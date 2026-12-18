#ifndef PITRIX_WEATHER_PLACES_H
#define PITRIX_WEATHER_PLACES_H

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// 来源、署名和导出规则见 tools/export-weather-places.mjs。仅索引有坐标的区划。
// 在 fork 前读取一次，子进程共享只读页，配置校验时不再访问文件系统。
typedef struct {
  uint32_t code;
  int32_t latitude_e6;
  int32_t longitude_e6;
} weather_place_t;

#define WEATHER_POINT_COUNT 38524
static weather_place_t g_weather_points[WEATHER_POINT_COUNT];
static size_t g_weather_point_count;

static uint32_t parse_place_code(const char *code)
{
  size_t len = strlen(code);
  if ((len != 2 && len != 4 && len != 6 && len != 9) ||
      code[0] == '0' || strspn(code, "0123456789") != len) return 0;
  return (uint32_t)strtoul(code, NULL, 10);
}

static int load_weather_places(const char *file_name)
{
  char line[128];
  size_t count = 0;
  uint32_t previous = 0;
  g_weather_point_count = 0;
  FILE *file = fopen(file_name, "r");
  if (!file) return -1;

  while (fgets(line, sizeof(line), file)) {
    char *name = strchr(line, '\t');
    if (!name) break;
    *name++ = '\0';
    char *point = strchr(name, '\t');
    uint32_t code = parse_place_code(line);
    if (!point || point == name || code <= previous) break;
    previous = code;
    point++;
    if (strcmp(point, "-\n") == 0) continue;
    if (count == WEATHER_POINT_COUNT) break;

    char *end;
    double latitude = strtod(point, &end);
    if (*end != ',' || !isfinite(latitude) || latitude <= 0 || latitude > 90) break;
    double longitude = strtod(end + 1, &end);
    if (strcmp(end, "\n") != 0 || !isfinite(longitude) || longitude <= 0 || longitude > 180) break;
    g_weather_points[count++] = (weather_place_t){
      .code = code, .latitude_e6 = lround(latitude * 1e6), .longitude_e6 = lround(longitude * 1e6)
    };
  }
  int complete = feof(file) && !ferror(file) && count == WEATHER_POINT_COUNT;
  if (fclose(file) != 0 || !complete) return -1;
  g_weather_point_count = count;
  return 0;
}

static const weather_place_t *find_weather_place(const char *value)
{
  uint32_t code = parse_place_code(value);
  size_t low = 0, high = g_weather_point_count;
  while (low < high) {
    size_t mid = low + (high - low) / 2;
    const weather_place_t *point = &g_weather_points[mid];
    if (point->code == code) return point;
    if (point->code < code) low = mid + 1;
    else high = mid;
  }
  return NULL;
}

#endif
