import assert from "node:assert/strict";

const gallery = new URL("../public/icon-gallery.html", import.meta.url);
const header = new URL("../gallery_icons.h", import.meta.url);
const sceneFrameCount = 16;
const panelFrameCount = 8;
const groups = {
    full: [
        "sunny", "night", "boot", "clock", "date", "cloudy", "cloudy_night",
        "rain", "storm", "snow", "mist", "wind", "unknown",
    ],
    sensors: ["outdoor_humidity", "indoor_temperature", "indoor_humidity", "cpu_temperature", "pressure"],
    direction: ["wind_n", "wind_ne", "wind_e", "wind_se", "wind_s", "wind_sw", "wind_w", "wind_nw"],
    week: ["weekday_1", "weekday_2", "weekday_3", "weekday_4", "weekday_5", "weekday_6", "weekday_0"],
};
const originalIds = new Set(["clock", "date", "indoor_temperature", "cpu_temperature", ...groups.week]);
const originalCounts = { clock: 2, indoor_temperature: 7, cpu_temperature: 8 };

function readGallery(html) {
    let count = 0;
    let json = "";
    new HTMLRewriter().on('script#data[type="application/json"]', {
        element() {
            count++;
        },
        text(chunk) {
            json += chunk.text;
        },
    }).transform(html);
    assert.equal(count, 1, "画廊应包含唯一的 data JSON 数据块");
    return JSON.parse(json);
}

function decodeFrames({ palette, data }, name, width, frameCount) {
    assert.ok(Array.isArray(palette) && palette.length > 0 && palette.length <= 256, `${name} 调色板大小无效`);
    for (const color of palette) {
        assert.match(color, /^#[0-9a-f]{6}$/i, `${name} 调色板颜色应为 #RRGGBB`);
    }
    assert.ok(Array.isArray(data) && data.length === frameCount, `${name} 应为 ${frameCount} 帧`);
    return data.map((encoded, index) => {
        const position = `${name} 第 ${index + 1} 帧`;
        assert.equal(typeof encoded, "string", `${position} 应为 Base64 字符串`);
        const indices = Buffer.from(encoded, "base64");
        assert.equal(indices.toString("base64"), encoded, `${position} Base64 编码无效`);
        assert.equal(indices.length, width * 8, `${position} 应为 ${width}×8 像素`);
        return Array.from(indices, (value, offset) => {
            assert.ok(value < palette.length, `${position} 像素 ${offset} 调色板索引越界`);
            return palette[value].replace("#", "0x");
        });
    });
}

const data = readGallery(await Bun.file(gallery).text());
assert.ok(Array.isArray(data), "画廊数据应为数组");
assert.deepEqual(data.map(group => group.id).sort(), Object.keys(groups).sort(), "画廊分组不匹配");
const lines = [
    "// 由 bun --no-env-file --no-install tools/export-gallery.mjs 生成。",
    "// 从左上角开始逐行保存 RGB，蛇形映射由绘图函数处理。",
    "#ifndef PITRIX_GALLERY_ICONS_H",
    "#define PITRIX_GALLERY_ICONS_H",
    "",
    `#define SCENE_FRAME_COUNT ${sceneFrameCount}`,
    `#define PANEL_FRAME_COUNT ${panelFrameCount}`,
    "",
];
for (const [groupId, ids] of Object.entries(groups)) {
    const group = data.find(entry => entry.id === groupId);
    const full = groupId === "full";
    const width = full ? 32 : 8;
    const prefix = full ? "SCENE" : "PANEL";
    const frameCount = full ? sceneFrameCount : panelFrameCount;
    assert.equal(group.width, width, `${groupId} 宽度错误`);
    assert.ok(Array.isArray(group.items), `${groupId} 缺少图标列表`);
    assert.deepEqual(group.items.map(item => item.id).sort(), [...ids].sort(), `${groupId} 图标 ID 不匹配`);

    for (const id of ids) {
        const item = group.items.find(entry => entry.id === id);
        const selected = originalIds.has(id) ? "original" : "proposed";
        assert.equal(item.selected, selected, `${id} 应选用 ${selected}`);

        // 原版风向有 9 帧，时钟、温度图标也有各自的帧数。
        const originalCount = groupId === "direction" ? 9 : (originalCounts[id] ?? 1);
        decodeFrames(item.original, `${id} 原版`, width, originalCount);
        const proposedCount = id === "clock" || id === "date" ? 10 : frameCount;
        const frames = decodeFrames(item.proposed, `${id} 新版`, width, proposedCount);
        if (selected === "original") {
            continue;
        }

        lines.push(`static const ws2811_led_t ${prefix}_${id.toUpperCase()}[${frameCount}][${width * 8}] = {`);
        for (const frame of frames) {
            lines.push("    {");
            for (let offset = 0; offset < frame.length; offset += width) {
                lines.push(`        ${frame.slice(offset, offset + width).join(", ")},`);
            }
            lines.push("    },");
        }
        lines.push("};", "");
    }
}
lines.push("#endif", "");
await Bun.write(header, lines.join("\n"));
