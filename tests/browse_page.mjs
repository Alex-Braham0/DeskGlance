// Clicks through the screen's own pages. Used by test_page.py, which acts on the words in capitals
// node browse_page.mjs <settings or updates> <address> <folder for the profile>
import { browse, say } from "./browser.mjs";
const [part, address, folder] = process.argv.slice(2);
const post = async (path, body, key) => (await fetch(address + path, { method: "POST", body: JSON.stringify(body), headers: key ? { Authorization: "Bearer " + key } : {} })).json();
const settings = async () => (await (await fetch(address + "api/v1/status")).json()).settings;
const becomes = async (name, value) => { for (const end = Date.now() + 5000; Date.now() < end; await new Promise(r => setTimeout(r, 50))) if ((await settings())[name] === value) return true; return false; };

if (part === "settings") await browse(address, folder, async ({ js, until, seen, text, click, says, signIn }) => {
  say("a new screen asks for its first computer", await until(seen("#intro"), 10) && !(await js(seen("#now"))), true);
  await click("#connect");
  say("the steps offer a file and a line for Windows", await until(`document.querySelector("#line").value.includes("powershell")`, 5) && await js(`/^\\/connect\\/\\w{6}\\.ps1$/.test(document.querySelector("#file").getAttribute("href"))`));
  await click("input[value=unix]");
  say("and another line for Mac and Linux", (await js(`document.querySelector("#line").value`)).startsWith("curl ") && !(await js(seen("#file"))));
  const code = (await js(`document.querySelector("#line").value`)).match(/connect\/(\w{6})/)[1], pair = async (code, n) => (await post("api/v1/pair", { code, computer: n, machine: n })).key;
  const key = await pair(code, "Studio <b>PC</b>");
  say("the page sees it connect, and closes the steps", await says("#told", "Studio <b>PC</b> is connected.") && !(await js(seen("#steps"))));
  say("a computer's name is shown as text", await js(`!document.querySelector("#computers b b")`));

  const send = (event, more = {}) => post("api/v1/event", { event, at: Date.now(), session: "s1", turn: "t1", project: "<img src=x>", activity: "command", ...more }, key);
  await send("prompt"); await send("approval");
  say("a request shows, with what it wants", await says("#head", "Needs you") && (await text("#sub")).startsWith("Wants to run a command"));
  say("a project's name is shown as text", (await text("#cards")).includes("<img src=x>") && await js(`!document.querySelector("#cards img")`));
  await send("approval", { session: "s2", project: "two" });
  say("two requests are counted", await says("#head", "2 need you"));
  await send("ended"); await send("prompt", { session: "s3", project: "three", at: Date.now() + 1 }); await send("batch_done", { session: "s2", project: "two", at: Date.now() + 1 });
  say("two at work are counted as sessions", await says("#head", "2 sessions"));
  await click("#test");
  say("a test alert shows here too", await says("#sub", "Test alert"));

  await js(`document.querySelector("#set details").open = true; $("bright").value = 35; $("bright").dispatchEvent(new Event("input", { bubbles: true })); $("bright").dispatchEvent(new Event("change", { bubbles: true }))`);
  say("brightness saves by itself", await becomes("brightness", 35) && (await text("#level")) === "35%");
  await click("[name=flash][value=gentle]"); say("so does the flash", await becomes("flash", "gentle"));
  await click("[name=keep_minutes][value='15']"); say("and how long a finish stays", await becomes("keep_minutes", 15));
  say("quiet hours are hidden until wanted", !(await js(seen("#from"))));
  await click("#quiet"); say("then offered, and saved", await js(seen("#from")) && await becomes("quiet", true));
  await js(`$("zone").value = ZONES.Japan; $("zone").dispatchEvent(new Event("change", { bubbles: true }))`); say("the time zone saves", await becomes("timezone", "JST-9"));
  await js(`$("name").value = "Desk"; $("name").form.requestSubmit()`);
  say("the name saves with its button, and becomes the title", await becomes("name", "Desk") && await says("#title", "Desk"));
  console.log("FULL"); await until("false", 0.5);
  await click("[name=flash][value=off]");
  say("when the screen can't save, the page says so and goes back", await until(`[...document.querySelectorAll(".said.bad")].some(e => e.textContent.startsWith("Not saved."))`, 5) && await until(`document.querySelector("[name=flash][value=gentle]").checked`, 5));
  console.log("ROOM"); await until("false", 0.5);

  await click("#computers button");
  say("disconnecting asks first", (await text("#computers")).includes("Disconnect Studio <b>PC</b>?"));
  await js(`document.querySelector("#computers .risk").previousSibling.click()`);
  say("and can be called off", await js(`!document.querySelector("#computers .risk") && document.querySelectorAll("#computers li").length === 1`));
  await click("#computers button"); await click("#computers .risk");
  say("or done", await says("#told", "is disconnected.") && (await send("prompt")).error === "not_connected");

  await signIn();
  await js(`$("password").value = "long enough 1"; $("password").form.requestSubmit()`);
  say("a new password locks the page for whoever doesn't know it", await says("#head", "This screen has a password", 10));
  await signIn("long enough 1"); await js(`location.reload()`);
  say("and opens it for whoever does", await says("#net", "Online", 10) && await until(`$("locked").textContent === "A password is set."`, 5));
  console.log("GONE");
  say("a screen that is switched off is noticed", await says("#head", "The screen isn't answering", 15));
}, "1000,1000");

if (part === "updates") await browse(address + "wifi", folder, async ({ js, until, seen, says, click }) => {
  const file = (name, size) => js(`{ const d = new DataTransfer(); d.items.add(new File([new Uint8Array(${size})], "${name}")); $("file").files = d.files; $("file").dispatchEvent(new Event("change")); }`);
  say("it says what is running, and how the chip is doing", await says("#version", "Claude, Liquid Glass, 0.1.0", 10) && await js(`$("health").textContent.includes("60 KB free")`), true);
  say("it lists the networks", await until(`[...$("nets").options].map(o => o.text).join() === "Home,Cafe (no password),Another network"`, 5));
  say("a hidden network's name can be typed", !(await js(seen("#name"))) && await js(`$("nets").value = "", $("nets").onchange(), true`) && await js(seen("#name")));
  const join = (name, password) => js(`$("name").value = "${name}"; $("password").value = "${password}"; $("join").requestSubmit()`);
  await join("Home", "short"); say("details the screen refuses are explained", await says("#joined", "8 to 63"));
  await join("Home", "wrong password"); say("a wrong password is explained", await says("#joined", "Wrong password. Check it and try again.", 10));
  await join("Home", "right password"); say("joining says where to go next", await says("#joined", "Joined Home. Put your phone back on that network, then open http://10.0.0.7", 10));

  await click("#send"); say("installing needs a file", await says("#updated", "Choose a file first."));
  await file("big.bin", 900000); await click("#send"); say("a file bigger than the slot isn't even sent", await says("#updated", "too big"));
  await file("bad.bin", 1000); await click("#send"); say("a refused file is explained", await says("#updated", "damaged") && !(await js(seen("#anyway"))));
  await file("other.bin", 2000); await click("#send"); say("another project's file may be insisted on", await until(seen("#anyway"), 5));
  await click("#anyway"); say("and is then installed", await says("#updated", "Done. It's working.", 20));
  await file("fails.bin", 3000); await click("#send"); say("a version that was undone is told apart", await says("#updated", "That version failed, so the old one is back.", 20));
  await file("crashes.bin", 4000); await click("#send"); say("so is one that keeps crashing", await says("#updated", "keeps crashing", 20));
  await click("#back"); say("going back with nothing there is explained", await says("#updated", "There is no previous"));
});
