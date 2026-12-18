#!/usr/bin/env bash
set -Eeuo pipefail
src_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
tmp_dir=$(mktemp -d)
trap 'rm -rf -- "$tmp_dir"' EXIT
flags=(-std=gnu11 -Wall -Wextra -Werror -I "$src_dir")
if [[ $(uname -s) == Darwin ]]; then
  # 仅提供本地编译所需的 Linux 声明。测试不会调用这些 SPI 接口或 ioctl。
  mkdir -p "$tmp_dir/include/linux/spi" "$tmp_dir/include/sys"
  printf '%s\n' '#include <sys/ioctl.h>' > "$tmp_dir/include/linux/ioctl.h"
  printf '%s\n' '#include <stdint.h>' > "$tmp_dir/include/linux/types.h"
  printf '%s\n' '#include <sys/types.h>' > "$tmp_dir/include/sys/sysmacros.h"
  printf '%s\n' 'struct spi_ioc_transfer { uint64_t tx_buf, rx_buf; uint32_t len; };' \
    '#define SPI_IOC_WR_MODE 1' '#define SPI_IOC_RD_MODE 2' \
    '#define SPI_IOC_WR_BITS_PER_WORD 3' '#define SPI_IOC_RD_BITS_PER_WORD 4' \
    '#define SPI_IOC_WR_MAX_SPEED_HZ 5' '#define SPI_IOC_RD_MAX_SPEED_HZ 6' \
    '#define SPI_IOC_MESSAGE(n) (7 + (n))' > "$tmp_dir/include/linux/spi/spidev.h"
  flags+=(-I "$tmp_dir/include")
fi
cc "${flags[@]}" "$src_dir/tests/httpd_wait.c" -o "$tmp_dir/httpd_wait"
cc "${flags[@]}" "$src_dir/tests/mailbox_reply.c" -o "$tmp_dir/mailbox_reply"
cc "${flags[@]}" "$src_dir/tests/ws2811_lock.c" "$src_dir/ws2811.c" \
  "$src_dir/dma.c" "$src_dir/pwm.c" "$src_dir/pcm.c" -lm -o "$tmp_dir/ws2811_lock"
"$tmp_dir/httpd_wait"
"$tmp_dir/mailbox_reply"
"$tmp_dir/ws2811_lock"
bash "$src_dir/tests/release_atomic.sh"
