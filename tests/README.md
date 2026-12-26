# Tests and simulator

Every test, and a pretend screen that runs the screen's own code on this PC. No hardware, account or cost. Set the project up first, as in [Contributing](../CONTRIBUTING.md#set-up).

| Task | Command, from the project folder |
|---|---|
| Start the screen, then open http://127.0.0.1:8097 | `.venv\Scripts\python tests\clock.py` |
| Start a second one | `.venv\Scripts\python tests\clock.py --port 8096 --id b00002` |
| Choose its page's look: `neutral`, `glass` or `desktop` | `.venv\Scripts\python tests\clock.py --look glass` |
| Run every test that needs no firmware build, about 2.5 minutes | `.venv\Scripts\python tests\test.py` |
| Run some. The start of a name will do | `.venv\Scripts\python tests\test.py rules connect page` |
| Run the [simulated screen's](#the-simulated-screen) tests, about 7 minutes | `.venv\Scripts\python tests\test.py chip` |
| Run both, about 9 minutes | `.venv\Scripts\python tests\test.py all` |
| See what there is | `.venv\Scripts\python tests\test.py --list` |

`test.py` runs as many tests side by side as the PC has room for, and a second run waits for the first. What each one printed is kept in `tests/build/results`. The thousands of random pictures are drawn again only once the drawing code has changed: they would come out the same. `--fresh` draws them anyway.

| File | What it does |
|---|---|
| `clock.py`, `bridge.cpp` | The pretend screen. It is only reachable from this PC, and saves to `data/` |
| `fake_api.py` | Stands in for Claude's API, with scripted replies |
| `claude_code.py` | Runs the real Claude Code program against it, with settings of its own |
| `test_rules.py` | What the screen shows, with pretend time |
| `test_connect.py` | The Windows and Mac/Linux helpers |
| `test_real.py` | Claude Code, helper and screen together |
| `test_joining.py` | When to join Wi-Fi, retry and offer the setup network, with a pretend router and phone |
| `test_glass.py` | The Liquid Glass drawing code, with thousands of random pictures |
| `test_desktop.py` | The Y2K Desktop drawing code, against its mock-up and with thousands of random pictures. Needs Node |
| `test_page.py`, `browse_page.mjs` | The settings page and the Wi-Fi and updates page, used in a hidden browser. Needs Node and Edge |
| `test_site.py`, `test_site_page.mjs` | The [website's](../site/README.md) build, with made-up releases, read by the installer page's own code. Needs Node |
| `test.py`, `check.py`, `native.py`, `browser.mjs` | What the tests share: running them side by side, counting checks, compiling, and the hidden browser |
| `desktop_web.py`, `desktop_web.cpp` | Builds the Desktop's live preview for the browser |
| `glass_web.py`, `glass_web.cpp` | Builds the Liquid Glass live preview for the browser |

The tests never touch your own Claude Code settings.

## The simulated screen

The pretend screen above is only our code. This one is the real firmware, starting on a simulated chip in Espressif's QEMU.

| Task | How |
|---|---|
| Build it, with each design | In PowerShell, in `firmware\device`: `..\..\.venv\Scripts\pio run -e virtual -e virtual_desktop` |
| Watch one start | `.venv\Scripts\python tests\virtual.py` |
| Test everything on it. Needs the two builds below too, and the [installer's](../firmware/installer/README.md) `virtual` | `.venv\Scripts\python tests\test.py chip` |
| Test the firmware. Its `helper` part runs the real Windows script against the real web server | `.venv\Scripts\python tests\test.py virtual` |
| Test rescue mode: a version that keeps crashing must still be replaceable | `.venv\Scripts\python tests\test.py rescue` |
| Swap one design for the other and back, also when the new one's page doesn't answer | `.venv\Scripts\python tests\test.py swap` |
| Count the drawing work, and see where it goes | `tests\speed.py`, `tests\profile.py 0` (scenes 0 to 8) |
| Also test a start-up program that never undoes updates, as the factory's may not | Build `-e virtual_plain` once. `test_virtual.py` and `test_rescue.py` need it too. Then `.venv\Scripts\python tests\test.py virtual-factory` |

`test.py` picks the design that is quicker to draw wherever the look doesn't matter, and Liquid Glass elsewhere. `--glass` or `--desktop` uses one for all of them, for a change to a design.

On their own, `test_virtual.py`, `test_rescue.py`, `virtual.py`, `speed.py` and `profile.py` use Liquid Glass. Add `desktop` for the Y2K Desktop. `test_rescue.py` uses the 1,536 KB layout, the others the factory's 768 KB. The first and third also take `new`, for the 1,536 KB layout.

**It can't restart into a different program.** It goes on running leftovers of the old one, though its memory is right. After uploading a different one, switch it off and on at once (`v.off(); v.on()`), and say so in the results.

**It has two clocks.** Most tests count the chip's instructions as its clock, which skips the waiting: `Virtual(..., fast=True)`. Wait there for something to appear or with `v.up(seconds)`, not with `time.sleep`. Tests that switch the power off at a chosen moment follow the PC's clock.

**A busy PC can crash it on the PC's clock.** A pause of 0.2 seconds or more can trip the chip's own check: "Interrupt wdt timeout", or `why=5` on the START line. If a test fails with that, run it again when the PC is quiet.

QEMU itself goes in `tools/qemu`: version `esp_develop_9.2.2_20260417`, from Espressif's GitHub, checked against the fingerprint in ESP-IDF's `tools.json`.

It simulates an ESP32-C3, the nearest chip it has to our ESP32-C2. Stand-ins replace the screen and Wi-Fi drivers. **It can't show** Wi-Fi, the picture on the screen, true speed, or how much memory is left once Wi-Fi is running.

## The trial version

The normal firmware, built with `TRIAL`, to run **once** beside the factory's program and be undone by unplugging. It shows the picture, speed and memory on a real screen before the one-way install.

| Task | How |
|---|---|
| Build it, with each design | In PowerShell, in `firmware\device`: `..\..\.venv\Scripts\pio run -e trial -e trial_desktop` |
| Build it for the simulated chip | The same, with `-e virtual_trial -e virtual_trial_desktop` |
| Test it. Needs `virtual` too, and the installer's `virtual` | `.venv\Scripts\python tests\test.py trial`. Add `--desktop` for the Y2K Desktop |

- Before anything else it names the original program as the next to start. A crash, a freeze, a power dip or a pulled plug then all lead back
- It opens the settings area it shares with that program read-only. It uses the saved Wi-Fi details, and forgets its own settings when it ends
- It refuses updates, which would overwrite the original program. With no original program to go back to, it says so and takes them
- Never publish it: its version ends in `-trial`, which `site/make.py` refuses

## Limits

**What the pretend screen can't show:** anything about the chip, Wi-Fi or the screen.
