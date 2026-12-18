# 第三方组件与数据

根目录的 `LICENSE` 保留了 jgarff 于 2014 年发布的 BSD 两条款声明。下表按组件说明适用范围。已收录的许可原文见相应文件头及 `licenses/` 目录。

## 设备程序与构建工具

| 组件 | 来源与许可 |
|---|---|
| LED 驱动与构建脚本 | 基于 [rpi_ws281x](https://github.com/jgarff/rpi_ws281x)。`ws2811`、`rpihw`、`dma`、`pwm`、`pcm`、`gpio.h`、`clk.h` 和 SCons 构建脚本保留 Jeremy Garff 的 BSD 三条款声明。PCM 实现还署名 Ton van Overbeek。 |
| Mailbox | `mailbox.c` 和 `mailbox.h` 保留 Broadcom Europe Ltd. 的 BSD 三条款声明。`mailbox.c` 还署名 Jeremy Garff。 |
| BME280 | `bme280.c` 和 `bme280.h` 保留 Andrei Vainik 的 Modified BSD 三条款声明。补偿和海拔计算参考 [Adafruit BME280](https://github.com/adafruit/Adafruit_BME280_Library)，再分发时须保留源文件所列的 Adafruit 声明。 |
| 日志 | `log.c` 与 `log.h` 署名 rxi，采用 MIT 许可。完整条款见 `log.c`。 |
| 字体 | `PixelItFont.h` 中的原始 3×5 字体采用 BSD 三条款。文件头列出 Brian J. Swetland、Vassilii Khachaturov、Dan Marks 及后续修改、转换者的署名。 |
| HTTP 服务与绘图 | HTTP 服务参考 [foxweb/pico](https://github.com/foxweb/pico)。`main.c` 列出 [Adafruit GFX](https://github.com/adafruit/Adafruit-GFX-Library)、[PixelIt](https://github.com/pixelit-project/PixelIt) 和 [AWTRIX](https://github.com/Blueforcer/awtrix3)。`gfxfont.h` 使用 Adafruit GFX 字体结构。复用代码的具体版本和适用条款仍需核对。 |

PiTrix 在构建时链接系统提供的 libcurl、cJSON 和 WiringPi。如果同时打包这些库，请按所分发版本核对各自的许可。

分发源代码时请保留文件中的版权、许可条款和免责声明。分发二进制时请在随附文档或材料中一并提供适用声明。BSD 三条款还限制未经许可使用原作者或贡献者的名义背书。

## 网页资源

`public/LICENSE.txt` 是 HTML5 Boilerplate 的 MIT 许可。旧版控制台 `public/index.html` 还从 `public/lib/` 加载以下组件。

| 组件 | 本地文件中的信息 |
|---|---|
| Vue | 3.2.37 |
| Element Plus 和 Icons Vue | Element Plus 脚本和样式表为 2.2.5，Icons Vue 为 2.0.5。 |
| Axios | 0.27.2，文件头署名 Matt Zabriskie。 |
| Day.js | 与 1.11.3 发行文件逐字节一致。 |
| Apache ECharts | 5.3.2，文件头标注 Apache License 2.0。上游依赖清单指定 ZRender 5.3.1，打包代码内标注 5.3.0，两版许可原文相同。独立主题包的版本与授权需另行核对。 |

[前端依赖许可清单](licenses/README.md)列出了已核对的发行版本和许可文本。发布时还需核实独立主题包和其他内嵌依赖，并保留原文件内的版权注释、许可证及适用的 NOTICE。

## 区划和天气

`public/weather-places.tsv` 采用 [Vonng/adcode 2016](https://github.com/Vonng/adcode/tree/b755d6e4abca8e0d309728abc9ad4b100dacc685) 的区划数据，按 [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) 使用。处理过程包括筛选区划、精简名称、把 GCJ-02 代表点近似转换为 WGS84、移除完整路径并将坐标保留至小数点后四位。目录以 UTF-8 TSV 格式存储。

天气预报由 [Open-Meteo](https://open-meteo.com/) 提供。启用备用接口后还可能使用中央气象台（NMC）的数据。使用和转发天气数据时，需分别核对服务提供方的数据许可与接口使用条件。

## 图标与动画

`pixelit_icons.h` 保留 [PixelIt 图标接口](https://pixelit.bastelbunker.de/api/GetBMPAll) 中编号 71、97、552、563 和 853 的五组动画。`icons.h` 保留星期字形。两份预览页 `public/weather-preview.html`、`public/icon-gallery.html` 还含有用于对比的旧图，部分素材会导出到 `weather_icons.h` 和 `gallery_icons.h`。

公开前请逐项核实原始素材的作者和再分发许可，范围包括 `icons.h`、预览页、生成的头文件及编入程序的帧数据。来源链接和编号仅用于识别素材。授权尚未明确的图标应先取得许可或替换。
