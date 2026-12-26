"""The website's build, with made-up releases:  .venv/Scripts/python tests/test_site.py
Needs Node, and builds the previews if they aren't there yet. Nothing is sent anywhere, and the real releases are never read."""
import contextlib, functools, hashlib, http.server, importlib.util, io, json, os, shutil, struct, subprocess, sys, tempfile, threading
from pathlib import Path
from check import check, run

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parent
spec = importlib.util.spec_from_file_location("make_site", PROJECT / "site/make.py")
site = importlib.util.module_from_spec(spec)
spec.loader.exec_module(site)
os.environ.pop("GITHUB_ACTIONS", None)
WORK = Path(tempfile.mkdtemp(prefix="deskglance-site-"))
OUT, SHOP, PREVIEWS = WORK / "out", WORK / "releases", WORK / "previews"
PAIRS = ["claude/liquid-glass", "claude/y2k-desktop"]


def firmware(integration="claude", design="liquid-glass", number="0.1.0", chip=12, board="SDC2", mark=b"DESKGLANCE-APP", magic=0xABCD5432, extra=b""):
    """The start of a DeskGlance file, some filling, and the fingerprint every program ends with."""
    head = bytearray(24)
    head[0], head[1], head[23] = 0xE9, 1, 1
    struct.pack_into("<H", head, 12, chip)
    record = struct.pack("<I", magic) + bytes(12) + number.encode().ljust(32, b"\0") + b"deskglance".ljust(208, b"\0")
    words = b"".join(w.encode().ljust(n, b"\0") for w, n in ((board, 16), (integration, 24), (integration.title(), 24), (design, 24), (design.title(), 24)))
    data = bytes(head) + bytes(8) + record + mark.ljust(15, b"\0") + b"\1" + words + extra + bytes(5000)
    return data + hashlib.sha256(data).digest()


def installer(number="1", says=b'"rehearsal":false', address=site.ADDRESS, **more):
    return firmware("installer", "", number, extra=says + b"\0" + address + b"\0", **more)


def versions(*wanted):
    return [{"number": n, "state": s, "files": files} for n, s, files in wanted]


def attempt(listed=(), files=None, catalogue=None, says=None):
    """Builds a site from these files and versions. Returns the list, or why it was refused."""
    shutil.rmtree(SHOP, ignore_errors=True)
    SHOP.mkdir()
    for path, data in (files or {}).items():
        (SHOP / path).parent.mkdir(exist_ok=True)
        (SHOP / path).write_bytes(data)
    if says:
        found = site.releases(SHOP)
        says(found)
        (SHOP / "releases.json").write_text(json.dumps(list(found.values())))
    whole = json.loads((PROJECT / "site/catalogue.json").read_text(encoding="utf-8"))
    whole["versions"] = list(listed)
    (WORK / "catalogue.json").write_text(json.dumps({**whole, **(catalogue or {})}))
    with contextlib.redirect_stdout(io.StringIO()) as attempt.said:
        try:
            return site.make(WORK / "catalogue.json", OUT, SHOP, PREVIEWS)
        except site.Refused as e:
            return str(e)


def named(number, *pairs, **more):
    return {f"v{number}/SDC2-deskglance-{p.replace('/', '-')}-{number}.bin": firmware(*p.split("/"), number, **more) for p in pairs or PAIRS}


INSTALLER = "installer-v1/SDC2-deskglance-installer-1.bin"
page = lambda name="index.html": (OUT / name).read_text(encoding="utf-8")


def refused(what, why, *a, **k):
    got = attempt(*a, **k)
    check("refuses " + what, isinstance(got, str) and why in got, got)
    check("and leaves no site behind, after " + what, not OUT.exists())


def node(case, *more):
    done = subprocess.run(["node", str(HERE / "test_site_page.mjs"), str(OUT), case, *more], capture_output=True, text=True, encoding="utf-8", timeout=60)
    lines = done.stdout.splitlines()
    check(f"the installer page's own code ran on the {case} list", done.returncode == 0 and lines, done.stderr)
    for line in lines:
        check(line.removeprefix("FAILED ").removeprefix("ok "), line.startswith("ok "))


def previews():
    PREVIEWS.mkdir()
    for design, script in site.PREVIEWS.items():
        built = PROJECT / f"tests/build/{design}.wasm"
        if not built.exists():
            subprocess.run([sys.executable, str(HERE / script)], check=True)
        shutil.copyfile(built, PREVIEWS / f"{design}.wasm")


def nothing_yet():
    got = attempt()
    check("with no releases there is still a site, with a list of no versions", isinstance(got, dict) and got["versions"] == [] and "installer" not in got, got)
    check("the home page says it isn't released", "Not released yet" in page())
    text = page("install/index.html")
    check("the install page says so too, and offers no download", "There is no installer to download yet" in text and ".bin" not in text)
    check("nothing is left unfilled", not any(x in page() + text for x in ("{{", "<!--")))
    node("empty")


def the_real_catalogue():
    try:
        catalogue = site.read_catalogue(PROJECT / "site/catalogue.json")
    except site.Refused as e:
        return check("site/catalogue.json is right", False, e)
    files = {}
    for v in catalogue["versions"]: files |= named(v["number"], *v["files"])
    got = attempt(catalogue["versions"], files)
    check("site/catalogue.json makes a good list", isinstance(got, dict), got)


def released():
    listed = versions(("0.2.0", "ready", PAIRS), ("0.10.0", "test", PAIRS[:1]), ("0.9.0", "withdrawn", PAIRS[1:]), ("0.1.0", "ready", PAIRS))
    files = named("0.2.0") | named("0.10.0", PAIRS[0]) | named("0.9.0", PAIRS[1]) | named("0.1.0") | {INSTALLER: installer(), "installer-v2/SDC2-deskglance-installer-2.bin": installer("2")}
    got = attempt(listed, files)
    check("a full site is made", isinstance(got, dict), got)
    check("newest version first, by number and not by letters", [v["number"] for v in got["versions"]] == ["0.10.0", "0.9.0", "0.2.0", "0.1.0"])
    check("the newest installer is at the permanent place", (OUT / site.INSTALLER).read_bytes() == installer("2") and got["installer"]["number"] == 2)
    check("the pages are ready to use", "Ready to install" in page() and 'href="SDC2-deskglance-installer.bin"' in page("install/index.html"))
    check("a withdrawn version isn't offered on the page", "0.9.0" not in page("install/index.html") and "0.10.0: test version" in page("install/index.html"))
    node("full")
    got = attempt(versions(("0.1.0", "test", PAIRS)), named("0.1.0") | {INSTALLER: installer()})
    check("with only test versions the pages say it is being tested", isinstance(got, dict) and "Still being tested" in page() and "For testers only" in page("install/index.html"), got)
    node("test")
    got = attempt([], named("0.1.0"))
    check("a release missing from the catalogue isn't offered, and it says so", isinstance(got, dict) and not got["versions"] and "v0.1.0 isn't in" in attempt.said.getvalue(), got)
    got = attempt([{**versions(("0.1.0", "test", PAIRS))[0], "notes": "<script>"}], named("0.1.0"))
    check("notes are shown as text", isinstance(got, dict) and "&lt;script&gt;" in page("install/index.html"), got)


def refusals():
    one = versions(("0.1.0", "test", PAIRS))
    good, name = named("0.1.0"), "v0.1.0/SDC2-deskglance-claude-liquid-glass-0.1.0.bin"
    but = lambda **k: good | {name: firmware(**k)}
    def change(**k):
        return lambda found: found["v0.1.0"]["assets"][0].update(k)
    refused("a version that is listed but not released", "no release v0.1.0", one)
    refused("a version whose release is only a draft", "no release v0.1.0", one, good, says=lambda f: f["v0.1.0"].update(draft=True))
    refused("a missing file", "has no file", one, named("0.1.0", PAIRS[0]))
    refused("a size that isn't GitHub's", "GitHub says", one, good, says=change(size=5))
    refused("a fingerprint that isn't GitHub's", "doesn't match the SHA-256", one, good, says=change(digest="sha256:" + "0" * 64))
    refused("a file GitHub gives no fingerprint for", "no SHA-256", one, good, says=change(digest=None))
    refused("a file bigger than a slot", "over the limit", one, but(extra=bytes(1500 * 1024)))
    refused("a file with another design inside", "says it is", one, but(design="y2k-desktop"))
    refused("a file with another integration inside", "says it is", one, but(integration="spotify"))
    refused("a file with another version inside", "says it is", one, but(number="0.1.1"))
    refused("a trial version under an ordinary name", "is a trial version", one, but(number="0.1.0-trial"))
    refused("a file for another box", "says it is", one, but(board="SDPRO"))
    refused("a file for another chip, such as a simulated one", "different kind of chip", one, but(chip=5))
    refused("another project's file", "DeskGlance's", one, but(mark=b"SOMETHING-ELSE"))
    refused("a file for a cable", "with a cable", one, but(magic=0))
    refused("a damaged file", "damaged", one, good | {name: good[name][:-40] + b"x" + good[name][-39:]})
    refused("something that isn't a program", "isn't a program", one, good | {name: b"hello"})
    for number in ("0.2", "0.2.0-beta.1", "v0.2.0", "0.02.0", "0.2.0 ", 2, None):
        refused(f"the version number {number!r}", "plain version number", versions((number, "test", PAIRS)))
    refused("an unknown state", "the state must be", versions(("0.1.0", "redy", PAIRS)), good)
    refused("a version with no files", "at least one pair", versions(("0.1.0", "test", [])), good)
    refused("the same version twice", "same number", one + one, good)
    refused("the same pair twice", "the same pair", versions(("0.1.0", "test", PAIRS[:1] * 2)), good)
    refused("a pair the catalogue doesn't know", "isn't in the catalogue", versions(("0.1.0", "test", ["spotify/liquid-glass"])), named("0.1.0", "spotify/liquid-glass"))
    refused("a design with no preview", "doesn't know how to build", catalogue={"designs": [{"id": "new", "name": "New"}]})
    refused("an integration with no name", "plain id and a name", catalogue={"integrations": [{"id": "claude", "about": "x", "needs": "x"}]})
    refused("a catalogue with a part missing", "needs integrations", catalogue={"designs": None})


def installers():
    refused("a rehearsal under the installer's name", "rehearsal", files={INSTALLER: installer(says=b'"rehearsal":true')})
    refused("an installer that can't be told from a rehearsal", "rehearsal", files={INSTALLER: installer(says=b"")})
    refused("a release holding only a file named as a rehearsal", "has no file", files={"installer-v1/SDC2-deskglance-rehearsal-1.bin": installer()})
    refused("an installer that reads its list from a test server", "doesn't read its list", files={INSTALLER: installer(address=b"http://127.0.0.1:8099/list.json")})
    refused("an installer with another number inside", "says it is", files={INSTALLER: installer("2")})
    refused("an ordinary version as the installer", "says it is", files={INSTALLER: firmware(number="1")})
    refused("an installer too big for the factory's page", "over the limit", files={INSTALLER: installer(says=b'"rehearsal":false' + bytes(765728))})
    refused("a damaged installer", "damaged", files={INSTALLER: installer()[:-1] + b"x"})


def the_list_itself():
    """The last check before publishing, on lists the build would never make."""
    whole = attempt(versions(("0.1.0", "ready", PAIRS)), named("0.1.0") | {INSTALLER: installer()})
    def wrong(what, change):
        made = json.loads(json.dumps(whole))
        change(made)
        try:
            site.check_list(made, OUT)
            check("the list's check refuses " + what, False)
        except site.Refused:
            check("the list's check refuses " + what, True)
    site.check_list(whole, OUT)
    first = lambda m: m["versions"][0]["files"][0]
    wrong("another format", lambda m: m.update(format=2))
    wrong("no format", lambda m: m.pop("format"))
    wrong("no list of versions", lambda m: m.pop("versions"))
    wrong("a missing file", lambda m: first(m).update(file="files/gone.bin"))
    wrong("a file on another site", lambda m: first(m).update(file="https://example.com/x.bin"))
    wrong("a file outside the site", lambda m: first(m).update(file="../x.bin"))
    wrong("the wrong size", lambda m: first(m).update(size=1))
    wrong("the wrong fingerprint", lambda m: first(m).update(sha256="0" * 64))
    wrong("a fingerprint in capitals", lambda m: first(m).update(sha256=first(m)["sha256"].upper()))
    wrong("another storage layout", lambda m: first(m).update(layout=2))
    wrong("a version number that isn't plain", lambda m: m["versions"][0].update(number="0.1"))
    wrong("an unknown state", lambda m: m["versions"][0].update(state="new"))
    wrong("a missing preview", lambda m: m["designs"][0].update(preview="designs/gone.wasm"))
    wrong("a missing installer", lambda m: m["installer"].update(file="install/gone.bin"))


def from_github():
    """The way releases are really read, from a stand-in for GitHub: page by page, and without the token on the files themselves."""
    data, seen, name = firmware(), [], "SDC2-deskglance-claude-liquid-glass-0.1.0.bin"
    class GitHub(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            seen.append((self.path, self.headers.get("Authorization")))
            asset = {"name": name, "size": len(data), "digest": "sha256:" + hashlib.sha256(data).hexdigest(), "browser_download_url": f"http://127.0.0.1:{self.server.server_port}/file"}
            many = [{"tag_name": f"old-{i}", "draft": False, "assets": []} for i in range(99)] + [{"tag_name": "v9.9.9", "draft": True, "assets": []}]
            body = data if self.path == "/file" else json.dumps(many if self.path.endswith("page=1") else [{"tag_name": "v0.1.0", "draft": False, "assets": [asset]}]).encode()
            self.send_response(200); self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)
        def log_message(self, *a): pass
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), GitHub)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    real, before = site.API, os.environ.get("GITHUB_TOKEN")
    site.API, os.environ["GITHUB_TOKEN"] = f"http://127.0.0.1:{server.server_port}", "pretend"
    try:
        found = site.releases()
        check("releases are read page by page, without the drafts", len(found) == 100 and "v0.1.0" in found and "v9.9.9" not in found, len(found))
        check("a file is fetched whole", site.fetch(found["v0.1.0"], name, site.MOST) == data)
        check("the token goes to GitHub's list only", [bool(a) for _, a in seen] == [True, True, False], seen)
        server.shutdown(); server.server_close()
        try:
            site.releases()
            check("refuses when GitHub can't be reached", False)
        except site.Refused as e:
            check("refuses when GitHub can't be reached", "couldn't be read" in str(e), e)
    finally:
        site.API = real
        os.environ.pop("GITHUB_TOKEN") if before is None else os.environ.update(GITHUB_TOKEN=before)


def nothing_else_harmed():
    other = WORK / "other"
    other.mkdir()
    (other / "mine.txt").write_text("x")
    try:
        site.make(PROJECT / "site/catalogue.json", other, SHOP, PREVIEWS)
    except site.Refused:
        pass
    check("a folder that isn't a site is never emptied", (other / "mine.txt").exists())


try:
    run(previews, nothing_yet, the_real_catalogue, released, refusals, installers, the_list_itself, from_github, nothing_else_harmed)
finally:
    shutil.rmtree(WORK, ignore_errors=True)
