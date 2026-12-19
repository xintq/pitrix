// Linux 无硬件回归。只用匿名共享内存和 socketpair，保留真实计时和断线行为。
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <assert.h>
#include <time.h>

static int sleep_calls;
static void (*observe_frame)(void);
static int counted_sleep(clockid_t clock_id, int flags, const struct timespec *target,
                         struct timespec *remaining)
{
  assert(clock_id == CLOCK_MONOTONIC && flags == TIMER_ABSTIME);
  if (observe_frame) {
    observe_frame();
    return 0;
  }
  sleep_calls++;
  return clock_nanosleep(clock_id, flags, target, remaining);
}

#define clock_nanosleep counted_sleep
#define ws2811_render record_render
#define main pitrix_device_main
#define PITRIX_CONFIG_DIR "."
#include "../main.c"
#undef main
#undef ws2811_render
#undef clock_nanosleep

static void check_json(const char *json, const ws2811_led_t *expected, bool with_time)
{
  cJSON *root = cJSON_ParseWithOpts(json, NULL, 1);
  assert(cJSON_IsObject(root));
  cJSON *pixels = cJSON_GetObjectItemCaseSensitive(root, "ledstring");
  assert(cJSON_IsArray(pixels) && cJSON_GetArraySize(pixels) == LED_COUNT);
  int index = 0;
  cJSON *pixel;
  cJSON_ArrayForEach(pixel, pixels) {
    assert(cJSON_IsNumber(pixel) && pixel->valuedouble == expected[index]);
    index++;
  }
  cJSON *stamp = cJSON_GetObjectItemCaseSensitive(root, "timestamp");
  if (with_time) {
    assert(cJSON_IsNumber(stamp) && fabs(stamp->valuedouble - time(NULL)) <= 3);
  } else {
    assert(!stamp);
  }
  cJSON_Delete(root);
}

static void test_format(void)
{
  ws2811_led_t leds[LED_COUNT];
  for (int i = 0; i < LED_COUNT; i++) leds[i] = UINT32_MAX;
  char json[SCREEN_JSON_SIZE];
  assert(format_screen_json(json, sizeof(json), leds, true) == 0);
  check_json(json, leds, true);
  assert(format_screen_json(json, sizeof(json), leds, false) == 0);
  check_json(json, leds, false);
  size_t len = strlen(json);
  assert(format_screen_json(json, len + 1, leds, false) == 0);
  size_t capacities[] = {0, 1, 16, len};
  for (int i = 0; i < LEN(capacities); i++) {
    size_t capacity = capacities[i];
    memset(json, '!', sizeof(json));
    assert(format_screen_json(json, capacity, leds, false) == -1);
    assert(json[capacity] == '!');
  }
  const uint32_t edges[] = {0, 1, 9, 10, 99, 100, 999, 1000, 0xFFFFFF, 1000000000, UINT32_MAX};
  for (int i = 0; i < LED_COUNT; i++) leds[i] = edges[i % LEN(edges)];
  assert(format_screen_json(json, sizeof(json), leds, true) == 0);
  check_json(json, leds, true);
  assert(format_screen_json(json, sizeof(json), leds, false) == 0);
  check_json(json, leds, false);
}

static void expect_line(FILE *input, const char *expected)
{
  char line[64];
  assert(fgets(line, sizeof(line), input) && !strcmp(line, expected));
}

static void read_frame(FILE *input, const ws2811_led_t *expected)
{
  char line[SCREEN_JSON_SIZE + 16];
  expect_line(input, "event: screen_update\n");
  assert(fgets(line, sizeof(line), input) && !strncmp(line, "data: ", 6));
  check_json(line + 6, expected, true);
  expect_line(input, "\n");
}

static FILE *open_stream(pid_t *worker)
{
  int sockets[2];
  assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
  pid_t child = fork();
  assert(child >= 0);
  if (!child) {
    alarm(18);
    close(sockets[0]);
    g_client_fp = fdopen(sockets[1], "w");
    assert(g_client_fp);
    stream_screen();
    _exit(fclose(g_client_fp) == 0 ? 0 : 1);
  }
  close(sockets[1]);
  FILE *input = fdopen(sockets[0], "r");
  assert(input);
  *worker = child;
  return input;
}

static void test_stream(void)
{
  pid_t child;
  FILE *input = open_stream(&child);
  ws2811_led_t leds[LED_COUNT] = {0};
  read_frame(input, leds);
  int64_t start = monotonic_ms();
  publish_screen(leds);
  assert(g_state->screen_revision == 0);
  expect_line(input, ": heartbeat\n");
  expect_line(input, "\n");
  int64_t elapsed = monotonic_ms() - start;
  assert(elapsed >= 9700 && elapsed < 12000);

  // 两个订阅者同时接收 5 Hz 动画。慢速轮询会使这五次同步请求超过两秒。
  pid_t second;
  FILE *other = open_stream(&second);
  read_frame(other, leds);
  start = monotonic_ms();
  for (uint32_t i = 1; i <= 5; i++) {
    usleep(200000);
    leds[0] = i;
    leds[LED_COUNT - 1] = UINT32_MAX - i;
    publish_screen(leds);
    publish_screen(leds);
    assert(g_state->screen_revision == i);
    read_frame(input, leds);
    read_frame(other, leds);
  }
  elapsed = monotonic_ms() - start;
  printf("两个预览连接各接收 5 帧，共用时 %" PRId64 " ms\n", elapsed);
  assert(elapsed < 1800);
  start = monotonic_ms();
  // 第二个子进程继承了第一个连接的读取端，先回收它。
  assert(fclose(other) == 0);
  int status;
  assert(waitpid(second, &status, 0) == second && WIFEXITED(status) && WEXITSTATUS(status) == 0);
  assert(fclose(input) == 0);
  assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
  assert(monotonic_ms() - start < 1500);
}

static int blocked_weather(struct weather_t *result)
{
  (void)result;
  for (;;) pause();
  return -1;
}

static void test_delay(void)
{
  g_weather_worker.due_ms = INT64_MAX;
  timer_tick();
  assert(timer_localtime());
  g_start_hour = timer_localtime()->tm_hour;
  g_stop_hour = (g_start_hour + 2) % 24;
  render_checkpoint();
  assert(g_display_on);
  int64_t start = monotonic_ms();
  delay(2000);
  int64_t elapsed = monotonic_ms() - start;
  assert(elapsed >= 1999 && elapsed < 3000 && sleep_calls >= 2 && sleep_calls <= 3);
  assert(g_state->renderer_checkpoint_ms >= start + 900);
  printf("2 秒静态帧共休眠 %d 次，实际用时 %" PRId64 " ms\n", sleep_calls, elapsed);

  // 下个检查点进入全天熄屏时段。取消的任务由后续检查点非阻塞回收。
  g_weather.fetched_ms = 123;
  assert(weather_worker_start(&g_weather_worker, monotonic_ms(), blocked_weather) == 0);
  pid_t job = g_weather_worker.pid;
  int result_fd = g_weather_worker.fd;
  g_stop_hour = g_start_hour;
  start = monotonic_ms();
  g_render_check_ms = start + 50;
  delay(2000);
  assert(!g_display_on && g_running && !g_renderer_failed && monotonic_ms() - start < 1000);
  int64_t deadline = monotonic_ms() + 1500;
  while (g_weather_worker.pid > 0 && monotonic_ms() < deadline) {
    usleep(1000);
    g_render_check_ms = -1;
    render_checkpoint();
  }
  assert(g_weather_worker.pid < 0 && g_weather_worker.fd < 0 && !g_weather_worker.due_ms);
  assert(waitpid(job, NULL, WNOHANG) < 0 && errno == ECHILD);
  assert(fcntl(result_fd, F_GETFD) == -1 && errno == EBADF);
  assert(g_weather.fetched_ms == 123);
  g_weather_worker.due_ms = INT64_MAX;
}

static int warnings;
static void count_warning(log_Event *event)
{
  assert(event->level == LOG_WARN);
  warnings++;
}

static void check_weather_icon(const char *info, bool night,
                               const ws2811_led_t (*expected)[64],
                               const ws2811_led_t (*scene)[LED_COUNT])
{
  assert(info);
  weather_icon_t icon = select_weather_icon(info, night);
  assert(icon.frames == expected && icon.fullscreen == scene);
  int count = (expected == IMG552_7X8X8 || expected == IMG563_7X8X8 || expected == IMG71_7X8X8) ? 7 : 8;
  assert(icon.count == count);
}

static void test_nmc_conditions(void)
{
  // 复现实况缺测但气温等观测值正常的响应；前一天的预报还未被服务端移除。
  const char *json =
    "{\"code\":0,\"msg\":\"success\",\"data\":{"
    "\"real\":{\"publish_time\":\"2026-12-30 10:35\","
    "\"weather\":{\"temperature\":-1.4,\"humidity\":35,\"info\":\"-\",\"img\":\"9999\"},"
    "\"wind\":{\"power\":\"2级\",\"degree\":40,\"speed\":2.6}},"
    "\"predict\":{\"detail\":["
    "{\"date\":\"2026-12-29\",\"day\":{\"weather\":{\"info\":\"雨\"}}},"
    "{\"date\":\"2026-12-30\",\"day\":{\"weather\":{\"info\":\"多云\",\"img\":\"1\"}},"
    "\"night\":{\"weather\":{\"info\":\"晴\",\"img\":\"0\"}}},"
    "{\"date\":\"2026-12-31\",\"day\":{\"weather\":{\"info\":\"-\",\"img\":\"02\"}}},"
    "{\"date\":\"2027-01-01\",\"day\":{\"weather\":{\"img\":5}}},"
    "{\"date\":\"2027-01-02\",\"day\":{\"weather\":{\"info\":\"未知\",\"img\":\"9999\"}},"
    "\"night\":{\"weather\":{\"info\":\"大雪\"}}},"
    "{\"date\":\"2027-01-03\",\"day\":{\"weather\":{\"info\":\"晴\"}}}]}}}";
  cJSON *root = cJSON_ParseWithOpts(json, NULL, 1);
  assert(root);
  struct tm local = {.tm_year = 126, .tm_mon = 11, .tm_mday = 30, .tm_hour = 10};
  struct weather_t current = {0};
  assert(parse_weather_nmc(root, &local, &current) == 0);
  assert(current.temperature == -1.4 && current.humidity == 35 && current.wind_speed == 2.6 && current.wind_degree == 40);
  check_weather_icon(current.info, false, IMG552_7X8X8, SCENE_CLOUDY);
  check_weather_icon(current.forecast[0], false, IMG563_7X8X8, SCENE_CLOUDY);
  check_weather_icon(current.forecast[1], false, WEATHER_ICON_HAIL, SCENE_STORM);
  check_weather_icon(current.forecast[2], false, WEATHER_ICON_HEAVY_SNOW, SCENE_SNOW);
  check_weather_icon(current.forecast[3], false, WEATHER_ICON_SUNNY, SCENE_SUNNY);

  local.tm_hour = g_night_start_hour;
  assert(parse_weather_nmc(root, &local, &current) == 0);
  check_weather_icon(current.info, true, WEATHER_ICON_CLEAR_NIGHT, SCENE_NIGHT);
  local.tm_hour = g_night_end_hour;
  cJSON *data = cJSON_GetObjectItemCaseSensitive(root, "data");
  cJSON *real = cJSON_GetObjectItemCaseSensitive(data, "real");
  cJSON *weather = cJSON_GetObjectItemCaseSensitive(real, "weather");
  cJSON *img = cJSON_GetObjectItemCaseSensitive(weather, "img");
  cJSON *info = cJSON_GetObjectItemCaseSensitive(weather, "info");
  assert(cJSON_SetValuestring(img, "00"));
  assert(parse_weather_nmc(root, &local, &current) == 0);
  check_weather_icon(current.info, false, WEATHER_ICON_SUNNY, SCENE_SUNNY);
  assert(cJSON_SetValuestring(info, "雷阵雨"));
  assert(parse_weather_nmc(root, &local, &current) == 0);
  check_weather_icon(current.info, false, IMG71_7X8X8, SCENE_STORM);

  cJSON_DeleteItemFromObjectCaseSensitive(weather, "info");
  const char *invalid[] = {"", "-", "0x", " 0", "9999", "99"};
  for (int i = 0; i < LEN(invalid); i++) {
    assert(cJSON_SetValuestring(img, invalid[i]));
    assert(!nmc_condition(weather, sizeof(current.info)));
  }
  assert(cJSON_ReplaceItemInObjectCaseSensitive(weather, "img", cJSON_CreateNumber(1.5)));
  assert(!nmc_condition(weather, sizeof(current.info)));
  assert(parse_weather_nmc(root, &local, &current) == 0);
  // 当天和未来四天都必须可信。禁止借用隔天的预报或提交残缺快照。
  cJSON *predict = cJSON_GetObjectItemCaseSensitive(data, "predict");
  cJSON *detail = cJSON_GetObjectItemCaseSensitive(predict, "detail");
  current.temperature = 18.5;
  cJSON_DeleteItemFromObjectCaseSensitive(cJSON_GetArrayItem(detail, 1), "day");
  assert(parse_weather_nmc(root, &local, &current) != 0 && current.temperature == 18.5);
  local.tm_hour = g_night_start_hour;
  cJSON_DeleteItemFromObjectCaseSensitive(cJSON_GetArrayItem(detail, 4), "night");
  assert(parse_weather_nmc(root, &local, &current) != 0 && current.temperature == 18.5);
  cJSON_Delete(root);
  check_weather_icon(current.info, false, IMG552_7X8X8, SCENE_CLOUDY);
}

static void test_weather_icons(void)
{
  // 通过实际 WMO 描述验证组合词的优先级，如雷雨伴冰雹和大阵雪。
  static const struct {
    const ws2811_led_t (*frames)[64];
    const ws2811_led_t (*scene)[LED_COUNT];
    int codes[5]; // -1 为结束标记，0 也是有效天气码
  } cases[] = {
    {WEATHER_ICON_SUNNY,         SCENE_SUNNY,  {0, 1, -1}},
    {IMG552_7X8X8,               SCENE_CLOUDY, {2, -1}},
    {IMG563_7X8X8,               SCENE_CLOUDY, {3, -1}},
    {WEATHER_ICON_FOG,           SCENE_MIST,   {45, 48, -1}},
    {WEATHER_ICON_LIGHT_RAIN,    SCENE_RAIN,   {51, 61, -1}},
    {WEATHER_ICON_MODERATE_RAIN, SCENE_RAIN,   {53, 63, -1}},
    {WEATHER_ICON_HEAVY_RAIN,    SCENE_RAIN,   {55, 65, -1}},
    {WEATHER_ICON_FREEZING_RAIN, SCENE_RAIN,   {56, 57, 66, 67, -1}},
    {WEATHER_ICON_LIGHT_SNOW,    SCENE_SNOW,   {71, 73, 77, 85, -1}},
    {WEATHER_ICON_HEAVY_SNOW,    SCENE_SNOW,   {75, 86, -1}},
    {WEATHER_ICON_SHOWERS,       SCENE_RAIN,   {80, 81, 82, -1}},
    {IMG71_7X8X8,                SCENE_STORM,  {95, -1}},
    {WEATHER_ICON_HAIL,          SCENE_STORM,  {96, 99, -1}}
  };
  for (int i = 0; i < LEN(cases); i++) {
    for (int j = 0; j < LEN(cases[i].codes) && cases[i].codes[j] != -1; j++)
      check_weather_icon(weather_wmo_description(cases[i].codes[j]), false,
                         cases[i].frames, cases[i].scene);
  }
  check_weather_icon("晴", true, WEATHER_ICON_CLEAR_NIGHT, SCENE_NIGHT);
  check_weather_icon("多云", true, WEATHER_ICON_PARTLY_CLOUDY_NIGHT, SCENE_CLOUDY_NIGHT);
  check_weather_icon("阴", true, IMG563_7X8X8, SCENE_CLOUDY_NIGHT);
  check_weather_icon("阴天", false, IMG563_7X8X8, SCENE_CLOUDY);
  check_weather_icon("雷阵雨", true, IMG71_7X8X8, SCENE_STORM);
  check_weather_icon("暴雨", false, WEATHER_ICON_HEAVY_RAIN, SCENE_RAIN);
  check_weather_icon("雨夹雪", false, WEATHER_ICON_SLEET, SCENE_RAIN);
  check_weather_icon("暴雪", false, WEATHER_ICON_HEAVY_SNOW, SCENE_SNOW);
  check_weather_icon("强阵雪", false, WEATHER_ICON_HEAVY_SNOW, SCENE_SNOW);
  check_weather_icon("霾", false, WEATHER_ICON_HAZE, SCENE_MIST);
  check_weather_icon("大风", false, WEATHER_ICON_WIND, SCENE_WIND);
  check_weather_icon("沙尘暴", false, WEATHER_ICON_DUST, SCENE_WIND);

  log_set_quiet(true);
  assert(log_add_callback(count_warning, NULL, LOG_WARN) == 0);
  for (int snapshot = 1; snapshot <= 2; snapshot++) {
    g_weather.fetched_ms = snapshot;
    check_weather_icon("-", false, WEATHER_ICON_UNKNOWN, SCENE_UNKNOWN);
    check_weather_icon("unknown", true, WEATHER_ICON_UNKNOWN, SCENE_UNKNOWN);
    assert(warnings == snapshot);
  }
}

static void test_wind_icons(void)
{
  // 用闭区间列出每个整数来向，北风跨过 0°，360° 与 0° 相同。
  static const struct {
    int first, last;
    const char *name;
    const ws2811_led_t (*frames)[PANEL_FRAME_COUNT][64];
  } sectors[] = {
    {  0,  14, "N",  &PANEL_WIND_N},
    { 15,  74, "NE", &PANEL_WIND_NE},
    { 75, 104, "E",  &PANEL_WIND_E},
    {105, 164, "SE", &PANEL_WIND_SE},
    {165, 194, "S",  &PANEL_WIND_S},
    {195, 254, "SW", &PANEL_WIND_SW},
    {255, 284, "W",  &PANEL_WIND_W},
    {285, 344, "NW", &PANEL_WIND_NW},
    {345, 360, "N",  &PANEL_WIND_N}
  };
  assert(PANEL_FRAME_COUNT == 8);
  for (int i = 0; i < LEN(sectors); i++) {
    for (int degree = sectors[i].first; degree <= sectors[i].last; degree++) {
      calculate_wind_direction(degree);
      assert(strcmp(g_wind_direction, sectors[i].name) == 0);
      assert(g_wind_direction_icon == *sectors[i].frames);
    }
  }
}

// 捕获每帧等待前的完整画面，能检测动画播放中额外叠加的像素。
static const ws2811_led_t (*expected_scene)[LED_COUNT];
static int observed;
static void check_displayed_frame(void)
{
  assert(observed < SCENE_FRAME_COUNT);
  for (int led = 0; led < LED_COUNT; led++) {
    int col = led / 8;
    int row = col % 2 ? 7 - led % 8 : led % 8;
    assert(g_ledstring.channel[0].leds[led] == expected_scene[observed][row * LED_WIDTH + col]);
  }
  observed++;
}

static void test_bitmap_clipping(void)
{
  ws2811_led_t pixels[LED_COUNT + 2], bitmap[7 * 5];
  ws2811_led_t *saved = g_ledstring.channel[0].leds;
  for (int i = 0; i < LEN(bitmap); i++) bitmap[i] = i + 1;
  g_ledstring.channel[0].leds = pixels + 1;
  // 覆盖四角、跨奇偶列、部分可见和完全不可见。独立从物理灯号反推坐标。
  for (int y = -5; y <= LED_HEIGHT; y++) {
    for (int x = -7; x <= LED_WIDTH; x++) {
      memset(pixels, 0xff, sizeof(pixels));
      draw_rgb_bitmap(y, x, bitmap, 7, 5);
      assert(pixels[0] == UINT32_MAX && pixels[LED_COUNT + 1] == UINT32_MAX);
      for (int led = 0; led < LED_COUNT; led++) {
        int col = led / 8;
        int row = col % 2 ? 7 - led % 8 : led % 8;
        ws2811_led_t expected = UINT32_MAX;
        if (row >= y && row < y + 5 && col >= x && col < x + 7)
          expected = bitmap[(row - y) * 7 + col - x];
        assert(pixels[led + 1] == expected);
      }
    }
  }
  draw_rgb_bitmap(0, 0, NULL, 7, 5);
  draw_rgb_bitmap(0, 0, bitmap, 0, 5);
  draw_rgb_bitmap(INT16_MIN, INT16_MAX, bitmap, 7, 5);
  for (int i = 0; i < LEN(pixels); i++) assert(pixels[i] == UINT32_MAX);
  g_ledstring.channel[0].leds = NULL;
  draw_rgb_bitmap(0, 0, bitmap, 7, 5);
  g_ledstring.channel[0].leds = saved;
}

static void test_fullscreen_frames(void)
{
  static const ws2811_led_t (*const scenes[])[SCENE_FRAME_COUNT][LED_COUNT] = {
    &SCENE_BOOT, &SCENE_SUNNY, &SCENE_NIGHT, &SCENE_CLOUDY, &SCENE_CLOUDY_NIGHT,
    &SCENE_RAIN, &SCENE_STORM, &SCENE_SNOW, &SCENE_MIST, &SCENE_WIND, &SCENE_UNKNOWN
  };
  assert(SCENE_FRAME_COUNT == 16 && LED_COUNT == 256);
  ws2811_led_t guarded[LED_COUNT + 2];
  ws2811_led_t *saved = g_ledstring.channel[0].leds;
  g_ledstring.channel[0].leds = guarded + 1;
  assert(!g_led_initialized);
  int old_transition = g_transition_delay;
  int old_display = g_display_on;
  int64_t old_checkpoint = g_render_check_ms;
  g_display_on = 1;
  g_render_check_ms = INT64_MAX;
  g_transition_delay = 0; // 直接显示首帧，分步下拉另测
  observe_frame = check_displayed_frame;
  for (int i = 0; i < LEN(scenes); i++) {
    memset(guarded, 0xff, sizeof(guarded));
    expected_scene = *scenes[i];
    observed = 0;
    play_fullscreen(expected_scene, expected_scene != SCENE_BOOT);
    assert(observed == SCENE_FRAME_COUNT);
    assert(guarded[0] == UINT32_MAX && guarded[LED_COUNT + 1] == UINT32_MAX);
  }
  observe_frame = NULL;
  g_transition_delay = old_transition;
  g_display_on = old_display;
  g_render_check_ms = old_checkpoint;
  g_ledstring.channel[0].leds = saved;
}

// 记录实际提交给驱动的帧，独立于休眠次数。下拉末帧也是图标首帧。
static ws2811_led_t submitted[LED_HEIGHT + 2 * PANEL_FRAME_COUNT][LED_COUNT];
static int submissions, waits;
ws2811_return_t record_render(ws2811_t *device)
{
  assert(submissions < LEN(submitted));
  memcpy(submitted[submissions++], device->channel[0].leds, sizeof(submitted[0]));
  return WS2811_SUCCESS;
}

static void count_wait(void) { waits++; }

static void switch_off(void)
{
  if (++waits == 3) {
    clear();
    g_display_on = 0;
  }
}

static void test_render_submissions(void)
{
  ws2811_led_t pixels[LED_COUNT], target[LED_COUNT];
  ws2811_led_t *saved = g_ledstring.channel[0].leds;
  int old_transition = g_transition_delay, old_display = g_display_on;
  int64_t old_checkpoint = g_render_check_ms;
  assert(!g_led_initialized && !observe_frame);
  g_ledstring.channel[0].leds = pixels;
  g_led_initialized = 1;
  g_display_on = 1;
  g_render_check_ms = INT64_MAX;
  observe_frame = count_wait;
  for (int i = 0; i < LED_COUNT; i++) pixels[i] = target[i] = i + 1;
  submissions = waits = 0;
  transition_pulldown(0);
  assert(submissions == 1 && waits == 0 && !memcmp(submitted[0], target, sizeof(target)));

  submissions = waits = 0;
  transition_pulldown(60);
  assert(submissions == LED_HEIGHT && waits == LED_HEIGHT);
  for (int f = 0; f < LED_HEIGHT; f++) {
    for (int y = 0; y < LED_HEIGHT; y++) {
      for (int x = 0; x < LED_WIDTH; x++) {
        int src = LED_HEIGHT - 1 - f + y;
        ws2811_led_t expected = src < LED_HEIGHT ? target[loc_to_led_id(src, x)] : BLACK;
        assert(submitted[f][loc_to_led_id(y, x)] == expected);
      }
    }
  }

  submissions = waits = 0;
  observe_frame = switch_off;
  transition_pulldown(60);
  assert(submissions == 3 && waits == 3 && !g_display_on);
  for (int i = 0; i < LED_COUNT; i++) assert(pixels[i] == BLACK);

  g_display_on = 1;
  observe_frame = count_wait;
  g_transition_delay = 60;
  for (int repeat = 0; repeat <= 1; repeat++) {
    submissions = waits = 0;
    build_common_appui("42%", PANEL_OUTDOOR_HUMIDITY, PANEL_FRAME_COUNT, repeat);
    int first = repeat ? 0 : LED_HEIGHT - 1;
    assert(submissions == first + 2 * PANEL_FRAME_COUNT + 1);
    int text_pixels = 0;
    for (int led = 64; led < LED_COUNT; led++) text_pixels += submitted[first][led] != BLACK;
    assert(text_pixels > 0);
    for (int i = first; i < submissions; i++) {
      int f = (i - first) % PANEL_FRAME_COUNT;
      for (int p = 0; p < 64; p++)
        assert(submitted[i][loc_to_led_id(p / 8, p % 8)] == PANEL_OUTDOOR_HUMIDITY[f][p]);
      // 蛇形布线的前 64 颗灯正好覆盖图标区域。
      assert(!memcmp(submitted[i] + 64, submitted[first] + 64, (LED_COUNT - 64) * sizeof(pixels[0])));
    }
  }
  observe_frame = NULL;
  g_led_initialized = 0;
  g_transition_delay = old_transition;
  g_display_on = old_display;
  g_render_check_ms = old_checkpoint;
  g_ledstring.channel[0].leds = saved;
}

static void test_forecast_frame(void)
{
  weather_icon_t forecast[] = {
    select_weather_icon("多云", false), select_weather_icon("大雪", false),
    select_weather_icon("雷雨", false), select_weather_icon("冻雨", false)
  };
  ws2811_led_t guarded[LED_COUNT + 2];
  ws2811_led_t *saved = g_ledstring.channel[0].leds;
  g_ledstring.channel[0].leds = guarded + 1;
  assert(loc_to_led_id(0, 0) == 0 && loc_to_led_id(7, 0) == 7);
  assert(loc_to_led_id(0, 31) == 255 && loc_to_led_id(7, 31) == 248);
  // 覆盖 7 帧与 8 帧的完整组合，从物理灯号反推每一天的逻辑坐标。
  for (int frame = 0; frame < 7 * 8; frame++) {
    memset(guarded, 0xff, sizeof(guarded));
    draw_forecast_frame(forecast, frame);
    assert(guarded[0] == UINT32_MAX && guarded[LED_COUNT + 1] == UINT32_MAX);
    for (int led = 0; led < LED_COUNT; led++) {
      int col = led / 8;
      int row = col % 2 ? 7 - led % 8 : led % 8;
      const weather_icon_t *icon = &forecast[col / 8];
      assert(guarded[led + 1] == icon->frames[frame % icon->count][row * 8 + col % 8]);
    }
  }
  g_ledstring.channel[0].leds = saved;
}

static void change_weather_place(void)
{
  if (++waits != 2) return;
  static const weather_place_t other = {.code = 3301};
  app_config_t config = {.weather_place = &other, .app_repeat_time = 1};
  apply_config(&config);
}

static void test_weather_interrupt(void)
{
  ws2811_led_t pixels[LED_COUNT];
  assert(!g_led_initialized && !observe_frame && g_weather_worker.pid < 0);
  g_ledstring.channel[0].leds = pixels;
  g_weather = (struct weather_t){.info = "晴", .forecast = {"晴", "阴", "小雨", "大雪"},
                                 .fetched_ms = monotonic_ms()};
  g_display_on = 1;
  g_transition_delay = 0;
  g_render_check_ms = INT64_MAX; // 测试期间不触发网络任务
  observe_frame = change_weather_place;
  waits = 0;
  assert(run_weather_app() == 0);
  assert(waits == 2 && g_weather.fetched_ms < 0 && g_weather_worker.pid < 0);
  assert(animation_active() && g_weather_display_ms == -1);
  observe_frame = NULL;
  g_ledstring.channel[0].leds = NULL;
}

int main(void)
{
  alarm(22);
  assert(setenv("TZ", "UTC0", 1) == 0);
  tzset();
  assert(init_shared_state() == 0);
  test_format();
  test_stream();
  test_delay();
  test_nmc_conditions();
  test_weather_icons();
  test_wind_icons();
  test_bitmap_clipping();
  test_fullscreen_frames();
  test_render_submissions();
  test_forecast_frame();
  test_weather_interrupt();
  assert(pthread_mutex_destroy(&g_state->mutex) == 0);
  assert(pthread_mutex_destroy(&g_state->config_commit_mutex) == 0);
  assert(unmap_shared_state() == 0 && !g_state);
  puts("通过：像素格式、SSE、定时熄屏、天气图标与告警、NMC 缺测与跨日预报、八风向、全屏与四天预报的 256 点映射");
  return 0;
}
