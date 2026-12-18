/* 使用真实 ws2811_init/cleanup，但不接触设备、GPIO、DMA 或固件。 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../ws2811.h"

static unsigned address, calls;
static char trace[16];
static void record(char c) { assert(calls + 1 < sizeof(trace)); trace[calls++] = c; trace[calls] = 0; }
const rpi_hw_t *rpi_hw_detect(void) {
    static const rpi_hw_t hw = {.hwver = 0x10, .videocore_base = 0x40000000};
    return &hw;
}
int mbox_open(void) { record('O'); return 42; }
void mbox_close(int fd) { assert(fd == 42); record('C'); }
unsigned mem_alloc(int fd, unsigned size, unsigned align, unsigned flags) {
    assert(fd == 42 && size >= 4096 && align == 4096 && flags == 12);
    record('A'); return 12;
}
unsigned mem_lock(int fd, unsigned handle) { assert(fd == 42 && handle == 12); record('L'); return address; }
unsigned mem_unlock(int fd, unsigned handle) { assert(fd == 42 && handle == 12); record('U'); return 0; }
unsigned mem_free(int fd, unsigned handle) { assert(fd == 42 && handle == 12); record('F'); return 0; }
void *mapmem(unsigned base, unsigned size, const char *dev) {
    assert(base == (address & UINT32_C(0x3fffffff)) && size >= 4096 && strcmp(dev, "/dev/mem") == 0);
    record('M'); return NULL;  /* 有效地址止于映射边界，不触及硬件。 */
}
void *unmapmem(void *addr, unsigned size) { (void)addr; (void)size; assert(0); return NULL; }

static void check(unsigned value, ws2811_return_t expected, const char *expected_trace)
{
    ws2811_t app = {.freq = 800000, .dmanum = 5, .channel = {{.count = 256, .gpionum = 18}}};
    address = value; calls = 0;
    assert(ws2811_init(&app) == expected && !app.device);
    assert(strcmp(trace, expected_trace) == 0);
}

int main(void)
{
    check(0, WS2811_ERROR_MEM_LOCK, "OALFC");
    check(UINT32_MAX, WS2811_ERROR_MEM_LOCK, "OALFC");
    check(0xc0100001, WS2811_ERROR_MEM_LOCK, "OALUFC");
    check(0xc0000000, WS2811_ERROR_MEM_LOCK, "OALUFC");
    check(0xfffff000, WS2811_ERROR_MEM_LOCK, "OALUFC");
    check(0xc0100000, WS2811_ERROR_MMAP, "OALMUFC");
    puts("ws2811 锁地址及分阶段清理测试通过");
}
