// Plays each design's real screen code, as firmware/installer/page.html does
"use strict";
const button = document.getElementById("play"), nothing = new Proxy({}, { get: () => () => 0 }), playing = [];
let on = !matchMedia("(prefers-reduced-motion: reduce)").matches;
const say = () => { button.textContent = on ? "Pause" : "Play"; };
button.onclick = () => { on = !on; say(); };
say();
for (const canvas of document.querySelectorAll("canvas[data-preview]")) {
  fetch(canvas.dataset.preview).then(r => { if (!r.ok) throw Error(r.status); return r.arrayBuffer(); })
    .then(b => WebAssembly.instantiate(b, { wasi_snapshot_preview1: nothing })).then(({ instance }) => {
      const e = instance.exports, pen = canvas.getContext("2d");
      let t = 0;
      const draw = () => { const at = e.frame(50); pen.putImageData(new ImageData(new Uint8ClampedArray(e.memory.buffer.slice(at, at + 230400)), 240, 240), 0, 0); };
      e._initialize(); e.begin(); e.pc(2); e.start(3); e.gentle(1);
      for (let i = 0; i < 60; i++) draw();
      playing.push(() => { t += 50; if (t === 5000) e.tell(1, 0, 0); if (t === 14000) { t = 0; e.start(3); } draw(); });
      button.hidden = false;
    }).catch(() => { const p = document.createElement("p"); p.textContent = "This preview couldn't be loaded."; canvas.replaceWith(p); });
}
setInterval(() => { if (on && !document.hidden) for (const step of playing) step(); }, 50);
