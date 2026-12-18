// Linux 无硬件回归：经 route() 的内存流，不开端口，不访问 /etc 或 LED。
#define main pitrix_device_main
#define PITRIX_CONFIG_DIR "."
#define PUBLIC_DIR "./public/"
#include "../main.c"
#undef main
#include <assert.h>

static char *request(const char *verb, const char *endpoint, const char *body, const char *status)
{
  char *reply = NULL;
  size_t count = 0;
  method = (char *)verb; uri = (char *)endpoint;
  payload = (char *)(body ? body : ""); payload_size = (int)strlen(payload);
  g_client_fp = open_memstream(&reply, &count);
  assert(g_client_fp);
  route(); assert(fclose(g_client_fp) == 0); g_client_fp = NULL;
  assert(reply && strncmp(reply, status, strlen(status)) == 0);
  assert(strstr(reply, "\r\n\r\n"));
  return reply;
}

static void check_weather_places(const char *cfg)
{
  char url[512];
  assert(find_weather_place("11") && find_weather_place("500229") && find_weather_place("659004003"));
  assert(!find_weather_place("33") && !find_weather_place("4190") && !find_weather_place("03301"));
  assert(build_open_meteo_url(url, sizeof(url)) == 0);
  assert(strstr(url, "latitude=39.902800&longitude=116.401200"));
  assert(strstr(url, "timezone=Asia%2FShanghai") && build_open_meteo_url(url, 20) != 0);

  cJSON *root = cJSON_Parse(cfg);
  cJSON *config = cJSON_GetObjectItemCaseSensitive(root, "config");
  assert(cJSON_IsObject(config));
  const char *codes[] = {"3301", "330106", "330106012"};
  const char *points[] = {"latitude=30.249300&longitude=120.205300",
                          "latitude=30.261800&longitude=120.125400",
                          "latitude=30.261100&longitude=120.121900"};
  for (int i = 0; i < LEN(codes); i++) {
    cJSON_DeleteItemFromObjectCaseSensitive(config, "weather_place_code");
    assert(cJSON_AddStringToObject(config, "weather_place_code", codes[i]));
    char *json = cJSON_PrintUnformatted(root);
    assert(json);
    free(request("POST", "/api/config", json, "HTTP/1.1 201 "));
    cJSON_free(json);
    g_weather.fetched_ms = 100;
    g_weather_worker.due_ms = 1000;
    pull_config_from_mmap();
    assert(g_weather.fetched_ms == -1 && g_weather_worker.due_ms == 0);
    assert(g_weather_place == find_weather_place(codes[i]));
    assert(build_open_meteo_url(url, sizeof(url)) == 0 && strstr(url, points[i]));
    assert(reload_persisted_config() == 0);
    char *reply = request("GET", "/api/config", NULL, "HTTP/1.1 200 ");
    assert(strstr(reply, codes[i]));
    free(reply);
  }
  cJSON_DeleteItemFromObjectCaseSensitive(config, "weather_place_code");
  assert(cJSON_AddStringToObject(config, "weather_place_code", "4190"));
  char *invalid = cJSON_PrintUnformatted(root);
  assert(invalid);
  free(request("POST", "/api/config", invalid, "HTTP/1.1 400 "));
  cJSON_free(invalid);
  assert(reload_persisted_config() == 0 && strstr(g_state->config, "330106012"));
  // 旧配置没有地点字段时使用示例地点。
  cJSON_DeleteItemFromObjectCaseSensitive(config, "weather_place_code");
  char *legacy = cJSON_PrintUnformatted(root);
  assert(legacy);
  free(request("POST", "/api/config", legacy, "HTTP/1.1 201 "));
  cJSON_free(legacy);
  cJSON_Delete(root);
  pull_config_from_mmap();
  assert(!g_weather_place);
}

static void check_backup_weather_url(const char *cfg)
{
  cJSON *root = cJSON_Parse(cfg);
  cJSON *config = cJSON_GetObjectItemCaseSensitive(root, "config");
  assert(cJSON_IsObject(config));
  assert(!g_weather_url[0] && !strcmp(g_weather_user_agent, "User-Agent: PiTrix weather display"));
  const char *urls[] = {"https://example.invalid/weather", "http://example.invalid/weather",
                        "missing-scheme", "https://example.invalid/weather\n", ""};
  for (int i = 0; i < LEN(urls); i++) {
    bool valid = i != 2 && i != 3;
    cJSON_DeleteItemFromObjectCaseSensitive(config, "weather_url");
    assert(cJSON_AddStringToObject(config, "weather_url", urls[i]));
    char *json = cJSON_PrintUnformatted(root);
    assert(json);
    free(request("POST", "/api/config", json, valid ? "HTTP/1.1 201 " : "HTTP/1.1 400 "));
    cJSON_free(json);
    pull_config_from_mmap();
    assert(!strcmp(g_weather_url, valid ? urls[i] : urls[1]));
  }
  cJSON_DeleteItemFromObjectCaseSensitive(config, "weather_url");
  char *json = cJSON_PrintUnformatted(root);
  assert(json);
  free(request("POST", "/api/config", json, "HTTP/1.1 201 "));
  cJSON_free(json);
  cJSON_Delete(root);
  assert(reload_persisted_config() == 0);
  assert(!strcmp(g_state->config, cfg));
}

static void check_config_snapshot(const char *original)
{
  uint64_t revision = g_state->config_revision;
  assert(revision && g_applied_config_revision == revision);
  // 重复提交相同的配置不需要渲染进程再次解析。
  free(request("POST", "/api/config", original, "HTTP/1.1 201 "));
  assert(g_state->config_revision == revision);
  size_t previous_len = g_state->config_len;
  cJSON *document = cJSON_Parse(original);
  cJSON *config = cJSON_GetObjectItemCaseSensitive(document, "config");
  assert(cJSON_IsObject(config));
  assert(cJSON_AddStringToObject(document, "other", "ignored"));
  assert(cJSON_ReplaceItemInObjectCaseSensitive(config, "weather_user_agent",
          cJSON_CreateString("User-Agent: \"x\" \\ {}}")));
  char *formatted = cJSON_Print(document);
  assert(formatted);
  free(request("POST", "/api/config", formatted, "HTTP/1.1 201 "));
  cJSON_free(formatted);
  assert(g_state->config_revision == revision + 1);
  char *reply = request("GET", "/api/config", NULL, "HTTP/1.1 200 ");
  char *expected = cJSON_PrintUnformatted(config);
  assert(expected && !strcmp(strstr(reply, "\r\n\r\n") + 4, expected));
  free(reply);
  cJSON_free(expected);
  cJSON_Delete(document);
  pull_config_from_mmap();
  assert(g_applied_config_revision == revision + 1);
  assert(g_state->config_len < previous_len);
  for (size_t i = g_state->config_len; i <= previous_len; i++)
    assert(g_state->config[i] == '\0');
  free(request("POST", "/api/config", original, "HTTP/1.1 201 "));
  assert(g_state->config_len == previous_len);
  pull_config_from_mmap();
  assert(g_applied_config_revision == revision + 2);
}

static void check_config_recovery(const char *updated, int expected_brightness)
{
  // 共享快照已有新值，渲染进程仍使用上一次成功拉取的配置。
  int previous_brightness = g_brightness;
  assert(previous_brightness != expected_brightness);
  FILE *file = fopen(get_config_file(), "w");
  assert(file && fputs(updated, file) >= 0);
  for (size_t i = strlen(updated); i < CONFIG_SIZE - 1; i++)
    assert(fputc(' ', file) != EOF);
  assert(fputs("invalid", file) >= 0 && fclose(file) == 0);

  assert(pthread_mutex_lock(&g_state->config_commit_mutex) == 0);
  g_state->config_recovery_pending = 1;
  assert(pthread_mutex_unlock(&g_state->config_commit_mutex) == 0);
  free(request("GET", "/api/config", NULL, "HTTP/1.1 503 "));
  pull_config_from_mmap();
  assert(g_brightness == previous_brightness);

  file = fopen(get_config_file(), "w");
  assert(file && fprintf(file, "%s \t\r\n", updated) > 0 && fclose(file) == 0);
  char *reply = request("GET", "/api/config", NULL, "HTTP/1.1 200 ");
  cJSON *readback = cJSON_Parse(strstr(reply, "\r\n\r\n") + 4);
  cJSON *brightness = cJSON_GetObjectItem(readback, "brightness");
  assert(cJSON_IsNumber(brightness) && brightness->valueint == expected_brightness);
  cJSON_Delete(readback);
  free(reply);
  pull_config_from_mmap();
  assert(g_brightness == expected_brightness);
}

static void check_renderer_health(int64_t checkpoint_ms, int ready)
{
  assert(state_lock() == 0);
  g_state->renderer_ready = 1;
  g_state->renderer_checkpoint_ms = checkpoint_ms;
  state_unlock();
  char *reply = request("GET", "/api/health", NULL, ready ? "HTTP/1.1 200 " : "HTTP/1.1 503 ");
  assert(strstr(reply, ready ? "\"renderer_ready\":true" : "\"renderer_ready\":false"));
  free(reply);
}

// 用本地 socket 按字节检查响应头与正文顺序。每次应只发送一份响应。
static void get_public(const char *resource, char *tag, char *bytes, size_t capacity)
{
  int sv[2];
  assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
  g_client_fp = fdopen(sv[0], "w");
  assert(g_client_fp);
  if (tag) reqhdr[0] = (header_t){"If-None-Match", tag};
  method = "GET";
  uri = (char *)resource;
  route();
  assert(fclose(g_client_fp) == 0);
  g_client_fp = NULL;
  method = uri = NULL;
  reqhdr[0] = (header_t){0};
  ssize_t got = recv(sv[1], bytes, capacity, MSG_WAITALL);
  assert(got > 0 && (size_t)got < capacity);
  bytes[got] = '\0';
  close(sv[1]);
}

static void check_public_files(void)
{
  assert(mkdir("public", 0700) == 0);
  FILE *page = fopen("public/index_v2.html", "w");
  assert(page && fputs("<html>PiTrix</html>", page) >= 0 && fclose(page) == 0);
  char bytes[1024], tag[128];
  get_public("/", NULL, bytes, sizeof(bytes));
  assert(strstr(bytes, "HTTP/1.1 200 OK\r\n") == bytes);
  assert(strstr(bytes, "Content-Type: text/html; charset=utf-8\r\n"));
  assert(strstr(bytes, "Content-Length: 19\r\n"));
  assert(strstr(bytes, "Cache-Control: no-cache\r\n"));
  assert(!strcmp(strstr(bytes, "\r\n\r\n"), "\r\n\r\n<html>PiTrix</html>"));
  char *header = strstr(bytes, "\r\nETag: ");
  assert(header && sscanf(header, "\r\nETag: %127s", tag) == 1);

  get_public("/", tag, bytes, sizeof(bytes));
  assert(strstr(bytes, "HTTP/1.1 304 Not Modified\r\n") == bytes && strstr(bytes, tag));
  assert(!strcmp(strstr(bytes, "\r\n\r\n"), "\r\n\r\n"));

  // 等长文件原子替换也必须使旧标记失效。
  page = fopen("public/new.html", "w");
  assert(page && fputs("<html>Update</html>", page) >= 0 && fclose(page) == 0);
  assert(rename("public/new.html", "public/index_v2.html") == 0);
  get_public("/index_v2.html", tag, bytes, sizeof(bytes));
  assert(strstr(bytes, "HTTP/1.1 200 OK\r\n") == bytes && !strstr(bytes, tag));
  assert(!strcmp(strstr(bytes, "\r\n\r\n"), "\r\n\r\n<html>Update</html>"));

  page = fopen("public/404.html", "w");
  assert(page && fputs("missing", page) >= 0 && fclose(page) == 0);
  get_public("/missing.html", "*", bytes, sizeof(bytes));
  assert(strstr(bytes, "HTTP/1.1 404 ") == bytes && strstr(bytes, "Cache-Control: no-store\r\n"));
  assert(!strcmp(strstr(bytes, "\r\n\r\n"), "\r\n\r\nmissing"));
  assert(unlink("public/404.html") == 0);
  assert(unlink("public/index_v2.html") == 0 && rmdir("public") == 0);
}

static void check_example_config(void)
{
  cJSON *document = load_json("pitrix_config.example.json");
  assert(cJSON_IsObject(document));
  char *json = cJSON_PrintUnformatted(document);
  cJSON_Delete(document);
  assert(json);
  app_config_t parsed;
  char reason[120];
  assert(parse_config_json(json, strlen(json), &parsed, reason, sizeof(reason)) == 0);
  assert(!parsed.weather_place && !parsed.weather_url[0]);
  assert(!strcmp(parsed.weather_user_agent, WEATHER_USER_AGENT));
  cJSON_free(json);
}

int main(void)
{
  assert(load_weather_places(PUBLIC_DIR "weather-places.tsv") == 0);
  check_example_config();
  char dir[] = "/tmp/pitrix-config-test.XXXXXX";
  assert(mkdtemp(dir) && chdir(dir) == 0);
  check_public_files();
  assert(init_shared_state() == 0);
  set_default_config();
  char *reply = request("POST", "/api/config", "{}", "HTTP/1.1 400 ");
  assert(strstr(reply, "\"result\":\"failed\"")); free(reply);
  char cfg[CONFIG_SIZE]; snprintf(cfg, sizeof(cfg), "%s", g_state->config);
  reply = request("POST", "/api/config", cfg, "HTTP/1.1 201 ");
  assert(strstr(reply, "\"result\":\"success\"")); free(reply);
  pull_config_from_mmap();
  check_backup_weather_url(cfg);
  check_config_snapshot(cfg);
  check_weather_places(cfg);
  char why[120], *updated = NULL; size_t len = 0;
  app_config_t parsed;
  assert(parse_config_json(cfg, strlen(cfg), &parsed, why, sizeof(why)) == 0);
  parsed.brightness = 37; assert(serialize_config(&parsed, &updated, &len) == 0);
  pid_t writer = fork(); assert(writer >= 0);
  if (!writer) {
    if (pthread_mutex_lock(&g_state->config_commit_mutex) || save_json(updated, get_config_file())) _exit(1);
    _exit(0); // 已落盘、尚未发布共享状态的正常测试退出；不对运行中的进程发信号
  }
  int result; assert(waitpid(writer, &result, 0) == writer && WIFEXITED(result) && !WEXITSTATUS(result));
  reply = request("GET", "/api/config", NULL, "HTTP/1.1 200 ");
  cJSON *readback = cJSON_Parse(strstr(reply, "\r\n\r\n") + 4);
  assert(readback && cJSON_GetObjectItem(readback, "brightness")->valueint == 37);
  cJSON_Delete(readback); free(reply); cJSON_free(updated);
  parsed.brightness = 38;
  assert(serialize_config(&parsed, &updated, &len) == 0);
  check_config_recovery(updated, parsed.brightness);
  cJSON_free(updated);
  check_renderer_health(monotonic_ms() - 5001, 0);
  check_renderer_health(monotonic_ms() + 60000, 0);
  check_renderer_health(monotonic_ms(), 1);
  assert(unlink(get_config_file()) == 0 && mkdir(get_config_file(), 0700) == 0);
  reply = request("POST", "/api/config", cfg, "HTTP/1.1 500 ");
  assert(strstr(reply, "Failed to persist")); free(reply);
  assert(rmdir(get_config_file()) == 0);
  pthread_mutex_destroy(&g_state->config_commit_mutex); pthread_mutex_destroy(&g_state->mutex);
  assert(unmap_shared_state() == 0 && !g_state);
  assert(chdir("/") == 0 && rmdir(dir) == 0);
  puts("通过：静态文件缓存与更新、配置读写、区划与旧地点兼容、写进程退出恢复、超长文件拒绝与修复、渲染健康检查"); return 0;
}
