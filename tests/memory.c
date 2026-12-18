// Linux 无硬件回归。只在本测试进程模拟内存不足，不启动网络服务或修改设备配置。
#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>

static int g_fail_resize;
static int g_mutex_calls, g_fail_mutex, g_mutex_destroyed;

static void *test_resize(void *buffer, size_t bytes)
{
  return g_fail_resize ? NULL : realloc(buffer, bytes);
}

static int test_mutex_init(pthread_mutex_t *mutex, const pthread_mutexattr_t *attr)
{
  if (++g_mutex_calls == g_fail_mutex) return ENOMEM;
  return pthread_mutex_init(mutex, attr);
}

static int test_mutex_destroy(pthread_mutex_t *mutex)
{
  int rc = pthread_mutex_destroy(mutex);
  if (!rc) g_mutex_destroyed++;
  return rc;
}

#define main pitrix_device_main
#define PITRIX_CONFIG_DIR "."
#define realloc test_resize
#define pthread_mutex_init test_mutex_init
#define pthread_mutex_destroy test_mutex_destroy
#include "../main.c"
#undef pthread_mutex_destroy
#undef pthread_mutex_init
#undef realloc
#undef main

static void check_weather_buffer(void)
{
  curl_response_t response = {0};
  char chunk[4096];
  memset(chunk, 'w', sizeof(chunk));
  assert(pagedata_write_callback(chunk, 0, 1, &response) == 0);
  assert(pagedata_write_callback(chunk, 2, SIZE_MAX, &response) == 0);
  g_fail_resize = 1;
  assert(pagedata_write_callback(chunk, 1, 1, &response) == 0);
  assert(!response.data && !response.length && !response.capacity);

  g_fail_resize = 0;
  assert(pagedata_write_callback(chunk, 1, 4095, &response) == 4095);
  assert(response.capacity == 4096 && response.data[4095] == '\0');
  char *before = response.data;
  g_fail_resize = 1;
  assert(pagedata_write_callback(chunk, 1, 1, &response) == 0);
  assert(response.data == before && response.length == 4095 && response.capacity == 4096);
  assert(!memcmp(response.data, chunk, 4095) && response.data[4095] == '\0');

  g_fail_resize = 0;
  assert(pagedata_write_callback("!", 1, 1, &response) == 1);
  assert(response.data[4095] == '!' && response.data[4096] == '\0');
  for (size_t used = 4096; used < WEATHER_RESPONSE_MAX; used += sizeof(chunk)) {
    assert(pagedata_write_callback(chunk, 2, sizeof(chunk) / 2, &response) == sizeof(chunk));
    assert(response.length == used + sizeof(chunk) && response.capacity > response.length);
    assert(response.capacity <= WEATHER_RESPONSE_MAX + 1 && response.data[response.length] == '\0');
    assert(!memcmp(response.data + used, chunk, sizeof(chunk)));
  }
  assert(pagedata_write_callback(chunk, 1, 1, &response) == 0);
  assert(response.length == WEATHER_RESPONSE_MAX && response.data[response.length] == '\0');
  free(response.data);
}

static size_t g_json_calls, g_fail_json, g_live_json;

static void *test_json_alloc(size_t bytes)
{
  if (++g_json_calls == g_fail_json) return NULL;
  void *allocation = malloc(bytes);
  if (allocation) g_live_json++;
  return allocation;
}

static void test_json_free(void *allocation)
{
  if (!allocation) return;
  assert(g_live_json > 0);
  g_live_json--;
  free(allocation);
}

static void check_screen_reply(char *body, size_t length, const char *expected)
{
  char *reply = NULL;
  size_t count = 0;
  method = "POST";
  uri = "/api/screen";
  payload = body;
  payload_size = (int)length;
  g_client_fp = open_memstream(&reply, &count);
  assert(g_client_fp);
  route();
  assert(fclose(g_client_fp) == 0);
  g_client_fp = NULL;
  payload = method = uri = NULL;
  payload_size = 0;
  assert(reply && strstr(reply, "HTTP/1.1 201 Created\r\n\r\n") == reply);
  assert(!strcmp(strstr(reply, "\r\n\r\n") + 4, expected));
  free(reply);
  assert(!g_live_json);
}

static void check_json_ownership(void)
{
  cJSON_Hooks hooks = {.malloc_fn = test_json_alloc, .free_fn = test_json_free};
  cJSON_InitHooks(&hooks);
  app_config_t config = {.app_repeat_time = 1, .weather_url = WEATHER_URL,
                         .weather_user_agent = WEATHER_USER_AGENT, .pi_temp_path = PI_TEMP_PATH};
  char *json = NULL;
  size_t length = 0;
  assert(serialize_config(&config, &json, &length) == 0 && length == strlen(json));
  size_t calls = g_json_calls;
  cJSON_free(json);
  assert(!g_live_json && calls > 0);
  // 逐一让对象、键名、值和打印缓冲区的分配失败，调用方不应拿到半份配置。
  for (size_t i = 1; i <= calls; i++) {
    g_fail_json = i;
    g_json_calls = 0;
    json = "unchanged";
    length = 1;
    assert(serialize_config(&config, &json, &length) == -1);
    assert(!json && !length && !g_live_json);
  }

  const char *bad = "{\"reason\":\"Bad JSON\",\"result\":\"failed\"}";
  g_fail_json = 1;
  g_json_calls = 0;
  check_screen_reply("{}", 2, bad);
  assert(g_json_calls == 1);
  g_fail_json = 0;
  check_screen_reply("", 0, "{\"result\":\"failed\"}");
  check_screen_reply("{", 1, bad);
  check_screen_reply("{} {}", 5, bad);
  check_screen_reply("{}\0 ", 4, bad);
  char valid[] = "{\"ledstring\":[1,2]} \r\n";
  check_screen_reply(valid, sizeof(valid) - 1, "{\"result\":\"success\"}");
  cJSON_InitHooks(NULL);
  printf("配置序列化的 %zu 个分配失败分支均已释放\n", calls);
}

static void check_cached_reads(void)
{
  set_default_config();
  assert(g_state->config_len && g_state->config_revision);
  pull_config_from_mmap();
  assert(g_applied_config_revision == g_state->config_revision);
  cJSON_Hooks hooks = {.malloc_fn = test_json_alloc, .free_fn = test_json_free};
  cJSON_InitHooks(&hooks);
  g_json_calls = 0;
  g_fail_json = 1;
  for (int i = 0; i < 10; i++) {
    char *reply = NULL;
    size_t count = 0;
    method = "GET";
    uri = "/api/config";
    g_client_fp = open_memstream(&reply, &count);
    assert(g_client_fp);
    route();
    assert(fclose(g_client_fp) == 0);
    g_client_fp = NULL;
    method = uri = NULL;
    assert(reply && strstr(reply, "HTTP/1.1 200 OK\r\n") == reply);
    assert(strstr(reply, "\"app_repeat_time\":1"));
    free(reply);
    pull_config_from_mmap();
  }
  assert(!g_json_calls && !g_live_json);
  g_fail_json = 0;
  cJSON_InitHooks(NULL);
}

static void check_shared_state(void)
{
  for (int i = 1; i <= 2; i++) {
    g_mutex_calls = g_mutex_destroyed = 0;
    g_fail_mutex = i;
    assert(init_shared_state() == ENOMEM && !g_state);
    assert(g_mutex_destroyed == i - 1);
  }
  g_fail_mutex = 0;
  assert(init_shared_state() == 0 && g_state);
  assert(init_shared_state() == EALREADY);
  assert(state_lock() == 0);
  state_unlock();
  check_cached_reads();
  assert(pthread_mutex_destroy(&g_state->config_commit_mutex) == 0);
  assert(pthread_mutex_destroy(&g_state->mutex) == 0);
  assert(unmap_shared_state() == 0 && !g_state);
  assert(unmap_shared_state() == 0 && state_lock() == EINVAL);
}

int main(void)
{
  check_weather_buffer();
  check_json_ownership();
  check_shared_state();
  puts("通过：天气分段写入和扩容失败、JSON 资源回收、共享状态初始化与释放");
  return 0;
}
