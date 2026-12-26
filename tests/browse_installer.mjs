// Clicks through the installer's page in a hidden browser. Used by test_installer.py browser
// node browse_installer.mjs <address> <folder for the profile and pictures>
import { browse, say, wait } from "./browser.mjs";
const [address, folder] = process.argv.slice(2);
await browse(address, folder, async ({ js, until, seen, text, picture }) => {
  say("the page says plainly that the list can't be reached", await until(seen("#lost"), 25) && (await text("#losttitle")).includes("can't be reached"));
  say("and still offers to install a file by hand", await js(seen("#file") + ` || !!document.querySelector("#file").closest("details").checkVisibility()`));
  say("and says there too that there's no way back", await js(seen("#warn")) && (await text("#warn")).includes("no way back"));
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
  say("it says first that there's no way back", (await text("#warn")).includes("no way back"));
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
});
