# DeskGlance

**New life for the SDC2 "smart weather clock".** DeskGlance is free, open firmware that turns the cheap little Wi-Fi clock into a small screen that shows what your apps are doing, starting with Claude Code.

![Y2K Desktop: ready, working, three sessions, needs you, finished](docs/images/y2k-desktop.png)

![Liquid Glass: ready, working, three sessions, needs you, finished](docs/images/liquid-glass.png)

> **Not released yet.** DeskGlance has run on a real screen as a trial, but the one-way install hasn't been tried on one yet, so there is nothing to download. This page describes how it will work.

## What it does

**Claude Code on your desk.** See every session at a glance: what it's working on, and for how long. The whole screen flashes when Claude finishes or needs you, so you can look away while it works.

- Works with several computers and sessions at once
- Windows, Mac and Linux, over your own Wi-Fi. Mac and Linux haven't been tried on a real computer yet
- No account and no cloud service. Your prompts, code and file names never leave your computer
- Quiet hours, gentle flashing, or none

| | Liquid Glass | Y2K Desktop |
|---|---|---|
| **Claude Code** | Built | Built |
| **Spotify** | Planned | Planned |

## What you need

- An **SDC2** "smart weather clock". Similar-looking clocks have different parts inside and won't work: [check yours first](docs/INSTALL.md#1-check-your-screen)
- 2.4 GHz home Wi-Fi
- For the Claude version, a computer running Claude Code

No cable, tools or soldering.

## Install

1. **Download one file**, the DeskGlance installer
2. **Upload it** on your clock's own update page
3. **Choose** what it shows and how it looks. The installer fetches it and sets it up

**[Follow the full guide](docs/INSTALL.md)**, which also covers connecting Claude Code, changing the look, updating and fixing problems.

**Installing is one-way.** You can't go back to the original clock over Wi-Fi, and losing power at the wrong second could leave the screen dark. The guide says exactly when.

## Help and ideas

Try [If something goes wrong](docs/INSTALL.md#if-something-goes-wrong) first. To build it yourself, add a design or fix something, see [Contributing](CONTRIBUTING.md).

## Licence

DeskGlance is under the [MIT licence](LICENSE). It uses the font [Inter](https://rsms.me/inter/), under the [SIL Open Font License](firmware/tools/fonts/OFL.txt).

An independent project, not made, checked or approved by Anthropic, Spotify or the clock's maker.
