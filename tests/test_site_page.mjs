// Runs the installer page's own code, taken from the real page, on a site that site/make.py made. Used by test_site.py
// node test_site_page.mjs <the site> <empty, test or full>
import { readFileSync, existsSync } from "node:fs";
import { createHash } from "node:crypto";
const [site, kind] = process.argv.slice(2), ADDRESS = "https://alex-braham0.github.io/DeskGlance/list.json";
const page = readFileSync(new URL("../firmware/installer/page.html", import.meta.url), "utf8").replaceAll("\r\n", "\n");
const between = (a, b) => { const from = page.indexOf(a), to = page.indexOf(b, from); if (from < 0 || to < 0) throw Error("the page has changed: can't find " + (from < 0 ? a : b)); return page.slice(from, to); };
const ok = (what, is) => console.log((is ? "ok " : "FAILED ") + what);
const local = address => { const base = new URL(".", ADDRESS).href, s = String(address); if (!s.startsWith(base)) throw Error("outside the site: " + s); return site + "/" + s.slice(base.length); };
const fetch_ = async address => existsSync(local(address)) ? new Response(readFileSync(local(address))) : new Response("", { status: 404 });

const screen = { board: "SDC2", layout: 1, list: ADDRESS };
const { tidy, fits, choose, looks } = new Function(between("const parts = n =>", "// ---\n\nconst $") + "return { tidy, fits, choose, looks };")();
const download = new Function("fetch", "screen_", between("async function download(", "\nfunction tell(") + "return download;")(fetch_, screen);
const raw = JSON.parse(readFileSync(local(ADDRESS), "utf8")), list = tidy(structuredClone(raw));
ok(`${kind}: the page accepts the list`, !!list);
ok(`${kind}: and keeps every entry in it`, ["integrations", "designs"].every(k => list[k].length === raw[k].length) && list.versions.length === raw.versions.length && list.versions.every((v, i) => v.files.length === raw.versions[i].files.length));

const pick = (design, tests, number = "") => choose(list, screen, { integration: "claude", design, number }, tests), number = (...a) => (pick(...a) || {}).number;
const right = async (design, tests, number) => {
  const f = pick(design, tests), data = Buffer.from(await (await download(f)).arrayBuffer());
  const inside = (at, size) => data.subarray(at, at + size).toString("latin1").split("\0")[0];
  return f.number === number && createHash("sha256").update(data).digest("hex") === f.sha256 && inside(48, 32) === number && inside(320, 24) === "claude" && inside(368, 24) === design;
};
if (kind === "empty") ok("empty: there is nothing to choose, and nothing breaks", !fits(list, screen, {}, true).length && !looks(list, screen, "claude", true).length && pick("liquid-glass", true) === null);
if (kind === "test") {
  ok("test: nothing is offered unless test versions are asked for", !fits(list, screen, {}, false).length);
  ok("test: both looks are there when they are", looks(list, screen, "claude", true).length === 2);
  ok("test: the right file is downloaded for each look", await right("liquid-glass", true, "0.1.0") && await right("y2k-desktop", true, "0.1.0"));
}
if (kind === "full") {
  ok("full: the newest finished version is downloaded, for each look", await right("liquid-glass", false, "0.2.0") && await right("y2k-desktop", false, "0.2.0"));
  ok("full: a newer test version only when asked for", await right("liquid-glass", true, "0.10.0"));
  ok("full: a look the test version lacks still gets the newest it has, never the withdrawn one", await right("y2k-desktop", true, "0.2.0"));
  ok("full: an older version can be asked for", number("liquid-glass", false, "0.1.0") === "0.1.0");
}

// The previews, played by the page's own player on a pretend canvas
const pictures = {};
const pretend = { createElement: () => ({ setAttribute() {}, remove() { this.failed = true; }, getContext() { return { putImageData: i => { this.last = i.data; this.count = (this.count || 0) + 1; } }; } }) };
const player = new Function("fetch", "screen_", "document", "matchMedia", "ImageData", between("const players = {};", "$(\"number\").onchange") + "return player;")(
  fetch_, screen, pretend, () => ({ matches: true }), class { constructor(data) { this.data = data; } });
for (const d of list.designs) pictures[d.id] = player(d);
for (const end = Date.now() + 10000; Date.now() < end && Object.values(pictures).some(c => !c.failed && !(c.count >= 60));) await new Promise(r => setTimeout(r, 20));
for (const [id, c] of Object.entries(pictures)) ok(`${kind}: ${id} plays, with more than one colour`, c.count >= 60 && new Set(new Uint32Array(c.last.slice().buffer)).size > 1);
