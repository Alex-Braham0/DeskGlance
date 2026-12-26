# Setup and install guide

> **Not released yet.** The steps below work on a simulated chip, and DeskGlance has run on a real screen as a trial. The install itself will be checked on one, and photos added, before the first release.

It takes about 10 minutes, over Wi-Fi, with nothing to open or solder.

## Before you start

**Installing is one-way, and it starts being one-way when you send a file.** These are the two moments that matter:

| When | What changes |
|---|---|
| You press **Send to the screen** | **There's no way back from here.** It erases files the original program can't run without: its pages, fonts and icons, not only photos |
| You press **Install now** | The storage is changed and your version takes over. **Don't unplug it** until your new screen appears |

If the power goes in the instant the storage is changed, the screen stays dark and only a cable can fix it. Use a steady power supply, not a loose plug or a nearly empty battery.

## 1. Check your screen

It must be an **SDC2**. Many clocks look the same and have different parts inside.

1. Set the clock up on your Wi-Fi with its own instructions
2. Open its address in a browser, on a computer or phone on the same Wi-Fi
3. Find its firmware update page. It should ask for a file whose name starts with **SDC2**

If it asks for anything else, such as SDPro, **stop**. DeskGlance isn't for that clock.

## 2. Upload the installer

1. Download the installer. Its name starts with `SDC2-deskglance-installer`. Don't rename it: the clock refuses other names
2. Set the clock to a face with no moving pictures. Uploads have failed for other people while one was playing
3. Upload the file on the clock's update page, and wait for it to restart

The screen now says **DeskGlance** and shows an address. It uses the Wi-Fi the clock already knew. If it can't join, it shows how to set Wi-Fi up from your phone.

**Changed your mind?** You still can, **as long as you haven't sent a file**. Leave it alone, and after 10 minutes it goes back to the original program by itself. Once a file has been sent, even part of one, it stays on the installer until you install a version.

## 3. Choose your version

1. Open the address on the screen
2. Optional: under **Backup, and going back**, save a backup. It holds your Wi-Fi password, so keep it private. Putting it back needs a cable
3. Choose what the screen should show, then which look
4. Press **Send to the screen**, and leave the page open for about a minute
5. When it says **Ready to install**, press **Install now**

The screen restarts into the version you chose, and shows its address.

## 4. Connect Claude Code

Do this on each computer that runs Claude Code. It must be on the same Wi-Fi as the screen.

1. On that computer, open the screen's address
2. Under **Connect a computer**, press **Get a line to copy**
3. **Mac or Linux:** paste the line into a terminal

   **Windows:** save the file it offers to Downloads, then paste the line into PowerShell

4. The screen shows a test alert. That's it: start Claude Code as usual

The line works once, for 10 minutes. Get a new one for each computer.

**What it adds:** a small script in Claude Code's own folder, and a few entries in its settings. It sends the project's name, what kind of thing Claude is doing, and when. It never sends prompts, replies, commands or file names. The messages aren't encrypted, so others on your Wi-Fi could see project names.

It doesn't work with cloud sessions or ordinary Claude chats.

## Change the look, or update

1. Download the version you want
2. On the screen's page, open **Wi-Fi and updates**
3. Under **Update**, choose the file and press **Install**

Your Wi-Fi, settings and connected computers stay. If the new version doesn't work, the screen goes back to the last one by itself. You can also press **Go back to the previous program**.

You never need the installer again.

## If something goes wrong

| Problem | Try |
|---|---|
| The clock refuses the installer | Check the name still starts with `SDC2`, and that your browser didn't add anything in front. Switch to a face without moving pictures, then try again |
| The installer says **Can't install** | Your clock is different inside. Nothing was changed. Please report it |
| No list of versions | Check your phone or computer has internet, then press **Try again**. You can also download a version and use **Install a file by hand** |
| The screen isn't on your Wi-Fi | It makes its own network, named **DeskGlance-** and four characters. Join it on your phone, then open `192.168.4.1` |
| You changed your Wi-Fi, or forgot the page's password | Switch the screen on and off 4 times, a few seconds each. It opens Wi-Fi setup and removes the page's password |
| The page won't open | Your router may have moved it. Use the address on the screen |
| "This version keeps crashing" | Open the address it shows, and install another version |
| Claude Code doesn't show up | Press **Show a test alert** on the screen's page. If that works, connect the computer again with a new line |
| The screen stays dark after installing | Wait 5 minutes, then unplug it and plug it in again. If it's still dark it needs a cable: see [the rescue](HARDWARE.md#serial-rescue) |

## Disconnect a computer

Do it from either side. Both end with the computer off the screen's list and the script gone from the computer.

**On the screen's page:** press **Disconnect** beside the computer. Its script removes itself the next time you use Claude Code there.

**On the computer:** run this.

| Computer | Command |
|---|---|
| Windows, in PowerShell | `powershell -ExecutionPolicy Bypass -File "$HOME\.claude\deskglance\deskglance.ps1" disconnect` |
| Mac, Linux | `sh ~/.claude/deskglance/deskglance.sh disconnect` |

- **If the screen is off,** the computer stops sending at once, and tells the screen within about an hour of using Claude Code with it on. After 7 days it stops trying
- **To remove it without waiting,** use `remove` in place of `disconnect`. Then press **Disconnect** on the screen's page, or it stays listed there
- A computer that is only switched off stays connected
