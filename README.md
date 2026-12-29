# Wii Mini Wi-Fi Stick

*Deutsch: [README.de.md](README.de.md)*

![Wii cockpit: English and German](docs/cockpit.png)

A small **Raspberry Pi Zero W** (or Zero 2 W, or Orange Pi Zero 2W) that pretends to be the USB stick of a **Wii Mini**. Homebrew programs and files are copied over Wi-Fi, and the stick is handed back and forth between PC and Wii **from the Wii itself**, using small homebrew programs. Nothing has to be unplugged.

On top of that comes the **Wii cockpit**: a 3D start screen with live data from the Pi. The Wii Mini can boot straight into it.

> **Use at your own risk.** Changing the software of a console can damage it permanently ("brick"). No warranty, no liability, see [Disclaimer](#disclaimer).

## What it does

- The Pi is a USB mass storage device for the Wii (FAT32, USB gadget mode).
- Only one side has access at a time. Shared access would destroy the file system.
- **Stick to PC** (listed as "Stick an PC") in the Homebrew Channel hands the storage to a Samba share.
- **Stick to Wii** ("Stick an Wii") takes it back. While the PC has the storage, the Wii sees a tiny substitute stick that contains only this program and "All off".
- If the PC is still copying, the Wii waits. HOME cancels.
- **All off** ("Alles aus") shuts down the Pi cleanly, then the Wii switches itself off.
- Phone remote in the browser at `http://wiistick.local` (home network only, no password): switch the stick, shut down the Pi. The page follows the language of the browser.
- **Wii cockpit** replaces the individual switching programs with one 3D interface (see below).
- After every boot the stick belongs to the Wii.
- With a split card the Pi does not mind the Wii simply being switched off.
- 20 self-drawn themes for WiiFlow Lite are included.

![Theme examples](themes/preview.png)

## The Wii cockpit

Four pages: Cockpit (Wii Menu, Homebrew Channel, language, all off), Games, Classics and Tools (stick to PC and everything else). Programs in `/apps` are found automatically. The clock, CPU, RAM, free space, Wi-Fi and temperature come live from the Pi, about once per second. The interface is available in English and German. It follows the language of the Wii; the globe on the page Cockpit changes it by hand.

| Button | Function |
|---|---|
| D-pad left / right | choose a program, continues on the next page at the end |
| A, or point + A | start |
| Minus / Plus, or D-pad up / down | change page |
| 1 | background: silk ribbons, dots, lava lamp |
| 1 (hold) | lounge |
| 2 | Wii Menu |
| HOME | Homebrew Channel |
| B (hold) + 1 | Priiloader |
| Power | switch off Pi and Wii |

**Lounge and screensaver:** in the lounge the menus disappear and only the background stays. Six themes (lava lamp, soap bubbles, star flight, northern lights, silk ribbon, dots) with adjustable colours, speed, number and transparency. HOME shows the buttons, B goes back. Holding A pulls the bubbles towards the pointer. The hints fade out by themselves and the settings are saved. After 5 minutes without input the lounge starts as a screensaver.

![Lounge themes](docs/lounge.png)

**Booting straight into the cockpit** needs [Priiloader](https://github.com/DacoTaco/priiloader) already installed (tested with 0.10.0). Only do this if you know how to get back into Priiloader:

1. In the cockpit hold B and press 1. In Priiloader choose Load/Install File, wait 10 seconds, select Wii-Cockpit and press A until it says "installed".
2. Start "Installed File" once as a test.
3. Settings: `Autoboot: Installed File`, `Return to: Autoboot`, then save settings.

Way back: plug in a USB keyboard and keep pressing ESC while switching on. That opens Priiloader, where Autoboot can be set to System Menu.

If the screen stays black during step 1, shut down the Pi (phone remote), switch off the Wii, unplug its power supply for 10 seconds and try again. That happened once here, the second attempt worked.

## How the switching works

The Wii program writes one request byte into sector 64, which is unused space in front of the first partition. A service on the Pi polls that sector, waits until the console is back in the Wii Menu, and then switches. The Wii program only writes if it finds the Pi's marker there, so other USB devices are never written to.

The cockpit uses three more sectors: the Pi writes its live data to sector 65, the Wii a sign of life to sector 66 and the lounge settings to sector 67. The Pi only writes while the cockpit is running, to spare the SD card. The picture itself is rendered by the Wii.

The Pi tells the Wii Menu and homebrew apart by the USB speed: full speed in the Wii Menu, high speed in homebrew and games. This was observed on one Wii Mini.

## You need

- A Wii Mini with the Homebrew Channel already installed, see [First the Homebrew Channel](#first-the-homebrew-channel)
- A microSD card (16 GB or more) and a USB **data** cable
- One of these small computers:

| Board | For whom | Status |
|---|---|---|
| **Raspberry Pi Zero W** | **recommended:** cheap and powerful enough, boots a little slower | tested, following these exact steps |
| **Raspberry Pi Zero 2 W** | same installation, four cores, usually more expensive | not tested yet, reports welcome |
| **Orange Pi Zero 2W** | boots fast, but its Wi-Fi is more delicate, see [its own section](#orange-pi-zero-2w) | in daily use, but with a card that was built by hand |

With the Pi Zero W, the Wii received a steady 8 MB/s or so.

A Pi Zero **without W** has no Wi-Fi and will not do. The Pi connects to the Wii through its data socket (on a Raspberry Pi the one labelled "USB") and is powered by it as well.

### First the Homebrew Channel

This project does not modify the console, it needs one that already runs homebrew. On a Wii Mini this is done with **[BlueBomb](https://github.com/Fullmetal5/bluebomb)**, over Bluetooth. You need a computer with Linux, a Bluetooth adapter and an ordinary USB stick (FAT32).

1. Follow the [BlueBomb guide](https://wii.hacks.guide/bluebomb) on wii.hacks.guide step by step. Take the steps for the **Wii Mini**, not those for the regular Wii, and rather no videos.
2. Make a **NAND backup** right away and keep it safe.
3. Optional: [Priiloader](https://wii.hacks.guide/priiloader), only needed for booting straight into the cockpit.

A mistake here can brick the console. The tools come from their own projects and are not included.

## Installation (Raspberry Pi)

**1. Write the card.** In [Raspberry Pi Imager](https://www.raspberrypi.com/software/) choose **Raspberry Pi OS Lite (32-bit)**, the regular one, not "Legacy". In the customisation set host name `wiistick`, user, password, Wi-Fi and SSH. The Pi Zero W and Zero 2 W only support 2.4 GHz.

**2. Delete one word, before the first boot.** Plug the card in again and double-click `windows/Karte vorbereiten.cmd` ("prepare card"). This also works if Windows does not assign a letter to the drive `bootfs`. Always cancel when Windows offers to format something. Or by hand: open `cmdline.txt` on the drive `bootfs` and remove the word `resize`, keeping everything on one line. Otherwise the system takes over the whole card on its first boot and leaves no separate area for the Wii.

**3. Boot the Pi and set it up.** First connect the Pi to a USB power supply, wait a few minutes, then on the PC in the folder of this project:

```bash
scp -r pi USER@wiistick.local:umschalter
ssh USER@wiistick.local
```

And on the Pi:

```bash
sudo bash umschalter/wii-stick.sh setup
sudo reboot
```

It asks for a password for the network share on the way and ends with `SETUP-OK`. Messages of the script are in German. Then connect the Pi to the Wii. The Homebrew Channel shows the cockpit, stick to PC and all off.

**Without split card and protection**, for example on a card already in use: `setup --einfach` ("simple"). The Wii storage is then one large file, and the Pi must always be shut down with "all off". Afterwards install the programs, with the Wii in the Wii Menu:

```bash
sudo wii-stick pc
mkdir -p /srv/wii/apps
cp -r ~/umschalter/an-pc /srv/wii/apps/stick_an_pc
cp -r ~/umschalter/alles-aus /srv/wii/apps/alles_aus
cp -r ~/umschalter/cockpit /srv/wii/apps/cockpit
sudo wii-stick wii
```

## Split card and protection

The system gets the first 6 GB, the rest belongs to the Wii. This gives you two things:

- **Protection when switching off:** the system runs read-only and changes only go to memory. You may therefore simply switch the Wii off. Exception: not while files are being copied to the stick or a game is saving, because the Wii area stays writable.
- **Reinstalling without losing the Wii area:** repeat the installation, `setup` finds the existing area and leaves it unchanged. **Step 2 is crucial here:** if you forget the word `resize`, the Wii area is lost. Back up what matters first.

As changes to the system are gone after switching off, do this for updates, a new Wi-Fi or a new password:

```bash
sudo wii-stick schutz aus && sudo reboot      # protection off
# ... make your changes ...
sudo wii-stick schutz an && sudo reboot       # protection on
sudo wii-stick schutz status
```

**Installing a new version of this project:** protection off and reboot, copy the folder `pi` to `umschalter` again, run `setup` once more, reboot. The Wii area stays unchanged, new programs for the Wii have to be copied to `apps` by hand.

If `wiistick.local` is not found for a moment: wait briefly or use the address shown in your router.

If you can no longer reach the Raspberry Pi: put an empty file `kein-schutz.txt` ("no protection") on the drive `bootfs` with a PC, then it boots normally.

## Copying files

The share is `\\wiistick.local\wii`. It is only available while the PC has the stick.

For files above roughly 300 MB use `scp -r "F:\My Folder" USER@wiistick.local:/srv/wii/`, which normally comes with Windows 10 and 11, or optionally WinSCP. Windows Explorer makes the Pi reserve the full file size first, which takes minutes on FAT32, and gives up. Expect 1 to 1.3 MB/s with a Pi Zero W.

`windows` contains double-click files for switching from a PC. Enter your Pi user name in them first. They expect an SSH key at `%USERPROFILE%\.ssh\wiistick_ed25519`.

To use the themes, copy the contents of `themes` (without `preview.png`) to `wiiflow/themes_lite`.

## Orange Pi Zero 2W

Same program, a little more manual work. The base is the official **Debian 12 image (Bookworm, server, kernel 6.1)** from [orangepi.org](http://www.orangepi.org/). Here the resizing is switched off on a Linux computer before the card is written:

```bash
xz -dk Orangepizero2w_*.img.xz 2>/dev/null || true      # only if still packed
L=$(sudo losetup -fP --show Orangepizero2w_*.img)
sudo mount "${L}p1" /mnt
sudo touch /mnt/root/.no_rootfs_resize                   # do not grow the system
sudo umount /mnt; sudo losetup -d "$L"
```

Then write the card, boot with screen and keyboard or the serial console, set up Wi-Fi with `sudo orangepi-config`, set your own passwords, name it with `sudo hostnamectl set-hostname wiistick` and continue with step 3.

- The **outer** USB-C socket goes to the Wii, the middle one stays empty.
- `setup` also installs a watchdog that reloads the Wi-Fi driver when it hangs, and switches Bluetooth off, because both share one antenna.
- No `apt upgrade` without a backup, the vendor kernel is delicate.
- The way out via `kein-schutz.txt` does not exist here.

## Building the Wii programs

Ready-made files are in `pi/an-pc`, `pi/an-wii`, `pi/alles-aus` and `pi/cockpit`. To build them yourself:

```bash
docker run --rm -v "$PWD":/src devkitpro/devkitppc bash /src/wii/build.sh
```

## Status

Tested on **one** Wii Mini (PAL) with a Pi Zero W and Raspberry Pi OS based on Debian 13: switching in both directions, clean shutdown, phone remote, the network share, the cockpit including starting programs and booting straight into it. With the Pi Zero W the games appear about 40 seconds after power-on, the live data after about a minute. Not tested: the Nunchuk in the lounge, the English phone page on a real phone, the installation on Zero 2 W and Orange Pi following these exact steps, the Docker command in this form, other Wii models, other Pi models.

## Please note

- Never install a System Menu, IOS or cIOS made for the regular Wii on a Wii Mini.
- The phone remote has no password. Everyone in your network can use it. Never expose the Pi to the internet.
- Do not switch the Wii off while the PC is copying or a game is saving. It powers the Pi.
- This project contains no games, no covers, no keys, no Nintendo software and no tools for copying games, and it gives no help with that. It only shares your own files and homebrew. Respect the law of your country.
- Not affiliated with, authorised or endorsed by Nintendo. Wii and Wii Mini are trademarks of Nintendo, used here only to describe what the project works with. Product names in the program list belong to their owners.

## Disclaimer

- **No warranty.** This is a free hobby project. Everything here is provided "as is", without warranty of any kind. Sections 15 to 17 of the [GPL-3.0](LICENSE) apply.
- **No liability.** To the extent permitted by applicable law, the authors are not liable for any damage from using it or from being unable to use it. That includes bricked or damaged consoles, damaged Raspberry Pi boards, memory cards or other devices, lost data and saved games, and lost manufacturer warranty.
- **Your responsibility.** You decide what you do with your console and which programs and files you use. Whether modifying a console or making backup copies is allowed depends on your country. Find out first.
- **No illegal use.** This project is not meant for pirated games or other illegal purposes, and the authors do not support that. Please do not ask for games, keys or download sources, such requests are not answered.
- This is not legal advice.

## Thank you

This project stands on the work of others. If you enjoy it, buy them a coffee:

| Project | What it does here | Support |
|---|---|---|
| [devkitPro](https://devkitpro.org) with [libogc](https://github.com/devkitPro/libogc) | compiler and libraries, without them there would be no Wii program | [Patreon](https://www.patreon.com/devkitPro) |
| [BlueBomb](https://github.com/Fullmetal5/bluebomb) | opens the door to homebrew on the Wii Mini | a star on GitHub |
| [Priiloader](https://github.com/DacoTaco/priiloader) | lets the Wii boot straight into the cockpit | [Ko-fi](https://ko-fi.com/dacotaco) |
| [Homebrew Channel](https://github.com/fail0verflow/hbc) | starts homebrew on the Wii | a star on GitHub |
| [WiiFlow Lite](https://github.com/Fledge68/WiiFlow_Lite) | the game library with covers | a star on GitHub |
| [Dolphin](https://dolphin-emu.org) | every version of the cockpit was tried here first | report bugs, spread the word |

## How this was made

One person with a Wii Mini and a lot of ideas, and one AI as programming buddy. fhu123 had the ideas, did the hardware and tested everything on the real console with photos and videos. [Claude](https://claude.com/claude-code) (Anthropic) wrote the code for the Pi and the Wii, tested it in the emulator, tracked down the errors and wrote these instructions.

> "Without your help I would be nowhere near this point. I would have spent weeks researching." (fhu123, translated)

## Credits

Idea, hardware and testing on the console: [fhu123](https://github.com/fhu123). Programming buddy: Claude (Anthropic), with Claude Code. Built with devkitPPC and libogc, licenses of the parts used are in [licenses](licenses). The pictures of the cockpit were taken in the Dolphin emulator with sample values. Works with the Homebrew Channel, Priiloader and WiiFlow Lite, which are separate projects and not included. The themes were drawn by scripts written for this project.

License: [GPL-3.0](LICENSE)
