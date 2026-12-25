// Clicks through the installer's page in a hidden browser with a throwaway profile. Used by test_installer.py browser
// node browse_installer.mjs <address> <folder for the profile and pictures>
import { spawn } from "node:child_process";
import { existsSync, writeFileSync } from "node:fs";
const [address, folder] = process.argv.slice(2), wait = ms => new Promise(r => setTimeout(r, ms));
const say = (what, is, must) => { console.log((is ? "ok " : "FAILED ") + what); if (must && !is) throw Error("stopped there"); };
const exe = ["C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe", "C:/Program Files/Google/Chrome/Application/chrome.exe"].find(existsSync);
const browser = spawn(exe, ["--headless=new", "--remote-debugging-port=0", `--user-data-dir=${folder}/profile`, "--no-first-run", "--disable-extensions", "--window-size=420,1000", "about:blank"], { stdio: ["ignore", "ignore", "pipe"] });
try {
  const port = await new Promise((done, fail) => { let t = ""; browser.stderr.on("data", d => { t += d; const m = t.match(/ws:\/\/127\.0\.0\.1:(\d+)/); if (m) done(m[1]); }); setTimeout(() => fail(Error("no browser")), 20000); });
  const tab = (await (await fetch(`http://127.0.0.1:${port}/json`)).json()).find(t => t.type === "page");
  const ws = new WebSocket(tab.webSocketDebuggerUrl); await new Promise(r => ws.onopen = r);
  let id = 0; const waiting = {}, errors = [];
  ws.onmessage = m => { const j = JSON.parse(m.data); if (j.id) waiting[j.id](j.result); else if (j.method === "Runtime.exceptionThrown") errors.push(j.params.exceptionDetails.exception?.description || "?"); };
  const cdp = (method, params = {}) => new Promise(r => { waiting[++id] = r; ws.send(JSON.stringify({ id, method, params })); });
  const js = async expression => (await cdp("Runtime.evaluate", { expression, awaitPromise: true, returnByValue: true })).result.value;
  const until = async (expression, seconds) => { for (const end = Date.now() + seconds * 1000; Date.now() < end; await wait(100)) if (await js(expression)) return true; return false; };
  const seen = q => `(e => !!e && e.checkVisibility())(document.querySelector("${q}"))`, text = q => js(`document.querySelector("${q}").innerText`);
  const picture = async name => writeFileSync(`${folder}/${name}.png`, Buffer.from((await cdp("Page.captureScreenshot", { captureBeyondViewport: true })).data, "base64"));
  await cdp("Runtime.enable"); await cdp("Page.enable");
  await cdp("Page.navigate", { url: address });
  say("the page says plainly that the list can't be reached", await until(seen("#lost"), 25) && (await text("#losttitle")).includes("can't be reached"));
  say("and still offers to install a file by hand", await js(seen("#file") + ` || !!document.querySelector("#file").closest("details").checkVisibility()`));
  await picture("lost");
  console.log("SITE"); await wait(1500);
  await js(`document.querySelector("#again").click()`);
  say("trying again finds the list", await until(seen("#pick"), 10), true);
  // As at the very first trial: a list with nothing finished in it, only versions for testers
  await js(`real = LIST; LIST = { ...LIST, versions: LIST.versions.map(v => ({ ...v, state: "test" })) }; show()`);
  say("with only test versions, it says so and offers them", await js(seen("#testers")) && !(await js(seen("#pick"))));
  await js(`document.querySelector("#testers").click()`);
  say("and pressing that shows them", await js(seen("#go")) && !(await js(seen("#lost"))) && (await text("#about")).includes("a test version"));
  await js(`LIST = real; $("tests").checked = false; want = { integration: "", design: "", number: "" }; show()`);
  say("what isn't ready can't be chosen", await js(`document.querySelector("input[value=spotify]").disabled`));
  say("the newest finished version is picked", (await text("#about")) === "Version 0.2.0, the newest");
  await js(`document.querySelector("input[value=server]").click()`);
  say("the server has no looks to choose", await js(`!document.querySelector("#designs").children.length && document.querySelector("#nolook").textContent.length > 20`));
  await js(`document.querySelector("input[value=claude]").click(); document.querySelector("input[value=y2k-desktop]").click()`);
  say("the button's words follow the choice", (await text("#what")) === "Claude with Y2K Desktop");
  say("it warns about the photos first", (await text("#warn")).includes("photos"));
  await wait(1500);
  say("the looks play", await js(`(c => c && c.getContext("2d").getImageData(0, 0, 240, 240).data.some(v => v && v < 255))(document.querySelector("#designs canvas"))`));
  await picture("choose");
  await js(`document.querySelector("#go").click()`);
  say("the file is sent, and it asks for a yes", await until(seen("#confirm"), 60), true);
  say("saying what can't be undone", (await text("#risk")).includes("can't be undone") && !(await js(seen("#stranger"))));
  await picture("confirm");
  await js(`document.querySelector("#install").click()`);
  say("the page sees the new firmware arrive", await until(seen("#done"), 60) && (await text("#end")).startsWith("Done."));
  await picture("done");
  say("no errors on the page", !errors.length); if (errors.length) console.log(errors.join("\n"));
  await cdp("Browser.close");
} catch (e) { say("the browser test runs: " + e, false); } finally { browser.kill(); }
