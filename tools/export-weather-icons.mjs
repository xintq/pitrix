import assert from "node:assert/strict";

const preview = new URL("../public/weather-preview.html", import.meta.url);
const header = new URL("../weather_icons.h", import.meta.url);

const iconIds = [
    "sunny", "clear_night", "partly_cloudy", "partly_cloudy_night", "overcast",
    "light_rain", "moderate_rain", "heavy_rain", "showers", "thunderstorm",
    "light_snow", "heavy_snow", "sleet", "freezing_rain", "hail",
    "fog", "haze", "wind", "dust", "unknown",
];
const originalIds = new Set(["partly_cloudy", "overcast", "thunderstorm"]);

function readWeatherData(html) {
    let count = 0;
    let json = "";
    new HTMLRewriter().on('script#weatherData[type="application/json"]', {
        element() {
            count++;
        },
        text(chunk) {
            json += chunk.text;
        },
    }).transform(html);
    assert.equal(count, 1, "预览页应包含唯一的 weatherData JSON 数据块");
    return JSON.parse(json);
}

function validateWeatherData(data) {
    assert.equal(data.width, 8);
    assert.equal(data.height, 8);
    assert.equal(data.frame_count, 8);
    const { icons, palette } = data;
    assert.ok(palette && typeof palette === "object" && !Array.isArray(palette), "缺少调色板");
    for (const [symbol, rgb] of Object.entries(palette)) {
        assert.equal(symbol.length, 1, `调色板符号无效 ${symbol}`);
        assert.equal(typeof rgb, "string", `符号 ${symbol} 的颜色应为字符串`);
        assert.match(rgb, /^#[0-9a-fA-F]{6}$/, `符号 ${symbol} 的颜色应为 #RRGGBB`);
    }
    assert.equal(palette["."], "#000000", "点号应表示熄灭");

    assert.ok(Array.isArray(icons), "icons 应为数组");
    assert.equal(icons.length, iconIds.length, "图标总数应为 20");
    const iconsById = new Map(icons.map(icon => [icon.id, icon]));
    for (const id of iconIds) {
        assert.ok(iconsById.has(id), `缺少图标 ${id}，请检查 ID 是否有误或重复`);
        const { frames } = iconsById.get(id);
        assert.ok(Array.isArray(frames) && frames.length === 8, `${id} 应为 8 帧`);
        for (const [index, frame] of frames.entries()) {
            const position = `${id} 第 ${index + 1} 帧`;
            assert.ok(Array.isArray(frame) && frame.length === 8, `${position} 应为 8 行`);
            for (const [y, row] of frame.entries()) {
                const line = `${position} 第 ${y + 1} 行`;
                assert.ok(typeof row === "string" && row.length === 8, `${line} 应为 8 列`);
                for (const symbol of row) {
                    assert.ok(Object.hasOwn(palette, symbol), `${line} 的符号 ${symbol} 未定义颜色`);
                }
            }
        }
    }
    return iconsById;
}

const data = readWeatherData(await Bun.file(preview).text());
const iconsById = validateWeatherData(data);
const lines = [
    "// 由 bun --no-env-file --no-install tools/export-weather-icons.mjs 生成。",
    "// 从左上角开始逐行保存 RGB，蛇形映射由绘图函数处理。",
    "#ifndef PITRIX_WEATHER_ICONS_H",
    "#define PITRIX_WEATHER_ICONS_H",
    "",
];
for (const id of iconIds) {
    if (originalIds.has(id)) {
        continue;
    }
    lines.push(`static const ws2811_led_t WEATHER_ICON_${id.toUpperCase()}[8][64] = {`);
    for (const frame of iconsById.get(id).frames) {
        lines.push("    {");
        for (const row of frame) {
            const colors = Array.from(row, symbol => data.palette[symbol].replace("#", "0x"));
            lines.push(`        ${colors.join(", ")},`);
        }
        lines.push("    },");
    }
    lines.push("};", "");
}
lines.push("#endif", "");
await Bun.write(header, lines.join("\n"));
