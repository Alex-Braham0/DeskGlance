"""Makes the whole website in site/build:  .venv/Scripts/python site/make.py
  --offline FOLDER   take the releases from a folder instead of GitHub: FOLDER/v0.1.0/<files>, FOLDER/installer-v1/<file>
  --catalogue FILE   another catalogue
  --previews FOLDER  previews already built, as <design>.wasm, instead of building them
  --out FOLDER       somewhere else to put it. Whatever is there is replaced
It never sends anything anywhere. If anything is wrong it says why, makes no site, and ends with an error."""
import argparse, hashlib, html, json, os, re, shutil, struct, subprocess, sys, urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parent
API = "https://api.github.com/repos/Alex-Braham0/DeskGlance"
ADDRESS = b"https://alex-braham0.github.io/DeskGlance/list.json"  # built into every installer, for good
INSTALLER = "install/SDC2-deskglance-installer.bin"               # its place on the website, for good
MOST, MOST_INSTALLER = 1500 * 1024, 765728                        # as in firmware/tools/check_build.py and firmware/installer/make.py
BOARD, LAYOUT, CHIP = "SDC2", 1, 12                               # 12 is Espressif's number for the ESP32-C2
STATES = {"ready": "Finished", "test": "Test version", "withdrawn": "Withdrawn"}
PREVIEWS = {"liquid-glass": "glass_web.py", "y2k-desktop": "desktop_web.py"}  # what builds each, as tests/build/<design>.wasm
NUMBER, ID = r"(?:0|[1-9][0-9]*)(?:\.(?:0|[1-9][0-9]*)){2}", r"[a-z0-9]+(?:-[a-z0-9]+)*"


class Refused(Exception):
    pass


def need(ok, why):
    if not ok:
        raise Refused(why)


def note(text):
    print(("::warning::" if os.environ.get("GITHUB_ACTIONS") else "Note: ") + text, flush=True)


# --- The catalogue

def read_catalogue(path):
    try:
        c = json.loads(path.read_text(encoding="utf-8"))
    except ValueError as e:
        raise Refused(f"{path.name} isn't valid JSON: {e}")
    need(isinstance(c, dict) and all(isinstance(c.get(k), list) and all(isinstance(x, dict) for x in c[k]) for k in ("integrations", "designs", "versions")),
         f"{path.name} needs integrations, designs and versions")
    for v in c["versions"]:
        n = v.get("number")
        need(isinstance(n, str) and re.fullmatch(NUMBER, n), f"{n!r} isn't a plain version number like 0.2.0. The installer would skip it")
        need(v.get("state") in STATES, f"{n}: the state must be ready, test or withdrawn, not {v.get('state')!r}")
        need(isinstance(v.get("notes", ""), str), f"{n}: the notes must be text")
        need(isinstance(v.get("files"), list) and v["files"] and all(isinstance(f, str) and f.count("/") == 1 for f in v["files"]),
             f'{n}: files must name at least one pair, such as "claude/liquid-glass"')
    return c


# --- The releases

def get(address, most, headers={}):
    try:
        with urllib.request.urlopen(urllib.request.Request(address, headers={"User-Agent": "site-build", **headers}), timeout=60) as r:
            data = r.read(most + 1)
    except OSError as e:
        raise Refused(f"{address} couldn't be read: {e}")
    need(len(data) <= most, f"{address} is bigger than expected")
    return data


def releases(folder=None):
    """Every published release by its tag, as GitHub describes it. Drafts are left out."""
    if folder:
        kept = folder / "releases.json"  # what GitHub would say, if a test wants it to differ from the files
        found = json.loads(kept.read_text(encoding="utf-8")) if kept.exists() else [
            {"tag_name": d.name, "assets": [{"name": f.name, "size": f.stat().st_size, "digest": "sha256:" + hashlib.sha256(f.read_bytes()).hexdigest()} for f in sorted(d.iterdir())]}
            for d in sorted(folder.iterdir()) if d.is_dir()]
    else:
        token, found = os.environ.get("GITHUB_TOKEN"), []
        headers = {"Accept": "application/vnd.github+json", **({"Authorization": "Bearer " + token} if token else {})}
        while len(found) % 100 == 0:
            more = json.loads(get(f"{API}/releases?per_page=100&page={len(found) // 100 + 1}", 50_000_000, headers))
            if not more: break
            found += more
    return {r["tag_name"]: r for r in found if not r.get("draft")}


def fetch(release, name, most, folder=None):
    """One file of a release, exactly as GitHub describes it."""
    tag = release["tag_name"]
    asset = next((a for a in release["assets"] if a["name"] == name), None)
    need(asset, f"Release {tag} has no file {name}")
    need(asset["size"] <= most, f"{name} is {asset['size']:,} bytes, over the limit of {most:,}")
    digest = asset.get("digest") or ""
    need(digest.startswith("sha256:"), f"GitHub gives no SHA-256 for {name}")
    if folder:
        path = folder / tag / name
        need(path.is_file(), f"Release {tag} has no file {name}")
        data = path.read_bytes()
    else:
        data = get(asset["browser_download_url"], most)  # public, so the token is never sent there
    need(len(data) == asset["size"], f"{name} is {len(data):,} bytes, but GitHub says {asset['size']:,}")
    need("sha256:" + hashlib.sha256(data).hexdigest() == digest, f"{name} doesn't match the SHA-256 GitHub gives")
    return data


# --- The firmware files

def about(data, name):
    """What a file says it is. The same checks as the screen's (firmware/installer/src/change.cpp), from firmware/lib/ms_core/src/about.h"""
    need(len(data) >= 416 and data[0] == 0xE9, f"{name} isn't a program for the screen")
    need(struct.unpack_from("<H", data, 12)[0] == CHIP, f"{name} is for a different kind of chip")
    need(struct.unpack_from("<I", data, 32)[0] == 0xABCD5432, f"{name} is for installing with a cable")
    need(data[288:303] == b"DESKGLANCE-APP\0" and data[303] >= 1, f"{name} doesn't say it is DeskGlance's")
    need(data[23] == 1 and hashlib.sha256(data[:-32]).digest() == data[-32:], f"{name} is damaged")
    text = lambda at, size: data[at:at + size].split(b"\0")[0].decode("ascii", "replace")
    return {"number": text(48, 32), "board": text(304, 16), "integration": text(320, 24), "design": text(368, 24)}


def version(entry, release, out, folder):
    """One version's entry in the list, with its files copied into the site."""
    number, files = entry["number"], []
    for pair in entry["files"]:
        integration, design = pair.split("/")
        name = f"SDC2-deskglance-{integration}-{design}-{number}.bin"
        data = fetch(release, name, MOST, folder)
        says = about(data, name)
        need(not says["number"].endswith("-trial"), f"{name} is a trial version, only for running once beside the factory's program. It must never be published")
        should = {"number": number, "board": BOARD, "integration": integration, "design": design}
        need(says == should, f"{name} says it is {says}")
        (out / "files" / name).write_bytes(data)
        files.append({"integration": integration, "design": design, "board": BOARD, "layout": LAYOUT, "file": "files/" + name, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()})
    made = {"number": number, "state": entry["state"]}
    if release.get("published_at"): made["date"] = release["published_at"][:10]
    if release.get("html_url"): made["notes"] = release["html_url"]
    return {**made, "files": files}


def installer(found, out, folder):
    """The newest published installer, copied to its permanent place. None if there isn't one."""
    numbers = [int(m[1]) for tag in found if (m := re.fullmatch(r"installer-v([1-9][0-9]*)", tag))]
    if not numbers:
        return None
    number = max(numbers)
    name = f"SDC2-deskglance-installer-{number}.bin"
    data = fetch(found[f"installer-v{number}"], name, MOST_INSTALLER, folder)
    says = about(data, name)
    need(says == {"number": str(number), "board": BOARD, "integration": "installer", "design": ""}, f"{name} says it is {says}")
    # The rehearsal has the same mark, so only what its page tells the browser sets it apart (firmware/installer/src/web.cpp)
    need(b'"rehearsal":true' not in data and b'"rehearsal":false' in data, f"{name} is a rehearsal, or can't be told from one. It must never be the public installer")
    need(ADDRESS + b"\0" in data, f"{name} doesn't read its list from {ADDRESS.decode()}")
    (out / INSTALLER).write_bytes(data)
    return {"number": number, "file": INSTALLER, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()}


# --- The list

def check_list(made, out):
    """Format 1, as in site/README.md. Installers already out there rely on every one of these."""
    text = lambda x, *keys: isinstance(x, dict) and all(isinstance(x.get(k), str) and x[k] for k in keys)
    def file(f, what):
        need(text(f, "file", "sha256") and type(f.get("size")) is int and f["size"] > 0 and re.fullmatch("[0-9a-f]{64}", f["sha256"]), f"{what}: its file isn't described properly")
        need(re.fullmatch(r"[A-Za-z0-9-]+/[A-Za-z0-9.-]+\.bin", f["file"]), f"{what}: {f['file']} isn't a plain place on this site")
        need((out / f["file"]).is_file(), f"{what}: the list points at {f['file']}, which is missing")
        data = (out / f["file"]).read_bytes()
        need(len(data) == f["size"] and hashlib.sha256(data).hexdigest() == f["sha256"], f"{what}: {f['file']} isn't the file the list describes")
    need(type(made.get("format")) is int and made["format"] == 1 and all(isinstance(made.get(k), list) for k in ("integrations", "designs", "versions")), "The list isn't format 1")
    for kind in ("integrations", "designs"):
        for x in made[kind]:
            need(text(x, "id", "name") and re.fullmatch(ID, x["id"]), f"{kind}: each needs a plain id and a name: {x}")
        need(len({x["id"] for x in made[kind]}) == len(made[kind]), f"{kind}: two have the same id")
    for x in made["integrations"]:
        need(text(x, "about", "needs"), f"{x['id']}: about and needs must say something")
    for x in made["designs"]:
        need(text(x, "preview") and (out / x["preview"]).is_file(), f"{x['id']}: its preview is missing")
    ids = {kind: {x["id"] for x in made[kind]} for kind in ("integrations", "designs")}
    need(len({v.get("number") for v in made["versions"]}) == len(made["versions"]), "Two versions have the same number")
    for v in made["versions"]:
        n = v.get("number")
        need(isinstance(n, str) and re.fullmatch(NUMBER, n), f"{n!r} isn't a plain version number")
        need(v.get("state") in STATES and isinstance(v.get("files"), list) and v["files"], f"{n}: its state or files are wrong")
        for f in v["files"]:
            file(f, n)
            need(f.get("board") == BOARD and f.get("layout") == LAYOUT and type(f["layout"]) is int, f"{n}: a file is for another screen or layout")
            need(f.get("integration") in ids["integrations"] and f.get("design") in ids["designs"], f"{n}: {f.get('integration')}/{f.get('design')} isn't in the catalogue")
        need(len({(f["integration"], f["design"]) for f in v["files"]}) == len(v["files"]), f"{n}: the same pair is there twice")
    if "installer" in made:
        need(isinstance(made["installer"], dict) and type(made["installer"].get("number")) is int, "The installer has no number")
        file(made["installer"], "installer")


# --- The pages

def preview(design, out, folder):
    need(design in PREVIEWS, f"{design}: site/make.py doesn't know how to build its preview")
    if not folder:
        done = subprocess.run([sys.executable, str(PROJECT / "tests" / PREVIEWS[design])])
        need(done.returncode == 0, f"{design}: its preview didn't build")
    made = folder / f"{design}.wasm" if folder else PROJECT / f"tests/build/{design}.wasm"
    need(made.is_file(), f"{design}: its preview is missing")
    shutil.copyfile(made, out / f"designs/{design}.wasm")


def pages(catalogue, made, out):
    """Fills in the pages. <!--if a b--> ... <!--end--> stays only while the site's stage is one of those named."""
    e, names = html.escape, {kind: {x["id"]: x["name"] for x in made[kind]} for kind in ("integrations", "designs")}
    offered = [v for v in made["versions"] if v["state"] != "withdrawn"]
    stage = "none" if "installer" not in made else "ready" if any(v["state"] == "ready" for v in offered) else "testing"
    words = {v["number"]: v.get("notes", "") for v in catalogue["versions"]}
    link = lambda f: f'<li><a href="../{e(f["file"])}" download>{e(names["integrations"][f["integration"]])} with {e(names["designs"][f["design"]])}</a> ({round(f["size"] / 1024)} KB)</li>'
    fill = {
        "designs": "\n".join(f'<figure><canvas width="240" height="240" role="img" aria-label="{e(d["name"])}, playing with pretend sessions" data-preview="{e(d["preview"])}"></canvas><figcaption>{e(d["name"])}</figcaption></figure>' for d in made["designs"]),
        "installer": f'Installer {made["installer"]["number"]}, {round(made["installer"]["size"] / 1024)} KB' if "installer" in made else "",
        "sha256": made.get("installer", {}).get("sha256", ""),
        "versions": "\n".join(f'<h3>{v["number"]}: {STATES[v["state"]].lower()}</h3>\n' + (f'<p>{e(words[v["number"]])}</p>\n' if words[v["number"]] else "")
                              + "<ul>\n" + "\n".join(map(link, v["files"])) + "\n</ul>" for v in offered) or "<p>No versions have been released yet.</p>",
    }
    for page in ("index.html", "install/index.html"):
        text = (HERE / page).read_text(encoding="utf-8")
        text = re.sub(r"<!--if ([a-z ]+)-->\n?(.*?)<!--end-->\n?", lambda m: m[2] if stage in m[1].split() else "", text, flags=re.S)
        text = re.sub(r"\{\{(\w+)\}\}", lambda m: fill[m[1]], text)
        (out / page).write_text(text, encoding="utf-8", newline="\n")
    for name in ("site.css", "designs.js"):
        shutil.copyfile(HERE / name, out / name)


def make(catalogue_path, out, offline=None, previews=None):
    if out.exists():
        need((out / "index.html").is_file() or not any(out.iterdir()), f"{out} holds something other than a site, so it was left alone")
        shutil.rmtree(out)
    try:
        catalogue, found = read_catalogue(catalogue_path), releases(offline)
        for folder in ("files", "designs", "install"):
            (out / folder).mkdir(parents=True)
        (out / "index.html").touch()  # marks the folder as ours, should this stop half way
        listed = {"v" + v["number"] for v in catalogue["versions"]}
        for v in catalogue["versions"]:
            need("v" + v["number"] in found, f"The catalogue lists {v['number']}, but no release v{v['number']} is published. Publish it first, and never delete one")
        for tag in found:
            if tag not in listed and not tag.startswith("installer-v"):
                note(f"Release {tag} isn't in site/catalogue.json, so no screen is offered it")
        made = {"format": 1}
        if one := installer(found, out, offline): made["installer"] = one
        made["integrations"] = catalogue["integrations"]
        made["designs"] = [{**d, "preview": f"designs/{d.get('id')}.wasm"} for d in catalogue["designs"]]
        order = lambda v: [int(n) for n in v["number"].split(".")]
        made["versions"] = [version(v, found["v" + v["number"]], out, offline) for v in sorted(catalogue["versions"], key=order, reverse=True)]
        for d in catalogue["designs"]:
            preview(d.get("id"), out, previews)
        check_list(made, out)
        pages(catalogue, made, out)
        (out / "list.json").write_text(json.dumps(made, indent=1) + "\n", encoding="utf-8", newline="\n")
        check_list(json.loads((out / "list.json").read_text(encoding="utf-8")), out)
        return made
    except BaseException:
        shutil.rmtree(out, ignore_errors=True)
        raise


if __name__ == "__main__":
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--offline", type=Path)
    a.add_argument("--catalogue", type=Path, default=HERE / "catalogue.json")
    a.add_argument("--previews", type=Path)
    a.add_argument("--out", type=Path, default=HERE / "build")
    a = a.parse_args()
    try:
        made = make(a.catalogue, a.out.resolve(), a.offline, a.previews)
    except Refused as e:
        sys.exit(("::error::" if os.environ.get("GITHUB_ACTIONS") else "") + f"No site was made. {e}")
    count = sum(len(v["files"]) for v in made["versions"])
    print(f"{a.out}: {len(made['versions'])} versions, {count} files, {'installer ' + str(made['installer']['number']) if 'installer' in made else 'no installer yet'}")
