# The website

What people see at `https://alex-braham0.github.io/DeskGlance/`, and the list the installer reads. GitHub Releases keeps every finished file, and the website is where people are sent, so the installer is always at one address: `install/SDC2-deskglance-installer.bin`.

| File | What it is |
|---|---|
| `catalogue.json` | **The one file to edit:** the integrations, the designs, and each version's state and notes |
| `index.html`, `install/index.html` | The pages. Parts between `<!--if ...-->` and `<!--end-->` show only at that stage: `none` (no installer), `testing` (no finished version) or `ready` |
| `site.css`, `designs.js` | How the pages look, plain for now, and what plays the designs |
| `make.py` | Checks everything and makes the whole site in `site/build`, which git ignores |

GitHub makes and publishes the site by itself ([pages.yml](../.github/workflows/pages.yml)) when `main` changes, a release is published or edited, or someone presses **Actions > Website > Run workflow**. If anything is wrong, nothing is published and the last good site stays.

## Make it on your PC

[Set the project up](../CONTRIBUTING.md#set-up) first. Then, in the project folder:

| Task | Command |
|---|---|
| Make it from the real releases | `.venv\Scripts\python site\make.py` |
| Make it from files in a folder | `.venv\Scripts\python site\make.py --offline FOLDER` |
| Look at it, at http://127.0.0.1:8094 | `.venv\Scripts\python -m http.server 8094 --bind 127.0.0.1 -d site\build` |
| Test it. Needs Node | `.venv\Scripts\python tests\test_site.py` |

The folder has one folder for each release, named like its tag: `v0.1.0`, `installer-v1`. The files inside have the names below. To try another catalogue, add `--catalogue FILE`.

## Publish a version

**The release comes first, then the line in the catalogue.** A listed version with no release stops the site from being made.

1. Build the files, and name each `SDC2-deskglance-<integration>-<design>-<version>.bin`, such as `SDC2-deskglance-claude-y2k-desktop-0.1.0.bin`
2. On GitHub, draft a release with the tag `v0.1.0`. Attach every file **before** publishing, then publish. Tick **Set as a pre-release** if it's only a test
3. Add its line to `versions` in `catalogue.json`, and merge that into `main`:

       { "number": "0.1.0", "state": "test", "notes": "The first version", "files": ["claude/liquid-glass", "claude/y2k-desktop"] }

A release that isn't in the catalogue is never offered to anyone. The build says so in a warning.

## Change a version's state

Edit the one word in its line, and merge it into `main`.

| State | Who is offered it |
|---|---|
| `test` | Only people who ask for test versions |
| `ready` | Everyone |
| `withdrawn` | Nobody. The list still has it, and its files stay |

Never delete a line or a release. Withdraw the version instead.

## Publish the installer

Draft a release with the tag `installer-v1`, holding `SDC2-deskglance-installer-1.bin`. Untick **Set as the latest release**, then publish. It needs no line in the catalogue: the site takes the highest number. **It is public at once**, so publish it only when others may use it.

Never attach the rehearsal or a [trial version](../tests/README.md#the-trial-version). The build refuses both, even under another file's name.

## The list

`list.json` is what every installer reads, from an address built into it for good. So the account and repository can never be renamed, capitals included.

    { "format": 1,
      "installer": { "number": 1, "file": "...", "size": 541696, "sha256": "..." },
      "integrations": [ { "id": "claude", "name": "Claude", "about": "...", "needs": "..." } ],
      "designs": [ { "id": "y2k-desktop", "name": "Y2K Desktop", "preview": "designs/y2k-desktop.wasm" } ],
      "versions": [
        { "number": "0.2.0", "state": "ready", "date": "2027-02-01", "notes": "...",
          "files": [ { "integration": "claude", "design": "y2k-desktop", "board": "SDC2", "layout": 1,
                       "file": "...", "size": 673072, "sha256": "..." } ] } ] }

- **Nothing here is ever renamed, removed or given a new meaning.** New details may be added, and installers ignore what they don't know
- Numbers are always three plain parts, like `0.2.0`. The installer skips any other kind, such as `0.2.0-beta.1`
- Files are found relative to the list. A `design` of `any` means the look is chosen elsewhere
- `installer`, `date` and `notes` are for the website
