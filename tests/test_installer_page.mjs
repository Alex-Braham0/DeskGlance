// The installer page's choosing logic, run on its own with odd lists. Used by test_installer.py page
import { readFileSync } from "node:fs";
const read = p => readFileSync(new URL(p, import.meta.url), "utf8").replaceAll("\r\n", "\n");
const page = read("../firmware/installer/page.html");
const between = (s, a, b) => s.slice(s.indexOf(a), s.indexOf(b));
const code = between(page, "const parts = n =>", "// ---\n\nconst $");
const ok = (what, is) => console.log((is ? "ok " : "FAILED ") + what);
const { tidy, fits, choose, looks } = new Function(code + "return { tidy, fits, choose, looks };")();
const sha256 = "a".repeat(64), screen = { board: "SDC2", layout: 1 };
const file = (integration, design, more) => ({ integration, design, board: "SDC2", layout: 1, file: "x.bin", size: 5, sha256, ...more });
const make = versions => tidy({ format: 1, integrations: [{ id: "claude", name: "Claude" }, { id: "server", name: "S" }], designs: [{ id: "glass", name: "G" }, { id: "y2k", name: "Y" }], versions });
const list = make([
  { number: "0.10.0", state: "test", files: [file("claude", "glass")] },
  { number: "0.9.0", state: "ready", files: [file("claude", "glass"), file("server", "any")] },
  { number: "0.8.0", state: "withdrawn", files: [file("claude", "y2k")] },
  { number: "0.7.0", state: "ready", files: [file("claude", "y2k"), file("claude", "y2k", { board: "OTHER", file: "no.bin" }), file("claude", "y2k", { layout: 2, file: "no.bin" })] }]);
const pick = (integration, design, tests, number = "") => (choose(list, screen, { integration, design, number }, tests) || {}).number;
ok("the newest finished version is picked", pick("claude", "glass", false) === "0.9.0");
ok("a test version only when asked for, and 0.10 is newer than 0.9", pick("claude", "glass", true) === "0.10.0");
ok("a look missing from the latest still works, and a withdrawn one is never offered", pick("claude", "y2k", true) === "0.7.0");
ok("files for other screens or layouts never appear", fits(list, screen, { integration: "claude", design: "y2k" }, true).length === 1);
ok("another version can be asked for", pick("claude", "glass", true, "0.9.0") === "0.9.0");
ok("the server has no looks to choose", looks(list, screen, "server", false).length === 0 && pick("server", "glass", false) === "0.9.0");
ok("a newer format is recognised", tidy({ format: 2, integrations: [], designs: [], versions: [] }) === null);
const throws = x => { try { tidy(x); return false; } catch { return true; } };
ok("rubbish counts as no list", [null, 5, "x", [], {}, { format: 1 }].every(throws));
const odd = make([null, 7, { number: 3 }, { number: "1.0", state: "ready", files: [] }, { number: "1.0.0", state: "ready" },
  { number: "2.0.0", state: "ready", new: 1, files: [null, file("claude", "unknown"), file("unknown", "glass"), file("claude", "glass", { sha256: "" }), file("claude", "glass", { later: true })] }]);
ok("damaged or unknown entries are left out, new details are ignored", fits(odd, screen, {}, true).length === 1);
