const $ = id => document.getElementById(id), all = q => document.querySelectorAll(q), set = $("set"), make = (tag, text, cls) => { const e = document.createElement(tag); e.textContent = text; if (cls) e.className = cls; return e; };
const ZONES = { 'UTC': 'UTC0', 'UK': 'GMT0BST,M3.5.0/1,M10.5.0', 'Ireland': 'IST-1GMT0,M10.5.0,M3.5.0/1', 'Central Europe': 'CET-1CEST,M3.5.0,M10.5.0/3',
  'Eastern Europe': 'EET-2EEST,M3.5.0/3,M10.5.0/4', 'India': 'IST-5:30', 'China, Singapore': 'CST-8', 'Japan': 'JST-9',
  'Sydney': 'AEST-10AEDT,M10.1.0,M4.1.0/3', 'New Zealand': 'NZST-12NZDT,M9.5.0,M4.1.0/3', 'US Eastern': 'EST5EDT,M3.2.0,M11.1.0',
  'US Central': 'CST6CDT,M3.2.0,M11.1.0', 'US Mountain': 'MST7MDT,M3.2.0,M11.1.0', 'US Pacific': 'PST8PDT,M3.2.0,M11.1.0' };
const AWAY = "The screen isn't answering.", fields = [...set.querySelectorAll("[name]")];
let last, filled, missed = 0, asking, drawn, before, until = 0, lines = {}, timers = {};
const put = (e, text) => { if (e.textContent !== text) e.textContent = text; };  // so a screen reader only hears what is new
const some = (n, word) => `${n} ${word}${n === 1 ? "" : "s"}`;
async function call(method, path, body) {
  const stop = new AbortController(), t = setTimeout(() => stop.abort(), 6000);
  let r, j;
  try { r = await fetch(path, { method, body: body && JSON.stringify(body), signal: stop.signal }); j = await r.json(); }
  catch { throw Error(AWAY); } finally { clearTimeout(t); }
  if (!r.ok) throw Object.assign(Error(j.message), { locked: r.status === 401 });
  return j;
}

// Settings. A tap saves at once; typing waits for its button
for (const e of all("select[name=timezone]")) e.replaceChildren(...Object.entries(ZONES).map(z => new Option(...z)));
for (const e of set.querySelectorAll(".row > div:first-child, form > div")) { const o = make("span", "", "said"); o.setAttribute("role", "status"); e.append(" ", o); }
function show() {
  $("level").textContent = $("bright").value + "%";
  for (const e of all("[data-if]")) e.hidden = !fields.find(f => f.name === e.dataset.if).checked;
}
function fill() {
  for (const f of fields) if (f.name in last.settings) { const v = last.settings[f.name]; if (f.type === "radio") f.checked = f.value === "" + v; else if (f.type === "checkbox") f.checked = v; else f.value = v; }
  show();
}
async function save(f, value) {
  const said = f.closest(".row, form").querySelector(".said"), say = (t, bad) => { said.textContent = t; said.classList.toggle("bad", !!bad); };
  say("Saving");
  try {
    await call("POST", "/api/v1/settings", { [f.name]: value });
    if (f.name === "password") { f.value = ""; last.settings.has_password = true; } else last.settings[f.name] = value;
    say("Saved"); setTimeout(() => said.textContent === "Saved" && say(""), 4000);
  } catch (x) { say("Not saved. " + x.message, true); if (!f.form) { fill(); filled = false; } }
}
set.oninput = show;
set.onchange = ({ target: f }) => {
  if (!f.name || f.form || !f.value) return;
  clearTimeout(timers[f.name]);
  timers[f.name] = setTimeout(() => save(f, f.type === "checkbox" ? f.checked : typeof last.settings[f.name] === "number" ? +f.value : f.value), 400);
};
set.addEventListener("focusout", ({ target: f }) => { if (f.type === "time" && !f.value) f.value = last.settings[f.name]; });  // a time left empty goes back
set.onsubmit = e => { e.preventDefault(); const f = e.target.querySelector("[name]"); save(f, f.value); };
$("show").onchange = () => $("password").type = $("show").checked ? "text" : "password";
if ($("test")) $("test").onclick = () => { const said = $("test").closest(".row").querySelector(".said"); call("POST", "/api/v1/test").then(s => { put(said, "Look at the screen"); draw(s); }, x => put(said, x.message)); setTimeout(() => put(said, ""), 5000); };

// What the screen is doing
function draw(s) {
  const v = s.screen, cards = v.cards, n = cards.length, k = s.computers.length, first = !k && !n && v.scene === "idle", list = v.scene === "working" && n > 1;
  last = s;
  $("now").dataset.scene = v.scene;
  put($("what"), "On the screen now"); put($("who"), first ? "Connect your first computer" : "Connected computers");
  $("now").hidden = first; $("intro").hidden = !first; $("connect").classList.toggle("main", first);
  document.title = s.settings.name; put($("title"), s.settings.name); put($("net"), "Online"); $("net").className = "";
  put($("head"), v.waiting > 1 ? v.waiting + " need you" : v.scene === "idle" ? "Ready" : list ? some(n, (all("[data-one]")[0] || { dataset: { one: "item" } }).dataset.one) : v.title);
  put($("sub"), [v.scene === "idle" ? some(k, "computer") + " connected" : v.scene === "test" ? "Test alert" : list ? "" : v.detail, n < 2 && v.scene !== "test" && v.computer, v.dim && "Dimmed for quiet hours"].filter(Boolean).join(" \xb7 "));
  $("cards").replaceChildren(...(v.scene === "test" ? [] : cards).map(c => { const li = make("li", ""); li.append(make("b", c.name), make("span", n > 1 ? c.title : ""), make("i", c.number)); return li; }));
  put($("locked"), s.settings.has_password ? "A password is set." : "None is set, so anyone on your Wi-Fi can open this page.");
  put($("where"), "http://" + s.address);
  if (!filled) { filled = true; fill(); }
  $("link").hidden = set.hidden = false;
  people(s.computers);
  if (before && s.computers.some(c => !before.includes(c.id))) { put($("told"), s.computers.find(c => !before.includes(c.id)).name + " is connected."); shut(); }
  if (until) { const late = Date.now() > until; put($("wait"), late ? "This line has expired." : "Waiting for the computer. The line works once, for 10 minutes."); }
}
const heard = t => t === undefined ? "Not heard from since the screen started" : "Heard from " + (t < 60 ? "just now" : t < 3600 ? some(t / 60 | 0, "minute") + " ago" : t < 86400 ? some(t / 3600 | 0, "hour") + " ago" : some(t / 86400 | 0, "day") + " ago");
function people(list) {
  const key = asking + list.map(c => c.id + c.name).join();
  if (key !== drawn) $("computers").replaceChildren(...list.map(c => {
    const li = make("li", ""), text = make("div", ""), off = make("button", "Disconnect");
    if (asking === c.id) {
      const keep = make("button", "Keep");
      text.append(make("b", `Disconnect ${c.name}?`), make("small", "The screen stops showing it. To bring it back, connect it again."));
      off.className = "risk"; text.className = "ask";
      off.onclick = async () => { asking = 0; try { draw(await call("DELETE", "/api/v1/computers?id=" + c.id)); put($("told"), c.name + " is disconnected."); $("connect").focus(); } catch (x) { people(last.computers); put($("told"), x.message); } };
      keep.onclick = () => { ask(0); $("off" + c.id).focus(); };
      li.append(text, keep, off);
    } else {
      off.id = "off" + c.id; off.setAttribute("aria-label", "Disconnect " + c.name);
      off.onclick = () => { ask(c.id); $("computers").querySelector(".risk").previousSibling.focus(); };
      text.append(make("b", c.name), make("small", "")); li.append(text, off);
    }
    return li;
  }));
  drawn = key;
  list.forEach((c, i) => c.id !== asking && put($("computers").children[i].querySelector("small"), heard(c.seconds_ago)));
  $("full").hidden = list.length < 8;
}
function ask(id) { asking = id; people(last.computers); }

// Connecting a computer
function kind(os) { for (const e of all("[data-os]")) e.hidden = e.dataset.os !== os; $("line").value = lines[os] || ""; $("copy").textContent = os === "windows" ? "Select the line" : "Copy the line"; put($("copied"), ""); }
async function code() {
  try { lines = await call("POST", "/api/v1/code"); } catch (x) { return put($("told"), x.message); }
  until = Date.now() + lines.seconds * 1000;
  $("file").href = lines.windows_file; $("file").download = `deskglance-${lines.code}.ps1`;
  kind(document.querySelector("[name=os]:checked").value);
  reveal(false);
  put($("wait"), "Waiting for the computer. The line works once, for 10 minutes.");
}
function reveal(phone) {
  before = before || last.computers.map(c => c.id);
  $("phone").hidden = !phone; $("how").hidden = $("fresh").hidden = phone; $("connect").hidden = true; put($("told"), "");
  if ($("steps").hidden) { $("steps").hidden = false; $("steps").firstChild.focus(); }
}
function shut() { const inside = $("steps").contains(document.activeElement); $("steps").hidden = true; $("connect").hidden = false; before = until = 0; if (inside) $("connect").focus(); }
document.querySelector(`[value=${/Win/.test(navigator.userAgent) ? "windows" : "unix"}]`).checked = true;
for (const e of all("[name=os]")) e.onchange = () => kind(e.value);
$("connect").onclick = () => /Mobi|Android/.test(navigator.userAgent) ? reveal(true) : code();
$("here").onclick = $("fresh").onclick = code;
$("close").onclick = shut;
$("copy").onclick = () => {
  $("line").select();
  put($("copied"), "Now press Ctrl+C or Cmd+C");
  // Blockers such as uBlock Origin warn about any page that copies a PowerShell line by itself, as scams do. So on Windows the person copies it
  if (!document.querySelector("[name=os][value=windows]").checked) document.execCommand("copy");  // the newer way to copy needs https
};
$("line").oncopy = () => put($("copied"), "Copied");  // only when it really was: a blocker can make the line above claim success

function lost(head, sub, scene = "lost") { $("now").hidden = false; $("now").dataset.scene = scene; put($("what"), "Connection"); put($("head"), head); put($("sub"), sub); $("cards").replaceChildren(); $("net").className = "bad"; put($("net"), "Not answering"); }
(async function look() {
  if (!last || !document.hidden) try { draw(await call("GET", "/api/v1/status")); missed = 0; }
  catch (x) {
    if (x.locked) { lost("This screen has a password", "Open the page again to enter it. Any user name works.", "needs_you"); return put($("net"), "Locked"); }
    if (++missed > 1) lost("The screen isn't answering", "Check that it has power, and that this device is on the same Wi-Fi. This page keeps trying. If it still doesn't work, open the address shown on the screen.");
  }
  setTimeout(look, 2000);
})();
