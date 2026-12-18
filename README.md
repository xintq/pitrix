# PiTrix

PiTrix 是一个运行在 Raspberry Pi 上的 C 语言 LED 点阵项目，当前版本为 **26.12.18**。项目驱动 32×8 的 WS2812B 点阵，同时在局域网内提供 Web 管理界面、实时画面预览和配置接口。

[![PiTrix 树莓派点阵时钟演示 · PiTrix LED Matrix Clock](docs/pitrix-intro.webp)](https://raw.githubusercontent.com/xintq/pitrix/main/PiTrix-intro-web.mp4)

[下载有声版 · Download MP4 with sound](https://raw.githubusercontent.com/xintq/pitrix/main/PiTrix-intro-web.mp4) · 40 秒 · 720p

## 主要功能

- 显示时间、日期和星期；
- 按市、区县或乡镇街道查询 Open-Meteo 实况和未来四天预报。可为默认地点配置中央气象台（NMC）备用站。
- 可通过 Web UI 开关树莓派 CPU 温度 App；
- 可选显示 BME280 室内温度、湿度和气压；
- 支持开机动画、下拉和渐变等切换效果；
- 支持白天/夜间亮度和定时熄屏；
- 通过 Web UI 查看 256 个像素的实时状态；
- 通过 SSE 推送点阵画面变化；
- 通过 Web UI 在线修改并持久化配置；
- 使用 systemd 管理进程，并在异常退出后自动恢复。

## 天气数据源

在「设备设置 → 天气」逐级选择省、市、区县和乡镇街道，也可以输入地名搜索。重名时按完整区划选择。选到有坐标的一级即可点「保存设置」。直辖市直接选区县。「恢复默认地点」也需要保存。

地名查找在浏览器本地完成。设备保存区划编码，按目录中的代表点请求 Open-Meteo 网格预报。相邻街道可能落在同一网格，街道名称不意味着当地设有观测站。切换地点后，设备丢弃旧地点的快照和未完成的请求结果。自选地点只使用 Open-Meteo，防止回退到其他地区的气象站。

首次启动使用示例地点。请在设备设置中选择自己的预报地点。天气请求会携带所选地点的代表点坐标。

Open-Meteo 的风速单位为 km/h，程序会转换成现有显示所使用的 m/s；WMO 天气代码会转换为“晴、阴、多云、雾、雨、雪、雷雨”等现有图标可以识别的中文描述。

### 点阵天气图标

在「设备设置 → 天气 → 预览新旧图标」中，标为「使用中」的一侧和下方逐帧预览对应灯板当前采用的动画。页面也保留了原来的对比图和新版设计稿。

- 白天实况和四天预报的多云沿用 `IMG552_7X8X8`，阴天沿用 `IMG563_7X8X8`，雷雨和雷阵雨沿用 `IMG71_7X8X8`。三者各有 7 帧。
- 其余 17 种使用新版 8 帧图标。实况按夜间时段选择晴夜和夜间多云，四天预报使用白天图标。每帧 200 毫秒，四个位置各自循环。
- 雷雨伴冰雹优先显示冰雹，雨夹雪和冻雨各有独立图标。大雪、暴雪和强阵雪使用大雪图标，小雪、中雪和普通阵雪使用小雪图标。无法识别的天气描述显示问号。过期且刷新失败的整份预报仍跳过轮播。

天气小图标内嵌在 `public/weather-preview.html` 的 `weatherData` 中。修改设计后，在开发机运行 `bun --no-env-file --no-install tools/export-weather-icons.mjs` 生成 `weather_icons.h`，再用 SCons 构建。

备用地址 `weather_url` 默认留空。只有在使用默认地点、配置了备用地址且 Open-Meteo 请求失败时，设备才会尝试 NMC。迁移已有配置时，请确认备用站与默认地点匹配，或清空备用地址。

天气子进程收到首个数据块时才为正文分配缓冲区，容量从 4 KiB 按需增长，正文上限为 1 MiB。扩容失败时终止本次请求并释放已有缓冲区。天气子进程每 15 分钟刷新一次，失败后 60 秒再试。同一地点的旧快照最多使用 1 小时。变更地点或当前画面数据过期时，渲染进程在下一次每秒检查时结束旧天气页。同一地点正常刷新仍保持本轮数据一致。进入熄屏时段时，渲染进程会取消还在运行的天气请求，在后续检查点回收子进程和管道，保留上次有效快照。被取消的请求在下次开屏时立即重试。缺少图标时每份快照只记录一次告警。

PiTrix 启动时读取区划目录 `public/weather-places.tsv`，其中包含 38,524 个可查询地点和 37 个上级分组。找不到街道时，可选择所属区县或城市。

重建目录时，将区划数据文件作为参数传给 `tools/export-weather-places.mjs`。更新后，请核对 `weather_places.h` 中的查询点数和网页中的区划总行数，并将目录与网页和可执行文件一起部署。

## 全屏动画与设备图标

独立页面 `/icon-gallery.html` 保留 33 组动画对比，设备控制台不再显示选稿入口。标有「已采用」的版本对应当前程序。浏览器内点选和导出仅修改本机清单，设备配置和传感器开关不随之改变。

- 时钟、日期、星期一至星期日、室内温度和树莓派 CPU 温度保留原版。
- 开机和十种全屏天气场景均使用 32×8 的完整动画，每组 16 帧，每帧 200 毫秒。开机直接播放，天气首帧下拉入场，所有帧都直接使用设计的 RGB 像素，不再添加随机亮点。
- 室外湿度、室内湿度、气压和八个风向使用 8 帧动画。风名按来向标注，箭头指向风吹去的方向。启用 BME280 且采样成功后，依次显示室内温度、湿度和气压。气压显示为整数百帕（hPa）。

在开发机运行 `bun --no-env-file --no-install tools/export-gallery.mjs` 可从 `public/icon-gallery.html` 中的 `selected` 和像素数据重新生成 `gallery_icons.h`。脚本校验 33 项选择和帧格式，仅导出 22 组新版动画。SCons 将 RGB 数组编入程序，运行时不需要 Bun 或加载网页。变更选稿后请同步检查导出脚本、程序映射和 `tests/render_stream.c`，发布时一并备份并更新对比页。

## 硬件参数

当前程序默认面向以下硬件：

| 项目 | 默认值 |
|---|---|
| 设备 | Raspberry Pi 3B / 3B+（图示） |
| LED | WS2812B |
| 点阵尺寸 | 32×8，共 256 像素 |
| 布线方式 | 按列蛇形排列 |
| 数据引脚 | GPIO 18 |
| DMA 通道 | 5 |
| 颜色顺序 | GRB |
| 默认亮度 | 50（范围 0–255） |

修改 GPIO、DMA、频率、矩阵尺寸或颜色顺序前，必须先确认实际接线和 LED 型号。

### 硬件接线图

图中按树莓派 40 针排针的物理位置编号。第 12 脚（GPIO18）直连灯板 DIN。注意区分两根红线，灯板红线接第 2 脚（5 V），可选的 BME280 模块红线接第 1 脚（3.3 V）。

![树莓派 3B+ 通过 GPIO 螺丝端子转接板连接 WS2812B 点阵和可选的 BME280 传感器](docs/pitrix-wiring.png)

[矢量图（SVG）](docs/pitrix-wiring.svg) · [A4 打印版（PDF）](docs/pitrix-wiring.pdf)

> LED 点阵应使用容量充足且稳定的 5V 电源。LED 与树莓派应共地，大电流不应经树莓派主板走线供给。可使用 `vcgencmd get_throttled` 检查欠压和降频状态。

## 项目结构

| 文件/目录 | 说明 |
|---|---|
| `main.c` | 主程序、绘图、应用循环、配置、天气和 Web 路由 |
| `weather_places.h` | 在启动时建立区划索引，按编码二分查找天气查询点 |
| `httpd.c` / `httpd.h` | 有边界和超时控制的轻量 HTTP 服务器 |
| `ws2811.c` / `ws2811.h` | WS2811/WS2812 底层驱动 |
| `dma.c`、`pwm.c`、`pcm.c`、`mailbox.c` | Raspberry Pi DMA 和外设控制 |
| `log.c` / `log.h` | 日志模块 |
| `bme280.c` / `bme280.h` | BME280 相关代码 |
| `public/` | Web UI 与静态资源 |
| `SConstruct` / `SConscript` | 生产构建配置 |
| `pitrix.service` | systemd 服务单元 |
| `rebuild_release.sh` | 带备份、健康检查和失败回退的发布脚本 |
| `version` | 项目版本号来源 |

## 运行架构

PiTrix 启动后由顶层 supervisor 管理两个核心子进程：

```text
systemd
└── PiTrix supervisor
    ├── LED renderer
    │   └── 天气刷新（按需，最多一个，不访问灯板）
    └── HTTP manager
        └── HTTP/SSE workers
```

- **LED renderer**：初始化 GPIO、PWM/DMA，驱动 LED，执行时钟、天气和传感器应用；
- **HTTP manager**：监听 8000 端口，提供 Web 页面和 API，并管理有上限的请求 worker；
- **supervisor**：监控 LED 和 HTTP 子系统；任一核心子进程异常退出时，整个服务以失败状态退出，由 systemd 重新启动；
- **共享状态**：配置和 256 像素快照通过匿名共享内存传递，并使用 robust、`PTHREAD_PROCESS_SHARED` mutex 同步；
- HTTP 管理进程收到 `SIGCHLD` 通知后，批量检查自己登记的子进程，回收退出的 worker。没有退出通知时，新连接就绪无需逐个查询已有长连接。服务关闭时也会回收仍在运行的 worker。
- HTTP worker 总数最多为 32，SSE 长连接最多为 4。每个请求先使用 2 KiB 局部缓冲区，超过时才额外分配内存。请求头上限为 16 KiB，正文上限为 8191 字节。接收总时限为 15 秒。
- HTTP 请求结束或接收中断时，worker 会清空请求引用、释放缓冲区并关闭连接。HTTP 管理进程回收 worker 时归还槽位和 SSE 配额。支持 `TCP_USER_TIMEOUT` 的内核将未确认数据的等待上限设为 30 秒，正常空闲的连接不受影响。

## 编译环境

生产构建需要：

- GCC；
- SCons；
- libcurl 开发文件；
- cJSON 库和头文件；
- WiringPi 库和头文件；
- pthread、rt、m 等系统库。

在 Raspbian/Debian 中可先安装：

```bash
sudo apt-get update
sudo apt-get install scons libcurl4-openssl-dev libcjson-dev
```

WiringPi 需根据树莓派系统单独安装，安装后可检查：

```bash
gpio -v
```

## 编译

项目以 SCons 作为生产构建入口：

```bash
cd /opt/code/pitrix
scons -n   # 只显示构建计划
scons      # 构建 libws2811.a 和 pitrix
```

构建默认启用以下检查，并将警告视为错误：

```text
-Wall -Wextra -Wformat=2 -Wshadow -Werror
```

构建产物应为 32 位 ARM hard-float 可执行文件：

```bash
file pitrix
ldd pitrix
```

不要在 `pitrix.service` 正在运行时直接执行 `./pitrix`，否则会争用 GPIO、PWM/DMA 和 TCP 8000 端口。

## 配置文件

生产配置文件为：

```text
/etc/pitrix_config.json
```

首次安装时，在项目根目录执行以下命令即可使用[示例配置](pitrix_config.example.json)。命令会跳过已有的配置文件。个人配置、设备日志和构建产物请保留在本地。

```bash
if ! sudo test -e /etc/pitrix_config.json && ! sudo test -L /etc/pitrix_config.json; then
  sudo install -o root -g root -m 0600 pitrix_config.example.json /etc/pitrix_config.json
fi
```

示例配置的内容如下。

```json
{
  "config": {
    "app_repeat_time": 1,
    "enable_bme_app": 0,
    "enable_pi_temp_app": 1,
    "brightness": 50,
    "night_end_hour": 6,
    "night_start_hour": 18,
    "start_hour": 5,
    "stop_hour": 22,
    "transition_delay_ms": 60,
    "weather_place_code": "",
    "weather_url": "",
    "weather_user_agent": "User-Agent: PiTrix weather display",
    "pi_temp_path": "/sys/class/thermal/thermal_zone0/temp"
  }
}
```

字段约束：

| 字段 | 说明 | 合法范围/格式 |
|---|---|---|
| `app_repeat_time` | 每个应用重复显示次数 | 1–10 |
| `enable_bme_app` | 是否启用 BME280 | 0 或 1 |
| `enable_pi_temp_app` | 是否在 LED 轮播中显示树莓派 CPU 温度 | 0=关闭，1=启用；旧配置缺失时默认 1 |
| `brightness` | LED 亮度 | 0–255 |
| `night_start_hour` | 夜间开始小时 | 0–23 |
| `night_end_hour` | 夜间结束小时 | 0–23 |
| `start_hour` | 屏幕开启小时 | 0–23 |
| `stop_hour` | 屏幕停止小时 | 0–23 |
| `transition_delay_ms` | 切换动画每步延时 | 0–1000 ms，0 直接提交目标画面 |
| `weather_place_code` | 天气地点 | 目录中有坐标的 2、4、6 或 9 位编码字符串。缺省或空串使用示例地点 |
| `weather_url` | NMC 备用天气地址 | 可省略或留空。填写时使用 `http://` 或 `https://` |
| `weather_user_agent` | NMC 兜底请求 User-Agent | 必须以 `User-Agent:` 开头且不能含换行 |
| `pi_temp_path` | CPU 温度文件 | `/sys/class/thermal/thermal_zoneN/temp` |

配置更新会经过类型、长度和范围校验，通过后使用临时文件、`fsync` 和原子 `rename` 持久化。无效配置不会覆盖已有文件；若启动配置无效，程序会以内存默认值运行，并在健康接口中标记 `config_valid=false`。

## Web UI 与 API

默认访问地址：

```text
http://<树莓派IP>:8000/
```

管理页无需 CDN 或外部字体。上方为只读点阵预览，暂停预览不会让实体屏关屏。下方按显示、时间、应用、天气、高级分组。修改只有在保存成功后才生效。预览刷新或网络错误不会清空草稿。

开屏区间含开始、不含结束，支持跨午夜：`22 → 6` 表示当日 22:00 至次日 06:00，起止相同表示全天关闭。

主要接口：

| 方法 | 路径 | 说明 |
|---|---|---|
| GET | `/` | Web 管理页面 |
| GET | `/api/health` | renderer 和配置健康状态 |
| GET | `/api/config` | 获取当前配置 |
| POST | `/api/config` | 校验、应用并持久化配置 |
| GET | `/api/screen` | 获取当前 256 像素快照 |
| GET | `/api/screen_sse` | 通过 SSE 实时接收画面变化 |
| POST | `/api/screen` | 预留接口，校验单个 JSON 文档，保留 HTTP 201 和 result 字段，不修改灯板 |

首页和静态文件返回 `Content-Length`、`ETag` 和 `Cache-Control: no-cache`。浏览器可以保存文件并在下次请求时携带 `If-None-Match`。标记相同时服务器返回无正文的 HTTP 304。静态文件发送有 30 秒总时限，配置、健康状态和实时画面不参与静态文件缓存。

预览首次连接立即收到 `screen_update`。之后渲染进程在画面变化时用 Linux futex 唤醒等待的 SSE 进程，发送 256 个像素和时间戳。普通动画每帧 200 毫秒，快速切换时每个连接最多每 100 毫秒推送一次，中间变化合并成最新画面。静止时每 500 毫秒检查断线，每 10 秒发一次心跳。浏览器只重绘颜色变化的像素，隐藏页面会释放连接，返回前台时恢复预览。手动暂停的状态保持不变。断线重试从 3 秒起逐次翻倍，最长 30 秒，收到有效画面后重置。

配置在写入和恢复时经过校验，统一生成只含 `config` 的紧凑 JSON 文档。`GET /api/config` 在锁内复制字段值，释放锁后发送，正常读取无需重新构造 JSON 对象树。内容不变时，渲染进程只检查版本号。

位图绘制先裁剪可见范围，再逐列写入蛇形点阵。下拉只在进入时清屏一次，仍按配置显示八帧，切换时长为零时直接显示目标帧。

渲染进程每秒检查配置和启停时段，熄屏时保持检查。超过 5 秒没有检查点时，`/api/health` 返回 HTTP 503 和 `renderer_ready=false`。

`POST /api/config` 保留成功响应 `201` 和 `{"result":"success"}`；字段无效返回 `400`，持久化失败返回 `500`，两者均提供 `result`、`reason`。配置读取不可用时返回 `503`，而不是空配置。设备写进程中途退出时，后续读取会从磁盘恢复快照。

健康接口正常时返回：

```json
{
  "ready": true,
  "renderer_ready": true,
  "config_valid": true,
  "version": "26.12.18"
}
```

项目定位为可信局域网设备，当前 Web/API 不提供身份认证，请勿将 8000 端口直接暴露到互联网。

## 安装 systemd 服务

首次安装时，先确认程序已编译、配置文件已准备好且服务尚未运行，再安装二进制和服务单元。已有实例升级请按下文的发布步骤操作。

```bash
cd /opt/code/pitrix
sudo install -o root -g root -m 0755 ./pitrix /usr/local/bin/pitrix
sudo install -o root -g root -m 0644 pitrix.service /etc/systemd/system/pitrix.service
sudo systemctl daemon-reload
sudo systemctl enable --now pitrix.service
```

常用命令：

```bash
systemctl status pitrix.service
systemctl restart pitrix.service
journalctl -u pitrix.service -n 100 --no-pager
```

服务以 root 身份运行，工作目录为 `/opt/code/pitrix`，可执行文件为 `/usr/local/bin/pitrix`。异常退出后等待 3 秒自动重启，正常停止不会触发自动拉起。

## 发布

使用带保护的发布脚本：

```bash
cd /opt/code/pitrix
sudo ./rebuild_release.sh
```

默认构建路径需要 `uv` 和已安装的 SCons，不联网安装依赖。如果设备没有 `uv`，可在已授权的发布窗口使用 `rebuild_release.sh --from-build /绝对路径/pitrix` 安装**已验证来源和 SHA-256** 的 ARM 构建产物；此模式不再编译，不跳过安装检查。脚本负责二进制，页面 `public/index_v2.html` 需另行备份并原子替换，故障时与二进制一同回退。

脚本会：

1. 预检并重新编译（或读取指定的已验证产物）；
2. 检查 ARM 架构和动态库依赖；
3. 备份 `/usr/local/bin/pitrix`；
4. 停止服务并安装新程序；
5. 连续检查 `/api/health`；
6. 比较源码构建产物与生产程序的 SHA-256；
7. 失败时停止新版本、恢复旧二进制并验证回退结果。

## 验证

在独立构建目录且使用非特权账号时，可运行以下无硬件回归：

```bash
# 页面：真实 Chrome + 本机模拟 API，不连接生产设备。
bun test tests/ui.test.js
# HTTP 信号、固件回复及临时目录中的发布/回退模拟。
bash tests/run_httpd_mailbox_release.sh
# 时段、天气刷新与传感器数据；不访问 GPIO。
cc -std=gnu11 -Wall -Wextra -Werror tests/render_weather.c -lm -o test-render && ./test-render
```

在 Linux 隔离目录用 SCons 构建 `version.h`、`libws2811.a`，再分别编译 `tests/config_api.c`、`tests/supervisor.c` 和 `tests/render_stream.c`，链接 `libws2811.a -lrt -lm -lcurl -lcjson -lwiringPi -lpthread`。从项目根目录运行，保留区划 TSV。测试使用临时配置、模拟回调和本地套接字，不启动生产 `pitrix`。

### 内存回归

在上述隔离构建目录中运行以下 Bash 命令。`tests/memory.c` 逐次模拟配置 JSON 分配失败、天气缓冲区扩容失败和共享锁初始化失败。HTTP 测试覆盖普通请求无需分配额外缓冲、分段请求头、正文边界、断开和槽位归还。配置测试也验证静态文件复核、等长文件替换、转义字符和配置版本切换。`tests/render_stream.c` 逐点检查裁剪、下拉和预报画面，并用模拟天气任务验证熄屏后的管道关闭和进程回收。

```bash
set -e
flags=(-std=gnu11 -O2 -g -Wall -Wextra -Werror)
libs=(libws2811.a -lrt -lm -lcurl -lcjson -lwiringPi -lpthread)
cc "${flags[@]}" tests/httpd_wait.c -o test-web
cc "${flags[@]}" tests/memory.c "${libs[@]}" -o test-memory
cc "${flags[@]}" tests/config_api.c "${libs[@]}" -o test-config
for test_bin in ./test-web ./test-memory ./test-config; do
  "$test_bin"
done
```

这台 32 位树莓派默认预加载 `libarmmem`。用 Valgrind 复核时，只为测试进程优先加载标准 libc，并关闭旧版 Valgrind 无法识别的 OpenSSL ARM 指令探测。保留所有内存错误检查，不修改系统或服务环境。

```bash
set -e
libc_file=$(realpath "$(cc -print-file-name=libc.so.6)")
options=(--leak-check=full --show-leak-kinds=definite,indirect,possible
         --errors-for-leak-kinds=definite,indirect,possible --error-exitcode=97)
for test_bin in ./test-web ./test-memory ./test-config; do
  OPENSSL_armcap=0 LD_PRELOAD="$libc_file" valgrind "${options[@]}" "$test_bin"
done
```

### 部署后的只读检查

```bash
systemctl is-enabled pitrix.service
systemctl is-active pitrix.service
curl --fail --max-time 5 http://127.0.0.1:8000/api/health
curl --fail --max-time 5 http://127.0.0.1:8000/api/config
curl --fail --max-time 5 http://127.0.0.1:8000/api/screen
sha256sum /opt/code/pitrix/pitrix /usr/local/bin/pitrix
vcgencmd get_throttled
```

`/api/screen` 的 `ledstring` 数组应包含 256 个元素。软件检查通过后，仍需现场确认 LED 画面、颜色顺序和动画正常。

## 故障排查

### 健康接口返回 503

检查具体字段：

- `renderer_ready=false`：LED/GPIO/PWM/DMA 初始化失败或 renderer 尚未就绪；
- `config_valid=false`：`/etc/pitrix_config.json` 未通过严格校验。

继续查看：

```bash
journalctl -u pitrix.service -n 200 --no-pager
```

### 8000 端口不可用

```bash
ss -ltnp | grep ':8000'
systemctl status pitrix.service
```

不要同时运行 systemd 实例和手工启动的 `./pitrix`。

### 天气不更新

先检查日志中的 `provider=open-meteo` 和设备的 DNS、HTTPS 访问。如果已为默认地点启用 NMC，请检查 `provider=nmc` 日志和配置中的 `weather_url`。自选地点使用 Open-Meteo，若地点不可选，请检查区划目录能否加载及区划是否有坐标。

### BME280 无数据

确认配置中的 `enable_bme_app`、I²C 是否启用、传感器地址及接线。传感器读取失败时程序会跳过该应用，不会使用未初始化数据。

### 欠压或降频

```bash
vcgencmd get_throttled
journalctl -k | grep -i voltage
```

欠压属于电源或布线问题，不能通过软件彻底修复。应检查 5V 电源容量、电源线压降、LED 独立供电和共地。

## 版本管理

版本号维护在根目录 `version` 文件中。更新版本后应同步检查：

- `SConscript` 中的 Debian 包版本；
- `DEBIAN/control`；
- `public/index_v2.html`；
- `public/js/main.js`。

提交前至少运行：

```bash
scons -c
scons
git diff --check
git status
```

## 参考与许可

- 免费格点天气来自 [Open-Meteo](https://open-meteo.com/)；
- 可为默认地点配置 NMC 作为备用数据源。
- Web 服务器参考了 [foxweb/pico](https://github.com/foxweb/pico)；
- LED 底层驱动基于 [rpi_ws281x](https://github.com/jgarff/rpi_ws281x)；
- 字体和图标实现参考了 Adafruit GFX、PixelIt 和 AWTRIX 等项目；
- 组件的来源和授权范围见[第三方说明](THIRD_PARTY.md)、[前端依赖许可清单](licenses/README.md)和各文件的许可声明。
