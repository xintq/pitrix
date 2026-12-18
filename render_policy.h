#ifndef PITRIX_RENDER_POLICY_H
#define PITRIX_RENDER_POLICY_H

#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* 半开区间，包括开始小时、不包括停止小时；同一小时为空区间。 */
static inline int hour_in_window(int hour, int start, int stop)
{
  return start <= stop ? hour >= start && hour < stop : hour >= start || hour < stop;
}

static inline int64_t monotonic_ms(void)
{
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return -1;
  return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

#define WEATHER_REFRESH_MS (15 * 60 * 1000)
#define WEATHER_RETRY_MS   (60 * 1000)
#define WEATHER_MAX_AGE_MS (60 * 60 * 1000)
#define WEATHER_JOB_MAX_MS (40 * 1000) /* 两个 provider 各 15 秒，另留解析及调度余量 */

static inline int weather_is_fresh(int64_t now, int64_t received)
{
  return received >= 0 && now >= received && now - received < WEATHER_MAX_AGE_MS;
}

/* sysfs 温度单位为毫摄氏度，可带一个末尾换行；失败不生成假温度。 */
static inline double parse_cpu_millidegrees(char *buf, size_t count)
{
  char *end;
  if (!count || memchr(buf, '\0', count)) return NAN;
  if (buf[count - 1] == '\n') count--;
  buf[count] = '\0'; /* 调用方提供额外一个字节 */
  errno = 0;
  long value = strtol(buf, &end, 10);
  if (errno || end == buf || end != buf + count || value < -100000 || value > 200000) return NAN;
  return value / 1000.0;
}

#endif
