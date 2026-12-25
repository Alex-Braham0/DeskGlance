// Takes the Y2K Desktop pictures, clouds and dot font out of the approved mock-up:  node firmware/tools/make_desktop_art.js
// With "frames <file> <label@seconds@flashing@flashes@early>..." it instead saves whole pictures from the mock-up, for tests/test_desktop.py to compare with.
const fs = require("fs"), path = require("path"), root = path.resolve(__dirname, "../..");
const html = fs.readFileSync(__dirname + "/desktop_mockup.html", "utf8");
let code = html.slice(html.indexOf('"use strict";'), html.indexOf("// --- The page"));
// The mock-up jumps straight to 1 second before an alert; the real one has been running for 3 by then
code = code.replaceAll("min(t, lead)", "min(t, lead) + EARLY").replace("sky(lead);", "sky(lead + EARLY);").replaceAll("lead + a - s.hold", "lead + EARLY + a - s.hold");
const mock = new Function("matchMedia", code.replace('"use strict";', '"use strict"; let EARLY = 2;') + `
return { F, CLOUD, STATES, N, FACE, WHITE, sign, small, monitor, folder, pencil, cog, star, pointer, draw,
  canvas: bg => { D = new Uint8ClampedArray(N * N * 4); rect(0, 0, N, N, bg); return D; }, setStyle: v => { style = v; }, setEarly: v => { EARLY = v; } };`)(() => ({ matches: false }));
const to565 = (d, i) => (d[i] >> 3) << 11 | (d[i + 1] >> 2) << 5 | d[i + 2] >> 3;

if (process.argv[2] === "frames") {
  const out = [];
  for (const want of process.argv.slice(4)) {
    const [label, t, style, beats, early] = want.split("@"); mock.setStyle(style || "On"); mock.setEarly(+(early || 2));
    const d = mock.canvas(0); const s = { ...mock.STATES.find(s => s.label === label) }; if (+beats) s.beats = +beats; mock.draw(s, +t);
    const b = Buffer.alloc(115200); for (let i = 0; i < 57600; i++) b.writeUInt16LE(to565(d, i * 4), i * 2); out.push(b);
  }
  fs.writeFileSync(process.argv[3], Buffer.concat(out)); process.exit();
}

const names = [], places = [], bytes = [], palettes = [];
const rgb = c => [(c >> 11) * 8, (c >> 5 & 63) * 4, (c & 31) * 8], far = (a, b) => { const p = rgb(a), q = rgb(b); return 2 * (p[0] - q[0]) ** 2 + 4 * (p[1] - q[1]) ** 2 + (p[2] - q[2]) ** 2; };
// Each picture: up to 15 colours, then for each row its length in bytes and runs of (length - 1) << 4 | colour. Colour 0 is left alone
function add(name, draw, bg = mock.FACE, edge = null) {
  const cx = 120, cy = 120, a = mock.canvas(bg); draw(cx, cy);
  let bgs = to565(a, 0), px = new Int32Array(57600);
  if (edge === null) for (let i = 0; i < 57600; i++) { const c = to565(a, i * 4); px[i] = c === bgs ? -1 : c; }
  else { const b = mock.canvas(edge); draw(cx, cy); for (let i = 0; i < 57600; i++) px[i] = Math.abs(a[i * 4] - b[i * 4]) > 128 ? -1 : to565(a, i * 4); }  // solid where the background hardly shows
  let l = 240, r = -1, t = 240, m = -1; const uses = new Map();
  for (let i = 0; i < 57600; i++) if (px[i] >= 0) { const x = i % 240, y = i / 240 | 0; l = Math.min(l, x); r = Math.max(r, x); t = Math.min(t, y); m = Math.max(m, y); uses.set(px[i], (uses.get(px[i]) || 0) + 1); }
  const pal = [...uses.keys()], as = new Map(pal.map(c => [c, c]));
  while (pal.length > 15) {  // merge the two colours that would be missed least
    let best = 1e18, bi, bj; for (let i = 0; i < pal.length; i++) for (let j = 0; j < pal.length; j++) if (i !== j) { const e = far(pal[i], pal[j]) * uses.get(pal[i]); if (e < best) { best = e; bi = i; bj = j; } }
    uses.set(pal[bj], uses.get(pal[bj]) + uses.get(pal[bi])); for (const [k, v] of as) if (v === pal[bi]) as.set(k, pal[bj]); pal.splice(bi, 1);
  }
  const at = bytes.length;
  const half = name.startsWith("cog");  // the same upside down, so only the top half is kept
  if (half && (t + m !== 239 || l + r !== 239)) throw Error(name + " is not even");
  for (let y = t; y <= (half ? 119 : m); y++) {
    const row = []; let x = l, end = r; while (end >= l && px[y * 240 + end] < 0) end--;
    while (x <= end) { const v = px[y * 240 + x], q = v < 0 ? 0 : pal.indexOf(as.get(v)) + 1; let n = 1; while (n < 16 && x + n <= end) { const w = px[y * 240 + x + n], z = w < 0 ? 0 : pal.indexOf(as.get(w)) + 1; if (z !== q) break; n++; } row.push((n - 1) << 4 | q); x += n; }
    bytes.push(row.length, ...row);
  }
  let p = palettes.findIndex((_, i) => pal.every((c, k) => palettes[i + k] === c)); if (p < 0) { p = palettes.length; palettes.push(...pal); }
  names.push(name); places.push([at, p, l - cx, t - cy, r - l + 1, m - t + 1]);
}
const SIZES = { ask: [20, 21, 12, 7], good: [20, 21, 12, 7], bad: [20, 21, 12, 7], calm: [22, 21, 12, 7] };
for (const tone in SIZES) SIZES[tone].forEach((r, i) => add(tone + "_" + ["large", "two", "list", "bar"][i], (x, y) => mock.sign(tone, x, y, r)));
const FRAMES = { edit: [6, 5], read: [4, 3], command: [2, 2], helper: [2, 2] };  // how many, and how many a second
for (const act in FRAMES) for (const [size, r] of [["two", 21], ["list", 12]]) for (let k = 0; k < FRAMES[act][0]; k++) add(`${act}_${size}${k ? "_" + k : ""}`, (x, y) => mock.small({ tone: "busy", act }, x, y, r, (k + .01) / FRAMES[act][1]));
for (const [name, r, c, turn] of [["cog_two", 21, 0x9aa4b8, 0], ["cog_list", 12, 0x9aa4b8, 0], ["cog_big", 25, 0x9aa4b8, 0], ["cog_gold", 18, 0xd9a520, .3]])
  for (let k = 0; k < 8; k++) add(name + (k ? "_" + k : ""), (x, y) => mock.cog(x, y, r, turn + (turn ? -1 : 1) * k * Math.PI / 32, c));
add("monitor_bar", (x, y) => mock.monitor(x, y, 8)); add("monitor_dark", (x, y) => mock.monitor(x, y, 21, 0x101840)); add("monitor_blue", (x, y) => mock.monitor(x, y, 23)); add("monitor_green", (x, y) => mock.monitor(x, y, 23, 0x3cc850)); add("monitor_big", (x, y) => mock.monitor(x, y, 26));
add("folder_open", (x, y) => mock.folder(x, y, true)); add("folder_shut", (x, y) => mock.folder(x, y, false));
add("pencil", (x, y) => mock.pencil(x, y, 1.5), mock.WHITE); add("star", (x, y) => mock.star(x + .0, y + .5)); add("pointer", (x, y) => mock.pointer(x, y), 0, 0xffffff);

// Clouds: how many of the 16 dot levels are white, two cells to a byte. Only the rows above the taskbar
const cloud = []; for (let i = 0; i < 106 * 120; i += 2) { const q = v => { let n = 0; for (let k = 0; k < 16; k++) n += v > (k + .5) / 16; return Math.min(n, 15); }; cloud.push(q(mock.CLOUD[i]) | q(mock.CLOUD[i + 1]) << 4); }
const font = [], widths = []; for (let c = 32; c < 123; c++) { const g = mock.F[String.fromCharCode(c)]; widths.push(font.length); font.push(...g); } widths.push(font.length);
const rows = (a, n = 32) => { let s = ""; for (let i = 0; i < a.length; i += n) s += a.slice(i, i + n).join(",") + ",\n"; return s; };
fs.writeFileSync(root + "/firmware/lib/ms_desktop/src/desktop_art.h", `// Generated by tools/make_desktop_art.js from desktop_mockup.html. Do not edit.
#pragma once
#include <cstdint>
namespace ms {
namespace desktop {
enum Picture : uint8_t { ${names.map(n => n.replace(/(^|_)(\w)/g, (_, a, b) => b.toUpperCase()).replace(/^/, "P")).join(", ")} };
struct Place { uint16_t at; uint16_t palette; int8_t x, y; uint8_t w, h; };
static const Place PLACES[] = {${places.map(p => `{${p.join(",")}}`).join(",")}};
static const uint16_t PALETTES[] = {
${rows(palettes)}};
static const uint8_t PICTURES[] = {
${rows(bytes)}};
static const uint8_t CLOUD[] = {
${rows(cloud)}};
static const uint8_t FONT[] = {
${rows(font)}};
static const uint16_t LETTERS[] = {
${rows(widths)}};
}  // namespace desktop
}  // namespace ms
`);
console.log(names.length, "pictures", bytes.length, "bytes, palettes", palettes.length * 2, "places", places.length * 8 + 0, "clouds", cloud.length, "font", font.length + widths.length * 2);
