# The installer

A small program, uploaded once on the factory's own update page. It joins the Wi-Fi the factory program knows, offers the versions listed on GitHub, saves the one chosen, and then changes the storage layout. The storage layout before and after is in [the hardware notes](../../docs/HARDWARE.md#flash-layout-reported), and the list it reads in [the website's README](../../site/README.md#the-list). Its rehearsal has run on a real screen, but the storage change never has.

| Task | Command, from the project folder |
|---|---|
| Build everything and check its size and instructions | `.venv\Scripts\python firmware\installer\make.py` |
| Build one | the same, then `installer`, `rehearsal`, `virtual` or `virtual_rehearsal` |
| Every test, on the simulated chip | `.venv\Scripts\python tests\test.py installer` |
| Some of them | the same, then any of `install refuse cuts slot1 back sent freeze layouts rehearsal ways_back setup pulls page browser` |
| Try the page yourself, with a pretend list | `.venv\Scripts\python tests\virtual_installer.py` |

- **There is no way back from the first byte of a file.** It goes over the factory program's own files, and that program [can't start Wi-Fi without them](../../docs/HARDWARE.md#the-stock-program-cant-live-without-its-files). So nothing may start it after that: `goBack` checks, and so do the tests each time the stand-in for it has run
- Builds take turns: several at once overload the PC
- Each part of the tests takes about a minute or less, and parts can run side by side, three at a time
- The tests need the normal firmware's `virtual` build, which stands in for both the factory program and the version chosen
- **Settings:** `LIST_ADDRESS` in `CMakeLists.txt` is the list's address, built in for good. The simulated builds use a local test server instead
- Finished files go in `build`. The one ending in `rehearsal-1.bin` takes no files, can't change the storage, and names the earlier program as the next to start before it does anything else

| File | What it does |
|---|---|
| `src/change.cpp` | Everything that touches storage outside the installer: checks, saving, the change, going back |
| `src/saved.cpp` | Reads the factory's Wi-Fi details |
| `src/web.cpp`, `page.html` | The page and what it asks of the screen |
| `src/wifi.cpp`, `panel.cpp` | Copied from `../device/src`, with the differences noted at the top |
| `src/screen.cpp`, `font.h` | Plain words on the screen |
| `src/virtual.cpp` | Stand-ins for the screen and Wi-Fi on the simulated chip |

Files aren't signed. If they ever are, its place is `unsigned_` in `src/change.cpp`.

**A trap when testing:** the simulator can't restart into a *different* program. It runs leftovers of the old one, though its memory is right. The tests switch it off and on in place of that one restart.
