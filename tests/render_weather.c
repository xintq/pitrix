/* 无硬件回归；不访问生产配置、天气网络或 LED。 */
#define _POSIX_C_SOURCE 200809L
#include "../weather_worker.h"
#include "../bme280.h"
#include <assert.h>
#include <stdio.h>

static int config_copy, gate[2];
static int mock_fetch(struct weather_t *r)
{
  char token;
  if (read(gate[0], &token, 1) != 1) return -1;
  *r = (struct weather_t){ .fetched_ms = 100, .temperature = config_copy,
                          .forecast = { "clear", "snow", "rain", "sun" } };
  return token == 's' ? 0 : -1;
}

static int await_result(weather_worker_t *w, struct weather_t *result, int64_t now)
{
  int64_t deadline = monotonic_ms() + 2000;
  int rc;
  do {
    rc = weather_worker_poll(w, now, 0, mock_fetch, result);
    if (rc || w->pid < 0) return rc;
    struct timespec nap = { .tv_nsec = 1000000 };
    nanosleep(&nap, NULL);
  } while (monotonic_ms() < deadline);
  assert(!"mock weather child failed to finish");
  return -99;
}

static void test_worker(void)
{
  weather_worker_t w = WEATHER_WORKER_INIT;
  struct weather_t r = { .fetched_ms = -1 };
  assert(WEATHER_STALL_SEC == 30L && WEATHER_JOB_MAX_MS == 120000L);
  assert(weather_time_left_ms(1000, 1000) == 120000L);
  assert(weather_time_left_ms(1000, 31000) == 90000L);
  assert(weather_time_left_ms(1000, 120999) == 1);
  assert(!weather_time_left_ms(1000, 121000) && !weather_time_left_ms(1000, 121001));
  assert(!weather_time_left_ms(-1, 0) && !weather_time_left_ms(1000, 999));
  assert(pipe(gate) == 0);
  config_copy = 15;
  assert(weather_worker_poll(&w, 100, 0, mock_fetch, &r) == 0 && w.pid < 0);
  assert(weather_worker_poll(&w, 100, 1, mock_fetch, &r) == 0 && w.pid > 0);
  config_copy = 99; /* 子进程获取的是发起时的配置 */
  pid_t first = w.pid;
  for (int i = 0; i < 10; ++i)
    assert(weather_worker_poll(&w, 101+i, 1, mock_fetch, &r) == 0 && w.pid == first && r.fetched_ms == -1);
  // 越过旧的 40 秒门槛仍可成功，在 120 秒前收到的响应可用。
  assert(weather_worker_poll(&w, 40100, 1, mock_fetch, &r) == 0 && w.pid == first);
  int64_t completed = 100 + WEATHER_JOB_MAX_MS - 1;
  assert(write(gate[1], "s", 1) == 1 && await_result(&w, &r, completed) == 1);
  assert(r.temperature == 15 && !strcmp(r.forecast[3], "sun") && w.fd == -1);
  assert(weather_is_fresh(100, r.fetched_ms) && weather_is_fresh(100 + WEATHER_MAX_AGE_MS - 1, r.fetched_ms));
  assert(!weather_is_fresh(99, r.fetched_ms) && !weather_is_fresh(100 + WEATHER_MAX_AGE_MS, r.fetched_ms));
  int64_t next = completed + WEATHER_REFRESH_MS;
  assert(weather_worker_poll(&w, next-1, 1, mock_fetch, &r) == 0 && w.pid < 0);
  assert(weather_worker_poll(&w, next, 1, mock_fetch, &r) == 0 && w.pid > 0);
  assert(write(gate[1], "f", 1) == 1 && await_result(&w, &r, next) == -1);
  assert(r.temperature == 15 && w.due_ms == next + WEATHER_RETRY_MS);
  next = w.due_ms;
  assert(weather_worker_poll(&w, next, 1, mock_fetch, &r) == 0 && w.pid > 0);
  weather_worker_invalidate(&w);
  assert(await_result(&w, &r, next) == 0 && w.due_ms == 0 && r.temperature == 15);
  /* 模拟系统单调时间越过总超时，另外验证关停回收不留下僵尸。 */
  assert(weather_worker_poll(&w, next, 1, mock_fetch, &r) == 0 && w.pid > 0);
  assert(await_result(&w, &r, next + WEATHER_JOB_MAX_MS) == -1 && r.temperature == 15);
  assert(weather_worker_poll(&w, w.due_ms, 1, mock_fetch, &r) == 0 && w.pid > 0);
  pid_t final = w.pid;
  weather_worker_stop(&w); weather_worker_stop(&w);
  assert(w.fd < 0 && w.pid < 0 && waitpid(final, NULL, WNOHANG) == -1 && errno == ECHILD);
  close(gate[0]); close(gate[1]);
}

static void test_hours(void)
{
  for (int start = 0; start < 24; start++)
    for (int stop = 0; stop < 24; stop++)
      for (int h = 0; h < 24; h++)
        assert(hour_in_window(h, start, stop) == ((h-start+24)%24 < (stop-start+24)%24));
}

static void test_sensors(void)
{
  char neg[] = "-1000\n", hot[] = "42000", bad[] = "123\nbad", nul[] = "42\0x";
  assert(parse_cpu_millidegrees(neg, sizeof(neg)-1) == -1.0);
  assert(parse_cpu_millidegrees(hot, sizeof(hot)-1) == 42.0);
  assert(isnan(parse_cpu_millidegrees(bad, sizeof(bad)-1)) && isnan(parse_cpu_millidegrees(nul, sizeof(nul)-1)));
  /* Bosch 参考温压向量 adc_T=519888, adc_P=415148 */
  bme280_calib_data cal = { .dig_T1=27504, .dig_T2=26435, .dig_T3=-1000,
    .dig_P1=36477, .dig_P2=-10685, .dig_P3=3024, .dig_P4=2855, .dig_P5=140,
    .dig_P6=-7, .dig_P7=15500, .dig_P8=-14600, .dig_P9=6000, .dig_H2=128 };
  uint8_t raw[8] = {0x65,0x5a,0xc0,0x7e,0xed,0x00,0x64,0};
  float t=0, h=0, p=0;
  assert(bme280_compensate(&cal, raw, &t, &h, &p) == 0);
  assert(fabs(t-25.08) < 0.01 && fabs(p-1006.53) < 0.02 && h == 50.0);
  raw[3] = 0x80; raw[4] = raw[5] = 0; t = h = p = -3;
  assert(bme280_compensate(&cal, raw, &t, &h, &p) < 0 && t == -3 && h == -3 && p == -3);
}

int main(void)
{
  alarm(8); /* 捕获误引入的阻塞式 wait/read */
  test_hours(); test_worker(); test_sensors();
  puts("通过：时段、天气异步/快照/重试/退出、温度和 BME280 参考向量");
  return 0;
}
