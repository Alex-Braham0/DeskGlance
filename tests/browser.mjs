// A hidden browser with a throwaway profile, for the tests that click through our pages
import { spawn } from "node:child_process";
import { existsSync, writeFileSync } from "node:fs";
export const wait = ms => new Promise(r => setTimeout(r, ms));
export const say = (what, is, must) => { console.log((is ? "ok " : "FAILED ") + what); if (must && !is) throw Error("stopped there"); };

export async function browse(address, folder, steps, size = "420,1000") {
  const exe = ["C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe", "C:/Program Files/Google/Chrome/Application/chrome.exe"].find(existsSync);
  const browser = spawn(exe, ["--headless=new", "--remote-debugging-port=0", `--user-data-dir=${folder}/profile`, "--no-first-run", "--disable-extensions", `--window-size=${size}`, "about:blank"], { stdio: ["ignore", "ignore", "pipe"] });
  try {
    const port = await new Promise((done, fail) => { let t = ""; browser.stderr.on("data", d => { t += d; const m = t.match(/ws:\/\/127\.0\.0\.1:(\d+)/); if (m) done(m[1]); }); setTimeout(() => fail(Error("no browser")), 20000); });
    const tab = (await (await fetch(`http://127.0.0.1:${port}/json`)).json()).find(t => t.type === "page");
    const ws = new WebSocket(tab.webSocketDebuggerUrl); await new Promise(r => ws.onopen = r);
    let id = 0, password; const waiting = {}, errors = [];
    ws.onmessage = m => { const j = JSON.parse(m.data); if (j.id) waiting[j.id](j.result); else if (j.method === "Fetch.requestPaused") cdp("Fetch.continueRequest", { requestId: j.params.requestId });
      else if (j.method === "Fetch.authRequired") cdp("Fetch.continueWithAuth", { requestId: j.params.requestId, authChallengeResponse: password ? { response: "ProvideCredentials", username: "me", password } : { response: "CancelAuth" } });
      else if (j.method === "Runtime.exceptionThrown") errors.push(j.params.exceptionDetails.exception?.description || "?"); };
    const cdp = (method, params = {}) => new Promise(r => { waiting[++id] = r; ws.send(JSON.stringify({ id, method, params })); });
    const js = async expression => (await cdp("Runtime.evaluate", { expression, awaitPromise: true, returnByValue: true })).result.value;
    const until = async (expression, seconds) => { for (const end = Date.now() + seconds * 1000; Date.now() < end; await wait(50)) if (await js(expression)) return true; return false; };
    const seen = q => `(e => !!e && e.checkVisibility())(document.querySelector("${q}"))`, text = q => js(`document.querySelector("${q}").innerText`);
    const click = q => js(`document.querySelector("${q}").click()`), says = (q, words, seconds = 5) => until(`document.querySelector("${q}").innerText.includes(${JSON.stringify(words)})`, seconds);
    const signIn = async with_ => { password = with_; await cdp("Fetch.enable", { handleAuthRequests: true }); };  // answers the browser's own box for a password. Without one it presses Cancel
    const picture = async name => writeFileSync(`${folder}/${name}.png`, Buffer.from((await cdp("Page.captureScreenshot", { captureBeyondViewport: true })).data, "base64"));
    await cdp("Runtime.enable"); await cdp("Page.enable");
    await cdp("Page.navigate", { url: address });
    await steps({ js, until, seen, text, click, says, signIn, picture, cdp });
    say("no errors on the page", !errors.length); if (errors.length) console.log(errors.join("\n"));
    await cdp("Browser.close");
  } catch (e) { say("the browser test runs: " + e, false); } finally { browser.kill(); }
}
