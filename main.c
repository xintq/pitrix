#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

/********************************************************************************
 * LED Pixel Matrix in a Single C File
 * 
 * Ref.:
 * https://github.com/adafruit/Adafruit-GFX-Library
 * https://github.com/pixelit-project/PixelIt/
 * https://github.com/Blueforcer/awtrix3/tree/main
 * 
 * Layout of LED Matrix of WS2812b
y\x c00 c01 c02 c03 c04 c05 c06 c07 c08 c09 c10 c11 c12 c13 c14 c15 c16 c17 c18 c19 c20 c21 c22 c23 c24 c25 c26 c27 c28 c29 c30 c31
r00 000 015 016 031 032 047 048 063 064 079 080 095 096 111 112 127 128 143 144 159 160 175 176 191 192 207 208 223 224 239 240 255
r01 001 014 017 030 033 046 049 062 065 078 081 094 097 110 113 126 129 142 145 158 161 174 177 190 193 206 209 222 225 238 241 254
r02 002 013 018 029 034 045 050 061 066 077 082 093 098 109 114 125 130 141 146 157 162 173 178 189 194 205 210 221 226 237 242 253
r03 003 012 019 028 035 044 051 060 067 076 083 092 099 108 115 124 131 140 147 156 163 172 179 188 195 204 211 220 227 236 243 252
r04 004 011 020 027 036 043 052 059 068 075 084 091 100 107 116 123 132 139 148 155 164 171 180 187 196 203 212 219 228 235 244 251
r05 005 010 021 026 037 042 053 058 069 074 085 090 101 106 117 122 133 138 149 154 165 170 181 186 197 202 213 218 229 234 245 250
r06 006 009 022 025 038 041 054 057 070 073 086 089 102 105 118 121 134 137 150 153 166 169 182 185 198 201 214 217 230 233 246 249
r07 007 008 023 024 039 040 055 056 071 072 087 088 103 104 119 120 135 136 151 152 167 168 183 184 199 200 215 216 231 232 247 248
********************************************************************************/
#include <stdint.h>
#include <inttypes.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <linux/futex.h>
#include <sys/socket.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <getopt.h>
#include <time.h>
#include <math.h>
#include <pthread.h>
#include <curl/curl.h>
#include <cjson/cJSON.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <wiringPiI2C.h>

#include "clk.h"
#include "gpio.h"
#include "dma.h"
#include "pwm.h"
#include "version.h"
#include "ws2811.h"
#include "PixelItFont.h"
#include "icons.h"
#include "pixelit_icons.h"
#include "weather_icons.h"
#include "gallery_icons.h"
#include "log.h"
#include "bme280.h"
#include "weather_worker.h"
#include "weather_places.h"
#include "httpd.h"

///////////////////////////////// MACROS START /////////////////////////////////
#define CHUNK_SIZE 8192 // 分块发送静态页面和区划目录
// Public directory settings
#ifndef PUBLIC_DIR
#define PUBLIC_DIR "/opt/code/pitrix/public/"
#endif
#define INDEX_HTML "/index_v2.html"
#define NOT_FOUND_HTML "/404.html"
// #define DATABASE_NAME ":memory"
#ifndef PITRIX_CONFIG_DIR
#define PITRIX_CONFIG_DIR   "/etc"
#endif
#define CONFIG_FILE_NAME    "pitrix_config.json"
#define LED_WIDTH 32                       // LED宽度： x，column
#define LED_HEIGHT 8                       // LED 高度：y，row
#define LED_COUNT (LED_WIDTH * LED_HEIGHT) // 8x32 LED矩阵
#define LED_PIN 18                         // 连接LED矩阵的GPIO引脚
#define LED_FREQ WS2811_TARGET_FREQ        // LED刷新频率
#define LED_DMA 5                          // DMA通道
#define LED_BRIGHTNESS 50                  // LED亮度:0-255
#define STRIP_TYPE WS2812_STRIP            // 点阵类型，很关键，取决于 RGB 颜色的组成顺序，ws2812b 是 grb构成的
// #define STRIP_TYPE            WS2811_STRIP_RGB		// WS2812/SK6812RGB integrated chip+leds
// #define STRIP_TYPE              WS2811_STRIP_GBR		// WS2812/SK6812RGB integrated chip+leds
// #define STRIP_TYPE            SK6812_STRIP_RGBW		// SK6812RGBW (NOT SK6812RGB)
// 3 color R, G and B ordering
// #define WS2811_STRIP_RGB                         0x00100800
// #define WS2811_STRIP_RBG                         0x00100008
// #define WS2811_STRIP_GRB                         0x00081000
// #define WS2811_STRIP_GBR                         0x00080010
// #define WS2811_STRIP_BRG                         0x00001008
// #define WS2811_STRIP_BGR                         0x00000810

// 常用颜色定义
#define BLACK 0x000000
#define WHITE 0xFFFFFF
#define RED 0xFF0000
#define LIME 0x00FF00
#define BLUE 0x0000FF
#define YELLOW 0xFFFF00
#define CYAN 0x00FFFF
#define MAGENTA 0xFF00FF
#define SILVER 0xC0C0C0
#define GRAY 0x808080
#define MAROON 0x800000
#define OLIVE 0x808000
#define GREEN 0x008000
#define PURPLE 0x800080
#define TEAL 0x008080
#define NAVY 0x000080

// 不同亮度的颜色值
#define LED_BLACK 0
#define LED_RED_VERYLOW (3 << 11)
#define LED_RED_LOW (7 << 11)
#define LED_RED_MEDIUM (15 << 11)
#define LED_RED_HIGH (31 << 11)

#define LED_GREEN_VERYLOW (1 << 5)
#define LED_GREEN_LOW (15 << 5)
#define LED_GREEN_MEDIUM (31 << 5)
#define LED_GREEN_HIGH (63 << 5)

#define LED_BLUE_VERYLOW 3
#define LED_BLUE_LOW 7
#define LED_BLUE_MEDIUM 15
#define LED_BLUE_HIGH 31

#define LED_ORANGE_VERYLOW (LED_RED_VERYLOW + LED_GREEN_VERYLOW)
#define LED_ORANGE_LOW (LED_RED_LOW + LED_GREEN_LOW)
#define LED_ORANGE_MEDIUM (LED_RED_MEDIUM + LED_GREEN_MEDIUM)
#define LED_ORANGE_HIGH (LED_RED_HIGH + LED_GREEN_HIGH)

#define LED_PURPLE_VERYLOW (LED_RED_VERYLOW + LED_BLUE_VERYLOW)
#define LED_PURPLE_LOW (LED_RED_LOW + LED_BLUE_LOW)
#define LED_PURPLE_MEDIUM (LED_RED_MEDIUM + LED_BLUE_MEDIUM)
#define LED_PURPLE_HIGH (LED_RED_HIGH + LED_BLUE_HIGH)

#define LED_CYAN_VERYLOW (LED_GREEN_VERYLOW + LED_BLUE_VERYLOW)
#define LED_CYAN_LOW (LED_GREEN_LOW + LED_BLUE_LOW)
#define LED_CYAN_MEDIUM (LED_GREEN_MEDIUM + LED_BLUE_MEDIUM)
#define LED_CYAN_HIGH (LED_GREEN_HIGH + LED_BLUE_HIGH)

#define LED_WHITE_VERYLOW (LED_RED_VERYLOW + LED_GREEN_VERYLOW + LED_BLUE_VERYLOW)
#define LED_WHITE_LOW (LED_RED_LOW + LED_GREEN_LOW + LED_BLUE_LOW)
#define LED_WHITE_MEDIUM (LED_RED_MEDIUM + LED_GREEN_MEDIUM + LED_BLUE_MEDIUM)
#define LED_WHITE_HIGH (LED_RED_HIGH + LED_GREEN_HIGH + LED_BLUE_HIGH)

#define PI_TEMP_PATH "/sys/class/thermal/thermal_zone0/temp" // 树莓派温度记录文件
#define TRANSITION_DELAY 60                                  // 过度效果的默认延时，单位为毫秒
#define WEATHER_URL "" // 仅在用户配置备用站时请求 NMC
#define WEATHER_USER_AGENT "User-Agent: " OPEN_METEO_USER_AGENT
#ifndef LEN
// 计算数组长度
#define LEN(arr) ((int)(sizeof(arr) / sizeof(arr[0])))
#endif

#ifndef MIN
// 求较小值
#define MIN(a, b) (((a) < (b)) ? (a) : (b))
#endif

#ifndef RGB
// RGB 颜色转换为颜色值
#define RGB(r, g, b) (((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))
#endif

#ifndef READ_BYTE
// 读取一个字节（8 位）
#define READ_BYTE(addr) (*(const unsigned char *)(addr))
#endif

#ifndef READ_WORD
// 读取一个两个字节（16 位，一个字长）
#define READ_WORD(addr) (*(const unsigned short *)(addr))
#endif

#ifndef READ_DWORD
// 读取一个是个字节（32 位，双字长）
#define READ_DWORD(addr) (*(const unsigned long *)(addr))
#endif

// Pointers are a peculiar case...typically 16-bit on AVR boards,
// 32 bits elsewhere.  Try to accommodate both...
#if !defined(__INT_MAX__) || (__INT_MAX__ > 0xFFFF)
// 读取指针地址（32 位）
#define READ_POINTER(addr) ((void *)READ_DWORD(addr))
#else
// 读取指针地址（16 位）
#define READ_POINTER(addr) ((void *)READ_WORD(addr))
#endif

static inline GFXglyph *READ_GLYPH_POINTER(const GFXfont *g_gfx_font, uint8_t c)
{
#ifdef __AVR__
    return &(((GFXglyph *)READ_POINTER(&g_gfx_font->glyph))[c]);
#else
    // expression in __AVR__ section may generate "dereferencing type-punned
    // pointer will break strict-aliasing rules" warning In fact, on other
    // platforms (such as STM32) there is no need to do this pointer magic as
    // program memory may be read in a usual way So expression may be simplified
    return g_gfx_font->glyph + c;
#endif //__AVR__
}

static inline uint8_t *READ_BITMAP_PTR(const GFXfont *g_gfx_font)
{
#ifdef __AVR__
    return (uint8_t *)READ_POINTER(&g_gfx_font->bitmap);
#else
    // expression in __AVR__ section generates "dereferencing type-punned pointer
    // will break strict-aliasing rules" warning In fact, on other platforms (such
    // as STM32) there is no need to do this pointer magic as program memory may
    // be read in a usual way So expression may be simplified
    return g_gfx_font->bitmap;
#endif //__AVR__
}

#ifndef SWAP_INT16_T
// 交换变量值
#define SWAP_INT16_T(a, b) \
    {                      \
        int16_t t = a;     \
        a = b;             \
        b = t;             \
    }
#endif
///////////////////////////////// MACROS START /////////////////////////////////

//////////////////////////////// GLOBALS START /////////////////////////////////
#define CONFIG_SIZE (1024U * 8U)
// serialize_config 生成的对象只有 config 这一个字段。磁盘保存完整文档，API 只返回字段值。
#define CONFIG_JSON_PREFIX "{\"config\":"
#define CONFIG_PREFIX_LEN (sizeof(CONFIG_JSON_PREFIX) - 1)
#define RENDER_CHECK_MS 1000
#define RENDER_STALE_MS (5 * RENDER_CHECK_MS)
#define WEATHER_RESPONSE_MAX (1024U * 1024U)
#define OPEN_METEO_URL "https://api.open-meteo.com/v1/forecast?latitude=%.6f&longitude=%.6f" \
  "&current=temperature_2m,relative_humidity_2m,precipitation,weather_code,wind_speed_10m,wind_direction_10m" \
  "&daily=weather_code&wind_speed_unit=kmh&timezone=Asia%%2FShanghai&forecast_days=5"
#define OPEN_METEO_USER_AGENT "PiTrix weather display"

typedef struct {
  pthread_mutex_t mutex;
  pthread_mutex_t config_commit_mutex;
  int config_recovery_pending;  // 仅在持有 config_commit_mutex 时读写
  int renderer_ready;
  int64_t renderer_checkpoint_ms;
  int startup_config_valid;
  size_t config_len;
  uint64_t config_revision; // 仅在持有 mutex 时读写，0 表示尚未发布
  char config[CONFIG_SIZE];
  uint32_t screen_revision; // 受 mutex 保护，同时作为跨进程 futex 的等待值
  ws2811_led_t leds[LED_COUNT];
} shared_state_t;

typedef struct {
  int app_repeat_time;
  int enable_bme_app;
  int enable_pi_temp_app;
  int brightness;
  int night_end_hour;
  int night_start_hour;
  int start_hour;
  int stop_hour;
  int transition_delay_ms;
  const weather_place_t *weather_place;  // NULL 使用北京市示例点，可设置同地点的 NMC 备用站
  char weather_url[2048];
  char weather_user_agent[4096];
  char pi_temp_path[1024];
} app_config_t;

char g_config_file[PATH_MAX];
static shared_state_t *g_state;
static uint64_t g_applied_config_revision;
static pid_t g_renderer_pid = -1;
static pid_t g_http_pid = -1;
static pid_t g_http_pgid = -1;
static volatile sig_atomic_t g_running = 1;
static volatile sig_atomic_t g_signal_received = 0;
static int g_led_initialized = 0;
static int g_cleanup_done = 0;
static int g_renderer_failed = 0;
//////////////////////// 文字显示 START ////////////////////////
int g_cursor_y = 6;     // 打印字符时，光标开始的行号 y，默认位 6，代表第六行是字符的基线，也就是字符不能超过这一行
int g_cursor_x = 1;     // 打印字符时，光标开始的列号 x
int g_textsize_x = 1;   // 打印字符时，列（X）缩放比例
int g_textsize_y = 1;   // 打印字符时，行（Y）缩放比例
int g_rotation = 0;     // 打印字符时，旋转标记 (0 到 3)
int16_t _width = 0;       ///< Display width as modified by current rotation
int16_t _height = 0;      ///< Display height as modified by current rotation
int g_wrap = 0;         // 打印字符时，自动换行标记，目前不支持If set, 'g_wrap' text at right edge of display
const GFXfont *g_gfx_font = &PixelItFont;   // 全局字体，这里使用自定义字体
ws2811_led_t g_textcolor = 0xFFFF00;        // 全局字体颜色
ws2811_led_t g_textbgcolor = 0x000000;      // 全局字体背景颜色（目前不支持）
int g_cp437 = 0;        // 是否处理cp437的显示 bug，目前不支持，无视
int g_raw_width = 0;    // 原始显示宽度，值不变
int g_raw_height = 0;   // 原始显示高度，值不变
unsigned g_ticker = 0;  // 只依赖自增及奇偶，允许按无符号规则回绕
int g_app_repeat_time = 1; // App生命周期-也就是重复显示次数
int g_enable_bme_app = 0; // 是否启用BME传感器App
int g_enable_pi_temp_app = 1; // 是否在轮播中显示树莓派 CPU 温度
int g_night_start_hour = 18;
int g_night_end_hour = 6;
int g_start_hour = 4;
int g_stop_hour = 23;
int g_brightness = LED_BRIGHTNESS;
static const weather_place_t *g_weather_place;
char g_weather_url[2048];
char g_weather_user_agent[4096];
char g_pi_temp_path[1024];
int g_transition_delay = TRANSITION_DELAY;
//////////////////////// 文字显示 START ////////////////////////
/////////////////////// LED 矩阵 START ///////////////////////

// LED matrix 的数据结构
ws2811_t g_ledstring = {
    .freq = LED_FREQ,
    .dmanum = LED_DMA,
    .channel = {
        [0] = {
            // 只使用 0 号通道
            .gpionum = LED_PIN,
            .count = LED_COUNT,
            .invert = 0,
            .strip_type = STRIP_TYPE,
            .brightness = LED_BRIGHTNESS,
        },
        [1] = {
            .gpionum = 0,
            .count = 0,
            .invert = 0,
            .brightness = 0,
        },
    },
};
/////////////////////// LED 矩阵 END ///////////////////////

//////////////////////// 天气信息 START ////////////////////////

static struct weather_t g_weather = { .fetched_ms = -1 };
static weather_worker_t g_weather_worker = WEATHER_WORKER_INIT;
static int64_t g_weather_display_ms = -1; // 正在播放的快照时间，其他应用为 -1
static bool g_weather_interrupted;
static int g_display_on;       // 关闭时禁止显示动画帧
static int64_t g_render_check_ms = -1;
static void render_checkpoint(void);
char g_wind_direction[3];   // 全局风向
typedef struct {
  const ws2811_led_t (*frames)[64];
  int count;
  const ws2811_led_t (*fullscreen)[LED_COUNT];
} weather_icon_t;

static const ws2811_led_t (*g_wind_direction_icon)[64]; // 风向动图
///////////////////////// 天气信息 END /////////////////////////
static double g_pi_temperature = NAN;
static int64_t g_pi_temp_due_ms;
///////////////////////////////// GLOBALS END //////////////////////////////////

////////////////////////////// DELCARATION START ///////////////////////////////
ws2811_led_t rgb565_to_rgb888(ws2811_led_t rgb565);
int utf8_to_ascii(const char *utf8_char, uint32_t *ascii_code);
int loc_to_led_id(int row, int col);
void draw_pixel(int row, int col, ws2811_led_t color);
void _write_pixel(int16_t x0, int16_t y0, ws2811_led_t color);
int find_max(int arr[], int size);
int init_led_matrix();
void fill_screen(ws2811_led_t color);
void _write_line(int x0, int y0, int x1, int y1, int color);
void draw_vline(int r0, int c0, int h, ws2811_led_t color);
void draw_hline(int r0, int c0, int w, ws2811_led_t color);
void draw_line(int r0, int c0, int r1, int c1, ws2811_led_t color);
void fill_rect(int r0, int c0, int w, int h, ws2811_led_t color);
void fill_range(int r0, int c0, int r1, int c1, ws2811_led_t color);
void draw_rect(int r1, int c1, int w, int h, ws2811_led_t color);
void draw_circle(int16_t y0, int16_t x0, int16_t r, ws2811_led_t color);
void _draw_circle_helper(int16_t x0, int16_t y0, int16_t r, uint8_t cornername, ws2811_led_t color);
void _fill_circle_helper(int16_t x0, int16_t y0, int16_t r, uint8_t corners, int16_t delta, ws2811_led_t color);
void fill_circle(int16_t y0, int16_t x0, int16_t r, ws2811_led_t color);
void draw_round_rect(int16_t y, int16_t x, int16_t w, int16_t h, int16_t r, ws2811_led_t color);
void fill_triangle(int16_t y0, int16_t x0, int16_t y1, int16_t x1, int16_t y2, int16_t x2, ws2811_led_t color);
void _draw_bitmap(int16_t x, int16_t y, const uint8_t *bitmap, int16_t w,  int16_t h, ws2811_led_t color);
void draw_rgb_bitmap(int16_t r0, int16_t c0, const ws2811_led_t *bitmap,  int16_t w, int16_t h);
void draw_char(int16_t x, int16_t y, unsigned char c,  ws2811_led_t color, ws2811_led_t bg, uint8_t size_x,  uint8_t size_y);
size_t print_char(uint8_t c);
void show(void);
void cleanup(void);
static void ctrl_c_handler(int signum);
static void setup_handlers(void);
unsigned char get_bit(uint64_t data, int position);
void clear();
static void sleep_slice(int ms);
void delay(int ms);
// void log_info(const char *func, const char *format, ...);
void build_clock_ui();
void close_led_matrix();
void transition_pulldown(int delay_ms);
void transition_fadeout(int delay_ms);
void transition_fadein(int delay_ms);
void build_common_appui(char msg[], const ws2811_led_t gif[][64], int frames, int lifetime_count);
static void play_fullscreen(const ws2811_led_t frames[][LED_COUNT], bool pulldown);
int run_weather_app();
int run_clock_app();
int run_bme_app();
ws2811_led_t grb2rgb(ws2811_led_t grb);
ws2811_led_t rgb2grb(ws2811_led_t rgb);
void set_brightness(int brightness);
ws2811_return_t init();
struct tm *timer_localtime();
void timer_tick();
static weather_icon_t match_weather_icon(const char *info, bool night);
static weather_icon_t select_weather_icon(const char *info, bool night);
void calculate_wind_direction(int degree);
double get_pi_temperature();
void run_pi_stat_app();
void get_char_bounds(unsigned char c, int *x, int *y, int *minx, int *miny, int *maxx, int *maxy);
int read_bme280(float *temperature, float *humidity, float *pressure);
int save_json(const char *json_str, const char *file_name);
int save_cjson(cJSON *root, char *file_name);
cJSON *load_json(char *file_name);
char *get_config_file(void);
void set_default_config(void);
void init_config(void);
int save_config(void);
static int state_lock(void);
static void state_unlock(void);
static int parse_config_json(const char *json, size_t len, app_config_t *out,
                             char *reason, size_t reason_size);
static void apply_config(const app_config_t *config);
static int serialize_config(const app_config_t *config, char **json, size_t *len);
void route();
/////////////////////////////// DELCARATION END ////////////////////////////////

////////////////////////////// CONFIG FILE START ///////////////////////////////

// 每个进程只解除自己的映射。共享锁由监督进程在所有子进程退出后销毁。
static int unmap_shared_state(void)
{
  if (!g_state) return 0;
  if (munmap(g_state, sizeof(*g_state)) != 0) {
    log_error("shared state munmap failed: %s", strerror(errno));
    return -1;
  }
  g_state = NULL;
  return 0;
}

static int init_shared_state(void)
{
  pthread_mutexattr_t attr;
  if (g_state) return EALREADY;
  shared_state_t *state = mmap(NULL, sizeof(*state), PROT_READ | PROT_WRITE,
                              MAP_SHARED | MAP_ANONYMOUS, -1, 0);
  if (state == MAP_FAILED) return errno;

  // 匿名映射已清零。两把锁均初始化成功后才允许其他代码访问。
  int rc = pthread_mutexattr_init(&attr);
  if (rc != 0) goto fail;
  rc = pthread_mutexattr_setpshared(&attr, PTHREAD_PROCESS_SHARED);
  if (rc == 0) rc = pthread_mutexattr_setrobust(&attr, PTHREAD_MUTEX_ROBUST);
  if (rc == 0) rc = pthread_mutex_init(&state->mutex, &attr);
  if (rc == 0) {
    rc = pthread_mutex_init(&state->config_commit_mutex, &attr);
    if (rc != 0) pthread_mutex_destroy(&state->mutex);
  }
  pthread_mutexattr_destroy(&attr);
  if (rc != 0) goto fail;
  g_state = state;
  g_applied_config_revision = 0;
  return 0;

fail:
  if (munmap(state, sizeof(*state)) != 0)
    log_error("shared state munmap failed: %s", strerror(errno));
  return rc;
}

static int state_lock(void)
{
  int rc;
  if (g_state == NULL || g_state == MAP_FAILED) return EINVAL;
  rc = pthread_mutex_lock(&g_state->mutex);
  if (rc == EOWNERDEAD) {
    app_config_t recovered;
    char reason[80];
    memset(g_state->leds, 0, sizeof(g_state->leds));
    g_state->screen_revision++;
    // 写进程可能在拷贝后、更新版本前退出，恢复后让渲染进程重新检查配置。
    g_state->config_revision++;
    if (g_state->config_len >= CONFIG_SIZE || g_state->config[g_state->config_len] != '\0' ||
        parse_config_json(g_state->config, g_state->config_len, &recovered, reason, sizeof(reason)) != 0) {
      g_state->config_len = 0;
      memset(g_state->config, 0, sizeof(g_state->config));
      g_state->startup_config_valid = 0;
    }
    rc = pthread_mutex_consistent(&g_state->mutex);
    if (rc != 0) pthread_mutex_unlock(&g_state->mutex);
  }
  if (rc != 0) log_error("shared state lock failed: %s", strerror(rc));
  return rc;
}

static void state_unlock(void)
{
  int rc = pthread_mutex_unlock(&g_state->mutex);
  if (rc != 0) log_error("shared state unlock failed: %s", strerror(rc));
}

static int json_integer_in_range(cJSON *object, const char *name, int min, int max, int *value)
{
  cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
  if (!cJSON_IsNumber(item) || !isfinite(item->valuedouble) || floor(item->valuedouble) != item->valuedouble ||
      item->valuedouble < min || item->valuedouble > max) return -1;
  *value = (int)item->valuedouble;
  return 0;
}

static int json_optional_integer_in_range(cJSON *object, const char *name, int min, int max,
                                          int default_value, int *value)
{
  cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
  if (!item) {
    *value = default_value;
    return 0;
  }
  if (!cJSON_IsNumber(item) || !isfinite(item->valuedouble) ||
      floor(item->valuedouble) != item->valuedouble ||
      item->valuedouble < min || item->valuedouble > max) return -1;
  *value = (int)item->valuedouble;
  return 0;
}

static int json_string(cJSON *object, const char *name, char *value, size_t value_size, bool optional)
{
  cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
  size_t len;
  if (!item && optional) {
    value[0] = '\0';
    return 0;
  }
  if (!cJSON_IsString(item) || item->valuestring == NULL) return -1;
  len = strlen(item->valuestring);
  if ((!optional && len == 0) || len >= value_size) return -1;
  memcpy(value, item->valuestring, len + 1);
  return 0;
}

static int valid_temperature_path(const char *path)
{
  static const char prefix[] = "/sys/class/thermal/thermal_zone";
  const char *cursor;
  if (!path || strncmp(path, prefix, sizeof(prefix) - 1) != 0) return 0;
  cursor = path + sizeof(prefix) - 1;
  if (!isdigit((unsigned char)*cursor)) return 0;
  while (isdigit((unsigned char)*cursor)) cursor++;
  return strcmp(cursor, "/temp") == 0;
}

static int parse_config_json(const char *json, size_t len, app_config_t *out, char *reason, size_t reason_size)
{
  cJSON *root = NULL, *config;
  const char *end = NULL;
  app_config_t parsed;
  int ok = -1;
#define CONFIG_FAIL(msg) do { snprintf(reason, reason_size, "%s", (msg)); goto done; } while (0)
  if (!json || !out || len == 0 || len >= CONFIG_SIZE || memchr(json, '\0', len) != NULL)
    CONFIG_FAIL("Configuration size or NUL is invalid");
  if (json[len] != '\0') CONFIG_FAIL("Configuration is not terminated");
  root = cJSON_ParseWithLengthOpts(json, len + 1, &end, 1);
  if (!root || end != json + len || !cJSON_IsObject(root)) CONFIG_FAIL("Bad JSON object");
  config = cJSON_GetObjectItemCaseSensitive(root, "config");
  if (!cJSON_IsObject(config)) CONFIG_FAIL("Missing config object");
  if (json_integer_in_range(config, "app_repeat_time", 1, 10, &parsed.app_repeat_time) ||
      json_integer_in_range(config, "enable_bme_app", 0, 1, &parsed.enable_bme_app) ||
      json_optional_integer_in_range(config, "enable_pi_temp_app", 0, 1, 1,
                                     &parsed.enable_pi_temp_app) ||
      json_integer_in_range(config, "brightness", 0, 255, &parsed.brightness) ||
      json_integer_in_range(config, "night_end_hour", 0, 23, &parsed.night_end_hour) ||
      json_integer_in_range(config, "night_start_hour", 0, 23, &parsed.night_start_hour) ||
      json_integer_in_range(config, "start_hour", 0, 23, &parsed.start_hour) ||
      json_integer_in_range(config, "stop_hour", 0, 23, &parsed.stop_hour) ||
      json_integer_in_range(config, "transition_delay_ms", 0, 1000, &parsed.transition_delay_ms))
    CONFIG_FAIL("Invalid numeric configuration field");
  cJSON *place = cJSON_GetObjectItemCaseSensitive(config, "weather_place_code");
  parsed.weather_place = NULL;
  if (place) {
    if (!cJSON_IsString(place) || !place->valuestring) CONFIG_FAIL("Invalid weather_place_code");
    if (place->valuestring[0]) {
      parsed.weather_place = find_weather_place(place->valuestring);
      if (!parsed.weather_place) CONFIG_FAIL("Unknown weather_place_code or missing coordinates");
    }
  }
  if (json_string(config, "weather_url", parsed.weather_url, sizeof(parsed.weather_url), true) ||
      json_string(config, "weather_user_agent", parsed.weather_user_agent, sizeof(parsed.weather_user_agent), false) ||
      json_string(config, "pi_temp_path", parsed.pi_temp_path, sizeof(parsed.pi_temp_path), false))
    CONFIG_FAIL("Invalid or oversized string configuration field");
  if ((parsed.weather_url[0] && strncmp(parsed.weather_url, "http://", 7) &&
       strncmp(parsed.weather_url, "https://", 8)) ||
      strchr(parsed.weather_url, '\r') || strchr(parsed.weather_url, '\n'))
    CONFIG_FAIL("weather_url must be empty or HTTP(S) without CR/LF");
  if (strncmp(parsed.weather_user_agent, "User-Agent:", 11) != 0 ||
      parsed.weather_user_agent[11] == '\0' || strchr(parsed.weather_user_agent, '\r') ||
      strchr(parsed.weather_user_agent, '\n'))
    CONFIG_FAIL("weather_user_agent must contain one User-Agent value");
  if (!valid_temperature_path(parsed.pi_temp_path))
    CONFIG_FAIL("pi_temp_path must be /sys/class/thermal/thermal_zoneN/temp");
  *out = parsed;
  ok = 0;
done:
  cJSON_Delete(root);
  return ok;
#undef CONFIG_FAIL
}

static void apply_config(const app_config_t *config)
{
  g_app_repeat_time = config->app_repeat_time;
  g_enable_bme_app = config->enable_bme_app;
  g_enable_pi_temp_app = config->enable_pi_temp_app;
  if (g_brightness != config->brightness) set_brightness(config->brightness);
  g_brightness = config->brightness; g_night_end_hour = config->night_end_hour;
  g_night_start_hour = config->night_start_hour; g_start_hour = config->start_hour;
  g_stop_hour = config->stop_hour; g_transition_delay = config->transition_delay_ms;
  if (g_weather_place != config->weather_place) {
    if (g_weather_display_ms >= 0) g_weather_interrupted = true;
    g_weather_place = config->weather_place;
    g_weather.fetched_ms = -1;  // 新地点请求失败时也不能展示旧地点数据
    weather_worker_invalidate(&g_weather_worker);
  }
  if (strcmp(g_weather_url, config->weather_url) || strcmp(g_weather_user_agent, config->weather_user_agent)) {
    if (!g_weather_place) weather_worker_invalidate(&g_weather_worker);
    snprintf(g_weather_url, sizeof(g_weather_url), "%s", config->weather_url);
    snprintf(g_weather_user_agent, sizeof(g_weather_user_agent), "%s", config->weather_user_agent);
  }
  if (strcmp(g_pi_temp_path, config->pi_temp_path)) {
    snprintf(g_pi_temp_path, sizeof(g_pi_temp_path), "%s", config->pi_temp_path);
    g_pi_temp_due_ms = 0;
  }
}

static int serialize_config(const app_config_t *value, char **json, size_t *len)
{
  char place_code[11] = "";
  *json = NULL;
  *len = 0;
  if (value->weather_place)
    snprintf(place_code, sizeof(place_code), "%" PRIu32, value->weather_place->code);
  cJSON *root = cJSON_CreateObject(), *config;
  if (!root || !(config = cJSON_AddObjectToObject(root, "config"))) goto fail;
  if (!cJSON_AddNumberToObject(config, "app_repeat_time", value->app_repeat_time) ||
      !cJSON_AddNumberToObject(config, "enable_bme_app", value->enable_bme_app) ||
      !cJSON_AddNumberToObject(config, "enable_pi_temp_app", value->enable_pi_temp_app) ||
      !cJSON_AddNumberToObject(config, "brightness", value->brightness) ||
      !cJSON_AddNumberToObject(config, "night_end_hour", value->night_end_hour) ||
      !cJSON_AddNumberToObject(config, "night_start_hour", value->night_start_hour) ||
      !cJSON_AddNumberToObject(config, "start_hour", value->start_hour) ||
      !cJSON_AddNumberToObject(config, "stop_hour", value->stop_hour) ||
      !cJSON_AddNumberToObject(config, "transition_delay_ms", value->transition_delay_ms) ||
      !cJSON_AddStringToObject(config, "weather_place_code", place_code) ||
      !cJSON_AddStringToObject(config, "weather_url", value->weather_url) ||
      !cJSON_AddStringToObject(config, "weather_user_agent", value->weather_user_agent) ||
      !cJSON_AddStringToObject(config, "pi_temp_path", value->pi_temp_path)) goto fail;
  char *result = cJSON_PrintUnformatted(root);
  cJSON_Delete(root);
  if (!result) return -1;
  size_t length = strlen(result);
  if (length >= CONFIG_SIZE || length < CONFIG_PREFIX_LEN + 3 ||
      memcmp(result, CONFIG_JSON_PREFIX "{", CONFIG_PREFIX_LEN + 1) != 0 ||
      memcmp(result + length - 2, "}}", 2) != 0) {
    cJSON_free(result);
    return -1;
  }
  *json = result;
  *len = length;
  return 0;
fail:
  cJSON_Delete(root);
  return -1;
}

/// @brief 将 JSON 字符串保存到指定文件
/// @param json_str JSON 字符串
/// @param file_name 文件路径
/// @return 保存成功返回 0，否则返回 1
int save_json(const char *json_str, const char *file_name)
{
  char temp_path[PATH_MAX];
  char dir_path[PATH_MAX];
  char *slash;
  int fd = -1, dir_fd = -1, saved_errno = 0, renamed = 0;
  size_t len, written = 0;
  if (!json_str || !file_name) return 1;
  len = strlen(json_str);
  if (len >= CONFIG_SIZE - 1 ||
      snprintf(temp_path, sizeof(temp_path), "%s.tmp.XXXXXX", file_name) >= (int)sizeof(temp_path)) return 1;

  fd = mkstemp(temp_path);
  if (fd < 0) goto fail;
  if (fchmod(fd, 0600) != 0) goto fail;
  while (written < len + 1) {
    const char *source = written < len ? json_str : "\n";
    size_t remaining = written < len ? len - written : 1;
    ssize_t count = write(fd, source + (written < len ? written : 0), remaining);
    if (count < 0 && errno == EINTR) continue;
    if (count <= 0) goto fail;
    written += (size_t)count;
  }
  {
    int sync_failed = fsync(fd) != 0;
    int close_failed = close(fd) != 0;
    fd = -1;
    if (sync_failed || close_failed) goto fail;
  }
  if (rename(temp_path, file_name) != 0) goto fail;
  renamed = 1;

  if (snprintf(dir_path, sizeof(dir_path), "%s", file_name) >= (int)sizeof(dir_path)) goto fail;
  slash = strrchr(dir_path, '/');
  if (slash) {
    if (slash == dir_path) slash[1] = '\0'; else *slash = '\0';
  } else {
    snprintf(dir_path, sizeof(dir_path), "%s", ".");
  }
  dir_fd = open(dir_path, O_RDONLY | O_DIRECTORY);
  if (dir_fd < 0 || fsync(dir_fd) != 0) goto fail;
  if (close(dir_fd) != 0) { dir_fd = -1; goto fail; }
  dir_fd = -1;
  return 0;

fail:
  saved_errno = errno;
  if (fd >= 0) close(fd);
  if (dir_fd >= 0) close(dir_fd);
  if (!renamed) unlink(temp_path);
  errno = saved_errno;
  log_error("Atomic configuration save failed: %s", strerror(errno));
  return 1;
}

/// @brief 将 cJSON 对象保存到指定文件，注意保存后不会释放 cJSON 对象的内存，需要手动释放
/// @param root cJSON 对象
/// @param file_name 文件路径
/// @return 保存成功返回 0，否则返回 1
int save_cjson(cJSON *root, char *file_name)
{
  // 将 cJSON 对象转换为 JSON 字符串
    char *json_str = cJSON_Print(root);
    if (json_str == NULL) {
        log_error("Error converting cJSON to string");
        return 1;
    }
    int result = save_json(json_str, file_name);
    cJSON_free(json_str);
    return result;
}

/// @brief 从文件中加载 JSON 数据，转换为 cJSON 对象
/// @param file_name JSON文件路径
/// @return 读取成功返回cJSON 对象，否则返回 NULL
cJSON *load_json(char *file_name)
{
  FILE *file = fopen(file_name, "rb");
  char buffer[CONFIG_SIZE];
  size_t len;
  cJSON *root;
  const char *end = NULL;
  if (!file) return NULL;
  len = fread(buffer, 1, sizeof(buffer), file);
  int read_failed = ferror(file) || (len == sizeof(buffer) && fgetc(file) != EOF);
  int close_failed = fclose(file) != 0;
  if (read_failed || close_failed) return NULL;
  while (len > 0 && (buffer[len - 1] == '\n' || buffer[len - 1] == '\r' ||
                     buffer[len - 1] == ' ' || buffer[len - 1] == '\t')) len--;
  if (len == 0 || len >= sizeof(buffer) || memchr(buffer, '\0', len)) return NULL;
  buffer[len] = '\0';
  root = cJSON_ParseWithLengthOpts(buffer, len + 1, &end, 1);
  if (!root || end != buffer + len) { cJSON_Delete(root); return NULL; }
  return root;
}

/// @brief 获取默认配置文件的路径
char* get_config_file(void)
{
  snprintf(g_config_file, sizeof(g_config_file), "%s/%s", PITRIX_CONFIG_DIR, CONFIG_FILE_NAME);
  return g_config_file;
}

// 只发布 serialize_config 生成的完整文档，不把原始请求或磁盘内容直接交给读者。
static int publish_normalized_config(const char *json, size_t len, int valid)
{
  if (!json || !len || len >= CONFIG_SIZE || json[len] != '\0') return -1;
  if (state_lock() != 0) return -1;
  size_t previous = g_state->config_len;
  if (previous != len || memcmp(g_state->config, json, len + 1) != 0) {
    memcpy(g_state->config, json, len + 1);
    // 配置缩短时也清除旧字符串尾部。
    if (previous > len && previous < CONFIG_SIZE)
      memset(g_state->config + len + 1, 0, previous - len);
    g_state->config_len = len;
    g_state->config_revision++;
  }
  g_state->startup_config_valid = valid;
  state_unlock();
  return 0;
}

// 启动和异常恢复必须读取同一份完整配置。多读一个字节识别超限文件。
static int read_persisted_config(app_config_t *config, char *reason, size_t reason_size)
{
  char buffer[CONFIG_SIZE + 1];
  size_t len = 0;
  int fd = open(get_config_file(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0) {
    snprintf(reason, reason_size, "open: %s", strerror(errno));
    return -1;
  }
  while (len < sizeof(buffer)) {
    ssize_t count = read(fd, buffer + len, sizeof(buffer) - len);
    if (count < 0 && errno == EINTR) continue;
    if (count < 0) {
      snprintf(reason, reason_size, "read: %s", strerror(errno));
      close(fd);
      return -1;
    }
    if (count == 0) break;
    len += (size_t)count;
  }
  if (close(fd) != 0 || len > CONFIG_SIZE) {
    snprintf(reason, reason_size, "close failed or configuration too large");
    return -1;
  }
  while (len > 0 && (buffer[len - 1] == '\n' || buffer[len - 1] == '\r' ||
                     buffer[len - 1] == ' ' || buffer[len - 1] == '\t')) len--;
  buffer[len] = '\0';
  return parse_config_json(buffer, len, config, reason, reason_size);
}

static int reload_persisted_config(void)
{
  char reason[80];
  char *normalized = NULL;
  size_t normalized_len = 0;
  app_config_t parsed;
  if (read_persisted_config(&parsed, reason, sizeof(reason)) != 0 ||
      serialize_config(&parsed, &normalized, &normalized_len) != 0) return -1;
  int rc = publish_normalized_config(normalized, normalized_len, 1);
  cJSON_free(normalized);
  return rc;
}

// 写进程可能在 rename 和发布共享快照之间退出；读者不必等下一次 POST。
// 调用前未持有 state mutex，锁顺序始终为 commit -> state。
static int config_commit_locked(int lock_rc)
{
  if (lock_rc == EOWNERDEAD) {
    g_state->config_recovery_pending = 1;
    lock_rc = pthread_mutex_consistent(&g_state->config_commit_mutex);
    if (lock_rc != 0) {
      pthread_mutex_unlock(&g_state->config_commit_mutex);
      return -1;
    }
  }
  return lock_rc == 0 ? 0 : -1;
}

static int reconcile_config_if_needed(void)
{
  int lock_rc = pthread_mutex_trylock(&g_state->config_commit_mutex);
  if (lock_rc == EBUSY) return 0;  // 近期提交尚未完成；允许读上一份完整快照
  if (config_commit_locked(lock_rc) != 0) return -1;
  int rc = 0;
  if (g_state->config_recovery_pending) {
    rc = reload_persisted_config();
    if (rc == 0) g_state->config_recovery_pending = 0;
  }
  pthread_mutex_unlock(&g_state->config_commit_mutex);
  return rc;
}

static int commit_config(const app_config_t *parsed)
{
  char *config = NULL;
  size_t len = 0;
  int rc = -1;
  if (serialize_config(parsed, &config, &len) != 0) return -1;
  int lock_rc = pthread_mutex_lock(&g_state->config_commit_mutex);
  if (config_commit_locked(lock_rc) != 0) {
    cJSON_free(config);
    return -1;
  }
  // 整份已验证的新提交也可修复损坏的旧文件，无须旧配置仍然可读。
  g_state->config_recovery_pending = 1;
  if (save_json(config, get_config_file()) == 0) {
    if (publish_normalized_config(config, len, 1) == 0) {
      g_state->config_recovery_pending = 0;
      rc = 0;
    }
  } else {
    // 目录同步失败前 rename 可能已完成；磁盘内容才是最终依据。
    if (reload_persisted_config() == 0) g_state->config_recovery_pending = 0;
  }
  pthread_mutex_unlock(&g_state->config_commit_mutex);
  cJSON_free(config);
  return rc;
}

/// @brief 设置默认的配置项目值
void set_default_config(void)
{
  app_config_t config = {
    .app_repeat_time = 1, .enable_bme_app = 0, .enable_pi_temp_app = 1,
    .brightness = LED_BRIGHTNESS,
    .night_end_hour = 6, .night_start_hour = 18, .start_hour = 4, .stop_hour = 23,
    .transition_delay_ms = TRANSITION_DELAY
  };
  char *json = NULL; size_t len = 0;
  snprintf(config.weather_url, sizeof(config.weather_url), "%s", WEATHER_URL);
  snprintf(config.weather_user_agent, sizeof(config.weather_user_agent), "%s", WEATHER_USER_AGENT);
  snprintf(config.pi_temp_path, sizeof(config.pi_temp_path), "%s", PI_TEMP_PATH);
  apply_config(&config);
  if (serialize_config(&config, &json, &len) == 0) {
    if (publish_normalized_config(json, len, 0) != 0) log_error("Failed to publish default configuration");
    cJSON_free(json);
  }
}

/// @brief 初始化配置信息，先从配置文件读取，如果读取失败则使用默认值
void init_config(void)
{
  char reason[160];
  char *normalized = NULL;
  size_t normalized_len = 0;
  app_config_t config;
  if (read_persisted_config(&config, reason, sizeof(reason)) != 0) {
    log_error("Invalid configuration file; using defaults: %s", reason);
    g_state->startup_config_valid = 0;
    set_default_config();
    return;
  }
  apply_config(&config);
  if (serialize_config(&config, &normalized, &normalized_len) != 0 ||
      publish_normalized_config(normalized, normalized_len, 1) != 0) {
    log_error("Failed to publish normalized startup configuration");
    g_state->startup_config_valid = 0;
  }
  cJSON_free(normalized);
  log_info("Loading configuration...Done");
}

/// @brief 从共享内存拉取最新的配置
void pull_config_from_mmap(void)
{
  uint64_t revision;
  char buffer[CONFIG_SIZE], reason[160];
  size_t len;
  app_config_t config;
  if (reconcile_config_if_needed() != 0) return;
  if (state_lock() != 0) return;
  len = g_state->config_len;
  revision = g_state->config_revision;
  if (!len || len >= CONFIG_SIZE || revision == g_applied_config_revision) {
    state_unlock();
    return;
  }
  memcpy(buffer, g_state->config, len + 1);
  state_unlock();
  if (parse_config_json(buffer, len, &config, reason, sizeof(reason)) != 0) {
    log_error("Rejected invalid shared configuration: %s", reason);
    return;
  }
  apply_config(&config);
  g_applied_config_revision = revision;
}

/// @brief 保存配置文件
/// @return 成功返回 0
int save_config(void)
{
  char buffer[CONFIG_SIZE];
  size_t len;
  int r;
  if (state_lock() != 0) return 1;
  len = g_state->config_len;
  if (len == 0 || len >= CONFIG_SIZE) { state_unlock(); return 1; }
  memcpy(buffer, g_state->config, len + 1);
  state_unlock();
  r = save_json(buffer, get_config_file());
  if (r == 0) log_info("Saving configuration...Done.");
  else log_error("Failed to save configuration.");
  return r;
}
/////////////////////////////// CONFIG FILE END ////////////////////////////////

///////////////////////////////// BME280 START /////////////////////////////////

static int bme_read_regs(int fd, uint8_t reg, uint8_t *buf, size_t count)
{
  // 一次读取整个寄存器块；短读或 I²C 错误不可视作传感器数据。
  return write(fd, &reg, 1) == 1 && read(fd, buf, count) == (ssize_t)count ? 0 : -1;
}

static unsigned bme_le16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static int bme_s12(unsigned v) { return (v & 0x800) ? (int)v - 4096 : (int)v; }

/// @brief 读取 BME280 传感器的数据
/// @param temperature 温度
/// @param humidity 湿度
/// @param pressure 大气压
/// @return 读取成功返回 0
int read_bme280(float *temperature, float *humidity, float *pressure)
{

  int fd = wiringPiI2CSetup(BME280_ADDRESS);
  if (fd < 0)
  {
    log_error("read_bme280: Device not found");
    return -1;
  }

  uint8_t c[26], h[7], raw[8];
  int rc = -1;
  if (wiringPiI2CReadReg8(fd, BME280_REGISTER_CHIPID) != 0x60 ||
      bme_read_regs(fd, BME280_REGISTER_DIG_T1, c, sizeof(c)) ||
      bme_read_regs(fd, BME280_REGISTER_DIG_H2, h, sizeof(h)) ||
      wiringPiI2CWriteReg8(fd, BME280_REGISTER_CONTROLHUMID, 0x01) < 0 ||
      wiringPiI2CWriteReg8(fd, BME280_REGISTER_CONTROL, 0x25) < 0) goto done;

  bme280_calib_data cal = {
    .dig_T1 = bme_le16(c), .dig_T2 = (int16_t)bme_le16(c+2), .dig_T3 = (int16_t)bme_le16(c+4),
    .dig_P1 = bme_le16(c+6), .dig_P2 = (int16_t)bme_le16(c+8), .dig_P3 = (int16_t)bme_le16(c+10),
    .dig_P4 = (int16_t)bme_le16(c+12), .dig_P5 = (int16_t)bme_le16(c+14), .dig_P6 = (int16_t)bme_le16(c+16),
    .dig_P7 = (int16_t)bme_le16(c+18), .dig_P8 = (int16_t)bme_le16(c+20), .dig_P9 = (int16_t)bme_le16(c+22),
    .dig_H1 = c[25], .dig_H2 = (int16_t)bme_le16(h), .dig_H3 = h[2],
    .dig_H4 = bme_s12((h[3] << 4) | (h[4] & 15)), .dig_H5 = bme_s12((h[5] << 4) | (h[4] >> 4)),
    .dig_H6 = (int8_t)h[6]
  };
  // 1× 温压湿 forced 转换最长约 9.3ms，不能立即读上一次的寄存器。
  sleep_slice(12);
  if (!g_running || wiringPiI2CReadReg8(fd, 0xf3) != 0 ||
      bme_read_regs(fd, BME280_REGISTER_PRESSUREDATA, raw, sizeof(raw))) goto done;
  rc = bme280_compensate(&cal, raw, temperature, humidity, pressure);
done:
  close(fd);
  if (rc != 0 && g_running) log_warn("read_bme280: invalid calibration, transfer or measurement; skipping");
  return rc;
}

////////////////////////////////// BME280 END //////////////////////////////////

///////////////////////////////// TIMER START //////////////////////////////////
static struct tm g_datetime;
static int g_datetime_valid;

void timer_tick()
{
    time_t now = time(NULL);
    g_datetime_valid = now != (time_t)-1 && localtime_r(&now, &g_datetime) != NULL;
}

struct tm *timer_localtime()
{
    return g_datetime_valid ? &g_datetime : NULL;
}

/// @brief 判断是否晚上（晚八点早 6 点之间）
/// @return  晚上：返回 1
int is_night()
{
  timer_tick();
  struct tm *local = timer_localtime();
  return local && hour_in_window(local->tm_hour, g_night_start_hour, g_night_end_hour);
}
////////////////////////////////// TIMER END ///////////////////////////////////

/**
 * @brief 接受一个UTF-8字符的指针和一个指向存储ASCII码的变量的指针。
 * 它会返回读取的字节数，如果读取失败则返回0。
 * 
 * 请注意，这个函数只支持最多4字节的UTF-8字符。
 * 使用方法如下：
  const char *utf8_char = "你";
  uint32_t ascii_code = 0;
  int bytes_read = utf8_to_ascii(utf8_char, &ascii_code);
 * @param utf8_char UTF-8字符串
 * @param ascii_code ASCII码数组
*/
int utf8_to_ascii(const char *utf8_char, uint32_t *ascii_code) {
    if (!utf8_char || !ascii_code) {
        return 0;
    }

    // 读取UTF-8字符的第一个字节
    unsigned char first_byte = (unsigned char)(*utf8_char++);

    if (first_byte <= 0x7F) {
        // ASCII字符，直接返回ASCII码
        *ascii_code = first_byte;
        return 1;
    } else if (first_byte >= 0xC0 && first_byte <= 0xDF) {
        // 2字节UTF-8字符
        unsigned char second_byte = (unsigned char)(*utf8_char++);
        *ascii_code = ((first_byte & 0x1F) << 6) | (second_byte & 0x3F);
        return 2;
    } else if (first_byte >= 0xE0 && first_byte <= 0xEF) {
        // 3字节UTF-8字符
        unsigned char second_byte = (unsigned char)(*utf8_char++);
        unsigned char third_byte = (unsigned char)(*utf8_char++);
        *ascii_code = ((first_byte & 0x0F) << 12) | ((second_byte & 0x3F) << 6) | (third_byte & 0x3F);
        return 3;
    } else if (first_byte >= 0xF0 && first_byte <= 0xF7) {
        // 4字节UTF-8字符
        unsigned char second_byte = (unsigned char)(*utf8_char++);
        unsigned char third_byte = (unsigned char)(*utf8_char++);
        unsigned char fourth_byte = (unsigned char)(*utf8_char++);
        *ascii_code = ((first_byte & 0x07) << 18) | ((second_byte & 0x3F) << 12) | ((third_byte & 0x3F) << 6) | (fourth_byte & 0x3F);
        return 4;
    }

    return 0; // 不支持的UTF-8字符
}

/**
 @brief 将行列号换算为 LED ID
 @param row - 行（y）索引，从 0 开始
 @param col - 列（x）索引，从 0 开始
*/
int loc_to_led_id(int row, int col)
{
	return col % 2 == 0 ? (col * 8) + row : (col * 8) + (8 - row - 1);
}

/**
 * @brief 在指定位置设置 LED 的颜色
 * @param row 行号（y）
 * @param col 列号（x）
 * @param color 颜色值
 */
void draw_pixel(int row, int col, ws2811_led_t color)
{
  if (!g_ledstring.channel[0].leds || row < 0 || row >= LED_HEIGHT || col < 0 || col >= LED_WIDTH) return;
  g_ledstring.channel[0].leds[loc_to_led_id(row, col)] = color;
}

/// @brief 在指定位置设置 LED 的颜色
/// @param x0 列号
/// @param y0 行号
/// @param color 颜色值
void _write_pixel(int16_t x0, int16_t y0, ws2811_led_t color) {
	draw_pixel(y0, x0, color);
}

/// @brief 计算数组中的最大值
/// @param arr 数组
/// @param size 数组长度
/// @return 最大值
int find_max(int arr[], int size)
{
	int max = arr[0]; // 假设第一个元素是最大值

	for (int i = 1; i < size; i++)
	{
		if (arr[i] > max)
		{
			max = arr[i];
		}
	}

	return max;
}

/// @brief 初始化LED矩阵
/// @return 成功：0，失败：-1
int init_led_matrix()
{
	if (ws2811_init(&g_ledstring) < 0)
	{
		fprintf(stderr, "ws2811_init failed\n");
		log_fatal("init_led_matrix - ws2811_init failed");
		return -1;
	}
	return 0;
}

/// @brief 把所有的 LED 都设置为指定颜色
/// @param color 填充的颜色
void fill_screen(ws2811_led_t color)
{
  if (g_ledstring.channel[0].leds) {
    for (int i = 0; i < LED_COUNT; i++) g_ledstring.channel[0].leds[i] = color;
  }
}

/**
 * 在指定的两个点之间画线
 * @param x0 开始列
 * @param y0 开始行
 * @param x1 结束列
 * @param y1 结束行
*/
void _write_line(int x0, int y0, int x1, int y1, int color)
{
	int steep = abs(y1 - y0) > abs(x1 - x0);
	if (steep)
	{
		SWAP_INT16_T(x0, y0);
		SWAP_INT16_T(x1, y1);
	}

	if (x0 > x1)
	{
		SWAP_INT16_T(x0, x1);
		SWAP_INT16_T(y0, y1);
	}

	int dx, dy;
	dx = x1 - x0;
	dy = abs(y1 - y0);

	int err = dx / 2;
	int ystep;

	if (y0 < y1)
	{
		ystep = 1;
	}
	else
	{
		ystep = -1;
	}

	for (; x0 <= x1; x0++)
	{
		if (steep)
		{
			draw_pixel(x0, y0, color);
		}
		else
		{
			draw_pixel(y0, x0, color);
		}
		err -= dy;
		if (err < 0)
		{
			y0 += ystep;
			err += dx;
		}
	}
}

/**
 * @brief 从给定的位置开始画一条垂直线
 * @param r0 开始行
 * @param c0 开始列
 * @param h 线段高度
 * @param color 线段颜色
*/
void draw_vline(int r0, int c0, int h, ws2811_led_t color) {
	_write_line(c0, r0, c0, r0 + h - 1, color);
}

/**
 * @brief 从给定的位置开始画一条水平线
 * @param r0 开始行
 * @param c0 开始列
 * @param w 线段长度
 * @param color 线段颜色
*/
void draw_hline(int r0, int c0, int w, ws2811_led_t color) {
	_write_line(c0, r0, c0 + w - 1, r0, color);
}

/**
 * @brief 在指定的两个点之间画线
 * @param r0 开始行
 * @param c0 开始列
 * @param r1 结束行
 * @param c1 结束列
*/
void draw_line(int r0, int c0, int r1, int c1, ws2811_led_t color)
{
	if (c0 == c1)
	{
		if (r0 > r1)
			SWAP_INT16_T(r0, r1);
		draw_vline(r0, c0, r1 - r0 + 1, color);
	}
	else if (r0 == r1)
	{
		if (c0 > c1)
			SWAP_INT16_T(c0, c1);
		draw_hline(r0, c0, c1 - c0 + 1, color);
	}
	else
	{
		_write_line(c0, r0, c1, r1, color);
	}
}

/**
   @brief    指定区域的绘制四边形，并设置为指定的颜色
    @param    r0   左上角起始的行号(y)
    @param    c0   左上角起始的列号(x)
    @param    w   四边形宽度
    @param    h   四边形高度
   @param    color 填充颜色
*/
void fill_rect(int r0, int c0, int w, int h, ws2811_led_t color)
{
	for (int i = c0; i < c0 + w; i++) {
		draw_vline(r0, i, h, color);
	}
}

/// @brief 指定区域的绘制四边形，并设置为指定的颜色
/// @param r0 开始行
/// @param c0 开始列
/// @param r1 结束行
/// @param c1 结束列
/// @param color 颜色
void fill_range(int r0, int c0, int r1, int c1, ws2811_led_t color)
{
	fill_rect(r0, c0, r1 - r0, c1 - c0, color);
}

/**
 * @brief 从指定点开始绘制四边形，并设置为指定的颜色
 * @param r1 开始行
 * @param c1 开始列
 * @param w 宽
 * @param  h 高
*/
void draw_rect(int r0, int c0, int w, int h, ws2811_led_t color)
{
	int r1 = r0 + h;
	int c1 = c0 + w;
	draw_hline(r0, c0, h, color);
	draw_hline(r1, c0, h, color);
	draw_vline(r0, c0, w, color);
	draw_vline(r0, c1, w, color);
}


/**************************************************************************/
/*!
   @brief    画圆
    @param    r0   圆心的行号
    @param    c0   圆心的列号
    @param    r   半径
    @param    color 线条颜色
*/
/**************************************************************************/
void draw_circle(int16_t r0, int16_t c0, int16_t r, ws2811_led_t color) {
  int16_t f = 1 - r;
  int16_t ddF_x = 1;
  int16_t ddF_y = -2 * r;
  int16_t x = 0;
  int16_t y = r;

  draw_pixel(r0 + r, c0, color);
  draw_pixel(r0 - r, c0, color);
  draw_pixel(r0, c0 + r, color);
  draw_pixel(r0, c0 - r, color);

  while (x < y) {
    if (f >= 0) {
      y--;
      ddF_y += 2;
      f += ddF_y;
    }
    x++;
    ddF_x += 2;
    f += ddF_x;

	draw_pixel(r0+y, c0 +x, color);
	draw_pixel(r0-y, c0 +x, color);
	draw_pixel(r0-y, c0 - x, color);
	draw_pixel(r0+x, c0 + y, color);
	draw_pixel(r0+x, c0 - y, color);
	draw_pixel(r0-x, c0 +y, color);
	draw_pixel(r0-x, c0 - y, color);
  }
}

/**************************************************************************/
/*!
    @brief    Quarter-circle drawer, used to do circles and roundrects
    @param    x0   Center-point x coordinate
    @param    y0   Center-point y coordinate
    @param    r   Radius of circle
    @param    cornername  Mask bit #1 or bit #2 to indicate which quarters of
   the circle we're doing
    @param    color 16-bit 5-6-5 Color to draw with
*/
/**************************************************************************/
void _draw_circle_helper(int16_t x0, int16_t y0, int16_t r,
                                    uint8_t cornername, ws2811_led_t color) {
  int16_t f = 1 - r;
  int16_t ddF_x = 1;
  int16_t ddF_y = -2 * r;
  int16_t x = 0;
  int16_t y = r;

  while (x < y) {
    if (f >= 0) {
      y--;
      ddF_y += 2;
      f += ddF_y;
    }
    x++;
    ddF_x += 2;
    f += ddF_x;
    if (cornername & 0x4) {
      _write_pixel(x0 + x, y0 + y, color);
      _write_pixel(x0 + y, y0 + x, color);
    }
    if (cornername & 0x2) {
      _write_pixel(x0 + x, y0 - y, color);
      _write_pixel(x0 + y, y0 - x, color);
    }
    if (cornername & 0x8) {
      _write_pixel(x0 - y, y0 + x, color);
      _write_pixel(x0 - x, y0 + y, color);
    }
    if (cornername & 0x1) {
      _write_pixel(x0 - y, y0 - x, color);
      _write_pixel(x0 - x, y0 - y, color);
    }
  }
}

/**************************************************************************/
/*!
    @brief  Quarter-circle drawer with fill, used for circles and roundrects
    @param  x0       Center-point x coordinate
    @param  y0       Center-point y coordinate
    @param  r        Radius of circle
    @param  corners  Mask bits indicating which quarters we're doing
    @param  delta    Offset from center-point, used for round-rects
    @param  color    16-bit 5-6-5 Color to fill with
*/
/**************************************************************************/
void _fill_circle_helper(int16_t x0, int16_t y0, int16_t r,
                                    uint8_t corners, int16_t delta,
                                    ws2811_led_t color) {

  int16_t f = 1 - r;
  int16_t ddF_x = 1;
  int16_t ddF_y = -2 * r;
  int16_t x = 0;
  int16_t y = r;
  int16_t px = x;
  int16_t py = y;

  delta++; // Avoid some +1's in the loop

  while (x < y) {
    if (f >= 0) {
      y--;
      ddF_y += 2;
      f += ddF_y;
    }
    x++;
    ddF_x += 2;
    f += ddF_x;
    // These checks avoid double-drawing certain lines, important
    // for the SSD1306 library which has an INVERT drawing mode.
    if (x < (y + 1)) {
      if (corners & 1)
        draw_vline(y0 - y, x0 + x, 2 * y + delta, color);
      if (corners & 2)
        draw_vline(y0 - y, x0 - x, 2 * y + delta, color);
    }
    if (y != py) {
      if (corners & 1)
        draw_vline(y0 - px, x0 + py, 2 * px + delta, color);
      if (corners & 2)
        draw_vline(y0 - px, x0 - py, 2 * px + delta, color);
      py = y;
    }
    px = x;
  }
}

/**************************************************************************/
/*!
   @brief    Draw a circle with filled color
    @param    c0   Center-point x coordinate
    @param    r0   Center-point y coordinate
    @param    r   Radius of circle
    @param    color 16-bit 5-6-5 Color to fill with
*/
/**************************************************************************/
void fill_circle(int16_t r0, int16_t c0, int16_t r,
                              ws2811_led_t color) {
  draw_vline(r0 - r, c0, 2 * r + 1, color);
  _fill_circle_helper(c0, r0, r, 3, 0, color);
}

/**************************************************************************/
/*!
   @brief   Draw a rounded rectangle with no fill color
    @param    r0   Top left corner r0 coordinate
    @param    c0   Top left corner c0 coordinate
    @param    w   Width in pixels
    @param    h   Height in pixels
    @param    r   Radius of corner rounding
    @param    color 16-bit 5-6-5 Color to draw with
*/
/**************************************************************************/
void draw_round_rect(int16_t r0, int16_t c0, int16_t w, int16_t h,
                                 int16_t r, ws2811_led_t color) {
  int16_t max_radius = ((w < h) ? w : h) / 2; // 1/2 MINor axis
  if (r > max_radius)
    r = max_radius;
  // smarter version
  draw_hline(r0, c0 + r, w - 2 * r, color);         // Top
  draw_hline(r0 + h - 1, c0 + r, w - 2 * r, color); // Bottom
  draw_vline(r0 + r, c0, h - 2 * r, color);         // Left
  draw_vline(r0 + r, c0 + w - 1, h - 2 * r, color); // Right
  // draw four corners
  _draw_circle_helper(c0 + r, r0 + r, r, 1, color);
  _draw_circle_helper(c0 + w - r - 1, r0 + r, r, 2, color);
  _draw_circle_helper(c0 + w - r - 1, r0 + h - r - 1, r, 4, color);
  _draw_circle_helper(c0 + r, r0 + h - r - 1, r, 8, color);
}

/**************************************************************************/
/*!
   @brief   Draw a rounded rectangle with fill color
    @param    r0   Top left corner r0 coordinate
    @param    c0   Top left corner c0 coordinate
    @param    w   Width in pixels
    @param    h   Height in pixels
    @param    r   Radius of corner rounding
    @param    color 16-bit 5-6-5 Color to draw/fill with
*/
/**************************************************************************/
void fill_round_rect(int16_t r0, int16_t c0, int16_t w, int16_t h,
                                 int16_t r, ws2811_led_t color) {
  int16_t max_radius = ((w < h) ? w : h) / 2; // 1/2 MINor axis
  if (r > max_radius)
    r = max_radius;
  fill_rect(r0,c0 + r,  w - 2 * r, h, color);
  // draw four corners
  _fill_circle_helper(c0 + w - r - 1, r0 + r, r, 1, h - 2 * r - 1, color);
  _fill_circle_helper(c0 + r, r0 + r, r, 2, h - 2 * r - 1, color);
}

/**************************************************************************/
/*!
   @brief   Draw a triangle with no fill color
    @param    r0  Vertex #0 y coordinate
    @param    c0  Vertex #0 x coordinate
    @param    r1  Vertex #1 y coordinate
    @param    c1  Vertex #1 x coordinate
    @param    r2  Vertex #2 y coordinate
    @param    c2  Vertex #2 x coordinate
    @param    color 16-bit 5-6-5 Color to draw with
*/
/**************************************************************************/
void draw_triangle(int16_t r0, int16_t c0, int16_t r1, int16_t c1,
                                int16_t r2, int16_t c2, ws2811_led_t color) {
  draw_line(r0, c0, r1, c1, color);
  draw_line(r1, c1, r2, c2, color);
  draw_line(r2, c2, r0, c0, color);
}


/**************************************************************************/
/*!
   @brief     Draw a triangle with color-fill
    @param    r0  Vertex #0 y coordinate
    @param    c0  Vertex #0 x coordinate
    @param    r1  Vertex #1 y coordinate
    @param    c1  Vertex #1 x coordinate
    @param    r2  Vertex #2 y coordinate
    @param    c2  Vertex #2 x coordinate
    @param    color to fill/draw with
*/
/**************************************************************************/
void fill_triangle(int16_t r0, int16_t c0, int16_t r1, int16_t c1, int16_t r2, int16_t c2, ws2811_led_t color) {

  int16_t a, b, y, last;

  // Sort coordinates by Y order (r2 >= r1 >= r0)
  if (r0 > r1) {
    SWAP_INT16_T(r0, r1);
    SWAP_INT16_T(c0, c1);
  }
  if (r1 > r2) {
    SWAP_INT16_T(r2, r1);
    SWAP_INT16_T(c2, c1);
  }
  if (r0 > r1) {
    SWAP_INT16_T(r0, r1);
    SWAP_INT16_T(c0, c1);
  }

  if (r0 == r2) { // Handle awkward all-on-same-line case as its own thing
    a = b = c0;
    if (c1 < a)
      a = c1;
    else if (c1 > b)
      b = c1;
    if (c2 < a)
      a = c2;
    else if (c2 > b)
      b = c2;
    draw_hline(r0, a, b - a + 1, color);
    return;
  }

  int16_t dx01 = c1 - c0, dy01 = r1 - r0, dx02 = c2 - c0, dy02 = r2 - r0,
          dx12 = c2 - c1, dy12 = r2 - r1;
  int32_t sa = 0, sb = 0;

  // For upper part of triangle, find scanline crossings for segments
  // 0-1 and 0-2.  If r1=r2 (flat-bottomed triangle), the scanline r1
  // is included here (and second loop will be skipped, avoiding a /0
  // error there), otherwise scanline r1 is skipped here and handled
  // in the second loop...which also avoids a /0 error here if r0=r1
  // (flat-topped triangle).
  if (r1 == r2)
    last = r1; // Include r1 scanline
  else
    last = r1 - 1; // Skip it

  for (y = r0; y <= last; y++) {
    a = c0 + sa / dy01;
    b = c0 + sb / dy02;
    sa += dx01;
    sb += dx02;
    /* longhand:
    a = c0 + (c1 - c0) * (y - r0) / (r1 - r0);
    b = c0 + (c2 - c0) * (y - r0) / (r2 - r0);
    */
    if (a > b)
      SWAP_INT16_T(a, b);
    draw_hline(y, a, b - a + 1, color);
  }

  // For lower part of triangle, find scanline crossings for segments
  // 0-2 and 1-2.  This loop is skipped if r1=r2.
  sa = (int32_t)dx12 * (y - r1);
  sb = (int32_t)dx02 * (y - r0);
  for (; y <= r2; y++) {
    a = c1 + sa / dy12;
    b = c0 + sb / dy02;
    sa += dx12;
    sb += dx02;
    /* longhand:
    a = c1 + (c2 - c1) * (y - r1) / (r2 - r1);
    b = c0 + (c2 - c0) * (y - r0) / (r2 - r0);
    */
    if (a > b)
      SWAP_INT16_T(a, b);
    draw_hline(y, a, b - a + 1, color);
  }
}

/**
    @brief   在指定位置显示 24 色位图
    @param    x   列号（左上角）
    @param    y   行号（左上角）
    @param    bitmap   24 色位图数据
    @param    w   宽
    @param    h   高
*/
void _draw_bitmap(int16_t x, int16_t y, const uint8_t *bitmap, int16_t w, int16_t h, ws2811_led_t color) {
  int16_t byteWidth = (w + 7) / 8; // Bitmap scanline pad = whole byte
  uint8_t b = 0;
  for (int16_t j = 0; j < h; j++, y++) {
    for (int16_t i = 0; i < w; i++) {
      if (i & 7)
        b <<= 1;
      else
        b = bitmap[j * byteWidth + i / 8];
      if (b & 0x80)
        _write_pixel(x + i, y, color);
    }
  }
}

// 输入位图按行存放。先裁剪到屏幕，再按蛇形布线逐列写入，每列只换算一次坐标。
void draw_rgb_bitmap(int16_t r0, int16_t c0, const ws2811_led_t *bitmap, int16_t w, int16_t h)
{
  ws2811_led_t *leds = g_ledstring.channel[0].leds;
  if (!leds || !bitmap || w <= 0 || h <= 0) return;
  int top = r0 < 0 ? 0 : r0;
  int left = c0 < 0 ? 0 : c0;
  int bottom = r0 + h < LED_HEIGHT ? r0 + h : LED_HEIGHT;
  int right = c0 + w < LED_WIDTH ? c0 + w : LED_WIDTH;
  if (top >= bottom || left >= right) return;
  for (int col = left; col < right; col++) {
    int led = loc_to_led_id(top, col);
    int step = col % 2 == 0 ? 1 : -1;
    int source = (top - r0) * w + col - c0;
    for (int row = top; row < bottom; row++) {
      leds[led] = bitmap[source];
      led += step;
      source += w;
    }
  }
}

/// @brief 显示 64 位位图，配合led-matrix-editor使用：http://xantorohara.github.io/led-matrix-editor
/// @param image 64 位位图数据
void draw_64bit_8x8bitmap(int r0, int c0, uint64_t image) {
  for (int i = 0; i < 8; i++) {
    uint8_t row = (image >> (i * 8)) & 0xFF;
    for (int j = 0; j < 8; j++) {
    //   display_setLed(0, i, j, (row >> j) & 0x01);
    draw_pixel(r0 + j, c0 + i, (row >> j) & 0x01);
    }
  }
}


/**
   @brief  显示单个字符
    @param    x   左下角 x 坐标值
    @param    y   左下角 y 坐标值
    @param    c   8位字符的索引值（ASCII 码）
    @param    color 文字颜色：16-bit 5-6-5 Color
    @param    bg 文字背景色
    @param    size_x  X 轴缩放值：1=原始大小
    @param    size_y  Y 轴缩放值：1=原始大小
*/
void draw_char(int16_t x, int16_t y, unsigned char c, ws2811_led_t color, ws2811_led_t bg, uint8_t size_x, uint8_t size_y)
{

  if (!g_gfx_font) { //  内置字体，永远走不到这里。。。无视
	  if ((x >= g_raw_width) ||				// Clip right
		  (y >= g_raw_height) ||				// Clip bottom
		  ((x + 6 * size_x - 1) < 0) || // Clip left
		  ((y + 8 * size_y - 1) < 0))	// Clip top
		  return;

	  if (!g_cp437 && (c >= 176))
		  c++; // Handle 'classic' charset behavior

	  for (int8_t i = 0; i < 5; i++)
	  { // Char bitmap = 5 columns
		  uint8_t line = READ_BYTE(&font[c * 5 + i]);
		  for (int8_t j = 0; j < 8; j++, line >>= 1)
		  {
			  if (line & 1)
			  {
				  if (size_x == 1 && size_y == 1)
					  _write_pixel(x + i, y + j, color);
				  else
					  // writeFillRect(x + i * size_x, y + j * size_y, size_x, size_y, color);
					  fill_rect(y + j * size_y, x + i * size_x, size_x, size_y, color);
			  }
			  else if (bg != color)
			  {
				  if (size_x == 1 && size_y == 1)
					  _write_pixel(x + i, y + j, bg);
				  else
					  // writeFillRect(x + i * size_x, y + j * size_y, size_x, size_y, bg);
					  fill_rect(y + j * size_y, x + i * size_x, size_x, size_y, bg);
			  }
		  }
    }
    if (bg != color) { // If opaque, draw vertical line for last column
      if (size_x == 1 && size_y == 1)
        // writeFastVLine(x + 5, y, 8, bg);
        draw_vline(y, x + 5, 8, bg);
      else
        // writeFillRect(x + 5 * size_x, y, size_x, 8 * size_y, bg);
        fill_rect(y, x + 5 * size_x, size_x, 8 * size_y, bg);
    }

  } else { // 自定义字体
    // Character is assumed previously filtered by write() to eliMINate
    // newlines, returns, non-printable characters, etc.  Calling
    // drawChar() directly with 'bad' characters of font may cause mayhem!

    c -= (uint8_t)READ_BYTE(&g_gfx_font->first);
    GFXglyph *glyph = READ_GLYPH_POINTER(g_gfx_font, c);
    uint8_t *bitmap = READ_BITMAP_PTR(g_gfx_font);

    uint16_t bo = READ_WORD(&glyph->bitmapOffset);
    uint8_t w = READ_BYTE(&glyph->width), h = READ_BYTE(&glyph->height);
    int8_t xo = READ_BYTE(&glyph->xOffset),
           yo = READ_BYTE(&glyph->yOffset);
    uint8_t xx, yy, bits = 0, bit = 0;
    int16_t xo16 = 0, yo16 = 0;

    if (size_x > 1 || size_y > 1) {
      xo16 = xo;
      yo16 = yo;
    }
    for (yy = 0; yy < h; yy++) {
      for (xx = 0; xx < w; xx++) {
        if (!(bit++ & 7)) {
          bits = READ_BYTE(&bitmap[bo++]);
        }
        if (bits & 0x80) {
          if (size_x == 1 && size_y == 1) {
            draw_pixel(y + yo + yy, x + xo + xx, color);
          }
          else
          {
              fill_rect(y + (yo16 + yy) * size_y, x + (xo16 + xx) * size_x, size_x, size_y, color);
          }
        }
        bits <<= 1;
      }
    }
  } // End classic vs custom font
}

/**************************************************************************/
/*!
    @brief  Helper to determine size of a character with current font/size.
            Broke this out as it's used by both the PROGMEM- and RAM-resident
            get_text_bounds() functions.
    @param  c     The ASCII character in question
    @param  x     Pointer to x location of character. Value is modified by
                  this function to advance to next character.
    @param  y     Pointer to y location of character. Value is modified by
                  this function to advance to next character.
    @param  minx  Pointer to minimum X coordinate, passed in to AND returned
                  by this function -- this is used to incrementally build a
                  bounding rectangle for a string.
    @param  miny  Pointer to minimum Y coord, passed in AND returned.
    @param  maxx  Pointer to maximum X coord, passed in AND returned.
    @param  maxy  Pointer to maximum Y coord, passed in AND returned.
*/
/**************************************************************************/
void get_char_bounds(unsigned char c, int *x, int *y, int *minx, int *miny, int *maxx, int *maxy)
{
  if (g_gfx_font)
  {
    if (c == '\n')
    {         // Newline?
      *x = 0; // Reset x to zero, advance y by one line
      *y += g_textsize_y * (uint8_t)READ_BYTE(&g_gfx_font->yAdvance);
    }
    else if (c != '\r')
    { // Not a carriage return; is normal char
      uint8_t first = READ_BYTE(&g_gfx_font->first),
              last = READ_BYTE(&g_gfx_font->last);
      if ((c >= first) && (c <= last))
      { // Char present in this font?
        GFXglyph *glyph = READ_GLYPH_POINTER(g_gfx_font, c - first);
        uint8_t gw = READ_BYTE(&glyph->width),
                gh = READ_BYTE(&glyph->height),
                xa = READ_BYTE(&glyph->xAdvance);
        int8_t xo = READ_BYTE(&glyph->xOffset),
               yo = READ_BYTE(&glyph->yOffset);
        if (g_wrap && ((*x + (((int16_t)xo + gw) * g_textsize_x)) > _width))
        {
          *x = 0; // Reset x to zero, advance y by one line
          *y += g_textsize_y * (uint8_t)READ_BYTE(&g_gfx_font->yAdvance);
        }
        int16_t tsx = (int16_t)g_textsize_x, tsy = (int16_t)g_textsize_y,
                x1 = *x + xo * tsx, y1 = *y + yo * tsy, x2 = x1 + gw * tsx - 1,
                y2 = y1 + gh * tsy - 1;
        if (x1 < *minx)
          *minx = x1;
        if (y1 < *miny)
          *miny = y1;
        if (x2 > *maxx)
          *maxx = x2;
        if (y2 > *maxy)
          *maxy = y2;
        *x += xa * tsx;
      }
    }
  }
  else
  { // Default font

    if (c == '\n')
    {                       // Newline?
      *x = 0;               // Reset x to zero,
      *y += g_textsize_y * 8; // advance y one line
      // min/max x/y unchaged -- that waits for next 'normal' character
    }
    else if (c != '\r')
    { // Normal char; ignore carriage returns
      if (g_wrap && ((*x + g_textsize_x * 6) > _width))
      {                       // Off right?
        *x = 0;               // Reset x to zero,
        *y += g_textsize_y * 8; // advance y one line
      }
      int x2 = *x + g_textsize_x * 6 - 1, // Lower-right pixel of char
          y2 = *y + g_textsize_y * 8 - 1;
      if (x2 > *maxx)
        *maxx = x2; // Track max x, y
      if (y2 > *maxy)
        *maxy = y2;
      if (*x < *minx)
        *minx = *x; // Track min x, y
      if (*y < *miny)
        *miny = *y;
      *x += g_textsize_x * 6; // Advance x one char
    }
  }
}


/**************************************************************************/
/*!
    @brief  Helper to determine size of a string with current font/size.
            Pass string and a cursor position, returns UL corner and W,H.
    @param  str  The ASCII string to measure
    @param  x    The current cursor X
    @param  y    The current cursor Y
    @param  x1   The boundary X coordinate, returned by function
    @param  y1   The boundary Y coordinate, returned by function
    @param  w    The boundary width, returned by function
    @param  h    The boundary height, returned by function
*/
/**************************************************************************/
void get_text_bounds(const char *str, int x, int y, int *x1, int *y1, int *w, int *h)
{

  uint8_t c;                                                  // Current character
  int minx = 0x7FFF, miny = 0x7FFF, maxx = -1, maxy = -1; // Bound rect
  // Bound rect is intentionally initialized inverted, so 1st char sets it

  *x1 = x; // Initial position is value passed in
  *y1 = y;
  *w = *h = 0; // Initial size is zero

  while ((c = *str++))
  {
    // get_char_bounds() modifies x/y to advance for each character,
    // and min/max x/y are updated to incrementally build bounding rect.
    get_char_bounds(c, &x, &y, &minx, &miny, &maxx, &maxy);
  }

  if (maxx >= minx)
  {                       // If legit string bounds were found...
    *x1 = minx;           // Update x1 to least X coord,
    *w = maxx - minx + 1; // And w to bound rect width
  }
  if (maxy >= miny)
  { // Same for height
    *y1 = miny;
    *h = maxy - miny + 1;
  }
}

/**
    @brief  从头开始打印一个字符
    @param  c   8 位字符
*/
size_t print_char(uint8_t c) {
  if (!g_gfx_font) { // 'Classic' built-in font

    if (c == '\n') {              // Newline?
      g_cursor_x = 0;               // Reset x to zero,
      g_cursor_y += g_textsize_y * 8; // advance y one line
    } else if (c != '\r') {       // Ignore carriage returns
      if (g_wrap && ((g_cursor_x + g_textsize_x * 6) > g_raw_width)) { // Off right?
        g_cursor_x = 0;                                       // Reset x to zero,
        g_cursor_y += g_textsize_y * 8; // advance y one line
      }
      draw_char(g_cursor_x, g_cursor_y, c, g_textcolor, g_textbgcolor, g_textsize_x, g_textsize_y);
      g_cursor_x += g_textsize_x * 6; // Advance x one char
    }
  } else { // Custom font
      if (c == '\n')
      {
        // 换行：光标复位
        g_cursor_x = 0; // 回到第一列
        g_cursor_y += (int16_t)g_textsize_y * (uint8_t)READ_BYTE(&g_gfx_font->yAdvance); // 回到字体基线处
      }
      else if (c != '\r')
      {
        uint8_t first = READ_BYTE(&g_gfx_font->first);
        if ((c >= first) && (c <= (uint8_t)READ_BYTE(&g_gfx_font->last)))
        {
          GFXglyph *glyph = READ_GLYPH_POINTER(g_gfx_font, c - first);
          uint8_t w = READ_BYTE(&glyph->width),
                  h = READ_BYTE(&glyph->height);
          if ((w > 0) && (h > 0))
          {                                                    // Is there an associated bitmap?
              int16_t xo = (int8_t)READ_BYTE(&glyph->xOffset); // sic
              if (g_wrap && ((g_cursor_x + g_textsize_x * (xo + w)) > g_raw_width))
              {
                // 折行处理，恢复光标位置
                g_cursor_x = 0;
                g_cursor_y += (int16_t)g_textsize_y * (uint8_t)READ_BYTE(&g_gfx_font->yAdvance);
              }
              draw_char(g_cursor_x, g_cursor_y, c, g_textcolor, g_textbgcolor, g_textsize_x, g_textsize_y);
          }
          // 更新到下一个字符位置
          g_cursor_x += (uint8_t)READ_BYTE(&glyph->xAdvance) * (int16_t)g_textsize_x;
        }
      }
  }
  return 1;
}

// 输出完成后才更新快照。锁内只比较和复制像素，不等待浏览器或网络。
static void publish_screen(const ws2811_led_t *pixels)
{
  if (state_lock() != 0) return;
  bool changed = memcmp(g_state->leds, pixels, sizeof(g_state->leds)) != 0;
  if (changed) {
    memcpy(g_state->leds, pixels, sizeof(g_state->leds));
    g_state->screen_revision++;
  }
  state_unlock();
  if (changed)
    (void)syscall(SYS_futex, &g_state->screen_revision, FUTEX_WAKE, INT_MAX, NULL, NULL, 0);
}

/// @brief 显示屏幕
static void render_frame(void)
{
  ws2811_return_t rc;
  if (!g_led_initialized || g_renderer_failed || (!g_running && !g_cleanup_done)) return;
  rc = ws2811_render(&g_ledstring);
  if (rc != WS2811_SUCCESS) {
    log_error("ws2811_render failed: %s", ws2811_get_return_t_str(rc));
    g_renderer_failed = 1;
    g_running = 0;
    return;
  }
  publish_screen(g_ledstring.channel[0].leds);
}

static bool animation_active(void)
{
  return g_running && g_display_on && !g_weather_interrupted;
}

void show(void)
{
  if (animation_active()) render_frame();
}

/// @brief 正常上下文中幂等释放资源
void cleanup(void)
{
  if (g_cleanup_done) return;
  g_cleanup_done = 1;
  if (g_led_initialized) {
    clear();
    (void)ws2811_render(&g_ledstring);
    ws2811_fini(&g_ledstring);
    g_led_initialized = 0;
  }
}

/// @brief Ctrl+C 中断信号处理
/// @param signum 信号
static void ctrl_c_handler(int signum)
{
  g_signal_received = signum;
  g_running = 0;
}

/// @brief 设置中断信号处理回调函数
/// @param  无
static void setup_handlers(void)
{
  struct sigaction sa;
  memset(&sa, 0, sizeof(sa));
  sa.sa_handler = ctrl_c_handler;
  sigemptyset(&sa.sa_mask);
  sigaction(SIGINT, &sa, NULL);
  sigaction(SIGTERM, &sa, NULL);
}

/// @brief 获取指定位置的二进制位值
/// @param data 数据
/// @param position 二进制位
/// @return 指定位置的二进制值（0 或者 1）
unsigned char get_bit(uint64_t data, int position) {
    return (data >> position) & 1;
}

/// @brief 清空整个屏幕
void clear() 
{
	fill_screen(0x000000);
}

/// @brief 延时（以毫秒为单位）
/// @param ms 时长，以毫秒为单位
static void sleep_slice(int ms)
{
  struct timespec request = { .tv_sec = ms / 1000, .tv_nsec = (ms % 1000) * 1000000L };
  while (g_running && nanosleep(&request, &request) != 0 && errno == EINTR) { }
}

static void sleep_until_ms(int64_t deadline)
{
  struct timespec target = { .tv_sec = deadline / 1000, .tv_nsec = (deadline % 1000) * 1000000L };
  while (g_running) {
    int rc = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &target, NULL);
    if (rc == 0) return;
    if (rc == EINTR) continue;
    log_error("clock_nanosleep failed: %s", strerror(rc));
    g_renderer_failed = 1;
    g_running = 0;
  }
}

void delay(int ms)
{
  if (!animation_active() || ms <= 0) return;
  int64_t now = monotonic_ms();
  if (now < 0) { g_renderer_failed = 1; g_running = 0; return; }
  // 长帧只在每秒检查点醒来。配置和天气处理时间也计入本帧时长。
  int64_t end = now + ms;
  if (now >= g_render_check_ms) render_checkpoint();
  while (animation_active()) {
    int64_t wake = end < g_render_check_ms ? end : g_render_check_ms;
    sleep_until_ms(wake);
    if (wake == g_render_check_ms) render_checkpoint();
    if (wake == end) break;
  }
}

/// @brief 过度效果：下拉
/// @param delay_ms 过度时长
void transition_pulldown(int delay_ms)
{
  if (!animation_active()) return;
  if (delay_ms <= 0) {
    show();
    return;
  }
  ws2811_led_t *leds = g_ledstring.channel[0].leds;
  if (!leds) return;
  ws2811_led_t target[LED_COUNT];
  memcpy(target, leds, sizeof(target));
  // 可见行从顶部逐帧增加，尚未显示的区域只需清空一次。
  clear();
  for (int rows = 1; animation_active() && rows < LED_HEIGHT; rows++) {
    // 蛇形布线每两列重复，分别处理正序和倒序列，避免逐像素判断奇偶。
    _Static_assert(LED_WIDTH % 2 == 0, "pulldown requires paired columns");
    for (int row = 0; row < rows; row++) {
      int source = LED_HEIGHT - rows + row;
      for (int col = 0; col < LED_WIDTH; col += 2) {
        leds[loc_to_led_id(row, col)] = target[loc_to_led_id(source, col)];
        leds[loc_to_led_id(row, col + 1)] = target[loc_to_led_id(source, col + 1)];
      }
    }
    show();
    delay(delay_ms);
  }
  if (!animation_active()) return;
  memcpy(leds, target, sizeof(target));
  show();
  delay(delay_ms);
}

/// @brief 设置 LED 亮度
/// @param brightness 亮度值
void set_brightness(int brightness)
{
  if (brightness > 255 || brightness < 0)
  {
    // 无效值，恢复位默认值
    brightness = LED_BRIGHTNESS;
  }
  g_ledstring.channel[0].brightness = brightness;
}

/// @brief 过度效果之渐隐
/// @param delay_ms 时长
void transition_fadeout(int delay_ms)
{
    int current_brightness = g_ledstring.channel[0].brightness;
    for (int r = g_brightness; r >= 0; r--)
    {
        // 逐渐减小亮度到0
        set_brightness(r);
        show();
        delay(delay_ms);
  }
  clear();
  // 恢复到原始亮度
  g_ledstring.channel[0].brightness = current_brightness;
}

/// @brief 过度效果之渐显
/// @param delay_ms 时长
void transition_fadein(int delay_ms)
{
    for (int r = 0; g_running && g_display_on && r <= g_brightness; r++)
    {
        set_brightness(r);
        show();
        delay(delay_ms);
    }
    set_brightness(g_brightness);
}

/// @brief RGB565转RGB888,高位对齐，低位补0
/// @param rgb565 RGB565颜色值
/// @return RGB888颜色值
ws2811_led_t rgb565_to_rgb888(ws2811_led_t rgb565)
{
    ws2811_led_t r,g,b;
    ws2811_led_t rgb888=0;
    r=(rgb565>>11)&0x1F;//  11 1111
    g=(rgb565>>5)&0x3F;
    b=(rgb565>>0)&0x1F;
    rgb888=(r<<19)|(g<<10)|(b<<3);
    return rgb888;
}

/**
 * @brief 显示时间日期界面
*/
void build_clock_ui()
{
  clear();
  // 获取当前时间戳
  struct tm *timeinfo;
  char timebuff[20] = {0};
  int i = 0;
  timer_tick();
  timeinfo = timer_localtime();
  if (!timeinfo || strftime(timebuff, sizeof(timebuff),
      g_ticker++ % 2 ? "%Y-%m-%d %H:%M:%S" : "%Y-%m-%d %H %M:%S", timeinfo) == 0) return;
  int weekday = timeinfo->tm_wday;
  // %Y-%m-%d %H:%M:%S - 16位
  // 2 0 2 4 - 0 3 - 2 9  1  5  :  35 :  3  2
  // | | | | | | | | | |  |  |  |  |  |  |  |
  // 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16
  /*左侧的日历
     V ---<-g_cursor_x 从这里开始显示字符，每个字符宽度为 4
   0 1 2 3 4 5 6 7 8 9 <- 描红
   0 1 2 3 4 5 6 7 8 9 <- 描红
   0 x x x x x x x x 9
   0 x x x x x x x x 9
   0 x x x x x x x x 9
   0 x x x x x x x x 9
   0 x x x x x x x x 9
   0 1 2 3 4 5 6 7 8 9 <- g_cursor_y 字符显示在这一行上面
  */
  fill_rect(0, 0, 9, 2, RED); // 前两行描红，日历头
  fill_rect(2, 0, 9, 6, WHITE);//第三行开始的日历填充位白色
  g_cursor_x = 1; //第一列开始显示字符
  g_cursor_y = 7; //第 7 行位字符基线（也就是字符不能超过这一行）
  g_textcolor = BLACK; //字体颜色黑色
  if (timebuff[8] != '0')
  {
    // 只显示不是 0 的值
    print_char(timebuff[8]); //日期十位
  } else {
    // 跳过 0，调整g_cursor_x让下一个数居中显示
    g_cursor_x = 3; // (总显示宽度 - 字长)/2 + 开始列 = (8 - 4) / 2 + 1
  }
  print_char(timebuff[9]); //日期个位

  // 右侧的时间 HH：MM
  g_cursor_x = 11;
  g_cursor_y = 6;
  g_textcolor = WHITE;
  for (i = 11; i < 16; i++)
  {
    uint8_t c = timebuff[i];
    print_char(c);
  }
  // 时间下方的星期标识
  int gap_col = 12;
  int weekday_index[] = {28, 10, 13, 16, 19, 22, 25};
  draw_hline(7, 10, 20, LED_WHITE_VERYLOW);
  draw_hline(7, weekday_index[weekday], 2, LED_WHITE_HIGH);
  draw_pixel(7, gap_col, BLACK);
  draw_pixel(7, gap_col + 1 * 3, BLACK);
  draw_pixel(7, gap_col + 2 * 3, BLACK);
  draw_pixel(7, gap_col + 3 * 3, BLACK);
  draw_pixel(7, gap_col + 4 * 3, BLACK);
  draw_pixel(7, gap_col + 5 * 3, BLACK);
}

/**
 * @brief 显示时间日期界面
*/
void build_calender_ui()
{
  clear();
  // fill_rect(0, 10, 22, 7, BLACK);
  // 获取当前时间戳
  struct tm *timeinfo;
  char timebuff[80];
  int i = 0;
  timer_tick();
  timeinfo = timer_localtime();
  if (!timeinfo || !strftime(timebuff, sizeof(timebuff), "%m.%d", timeinfo)) return;
  int weekday = timeinfo->tm_wday;
  // 03-29
  // 先计算文字占位，为居中显示做准备
  char disp_char[6]={0};
  int disp_count = 0;
  uint8_t c;
  int x1, y1, w, h;
  for (i = 0; i < 5; i++)
  {
    c = timebuff[i];
    if (c == '0' && (i==0 || i== 3))
      continue;
    disp_char[disp_count++] = c;
  }
  get_text_bounds(disp_char, 10, 6, &x1, &y1, &w, &h);
  w = w - 4;
  // 字符居中显示：开始位置位 10
  g_cursor_x = 10 + floor((LED_WIDTH - 10 - w) / 2);
  g_cursor_y = 6;
  for (i = 0; disp_char[i] != '\0' && i < disp_count; i++)
  {
    c = disp_char[i];
    g_textcolor = c == '.' ? GRAY : WHITE;
    print_char(c);
  }

  // 中文星期
  fill_rect(0, 0, 9, 8, BLACK);
  // 周末变色
  _draw_bitmap(1, 0, WEEKDAY_CHINESE[weekday], 8, 8, (weekday == 0 || weekday == 6) ? GREEN : YELLOW);
}

/// @brief 关闭LED矩阵
void close_led_matrix()
{
  log_info("close_led_matrix: Shutdown LED Matrix");
  cleanup();
  // Validated API updates are persisted at commit time. Do not overwrite an
  // invalid startup file with in-memory fallback defaults during shutdown.
}

/// @brief 创建通用 App 模版，左侧 8 x 8 图标，右侧空间居中显示内容
/// @param msg 要显示的内容
/// @param gif 左侧 8x8 动图
/// @param frames 动图帧数
/// @param lifetime_count 重复次数
void build_common_appui(char msg[], const ws2811_led_t gif[][64], int frames, int lifetime_count)
{
  if (!animation_active()) return;
  clear();
  // 预先计算字符串的占位大小
  // x，y-字符串显示的开始坐标
  // w,h 字符串显示后的宽度和高度
  int x, y, w, h;
  get_text_bounds(msg, 10, 6, &x, &y, &w, &h);
  // w 会比实际字符串多一个字的宽度（固定位 4）
  w = w - 4;
  // 字符居中显示：开始位置位 10
  g_cursor_x = 10 + floor((LED_WIDTH - 10 - w)/2);
  // g_cursor_x = 10;
  g_cursor_y = 6;
  g_textcolor = WHITE;
  for (int i = 0; msg[i] != '\0'; i++)
  {
    uint8_t c = msg[i];
    print_char(c);
  }
  g_textcolor = WHITE;
  // 左侧的图标
  draw_rgb_bitmap(0, 0, gif[0], 8, 8);
  if (lifetime_count == 0)
  {
    transition_pulldown(g_transition_delay);
  }
  else
  {
    show();
  }
  if (frames > 1) {
    // 入场时已显示首帧。保留 16 × 200 ms 播放时间，结束后停在首帧。
    for (int step = 1; step <= 16; step++) {
      delay(200);
      if (!animation_active()) return;
      int frame = step == 16 ? 0 : step % frames;
      draw_rgb_bitmap(0, 0, gif[frame], 8, 8);
      show();
    }
  }
  delay(2000);
}

// 四天各占 8 列，原版七帧和新版八帧按各自的长度循环。
static void draw_forecast_frame(const weather_icon_t forecast[4], int frame)
{
  for (int day = 0; day < 4; day++) {
    const weather_icon_t *icon = &forecast[day];
    draw_rgb_bitmap(0, day * 8, icon->frames[frame % icon->count], 8, 8);
  }
}

/// @brief 运行天气和天气预报
/// @return 成功返回 0
int run_weather_app()
{
  log_debug("run_weather_app: %u", g_ticker++);
  if (!weather_is_fresh(monotonic_ms(), g_weather.fetched_ms)) return -1;
  // 一轮只使用一个完整快照；只在渲染进程解析图标指针。
  struct weather_t current = g_weather;
  g_weather_display_ms = current.fetched_ms;
  weather_icon_t now_icon = select_weather_icon(current.info, is_night());
  weather_icon_t forecast[LEN(current.forecast)];
  for (int day = 0; day < LEN(forecast); day++) {
    // 每日预报使用白天图标，只有实况依设备夜间时段切换。
    forecast[day] = select_weather_icon(current.forecast[day], false);
  }
  char msg[32];
  for (int i = 0; animation_active() && i < g_app_repeat_time; i++)
  {
    // 全屏天气
    play_fullscreen(now_icon.fullscreen, true);
    if (!animation_active()) break;
    // 温度
    memset(msg, 0, 32);
    snprintf(msg, sizeof(msg), "%.1fc", current.temperature);
    build_common_appui(msg, now_icon.frames, now_icon.count, i);
    if (!animation_active()) break;
    // 风向和风力
    memset(msg, 0, 32);
    calculate_wind_direction(current.wind_degree);
    snprintf(msg, sizeof(msg), "%s:%.0f", g_wind_direction, current.wind_speed);
    build_common_appui(msg, g_wind_direction_icon, PANEL_FRAME_COUNT, i);
    if (!animation_active()) break;
    // 湿度
    memset(msg, 0, 32);
    snprintf(msg, sizeof(msg), "%d%c", current.humidity,'%');
    build_common_appui(msg, PANEL_OUTDOOR_HUMIDITY, PANEL_FRAME_COUNT, i);
    if (!animation_active()) break;
    // 四个图标完整覆盖屏幕，不需要先清屏。
    for (int frame = 0; animation_active() && frame < 20; frame++)
    {
      draw_forecast_frame(forecast, frame);
      show();
      delay(200);
    }
  }
  g_weather_display_ms = -1;
  g_weather_interrupted = false;
  return 0;
}

/// @brief 从 BME280 数据创建 App，显示室内环境指数
/// @return 成功返回 0
int run_bme_app()
{
  log_debug("run_bme_app: %u", g_ticker++);
  timer_tick();
  float t, h, p;
  if (read_bme280(&t, &h, &p) != 0) return -1;
  if (!isfinite(t) || !isfinite(h) || !isfinite(p)) return -1;
  char msg[16];
  for (int i = 0; animation_active() && g_enable_bme_app && i < g_app_repeat_time; i++)
  {
    // 温度
    memset(msg, 0, 10);
    snprintf(msg, sizeof(msg), "%.1f", t);
    build_common_appui(msg, IMG853_7X8X8, IMG853_7X8X8_FRAMES, i);
    if (!animation_active() || !g_enable_bme_app) break;
    // 湿度
    memset(msg, 0, 10);
    snprintf(msg, sizeof(msg), "%.0f%c", h, '%');
    build_common_appui(msg, PANEL_INDOOR_HUMIDITY, PANEL_FRAME_COUNT, i);
    // 补偿函数已将 Pa 转为 hPa，屏幕右侧只显示整数读数。
    if (!animation_active() || !g_enable_bme_app) break;
    snprintf(msg, sizeof(msg), "%.0f", p);
    build_common_appui(msg, PANEL_PRESSURE, PANEL_FRAME_COUNT, i);
  }
  return 0;
}

/// @brief 运行时钟 App
/// @return 成功返回 0
int run_clock_app()
{
  int i, j;
  log_debug("run_clock_app: %u", g_ticker++);
  for (j = 0; g_running && g_display_on && j < g_app_repeat_time; j++)
  {
    // 时间显示: 3秒钟
    for (i = 0; animation_active() && i < 3; i++)
    {
      build_clock_ui();
      if (i==0)
      {
        transition_pulldown(g_transition_delay);
      } else {
        show();
      }
      delay(1000);
    }
    // 日历显示：3 秒钟
    for (i = 0; animation_active() && i < 3; i++)
    {
      build_calender_ui();
      if (i==0)
      {
        transition_pulldown(g_transition_delay);
      } else {
        show();
      }
      delay(1000);
    }
  }
  return 0;
}

ws2811_led_t grb2rgb(ws2811_led_t grb)
{
  uint32_t g = grb >> 16;
  uint32_t r = (grb & 0x00FF00)>>8;
  uint32_t b = grb & 0x0000FF;
  return RGB(r, g, b);
}

ws2811_led_t rgb2grb(ws2811_led_t rgb)
{
  uint32_t r = rgb >> 16;
  uint32_t g = (rgb & 0x00FF00)>>8;
  uint32_t b = rgb & 0x0000FF;
  return RGB(g, r, b);
}

// 每一帧完整覆盖 32×8 点阵，天气首帧下拉入场，开机直接播放。
static void play_fullscreen(const ws2811_led_t frames[][LED_COUNT], bool pulldown)
{
  for (int frame = 0; animation_active() && frame < SCENE_FRAME_COUNT; frame++) {
    draw_rgb_bitmap(0, 0, frames[frame], LED_WIDTH, LED_HEIGHT);
    if (frame == 0 && pulldown) {
      transition_pulldown(g_transition_delay);
    } else {
      show();
    }
    delay(200);
  }
}

/// @brief 初始化 LED 点阵
/// @return 成功返回 0
ws2811_return_t init()
{
  ws2811_return_t ret;
	setup_handlers();
	if ((ret = ws2811_init(&g_ledstring)) != WS2811_SUCCESS)
	{
		fprintf(stderr, "ws2811_init failed: %s\n", ws2811_get_return_t_str(ret));
    log_fatal("ws2811_init failed: %s", ws2811_get_return_t_str(ret));
    return ret;
  }
  g_led_initialized = 1;
  set_brightness(g_brightness);
  return 0;
}

/// @brief 打开文件 /sys/class/thermal/thermal_zone0/temp，获取树莓派CPU温度
/// @return 温度
double get_pi_temperature(void)
{
  char buf[32];
  ssize_t count;
  int fd = open(g_pi_temp_path, O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
  if (fd < 0) {
    log_warn("get_pi_temperature: failed to open %s: %s", g_pi_temp_path, strerror(errno));
    return NAN;
  }
  do {
    count = read(fd, buf, sizeof(buf) - 1);
  } while (count < 0 && errno == EINTR);
  if (close(fd) != 0 || count <= 0 || count == (ssize_t)sizeof(buf) - 1) return NAN;
  return parse_cpu_millidegrees(buf, (size_t)count);
}

/// @brief 显示树莓派系统信息
void run_pi_stat_app()
{
  log_debug("run_pi_stat_app: %u", g_ticker++);
  for (int i = 0; g_running && g_display_on && i < g_app_repeat_time; i++)
  {
    // TEMPERATURE
    char msg[20];
    int64_t now = monotonic_ms();
    if (now < 0 || !g_enable_pi_temp_app) return;
    if (now >= g_pi_temp_due_ms) {
      g_pi_temperature = get_pi_temperature();
      g_pi_temp_due_ms = now + 60000;
    }
    if (!isfinite(g_pi_temperature)) return;
    snprintf(msg, sizeof(msg), "%.1fc", g_pi_temperature);
    log_debug("run_pi_stat_app: pi_temperature=%s", msg);
    build_common_appui(msg, IMG97_8X8X8, IMG97_8X8X8_FRAMES, i);
  }
}

typedef struct {
  char *data;
  size_t length;
  size_t capacity; // 包含字符串结束符
} curl_response_t;

// libcurl 可分多次交付正文。先用剩余额度检查乘法，再为结束符多留一个字节。
static size_t pagedata_write_callback(char *ptr, size_t size, size_t nmemb, void *userdata)
{
  curl_response_t *response = userdata;
  if (!response || !ptr || !size || !nmemb || response->length > WEATHER_RESPONSE_MAX ||
      nmemb > (WEATHER_RESPONSE_MAX - response->length) / size) return 0;

  size_t bytes = size * nmemb;
  size_t required = response->length + bytes + 1;
  if (required > response->capacity) {
    size_t capacity = response->capacity ? response->capacity : 4096;
    while (capacity < required) {
      if (capacity >= WEATHER_RESPONSE_MAX / 2) {
        capacity = WEATHER_RESPONSE_MAX + 1;
        break;
      }
      capacity *= 2;
    }
    char *grown = realloc(response->data, capacity);
    if (!grown) return 0; // 让 curl 中止请求，原缓冲区由 weather_http_json 释放
    response->data = grown;
    response->capacity = capacity;
  }
  memcpy(response->data + response->length, ptr, bytes);
  response->length += bytes;
  response->data[response->length] = '\0';
  return bytes;
}

///////////////////// WEATHER BEGIN /////////////////////
static int weather_number(cJSON *object, const char *name, double min, double max, double *out)
{
  cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
  if (!cJSON_IsNumber(item) || !isfinite(item->valuedouble) || item->valuedouble < min || item->valuedouble > max)
    return -1;
  *out = item->valuedouble;
  return 0;
}

static const char *weather_string(cJSON *object, const char *name, size_t max_len)
{
  cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
  size_t len;
  if (!cJSON_IsString(item) || !item->valuestring) return NULL;
  len = strlen(item->valuestring);
  if (len == 0 || len >= max_len) return NULL;
  return item->valuestring;
}

/// @brief 独立进程内执行带 1 MiB 上限和超时的 HTTP(S) JSON 请求
static int weather_http_json(const char *provider, const char *url, const char *user_agent,
                             int64_t started_ms, cJSON **root_out)
{
  CURL *curl = NULL;
  CURLcode curl_rc = CURLE_FAILED_INIT;
  long status = 0;
  const char *parse_end = NULL;
  curl_response_t response = {0};
  cJSON *root = NULL;
  int rc = -1;

  if (!root_out) return -1;
  *root_out = NULL;
  if (!provider || !url || !user_agent ||
      (strncmp(url, "http://", 7) && strncmp(url, "https://", 8)) ||
      strchr(url, '\r') || strchr(url, '\n') || *user_agent == '\0' ||
      strchr(user_agent, '\r') || strchr(user_agent, '\n')) return -1;
  curl = curl_easy_init();
  if (!curl) goto done;
#define WEATHER_CURL_SET(option, value) do { \
    curl_rc = curl_easy_setopt(curl, (option), (value)); \
    if (curl_rc != CURLE_OK) { \
      log_error("weather provider=%s: curl option failed: %s", provider, curl_easy_strerror(curl_rc)); \
      goto done; \
    } \
  } while (0)
  WEATHER_CURL_SET(CURLOPT_URL, url);
  WEATHER_CURL_SET(CURLOPT_USERAGENT, user_agent);
  WEATHER_CURL_SET(CURLOPT_PROTOCOLS, (long)(CURLPROTO_HTTP | CURLPROTO_HTTPS));
#ifdef CURLOPT_REDIR_PROTOCOLS
  WEATHER_CURL_SET(CURLOPT_REDIR_PROTOCOLS, (long)(CURLPROTO_HTTP | CURLPROTO_HTTPS));
#endif
  WEATHER_CURL_SET(CURLOPT_FOLLOWLOCATION, 0L);
  WEATHER_CURL_SET(CURLOPT_WRITEFUNCTION, pagedata_write_callback);
  WEATHER_CURL_SET(CURLOPT_WRITEDATA, &response);
  long remaining_ms = weather_time_left_ms(started_ms, monotonic_ms());
  if (!remaining_ms) {
    log_warn("weather provider=%s: no time left for request", provider);
    goto done;
  }
  WEATHER_CURL_SET(CURLOPT_CONNECTTIMEOUT, WEATHER_STALL_SEC);
  WEATHER_CURL_SET(CURLOPT_TIMEOUT_MS, remaining_ms);
  WEATHER_CURL_SET(CURLOPT_LOW_SPEED_LIMIT, 128L);
  WEATHER_CURL_SET(CURLOPT_LOW_SPEED_TIME, WEATHER_STALL_SEC);
  WEATHER_CURL_SET(CURLOPT_NOSIGNAL, 1L);
  log_info("weather provider=%s: fetching", provider);
  curl_rc = curl_easy_perform(curl);
  CURLcode status_rc = curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
  if (curl_rc != CURLE_OK || status_rc != CURLE_OK || status < 200 || status >= 300 || response.length == 0) {
    // 仅记录相对请求开始的时间点，未完成的阶段为 0，不输出带坐标或站号的 URL。
    double dns = 0, tcp = 0, tls = 0, first = 0, total = 0;
    curl_easy_getinfo(curl, CURLINFO_NAMELOOKUP_TIME, &dns);
    curl_easy_getinfo(curl, CURLINFO_CONNECT_TIME, &tcp);
    curl_easy_getinfo(curl, CURLINFO_APPCONNECT_TIME, &tls);
    curl_easy_getinfo(curl, CURLINFO_STARTTRANSFER_TIME, &first);
    curl_easy_getinfo(curl, CURLINFO_TOTAL_TIME, &total);
    log_warn("weather provider=%s: request failed (%s), HTTP %ld, elapsed_ms dns=%.0f tcp=%.0f tls=%.0f first=%.0f total=%.0f",
             provider, curl_easy_strerror(curl_rc), status, dns * 1000, tcp * 1000, tls * 1000, first * 1000, total * 1000);
    goto done;
  }
  root = cJSON_ParseWithLengthOpts(response.data, response.length + 1, &parse_end, 1);
  if (!cJSON_IsObject(root) || parse_end != response.data + response.length) {
    log_error("weather provider=%s: invalid JSON document", provider);
    goto done;
  }
  *root_out = root;
  root = NULL;
  rc = 0;
done:
  cJSON_Delete(root);
  if (curl) curl_easy_cleanup(curl);
  free(response.data);
  return rc;
#undef WEATHER_CURL_SET
}

static const char *weather_wmo_description(int code)
{
  switch (code) {
    case 0: return "晴";
    case 1: return "晴";
    case 2: return "多云";
    case 3: return "阴";
    case 45: case 48: return "雾";
    case 51: return "小雨";
    case 53: return "中雨";
    case 55: return "大雨";
    case 56: case 57: return "冻雨";
    case 61: return "小雨";
    case 63: return "中雨";
    case 65: return "大雨";
    case 66: case 67: return "冻雨";
    case 71: return "小雪";
    case 73: return "中雪";
    case 75: return "大雪";
    case 77: return "雪";
    case 80: return "小阵雨";
    case 81: return "中阵雨";
    case 82: return "大阵雨";
    case 85: return "小阵雪";
    case 86: return "大阵雪";
    case 95: return "雷雨";
    case 96: case 99: return "雷雨伴冰雹";
    default: return NULL;
  }
}

static int weather_wind_force(double speed_mps)
{
  static const double upper_limits[] = {
    0.2, 1.5, 3.3, 5.4, 7.9, 10.7, 13.8, 17.1, 20.7,
    24.4, 28.4, 32.6, 36.9, 41.4, 46.1, 50.9, 56.0, 61.2
  };
  for (size_t i = 0; i < sizeof(upper_limits) / sizeof(upper_limits[0]); i++)
    if (speed_mps <= upper_limits[i]) return (int)i;
  return 18;
}

static int build_open_meteo_url(char *url, size_t capacity)
{
  // 默认地点使用区划目录中北京市的代表点。目录缺失时仍可查询。
  double lat = g_weather_place ? g_weather_place->latitude_e6 / 1e6 : 39.9028;
  double lon = g_weather_place ? g_weather_place->longitude_e6 / 1e6 : 116.4012;
  int n = snprintf(url, capacity, OPEN_METEO_URL, lat, lon);
  return n < 0 || (size_t)n >= capacity ? -1 : 0;
}

/// @brief 从 Open-Meteo 获取所选位置天气；全部字段验证后一次提交
static int fetch_weather_open_meteo(struct weather_t *result, int64_t started_ms)
{
  cJSON *root = NULL, *current, *daily, *daily_time, *daily_code;
  struct weather_t candidate = {0};
  const char *publish, *timezone;
  double temperature, humidity, precipitation, code, speed_kph, degree, interval;
  int rc = 2;

  char url[512];
  if (!result || build_open_meteo_url(url, sizeof(url)) != 0 ||
      weather_http_json("open-meteo", url, OPEN_METEO_USER_AGENT, started_ms, &root)) return 2;
  current = cJSON_GetObjectItemCaseSensitive(root, "current");
  daily = cJSON_GetObjectItemCaseSensitive(root, "daily");
  daily_time = cJSON_IsObject(daily) ? cJSON_GetObjectItemCaseSensitive(daily, "time") : NULL;
  daily_code = cJSON_IsObject(daily) ? cJSON_GetObjectItemCaseSensitive(daily, "weather_code") : NULL;
  timezone = weather_string(root, "timezone", 64);
  if (!cJSON_IsObject(current) || !cJSON_IsObject(daily) || !cJSON_IsArray(daily_time) ||
      !cJSON_IsArray(daily_code) || !timezone || strcmp(timezone, "Asia/Shanghai") != 0 ||
      cJSON_GetArraySize(daily_time) != 5 || cJSON_GetArraySize(daily_code) != 5 ||
      weather_number(current, "interval", 1.0, 86400.0, &interval) || floor(interval) != interval ||
      weather_number(current, "temperature_2m", -100.0, 100.0, &temperature) ||
      weather_number(current, "relative_humidity_2m", 0.0, 100.0, &humidity) || floor(humidity) != humidity ||
      weather_number(current, "precipitation", 0.0, 1000.0, &precipitation) ||
      weather_number(current, "weather_code", 0.0, 99.0, &code) || floor(code) != code ||
      weather_number(current, "wind_speed_10m", 0.0, 500.0, &speed_kph) ||
      weather_number(current, "wind_direction_10m", 0.0, 360.0, &degree) || floor(degree) != degree)
    goto schema_error;
  publish = weather_string(current, "time", sizeof(candidate.publish_time));
  if (!publish || !weather_wmo_description((int)code)) goto schema_error;
  for (int i = 0; i < cJSON_GetArraySize(daily_code); i++) {
    cJSON *date_item = cJSON_GetArrayItem(daily_time, i);
    cJSON *code_item = cJSON_GetArrayItem(daily_code, i);
    const char *description;
    if (!cJSON_IsString(date_item) || !date_item->valuestring || strlen(date_item->valuestring) != 10 ||
        !cJSON_IsNumber(code_item) || !isfinite(code_item->valuedouble) ||
        floor(code_item->valuedouble) != code_item->valuedouble ||
        code_item->valuedouble < 0 || code_item->valuedouble > 99 ||
        !(description = weather_wmo_description((int)code_item->valuedouble))) goto schema_error;
    if (i > 0) snprintf(candidate.forecast[i - 1], sizeof(candidate.forecast[i - 1]), "%s", description);
  }
  candidate.temperature = temperature;
  candidate.humidity = (int)humidity;
  candidate.wind_degree = (int)degree % 360;
  candidate.wind_speed = speed_kph / 3.6;
  snprintf(candidate.publish_time, sizeof(candidate.publish_time), "%s", publish);
  snprintf(candidate.info, sizeof(candidate.info), "%s", weather_wmo_description((int)code));
  snprintf(candidate.wind_power, sizeof(candidate.wind_power), "%d 级", weather_wind_force(candidate.wind_speed));
  candidate.fetched_ms = monotonic_ms();
  *result = candidate;
  log_info("weather provider=open-meteo: success temperature=%.1f humidity=%d wind=%.1f m/s precipitation=%.1f",
           candidate.temperature, candidate.humidity, candidate.wind_speed, precipitation);
  rc = 0;
  goto done;
schema_error:
  log_error("weather provider=open-meteo: response schema or range validation failed");
done:
  cJSON_Delete(root);
  return rc;
}

// NMC 的 img 是国内天气现象码，不能按 Open-Meteo 的 WMO 编码解释。
static const char *nmc_condition(cJSON *weather, size_t capacity)
{
  static const char *const descriptions[] = {
    [0] = "晴", [1] = "多云", [2] = "阴", [3] = "阵雨", [4] = "雷阵雨", [5] = "雷阵雨伴冰雹",
    [6] = "雨夹雪", [7] = "小雨", [8] = "中雨", [9] = "大雨", [10] = "暴雨",
    [11] = "大暴雨", [12] = "特大暴雨", [13] = "阵雪", [14] = "小雪", [15] = "中雪",
    [16] = "大雪", [17] = "暴雪", [18] = "雾", [19] = "冻雨", [20] = "沙尘暴",
    [21] = "小到中雨", [22] = "中到大雨", [23] = "大到暴雨", [24] = "暴雨到大暴雨",
    [25] = "大暴雨到特大暴雨", [26] = "小到中雪", [27] = "中到大雪", [28] = "大到暴雪",
    [29] = "浮尘", [30] = "扬沙", [31] = "强沙尘暴", [32] = "浓雾", [49] = "强浓雾",
    [53] = "霾", [54] = "中度霾", [55] = "重度霾", [56] = "严重霾", [57] = "大雾", [58] = "特强浓雾"
  };
  if (!cJSON_IsObject(weather)) return NULL;
  const char *info = weather_string(weather, "info", capacity);
  if (info && match_weather_icon(info, false).frames) return info;

  // 实况缺测时会同时给出 info="-"、img="9999"。禁止把无效字符串转成 0（晴）。
  cJSON *img = cJSON_GetObjectItemCaseSensitive(weather, "img");
  int code;
  if (cJSON_IsNumber(img) && img->valuedouble == img->valueint) {
    code = img->valueint;
  } else {
    const char *digits = weather_string(weather, "img", 3);
    if (!digits || strspn(digits, "0123456789") != strlen(digits)) return NULL;
    code = (int)strtol(digits, NULL, 10);
  }
  if (code < 0 || code >= LEN(descriptions)) return NULL;
  return descriptions[code];
}

static const char *nmc_period(cJSON *entry, const char *period, size_t capacity)
{
  if (!cJSON_IsObject(entry)) return NULL;
  cJSON *part = cJSON_GetObjectItemCaseSensitive(entry, period);
  if (!cJSON_IsObject(part)) return NULL;
  return nmc_condition(cJSON_GetObjectItemCaseSensitive(part, "weather"), capacity);
}

// 只借用预报的天气现象，温度、湿度和风仍取实测值。完整校验后再替换旧快照。
static int parse_weather_nmc(cJSON *root, const struct tm *local, struct weather_t *result)
{
  cJSON *data, *real, *weather, *wind, *predict, *detail;
  struct weather_t candidate = {0};
  const char *publish, *info, *power;
  double code, temperature, humidity, degree, speed;
  if (!cJSON_IsObject(root) || !local || !result) return 2;
  data = cJSON_GetObjectItemCaseSensitive(root, "data");
  real = cJSON_IsObject(data) ? cJSON_GetObjectItemCaseSensitive(data, "real") : NULL;
  weather = cJSON_IsObject(real) ? cJSON_GetObjectItemCaseSensitive(real, "weather") : NULL;
  wind = cJSON_IsObject(real) ? cJSON_GetObjectItemCaseSensitive(real, "wind") : NULL;
  predict = cJSON_IsObject(data) ? cJSON_GetObjectItemCaseSensitive(data, "predict") : NULL;
  detail = cJSON_IsObject(predict) ? cJSON_GetObjectItemCaseSensitive(predict, "detail") : NULL;
  if (!cJSON_IsObject(data) || !cJSON_IsObject(real) || !cJSON_IsObject(weather) || !cJSON_IsObject(wind) ||
      !cJSON_IsObject(predict) || !cJSON_IsArray(detail) || cJSON_GetArraySize(detail) < 5 ||
      !weather_string(root, "msg", 256) ||
      weather_number(root, "code", 0.0, 0.0, &code) || floor(code) != code ||
      weather_number(weather, "temperature", -100.0, 100.0, &temperature) ||
      weather_number(weather, "humidity", 0.0, 100.0, &humidity) || floor(humidity) != humidity ||
      weather_number(wind, "degree", 0.0, 360.0, &degree) || floor(degree) != degree ||
      weather_number(wind, "speed", 0.0, 200.0, &speed)) return 2;
  publish = weather_string(real, "publish_time", sizeof(candidate.publish_time));
  info = nmc_condition(weather, sizeof(candidate.info));
  power = weather_string(wind, "power", sizeof(candidate.wind_power));
  if (!publish || !power) return 2;

  // 午夜前后的数据可能还带有昨天的条目。按设备本地日期找今天，不把明天当成实况。
  char date[11];
  if (!strftime(date, sizeof(date), "%Y-%m-%d", local)) return 2;
  cJSON *entry;
  cJSON_ArrayForEach(entry, detail) {
    const char *forecast_date = cJSON_IsObject(entry) ? weather_string(entry, "date", sizeof(date)) : NULL;
    if (forecast_date && strcmp(forecast_date, date) == 0) break;
  }
  if (!entry) return 2;
  if (!info) {
    bool night = hour_in_window(local->tm_hour, g_night_start_hour, g_night_end_hour);
    info = nmc_period(entry, night ? "night" : "day", sizeof(candidate.info));
    if (!info) return 2;
    log_info("weather provider=nmc: current condition unavailable, using today's %s forecast", night ? "night" : "day");
  }
  struct tm expected = *local;
  expected.tm_hour = 12;
  for (int i = 0; i < LEN(candidate.forecast); i++) {
    entry = entry->next;
    if (!cJSON_IsObject(entry)) return 2;
    expected.tm_mday++;
    expected.tm_isdst = -1;
    const char *forecast_date = weather_string(entry, "date", sizeof(date));
    if (!forecast_date || mktime(&expected) == (time_t)-1 ||
        !strftime(date, sizeof(date), "%Y-%m-%d", &expected) || strcmp(forecast_date, date) != 0) return 2;
    const char *description = nmc_period(entry, "day", sizeof(candidate.forecast[i]));
    if (!description) description = nmc_period(entry, "night", sizeof(candidate.forecast[i]));
    if (!description) return 2;
    snprintf(candidate.forecast[i], sizeof(candidate.forecast[i]), "%s", description);
  }
  candidate.temperature = temperature;
  candidate.humidity = (int)humidity;
  candidate.wind_degree = (int)degree;
  candidate.wind_speed = speed;
  snprintf(candidate.publish_time, sizeof(candidate.publish_time), "%s", publish);
  snprintf(candidate.info, sizeof(candidate.info), "%s", info);
  snprintf(candidate.wind_power, sizeof(candidate.wind_power), "%s", power);
  candidate.fetched_ms = monotonic_ms();
  *result = candidate;
  return 0;
}

/// @brief 从配置的国家气象中心接口获取天气；作为 Open-Meteo 自动回退
static int fetch_weather_nmc(struct weather_t *result, int64_t started_ms)
{
  cJSON *root = NULL;
  const char *user_agent = g_weather_user_agent + 11;
  while (*user_agent == ' ' || *user_agent == '\t') user_agent++;
  if (!result || weather_http_json("nmc", g_weather_url, user_agent, started_ms, &root)) return 2;
  timer_tick();
  int rc = parse_weather_nmc(root, timer_localtime(), result);
  cJSON_Delete(root);
  if (rc != 0) {
    log_warn("weather provider=nmc: invalid or incomplete weather snapshot; keeping previous data");
    return rc;
  }
  log_info("weather provider=nmc: fallback success temperature=%.1f humidity=%d wind=%.1f m/s",
           result->temperature, result->humidity, result->wind_speed);
  return 0;
}

static int fetch_weather_in_child(struct weather_t *result)
{
  // 不保留共享状态的可写映射，也不访问继承的 LED 资源或执行 LED cleanup。
  int64_t started_ms = monotonic_ms();
  if (unmap_shared_state() != 0 || started_ms < 0) return -1;
  if (!g_running || curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) return -1;
  int rc = fetch_weather_open_meteo(result, started_ms);
  // 备用站只用于默认地点，未配置地址或已选择其他区划时跳过。
  if (rc != 0 && g_running && !g_weather_place && g_weather_url[0]) {
    log_warn("weather provider=open-meteo: falling back to configured NMC provider");
    rc = fetch_weather_nmc(result, started_ms);
  }
  curl_global_cleanup();
  return rc;
}

/// @brief 根据风向角度计算风向
/// @param degree 风向：用角度表示风向
void calculate_wind_direction(int degree)
{
  // 沿用原有角度区间。标签表示风的来向，动画向下风方向移动。
  static const struct {
    int end;
    const char *name;
    const ws2811_led_t (*frames)[64];
  } sectors[] = {
    { 15, "N",  PANEL_WIND_N},
    { 75, "NE", PANEL_WIND_NE},
    {105, "E",  PANEL_WIND_E},
    {165, "SE", PANEL_WIND_SE},
    {195, "S",  PANEL_WIND_S},
    {255, "SW", PANEL_WIND_SW},
    {285, "W",  PANEL_WIND_W},
    {345, "NW", PANEL_WIND_NW},
    {360, "N",  PANEL_WIND_N},
  };
  degree %= 360;
  for (int i = 0; i < LEN(sectors); i++) {
    if (degree < sectors[i].end) {
      g_wind_direction_icon = sectors[i].frames;
      snprintf(g_wind_direction, sizeof(g_wind_direction), "%s", sectors[i].name);
      return;
    }
  }
}

// 同一份天气数据会轮播多次，缺少图标时每份快照只告警一次。
static void warn_missing_weather_icon(void)
{
  static int64_t warned_ms = -1;
  if (warned_ms == g_weather.fetched_ms) return;
  warned_ms = g_weather.fetched_ms;
  log_warn("weather: unknown description in current conditions or forecast; using fallback icon");
}

// 8×8 动画与 32×8 背景分别选取。帧数取自数组，避免换图后越界。
static weather_icon_t match_weather_icon(const char *info, bool night)
{
#define WEATHER_ART(animation, background) \
  ((weather_icon_t){ .frames = (animation), .count = LEN(animation), .fullscreen = (background) })

  if (!info) return (weather_icon_t){0};
  // 先匹配组合天气，避免“雷雨伴冰雹”“雨夹雪”等被普通雷雨或降雨覆盖。
  if (strstr(info, "冰雹"))
    return WEATHER_ART(WEATHER_ICON_HAIL, SCENE_STORM);
  if (strstr(info, "雷"))
    return WEATHER_ART(IMG71_7X8X8, SCENE_STORM);
  if (strstr(info, "雨夹雪") || strstr(info, "雪夹雨") || strstr(info, "雨雪"))
    return WEATHER_ART(WEATHER_ICON_SLEET, SCENE_RAIN);
  if (strstr(info, "冻雨"))
    return WEATHER_ART(WEATHER_ICON_FREEZING_RAIN, SCENE_RAIN);
  if (strstr(info, "阵雨"))
    return WEATHER_ART(WEATHER_ICON_SHOWERS, SCENE_RAIN);
  if (strstr(info, "暴雨") || strstr(info, "大雨"))
    return WEATHER_ART(WEATHER_ICON_HEAVY_RAIN, SCENE_RAIN);
  if (strstr(info, "中雨"))
    return WEATHER_ART(WEATHER_ICON_MODERATE_RAIN, SCENE_RAIN);
  if (strstr(info, "雨"))
    return WEATHER_ART(WEATHER_ICON_LIGHT_RAIN, SCENE_RAIN);
  if (strstr(info, "大雪") || strstr(info, "暴雪") || strstr(info, "大阵雪") || strstr(info, "强阵雪"))
    return WEATHER_ART(WEATHER_ICON_HEAVY_SNOW, SCENE_SNOW);
  if (strstr(info, "雪"))
    return WEATHER_ART(WEATHER_ICON_LIGHT_SNOW, SCENE_SNOW);
  if (strstr(info, "晴")) {
    if (night) return WEATHER_ART(WEATHER_ICON_CLEAR_NIGHT, SCENE_NIGHT);
    return WEATHER_ART(WEATHER_ICON_SUNNY, SCENE_SUNNY);
  }
  if (strstr(info, "阴"))
    return WEATHER_ART(IMG563_7X8X8, night ? SCENE_CLOUDY_NIGHT : SCENE_CLOUDY);
  if (strstr(info, "云")) {
    if (night) return WEATHER_ART(WEATHER_ICON_PARTLY_CLOUDY_NIGHT, SCENE_CLOUDY_NIGHT);
    return WEATHER_ART(IMG552_7X8X8, SCENE_CLOUDY);
  }
  if (strstr(info, "霾"))
    return WEATHER_ART(WEATHER_ICON_HAZE, SCENE_MIST);
  if (strstr(info, "雾"))
    return WEATHER_ART(WEATHER_ICON_FOG, SCENE_MIST);
  if (strstr(info, "尘") || strstr(info, "沙"))
    return WEATHER_ART(WEATHER_ICON_DUST, SCENE_WIND);
  if (strstr(info, "风"))
    return WEATHER_ART(WEATHER_ICON_WIND, SCENE_WIND);

  return (weather_icon_t){0};
#undef WEATHER_ART
}

static weather_icon_t select_weather_icon(const char *info, bool night)
{
  weather_icon_t icon = match_weather_icon(info, night);
  if (icon.frames) return icon;
  warn_missing_weather_icon();
  return (weather_icon_t){ .frames = WEATHER_ICON_UNKNOWN, .count = LEN(WEATHER_ICON_UNKNOWN),
                           .fullscreen = SCENE_UNKNOWN };
}

/* 运行时与停屏时共用同一个检查点，不按轮播长度延迟配置/关屏。 */
static void render_checkpoint(void)
{
  if (!g_running) return;
  int64_t now = monotonic_ms();
  if (now < 0) { g_renderer_failed = 1; g_running = 0; return; }
  if (now < g_render_check_ms) return;
  g_render_check_ms = now + RENDER_CHECK_MS;
  pull_config_from_mmap();
  // 同地点正常刷新仍播完当前快照，换地点或本快照过期时退出当前页。
  if (g_weather_display_ms >= 0 && !weather_is_fresh(now, g_weather_display_ms))
    g_weather_interrupted = true;
  timer_tick();
  struct tm *local = timer_localtime();
  int on = local && hour_in_window(local->tm_hour, g_start_hour, g_stop_hour);
  if (!on && g_display_on) {
    // 停屏时让未完成的请求走非阻塞取消和回收流程，保留上一次完整天气。
    if (g_weather_worker.pid > 0) weather_worker_invalidate(&g_weather_worker);
    clear();
    render_frame();
  }
  g_display_on = on;
  if (weather_worker_poll(&g_weather_worker, now, on && g_running, fetch_weather_in_child, &g_weather) < 0)
    log_warn("weather: refresh failed; retaining last complete snapshot until expiry");
  if (state_lock() == 0) {
    g_state->renderer_checkpoint_ms = now;
    state_unlock();
  }
}
///////////////////// WEATHER END /////////////////////
///////////////////// WEBSERVER START /////////////////////
static void html_write_escaped(FILE *out, const char *value)
{
  const unsigned char *p = (const unsigned char *)(value ? value : "");
  for (; *p; p++) {
    switch (*p) {
      case '&': fputs("&amp;", out); break;
      case '<': fputs("&lt;", out); break;
      case '>': fputs("&gt;", out); break;
      case '"': fputs("&quot;", out); break;
      case '\'': fputs("&#39;", out); break;
      default: fputc(*p, out); break;
    }
  }
}

// 只解析、打开一次。长度、缓存标记和实际发送的数据都取自同一个文件描述符。
static int open_public_file(const char *resource, struct stat *info)
{
  char requested[PATH_MAX], public_root[PATH_MAX], resolved[PATH_MAX];
  if (!resource || strstr(resource, "..")) return -1;
  int length = snprintf(requested, sizeof(requested), "%s%s", PUBLIC_DIR, resource);
  if (length < 0 || (size_t)length >= sizeof(requested)) return -1;
  if (!realpath(PUBLIC_DIR, public_root) || !realpath(requested, resolved)) return -1;
  size_t root_len = strlen(public_root);
  if (strncmp(resolved, public_root, root_len) != 0 || resolved[root_len] != '/') return -1;
  int fd = open(resolved, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
  if (fd < 0) return -1;
  if (fstat(fd, info) != 0 || !S_ISREG(info->st_mode) || info->st_size < 0) {
    close(fd);
    return -1;
  }
  return fd;
}

static const char *public_content_type(const char *resource)
{
  const char *extension = strrchr(resource, '.');
  if (!extension) return "application/octet-stream";
  if (!strcasecmp(extension, ".html")) return "text/html; charset=utf-8";
  if (!strcasecmp(extension, ".tsv")) return "text/tab-separated-values; charset=utf-8";
  if (!strcasecmp(extension, ".css")) return "text/css; charset=utf-8";
  if (!strcasecmp(extension, ".js")) return "text/javascript; charset=utf-8";
  if (!strcasecmp(extension, ".png")) return "image/png";
  if (!strcasecmp(extension, ".ico")) return "image/x-icon";
  if (!strcasecmp(extension, ".xml")) return "application/xml";
  if (!strcasecmp(extension, ".webmanifest")) return "application/manifest+json";
  if (!strcasecmp(extension, ".txt") || !strcasecmp(extension, ".md")) return "text/plain; charset=utf-8";
  return "application/octet-stream";
}

// 仅限普通静态文件。读写进度不会重置 30 秒总期限，发送长度不得超过响应头声明值。
static void send_file_body(int file, off_t remaining)
{
  char buf[CHUNK_SIZE];
  int fd = fileno(g_client_fp);
  int64_t start = monotonic_ms();
  if (fd < 0 || start < 0 || fflush(g_client_fp) != 0) return;
  while (remaining > 0) {
    size_t chunk = remaining < (off_t)sizeof(buf) ? (size_t)remaining : sizeof(buf);
    ssize_t count = read(file, buf, chunk);
    if (count < 0 && errno == EINTR) continue;
    if (count <= 0) return;
    for (size_t sent = 0; sent < (size_t)count;) {
      int64_t now = monotonic_ms(), left = start + 30000 - now;
      if (now < 0 || left <= 0) return;
      struct pollfd pfd = { .fd = fd, .events = POLLOUT };
      int ready = poll(&pfd, 1, (int)left);
      if (ready < 0 && errno == EINTR) continue;
      if (ready <= 0 || (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))) return;
      ssize_t n = send(fd, buf + sent, (size_t)count - sent, MSG_DONTWAIT | MSG_NOSIGNAL);
      if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
      if (n <= 0) return;
      sent += (size_t)n;
    }
    remaining -= count;
  }
}

// 一旦发出响应头，即使客户端断线也不能再追加另一份 HTTP 响应。
static bool serve_public_file(const char *resource, bool not_found)
{
  struct stat info;
  int file = open_public_file(resource, &info);
  if (file < 0) return false;

  if (not_found) {
    fputs(RESPONSE_PROTOCOL " 404 Not Found\r\nCache-Control: no-store\r\n", g_client_fp);
  } else {
    // 弱标记用于浏览器复核本地副本，兼顾原子替换和同秒内的原地修改。
    char tag[128];
    snprintf(tag, sizeof(tag), "W/\"%jx-%jx-%jx-%jx-%jx-%jx\"",
             (uintmax_t)info.st_ino, (uintmax_t)info.st_size,
             (uintmax_t)info.st_mtim.tv_sec, (uintmax_t)info.st_mtim.tv_nsec,
             (uintmax_t)info.st_ctim.tv_sec, (uintmax_t)info.st_ctim.tv_nsec);
    const char *validator = request_header("If-None-Match");
    bool cached = validator && (!strcmp(validator, tag) || !strcmp(validator, tag + 2) ||
                                !strcmp(validator, "*"));
    fprintf(g_client_fp, RESPONSE_PROTOCOL " %s\r\nETag: %s\r\nCache-Control: no-cache\r\n",
            cached ? "304 Not Modified" : "200 OK", tag);
    if (cached) {
      fputs("Connection: close\r\n\r\n", g_client_fp);
      close(file);
      return true;
    }
  }
  fprintf(g_client_fp, "Content-Type: %s\r\nContent-Length: %jd\r\nConnection: close\r\n\r\n",
          public_content_type(resource), (intmax_t)info.st_size);
  send_file_body(file, info.st_size);
  close(file);
  return true;
}

// 每个 uint32_t 至多 10 位及一个分隔符，另留字段名、时间戳和结尾空间。
#define SCREEN_JSON_SIZE (11 * LED_COUNT + 64)
#define SSE_IDLE_CHECK_MS 500
#define SSE_MIN_FRAME_MS 100
#define SSE_HEARTBEAT_MS 10000

static int format_screen_json(char *buffer, size_t capacity, const ws2811_led_t *leds, bool timestamp)
{
  static const char prefix[] = "{\"ledstring\":[";
  size_t used = sizeof(prefix) - 1;
  if (capacity <= used) return -1;
  memcpy(buffer, prefix, used);
  // 像素都是无符号整数，避免每帧调用 256 次 printf 格式解析。
  for (int i = 0; i < LED_COUNT; i++) {
    uint32_t value = leds[i];
    char digits[10];
    size_t pos = sizeof(digits);
    do {
      digits[--pos] = (char)('0' + value % 10);
      value /= 10;
    } while (value);
    size_t length = sizeof(digits) - pos;
    if (capacity - used < length + 2) return -1; // 分隔符和结尾
    memcpy(buffer + used, digits + pos, length);
    used += length;
    buffer[used++] = i == LED_COUNT - 1 ? ']' : ',';
  }
  int n;
  if (timestamp)
    n = snprintf(buffer + used, capacity - used, ",\"timestamp\":%jd}", (intmax_t)time(NULL));
  else
    n = snprintf(buffer + used, capacity - used, "}");
  return n < 0 || (size_t)n >= capacity - used ? -1 : 0;
}

// 版本号若已变化，FUTEX_WAIT 会立即返回 EAGAIN，避免复制后、睡眠前丢失通知。
// 静态画面最长等 500 ms 检查断线。内核不支持等待时退回原有的 poll 定时检查。
static bool wait_for_screen(struct pollfd *client, uint32_t revision, int64_t sent_ms)
{
  const struct timespec timeout = { .tv_nsec = SSE_IDLE_CHECK_MS * 1000000L };
  int rc = syscall(SYS_futex, &g_state->screen_revision, FUTEX_WAIT, revision, &timeout, NULL, 0);
  int wait_ms = 0;
  if (rc < 0 && errno != EAGAIN && errno != EINTR && errno != ETIMEDOUT) {
    wait_ms = SSE_IDLE_CHECK_MS;
  } else if (sent_ms >= 0) {
    int64_t now = monotonic_ms();
    if (now < 0) return false;
    int64_t left = sent_ms + SSE_MIN_FRAME_MS - now;
    if (left > 0) wait_ms = (int)left; // 快速过渡只发送最新帧，限制每连接的带宽
  }
  rc = poll(client, 1, wait_ms);
  return rc == 0 || (rc < 0 && errno == EINTR);
}

static void stream_screen(void)
{
  struct pollfd client = { .fd = fileno(g_client_fp), .events = POLLRDHUP };
  ws2811_led_t leds[LED_COUNT];
  char json[SCREEN_JSON_SIZE];
  bool first = true;
  int64_t heartbeat_due = 0;
  if (client.fd < 0 || fflush(g_client_fp) != 0 || ferror(g_client_fp)) return;

  while (g_running && http_server_running()) {
    if (state_lock() != 0) break;
    uint32_t revision = g_state->screen_revision;
    bool changed = first || memcmp(leds, g_state->leds, sizeof(leds)) != 0;
    if (changed) memcpy(leds, g_state->leds, sizeof(leds));
    state_unlock();

    int64_t now = monotonic_ms();
    if (now < 0) break;
    if (changed || now >= heartbeat_due) {
      if (changed) {
        if (format_screen_json(json, sizeof(json), leds, true) != 0) break;
        if (fprintf(g_client_fp, "event: screen_update\ndata: %s\n\n", json) < 0) break;
        first = false;
      } else if (fputs(": heartbeat\n\n", g_client_fp) == EOF) {
        break;
      }
      if (fflush(g_client_fp) != 0 || ferror(g_client_fp)) break;
      heartbeat_due = now + SSE_HEARTBEAT_MS;
    }

    if (!wait_for_screen(&client, revision, changed ? now : -1)) break;
  }
}

/// @brief WEB 请求路由函数
void route()
{
  ROUTE_START()

  GET("/")
  {
    if (!serve_public_file(INDEX_HTML, false)) {
      const char *user_agent = request_header("User-Agent");
      fputs(RESPONSE_PROTOCOL " 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\n"
            "Cache-Control: no-store\r\nConnection: close\r\n\r\n", g_client_fp);
      fprintf(g_client_fp, "Hello! You are using %s\n\n", user_agent ? user_agent : "unknown client");
    }
  }

  GET("/headers")
  {
    HTTP_200;
    fprintf(g_client_fp, "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>Test</title></head><body>");
    fprintf(g_client_fp, "<h1>List of request headers</h1>");
    fprintf(g_client_fp, "<h2>中文测试:</h2>");
    fprintf(g_client_fp, "<ul>");
    header_t *h = request_headers();

    while (h->name)
    {
      fputs("<li><em>", g_client_fp);
      html_write_escaped(g_client_fp, h->name);
      fputs(": </em>", g_client_fp);
      html_write_escaped(g_client_fp, h->value);
      fputs("</li>", g_client_fp);
      h++;
    }
    fprintf(g_client_fp, "</ul>");
    fprintf(g_client_fp, "</body></html>");
  }

  GET("/api/health")
  {
    int renderer_ready = 0;
    int config_valid = 0;
    if (reconcile_config_if_needed() == 0 && state_lock() == 0) {
      int64_t now = monotonic_ms();
      int64_t last = g_state->renderer_checkpoint_ms;
      renderer_ready = g_state->renderer_ready && last > 0 && now >= last && now - last <= RENDER_STALE_MS;
      config_valid = g_state->startup_config_valid && g_state->config_len > 0 && g_state->config_len < CONFIG_SIZE;
      state_unlock();
    }
    fprintf(g_client_fp, "%s %s\r\nContent-Type: application/json\r\nConnection: close\r\n\r\n",
            RESPONSE_PROTOCOL, renderer_ready && config_valid ? "200 OK" : "503 Service Unavailable");
    fprintf(g_client_fp, "{\"ready\":%s,\"renderer_ready\":%s,\"config_valid\":%s,\"version\":\"%d.%d.%d\"}",
            renderer_ready && config_valid ? "true" : "false",
            renderer_ready ? "true" : "false", config_valid ? "true" : "false",
            VERSION_MAJOR, VERSION_MINOR, VERSION_MICRO);
  }

  GET("/api/config")
  {
    char body[CONFIG_SIZE];
    size_t body_len = 0;
    if (reconcile_config_if_needed() == 0 && state_lock() == 0) {
      size_t len = g_state->config_len;
      // 发布时已验证固定外层结构。锁内只复制对象，不在持锁时写连接。
      if (len >= CONFIG_PREFIX_LEN + 3 && len < CONFIG_SIZE) {
        body_len = len - CONFIG_PREFIX_LEN - 1;
        memcpy(body, g_state->config + CONFIG_PREFIX_LEN, body_len);
      }
      state_unlock();
    }
    fprintf(g_client_fp, "%s %s\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n",
            RESPONSE_PROTOCOL, body_len ? "200 OK" : "503 Service Unavailable");
    if (body_len) fwrite(body, 1, body_len, g_client_fp);
    else fputs("{\"result\":\"failed\",\"reason\":\"Configuration unavailable\"}", g_client_fp);
  }

  GET("/api/screen")
  {
    ws2811_led_t leds[LED_COUNT];
    char json[SCREEN_JSON_SIZE];
    if (state_lock() != 0) {
      fprintf(g_client_fp, "%s 503 Service Unavailable\r\nConnection: close\r\n\r\n", RESPONSE_PROTOCOL);
      return;
    }
    memcpy(leds, g_state->leds, sizeof(leds));
    state_unlock();
    if (format_screen_json(json, sizeof(json), leds, false) != 0) {
      HTTP_500;
      return;
    }
    fprintf(g_client_fp, "%s 200 OK\r\nContent-Type: application/json\r\n"
            "Cache-Control: no-store\r\nConnection: close\r\n\r\n%s", RESPONSE_PROTOCOL, json);
  }

  GET("/api/screen_sse")
  {
    if (!http_sse_acquire()) {
      fprintf(g_client_fp, "%s 503 Service Unavailable\r\nConnection: close\r\n\r\nSSE client limit reached", RESPONSE_PROTOCOL);
      return;
    }
    fprintf(g_client_fp, "%s 200 OK\r\nContent-Type: text/event-stream\r\n"
            "Cache-Control: no-cache\r\nConnection: keep-alive\r\n"
            "Access-Control-Allow-Origin: *\r\n\r\n", RESPONSE_PROTOCOL);
    log_info("SSE client connected for /api/screen_sse");
    stream_screen();
    http_sse_release();
    log_info("SSE connection closed for /api/screen_sse");
  }

  /** 一定要放在所有 GET 方法的最后执行 */
  GET(uri)
  {
    if (!serve_public_file(uri, false) && !serve_public_file(NOT_FOUND_HTML, true)) {
      HTTP_404;
    }
  }


  /******************* POST 放在 GET 后面 **********************/
  POST("/api/config")
  {
    const char *status = "400 Bad Request";
    const char *result_text = "failed";
    char reason[160] = "Configuration body is empty or invalid";
    app_config_t parsed;
    if (payload_size > 0 && payload_size < (int)CONFIG_SIZE &&
        strnlen(payload, CONFIG_SIZE) == (size_t)payload_size &&
        parse_config_json(payload, (size_t)payload_size, &parsed, reason, sizeof(reason)) == 0)
    {
      if (commit_config(&parsed) == 0) {
        status = "201 Created";
        result_text = "success";
      } else {
        status = "500 Internal Server Error";
        snprintf(reason, sizeof(reason), "%s", "Failed to persist configuration");
      }
    }
    // reason 只来自本程序的固定诊断文字，不包含请求中的字符串。
    fprintf(g_client_fp, "%s %s\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n",
            RESPONSE_PROTOCOL, status);
    if (strcmp(result_text, "success") == 0) fputs("{\"result\":\"success\"}", g_client_fp);
    else fprintf(g_client_fp, "{\"result\":\"failed\",\"reason\":\"%s\"}", reason);
  }

  POST("/api/screen")
  {
    HTTP_201;
    if (payload_size <= 0) {
      fputs("{\"result\":\"failed\"}", g_client_fp);
    } else {
      // respond 已为正文追加结束符。只接受一个完整 JSON，回复无需再创建对象树。
      size_t length = (size_t)payload_size;
      const char *end = NULL;
      cJSON *root = NULL;
      if (payload && !memchr(payload, '\0', length))
        root = cJSON_ParseWithLengthOpts(payload, length + 1, &end, 1);
      bool valid = root && end == payload + length;
      cJSON_Delete(root);
      fputs(valid ? "{\"result\":\"success\"}" : "{\"reason\":\"Bad JSON\",\"result\":\"failed\"}",
            g_client_fp);
    }
  }

  ROUTE_END()
}
///////////////////// WEBSERVER END /////////////////////

int pitrix_serve(void)
{
  g_ticker = 0;
  int pi_temp_counter = 0; // 树莓派温度更新计数器
  if (init() != WS2811_SUCCESS) return 1;
  clear();
  render_frame();  // 第一帧始终为黑；停屏时不播放启动图
  render_checkpoint();
  if (g_running && g_display_on) play_fullscreen(SCENE_BOOT, false);
  if (!g_running) goto done;
  if (state_lock() != 0) { g_renderer_failed = 1; goto done; }
  g_state->renderer_ready = 1;
  state_unlock();
  while (g_running)
  {
    render_checkpoint();
    if (!g_display_on) { sleep_until_ms(g_render_check_ms); continue; }
    g_ticker++;
    set_brightness(g_brightness);
    run_clock_app();
    if (!g_running || !g_display_on) continue;
    run_weather_app();
    if (!g_running || !g_display_on) continue;

    // 开关启用时每 10 次循环显示一次树莓派 CPU 温度。
    if (g_enable_pi_temp_app != 0) {
      pi_temp_counter++;
      if (pi_temp_counter >= 10) {
        run_pi_stat_app();
        pi_temp_counter = 0;
      }
    } else {
      pi_temp_counter = 0;
    }

    if (g_running && g_display_on && g_enable_bme_app != 0)
      run_bme_app();
  }
done:
  weather_worker_stop(&g_weather_worker);
  if (state_lock() == 0) {
    g_state->renderer_ready = 0;
    state_unlock();
  }
  close_led_matrix();
  return g_renderer_failed ? 1 : 0;
}

static int supervise(int c, char **v, int (*render)(void), void (*serve)(const char *))
{
  const char *port = c == 1 ? "8000" : v[1];
  sigset_t startup_mask, previous_mask;
  int status = 0, exit_code = 1, drained = 0;
  pid_t exited;

  log_set_level(LOG_INFO);
  sigemptyset(&startup_mask);
  sigaddset(&startup_mask, SIGINT);
  sigaddset(&startup_mask, SIGTERM);
  sigaddset(&startup_mask, SIGCHLD);
  if (sigprocmask(SIG_BLOCK, &startup_mask, &previous_mask) != 0) return 1;
  setup_handlers();
  int init_rc = init_shared_state();
  if (init_rc != 0) {
    log_fatal("shared state initialization failed: %s", strerror(init_rc));
    sigprocmask(SIG_SETMASK, &previous_mask, NULL);
    return 1;
  }
  if (prctl(PR_SET_CHILD_SUBREAPER, 1) != 0) {
    log_fatal("failed to become child subreaper: %s", strerror(errno));
    pthread_mutex_destroy(&g_state->config_commit_mutex);
    pthread_mutex_destroy(&g_state->mutex);
    unmap_shared_state();
    sigprocmask(SIG_SETMASK, &previous_mask, NULL);
    return 1;
  }
  init_config();

  g_renderer_pid = fork();
  if (g_renderer_pid == 0) {
    int rc;
    g_renderer_pid = g_http_pid = g_http_pgid = -1;
    g_running = 1; g_signal_received = 0;
    sigprocmask(SIG_SETMASK, &previous_mask, NULL);
    log_info("Serving pitrix...");
    rc = render();
    if (unmap_shared_state() != 0) rc = 1;
    _exit(rc ? 1 : 0);
  }
  if (g_renderer_pid < 0) goto shutdown;

  g_http_pid = fork();
  if (g_http_pid == 0) {
    setpgid(0, 0);
    g_renderer_pid = g_http_pid = g_http_pgid = -1;
    g_running = 1; g_signal_received = 0;
    log_info("Serving httpd at port: %s...", port);
    serve(port);
    unmap_shared_state();
    _exit(1);
  }
  if (g_http_pid < 0) goto shutdown;
  (void)setpgid(g_http_pid, g_http_pid);
  g_http_pgid = g_http_pid;
  // 父进程同步消费受管信号，避免在检查退出标志和阻塞等子进程之间丢失唤醒。
  for (;;) {
    int signo = sigwaitinfo(&startup_mask, NULL);
    if (signo < 0 && errno == EINTR) continue;
    if (signo < 0) break;
    if (signo == SIGTERM || signo == SIGINT) { exit_code = 0; break; }
    while ((exited = waitpid(-1, &status, WNOHANG)) > 0) {
      if (exited == g_renderer_pid) { g_renderer_pid = -1; goto shutdown; }
      if (exited == g_http_pid) { g_http_pid = -1; goto shutdown; }
    }
  }

shutdown:
  sigprocmask(SIG_SETMASK, &previous_mask, NULL);
  if (g_renderer_pid > 0) kill(g_renderer_pid, SIGTERM);
  if (g_http_pgid > 0) kill(-g_http_pgid, SIGTERM);
  // 给予清屏和资源回收的机会；一个停滞的子系统不能无限阻止自动重启。
  for (int tick = 0; tick < 200; tick++) {
    while ((exited = waitpid(-1, &status, WNOHANG)) > 0) {
      if (exited == g_renderer_pid) g_renderer_pid = -1;
      if (exited == g_http_pid) g_http_pid = -1;
    }
    if (exited < 0 && errno == ECHILD) { drained = 1; break; }
    if (tick == 159) {
      log_warn("Shutdown grace period expired; terminating remaining PiTrix children");
      if (g_renderer_pid > 0) kill(g_renderer_pid, SIGKILL);
      if (g_http_pgid > 0) kill(-g_http_pgid, SIGKILL);
    }
    struct timespec pause = { .tv_sec = 0, .tv_nsec = 50000000 };
    nanosleep(&pause, NULL);
  }
  if (g_signal_received) exit_code = 0;
  if (drained) {
    pthread_mutex_destroy(&g_state->config_commit_mutex);
    pthread_mutex_destroy(&g_state->mutex);
  } else {
    log_error("Children did not exit before supervisor deadline");
  }
  if (unmap_shared_state() != 0) return 1;
  return exit_code;
}

int main(int c, char **v)
{
  if (load_weather_places(PUBLIC_DIR "weather-places.tsv") != 0)
    log_warn("Weather place catalogue unavailable; only the default point can be selected");
  return supervise(c, v, pitrix_serve, serve_forever);
}
