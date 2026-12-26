# Contributing

How to build DeskGlance, test it, and send a change. To use it, see the [README](README.md).

## Set up

You need Windows and Python 3.12, and Node for some tests. Nobody has built the firmware on Mac or Linux yet. In PowerShell, in the project folder:

    py -3.12 -m venv .venv
    .venv\Scripts\python -m pip install -r requirements.txt
    .venv\Scripts\python firmware\tools\get_libraries.py

| Task | Command, from the project folder |
|---|---|
| Start the pretend screen, then open http://127.0.0.1:8097 | `.venv\Scripts\python tests\clock.py` |
| Run its tests, about 2.5 minutes | `.venv\Scripts\python tests\test.py` |
| Build the firmware, both designs | `cd firmware\device` then `..\..\.venv\Scripts\pio run` |
| Build the installer | `.venv\Scripts\python firmware\installer\make.py` |
| Test the real firmware on a simulated chip | See [Tests and simulator](tests/README.md) |
| Make the website | See [The website](site/README.md) |

- Build from PowerShell or Command Prompt; Espressif's tools refuse to run in Git Bash
- The first build of each version takes several minutes, because it builds Espressif's framework too
- Run one build at a time. A busy PC makes the timing tests fail

**You don't need a screen to help.** Designs and integrations can be built and tested on a PC. Never upload a test build to a real screen unless you can [rescue it with a cable](docs/HARDWARE.md#serial-rescue): a program that crashes as it starts may be replaceable no other way.

## Send a change

1. Make a branch from `main` for one task, such as `fix/wifi-retry` or `design/new-look`
2. Run the tests, and the simulated screen's too if you changed the firmware, and say in the pull request which ones you ran
3. Open a pull request. Once its checks pass it is merged as one commit, and the branch is deleted

- `main` always builds and always passes. There is no separate development branch
- Finished versions are [GitHub Releases](https://github.com/Alex-Braham0/DeskGlance/releases), never files in the repository
- Never add passwords, home network details, or pictures you don't have the rights to

## Where things are

| Folder | Holds | May depend on |
|---|---|---|
| `firmware/lib/ms_core` | What every version shares: pairing, settings, the web page's layout | Nothing |
| `firmware/lib/ms_claude` | The Claude Code integration, and its helper for each computer | Core |
| `firmware/lib/ms_glass`, `ms_desktop` | The designs, Liquid Glass and Y2K Desktop | Core's `Show` only |
| `firmware/device` | The screen, Wi-Fi and web page | Core, one integration, one design |
| `firmware/installer` | The [one-time installer](firmware/installer/README.md) | Core |
| `site` | The [website](site/README.md), and the list of versions | |
| `tests` | The [pretend screen, the simulated chip and all tests](tests/README.md) | Everything |
| `docs` | The [install guide](docs/INSTALL.md) and [hardware notes](docs/HARDWARE.md) | |

The storage layout and the [list's format](site/README.md#the-list) can't change once people have the installer.

## Add a design

An integration says what is happening in a [`Show`](firmware/lib/ms_core/src/show.h): a title, a note and some cards. A design draws it. Neither knows about the other, so any design should work with any integration.

Put the design in `firmware/lib/ms_<name>`, name it in `firmware/device/CMakeLists.txt` and `firmware/device/src/design.h`, and give it a section in `firmware/device/platformio.ini`. It must have:

| Part | What it does |
|---|---|
| `ROWS` | How many rows it draws at a time. Must be 8 |
| `begin(true, name)` | Called once. `true` means the high byte of each colour goes first. `name` is the integration's, such as "Claude" |
| `frame(show, now)` | Works out one moment from a `Show` and the time in milliseconds. Called up to 20 times a second |
| `draw(out, top, all)` | Fills in `ROWS` rows from `top`. Returns the columns that changed, or `from == to` for none. `all` redraws everything |

- Handle all four layouts (Message, One, Alert, List), any number of cards, empty text and long names
- Take flashing only from `Show.pulse`, which never flashes more than twice a second
- Never tell states apart by colour alone
- Never look for a particular word, read the hardware or save anything
- Fit the whole program in 1,500 KB, on a 240 x 240 screen

### Its web pages

Layout, behaviour and look are separate files, joined when the firmware is built:

| File | Holds |
|---|---|
| `ms_core/page.html`, `page.js` | What is on the settings page, and what it does |
| `ms_core/page.css` | The layout, shared by every look and by the Wi-Fi page |
| `ms_core/neutral_page.css` | The plain look, for a design without its own |
| `ms_<name>/<name>_page.css` | A design's own look. Set `DESIGN_PAGE` to it in `design.h` |
| `ms_claude/page_section.html` | The integration's own settings |
| `device/wifi_page.html` | The Wi-Fi and updates page |

- A look changes colours, corners, lettering and backgrounds, never what is on the page or how it works. Start from a copy of `neutral_page.css`, which sets everything a look must set
- No fonts, pictures or scripts from the internet: the screen may have none. Keep a look under 2 KB compressed
- Text needs a contrast of at least 4.5 to 1, and everything must fit a phone 320 pixels wide
- See it with `.venv\Scripts\python tests\clock.py --look <name>`, once it is also named in `tests/bridge.cpp` and `clock.py`
