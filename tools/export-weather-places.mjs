#!/usr/bin/env bun
// bun --no-env-file --no-install tools/export-weather-places.mjs ./weather-places.json
// 来源为 Vonng/adcode (2016)，按 CC BY 4.0 使用 https://creativecommons.org/licenses/by/4.0/
// https://github.com/Vonng/adcode/tree/b755d6e4abca8e0d309728abc9ad4b100dacc685
// 输入为四层区划表。名称已精简，代表点从 GCJ-02 近似转换为 WGS84。
// PiTrix 保留各级编码、名称和坐标，去掉完整路径，补齐四位小数并转存为 UTF-8 TSV。
import { readFileSync, writeFileSync } from 'node:fs';
import { inflateSync } from 'node:zlib';

if (process.argv.length !== 3) {
  throw new Error('请传入包含四层区划表的 JSON 文件路径');
}
const { tables } = JSON.parse(readFileSync(process.argv[2], 'utf8'));
const lengths = [2, 4, 6, 9];
if (!Array.isArray(tables) || tables.length !== lengths.length) {
  throw new Error('需要省、市、区县、乡镇街道四层区划表');
}

function formatPoint(code, point) {
  if (!point) return '-';
  if (!/^\d{1,2}(?:\.\d{1,4})?,\d{1,3}(?:\.\d{1,4})?$/.test(point)) {
    throw new Error(`区划 ${code} 的坐标格式不正确`);
  }
  const [latitude, longitude] = point.split(',').map(Number);
  if (latitude <= 0 || latitude > 90 || longitude <= 0 || longitude > 180) {
    throw new Error(`区划 ${code} 的坐标超出范围`);
  }
  return `${latitude.toFixed(4)},${longitude.toFixed(4)}`;
}

const decoder = new TextDecoder('utf-8', { fatal: true });
const codes = new Set();
const rows = [];
let previous = 0;
for (const [level, table] of tables.entries()) {
  const text = decoder.decode(inflateSync(Buffer.from(table, 'base64')));
  const start = rows.length;
  for (const line of text.split('\n')) {
    if (!line) continue;
    const fields = line.split('|');
    const [code, name, point, full] = fields;
    if (fields.length !== 4 || !name || !full || /[\x00-\x1f\x7f]/.test(line)) {
      throw new Error(`第 ${level + 1} 层区划字段有误`);
    }
    if (!/^[1-9]\d*$/.test(code) || code.length !== lengths[level] || Number(code) <= previous) {
      throw new Error(`区划编码 ${code} 格式错误或未按数值严格递增`);
    }
    if (level && !codes.has(code.slice(0, lengths[level - 1]))) {
      throw new Error(`区划 ${code} 缺少上级`);
    }
    if (level >= 2 && !point) throw new Error(`区划 ${code} 缺少坐标`);
    rows.push(`${code}\t${name}\t${formatPoint(code, point)}\n`);
    codes.add(code);
    previous = Number(code);
  }
  if (rows.length === start) throw new Error(`第 ${level + 1} 层区划表为空`);
}

writeFileSync(new URL('../public/weather-places.tsv', import.meta.url), rows.join(''));
console.log(`已导出 ${rows.length} 条区划记录`);
