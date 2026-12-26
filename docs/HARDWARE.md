# The hardware: SDC2 "smart weather clock"

Last updated: 2026-12-26

What we know about the board, and [how to rescue one with a cable](#serial-rescue).

Each fact is marked by where it came from:

- **Seen**: observed on our own screen
- **Reported**: from other owners' SDC2 boards or project source; not yet checked on this one

## Identity

| Item | Value | Source |
|---|---|---|
| Sold as | "Smart weather clock", about £6.45 | Seen (listing) |
| Board family | SDC2 | Seen (update page only accepts `SDC2...` files) |
| Chip maker | Espressif (MAC prefix `DC:55:B1`) | Seen |
| Setup hotspot | `Smart weather clock`, open, `192.168.4.1` | Seen (network); address is Reported |

The hotspot MAC is the station MAC plus one, which fits an ESP32-family chip rather than an ESP8266.

## Hardware

| Part | Details | Source |
|---|---|---|
| Chip | ESP8684H (ESP32-C2), rev v2.0, single-core RISC-V | Reported |
| Flash | 4 MB, embedded | Reported |
| Crystal | 26 MHz | Reported |
| Display | 1.54" 240x240 IPS, ST7789, SPI mode 3 | Reported |
| USB-C | Power only; no USB-serial chip | Reported; fits Seen (two cables, no USB device) |
| PCB | V1.2, dated 2026/10/29 on one unit | Reported |

### Display pins (Reported)

| Signal | GPIO | Note |
|---|---|---|
| SPI clock | 1 | |
| SPI MOSI | 2 | |
| DC | 0 | |
| Reset | 3 | |
| CS | - | tied to ground |
| Backlight | 5 | PWM, active-low (low = bright) |

A different ESP32-C2 clock uses pins 4, 6, 5, 1 and 18. Firmware for that board boots here with a dark screen.

### Serial pads (Reported)

- Test pads on the back: `EN`, `IO0`-`IO7`, `IO9`, `IO10`, `IO18`, `TXD0`, `RXD0`
- Six-pad header: `G`, `9`, `E`, `3V3`, `TX`, `TX`. One of the two `TX` pads is presumably RX, so use the `TXD0`/`RXD0` test pads instead.
- Hold `IO9` to ground while powering on to enter download mode.
- Use a **3.3 V** adapter.

## Stock firmware

The web page needs no login (Seen). We fetched only `/` and `/javascript.js`; the endpoints below were read from that script and **not called**.

| Endpoint | Purpose |
|---|---|
| `/config` | current settings; **may expose the Wi-Fi password**, as the related SDPro firmware did |
| `/api/set?key=&value=` | changes a setting |
| `/theme/list`, `/theme/toggle`, `/theme/interval` | clock faces |
| `/photo`, `/photo/list`, `/upload` | photos and GIFs |
| `/scanwifi`, `/connect` | Wi-Fi |
| `/restart` | restarts the box |
| `/update_ota` | firmware upload (POST) |

Several of these change the box through a plain page request, so do not open or crawl them casually.

The page's "Firmware github" link (`JUZIPi-tech/SD_PRO`) is **not** for this board: an SDC2 owner reports that its firmware does not work.

## Flash layout (Reported)

| Layout | Program slots | Storage |
|---|---|---|
| Stock | 2 x 768 KB | 2,496 KB, for the stock program's own files and photos (Seen) |
| After the CAW Clock installer, and after [ours](../firmware/installer/README.md) | 2 x 1.5 MB | 960 KB |

### The stock program can't live without its files

**Never write to the 2,496 KB area and then start the stock program.** The screen would have no Wi-Fi, and only [a cable](#serial-rescue) could save it. This happened to our own screen on 2026-12-26.

- The area is a LittleFS file system from `0x190000`, and isn't only photos: it holds the web pages, fonts, digits and weather icons too (Seen, in a full backup)
- When the stock program can't open it, it shows "LittleFS Error" and ends its start-up **before turning on Wi-Fi**. It doesn't make a new one (Seen, in version V1.2.0's code and on a real screen)
- What is chosen to start stays the same, so unplugging doesn't help

## Ways to install

| | Over Wi-Fi | Over serial |
|---|---|---|
| Tools | none | 3.3 V USB-serial adapter, case opened |
| Backup of original | yes, with a small read-only program (Reported) | yes |
| Recovery if it won't boot | none without serial | yes |
| Size limit | 768 KB directly, 1.5 MB after an installer changes the layout | our own layout |

**More about the stock program (Reported, from another owner's SDC2):** it never undoes a bad program by itself. An upload goes in the slot that isn't running, so the stock program survives a first upload. Its update page accepted 765,728 bytes. It stores the Wi-Fi name and password where our program could read them.

The CAW Clock route is one-way. If its upload fails, owners report that switching the stock clock to a face without GIFs helps.

To copy or restore the original firmware with a cable, see [Serial rescue](#serial-rescue).

## Build notes (Reported)

- Build for **RV32IMC**. Code built with atomic instructions crashed at boot on this chip revision.
- Configure the crystal as **26 MHz**.
- Avoid `roundl()`: in one ESP32-C2 toolchain it called itself until the stack overflowed.
- A full 240x240 16-bit frame is 115,200 bytes (calculated), a large share of this chip's RAM. Plan to draw in strips.

## Not yet known

- Whether this unit's PCB revision, chip marking and pins match the reports
- The exact stock firmware version
- Whether the stock update page accepts our file, and whether the stock slots really are 768 KB on this unit
- Whether any button or sensor is fitted (the stock page mentions a "device key")

## Serial rescue

Only needed if the screen goes dark, or if you want a factory backup without using the installer. One owner used a spare ESP32 board instead of an adapter.

**Never** run an `espefuse burn` command: it changes the chip permanently.

### What it takes

- **USB-serial adapter with 3.3 V signals**: FT232, CP2102 or CH340 type. It should support 74880 baud, which this chip's start-up messages use
- **Jumper wires**, and either a **6-pin 2.54 mm spring clip** or a fine soldering iron. The pad spacing is Reported; whether a clip fits is Unproven
- **A multimeter**, to check voltage and find the right pad

Do not use the common black CH341A programmer: it can put 5 V on the signal pins even when set to 3.3 V.

### Connections

| Adapter | Pad on the box |
|---|---|
| GND | `G` |
| TX | `RXD0` |
| RX | `TXD0` |
| 3V3 / 5V / VCC | **Leave unconnected** |

- Power the box from its own USB-C port, never from the adapter as well.
- `RXD0` and `TXD0` are test pads on the back (Reported). The six-pad row reads `G`, `9`, `E`, `3V3`, `TX`, `TX`, and nobody has confirmed which `TX` is really RX.
- To use the row with a clip, unplug everything and use the multimeter's beep test to find which `TX` pad joins `RXD0`.

**Download mode:** hold `IO9` (marked `9`) to `G`, plug in USB-C, then let go. The screen should stay dark.

### Take the backup

Run these in the project folder, replacing `COM5` with your adapter's port. They only read from the box.

First, identify the chip. The address it shows should match the one your router lists for the box.

```powershell
.venv\Scripts\python -m esptool --chip esp32c2 --port COM5 --before no-reset --after no-reset flash-id
```

Check that the chip is not locked. Secure boot and flash encryption should both be off.

```powershell
.venv\Scripts\python -m esptool --chip esp32c2 --port COM5 --before no-reset --after no-reset get-security-info
```

Make a folder outside the project, then read all 4 MB twice. Each read takes about 6 minutes (Calculated).

```powershell
mkdir $HOME\deskglance-backup
```

```powershell
.venv\Scripts\python -m esptool --chip esp32c2 --port COM5 --before no-reset --after no-reset read-flash 0 0x400000 $HOME\deskglance-backup\stock-1.bin
```

```powershell
.venv\Scripts\python -m esptool --chip esp32c2 --port COM5 --before no-reset --after no-reset read-flash 0 0x400000 $HOME\deskglance-backup\stock-2.bin
```

If a command can't connect, unplug the box and enter download mode again. If it still can't, swap TX and RX.

### Check the backup

```powershell
Get-FileHash $HOME\deskglance-backup\*.bin
```

```powershell
.venv\Scripts\python -m esptool --chip esp32c2 image-info $HOME\deskglance-backup\stock-1.bin
```

It is good when all of these are true:

1. Both files are exactly 4,194,304 bytes with the same hash
2. `image-info` recognises an ESP32-C2 program at the start
3. The storage layout in the file is two 768 KB program slots
4. The factory firmware still starts normally afterwards

If the hashes differ, the box may have started normally between reads and saved something. Read both again without letting it start.

Keep a second copy on another drive. **The file probably contains your Wi-Fi password, so don't share or upload it.**

### Restore it

In download mode:

```powershell
.venv\Scripts\python -m esptool --chip esp32c2 --port COM5 --before no-reset --after no-reset write-flash --flash-mode keep --flash-freq keep --flash-size keep 0 $HOME\deskglance-backup\stock-1.bin
```

```powershell
.venv\Scripts\python -m esptool --chip esp32c2 --port COM5 --before no-reset --after no-reset verify-flash 0 $HOME\deskglance-backup\stock-1.bin
```

Then unplug, disconnect `IO9`, and power on. The method is documented, but a restore on an SDC2 is **Unproven**, so expect to work it out as you go.

## Sources

- [sdc2-desk-clock device facts](https://github.com/andrewng77/sdc2-desk-clock/blob/HEAD/docs/DEVICE-FACTS.md): the stock layout and behaviour, read from a real SDC2
- [smalltv-mod hardware page](https://giovi321.github.io/smalltv-mod/getting-started/hardware/) and [flashing guide](https://giovi321.github.io/smalltv-mod/getting-started/flashing/)
- [smalltv-mod issue 173](https://github.com/giovi321/smalltv-mod/issues/173): SDC2 bring-up by other owners
- [CAW Clock install guide](https://github.com/caw7777/caw-clock/blob/main/INSTALL.md)
- [smartclock-oss](https://github.com/michaeldale/smartclock-oss): the related ESP8266 SDPro board
- Commands: the installed esptool 5.7.0's own help, and [Espressif's guide](https://docs.espressif.com/projects/esptool/en/latest/esp32c2/esptool/basic-commands.html). The sources above use the older spelling `read_flash`, which still works but is being retired
- Download mode on this chip: [ESP8684 datasheet](https://documentation.espressif.com/esp8684_datasheet_en.pdf). It also needs GPIO8 high, which has no reported pad; owners entered the mode using `IO9` alone
