/* 替换 ioctl；不会打开设备或执行固件代码。 */
#include <assert.h>
#include <stdint.h>
#include <sys/ioctl.h>
static int reply(int fd, unsigned long request, void *buffer);
#define ioctl reply
#include "../mailbox.c"
#undef ioctl

static int mode;
static uint32_t result;
static int reply(int fd, unsigned long request, void *buffer)
{
    uint32_t *p = buffer;
    assert(fd == 42 && request == IOCTL_MBOX_PROPERTY);
    if (mode == 1) { errno = EIO; return -1; }
    if (mode == 2) return 0;  /* 内核返回成功，但保留了原请求。 */
    p[1] = UINT32_C(0x80000000);
    p[4] = UINT32_C(0x80000004);
    p[5] = result;
    switch (mode) {
    case 3: p[0] -= 4; break;
    case 4: p[1]++; break;
    case 5: p[2]++; break;
    case 6: p[3] += 4; break;
    case 7: p[4] = 4; break;
    case 8: p[4]--; break;
    case 9: p[4]++; break;
    case 10: p[p[0] / sizeof(*p) - 1] = 1; break;
    }
    return 0;
}

int main(void)
{
    result = 123;
    assert(mem_alloc(42, 4096, 4096, 4) == result);
    result = UINT32_C(0xc0100000);
    assert(mem_lock(42, 123) == result);
    result = 0;
    assert(mem_lock(42, 123) == 0 && mem_free(42, 123) == 0 && mem_unlock(42, 123) == 0);
    result = 123;
    for (mode = 1; mode <= 10; mode++) assert(mem_lock(42, 123) == 0);
    mode = 2;
    assert(mem_alloc(42, 4096, 4096, 4) == 0);
    assert(mem_free(42, 123) == UINT32_MAX && mem_unlock(42, 123) == UINT32_MAX);
    puts("mailbox 单 tag 回复校验测试通过");
}
