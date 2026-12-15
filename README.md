<p align="center"><img src="Source/SkylandersApp/www/assets/icon.png" alt="VirtPort icon" width="180"></p>

# VirtPort

VirtPort turns an Android phone into a Skylanders Portal of Power for Cemu (Wii U), Dolphin (Wii), RPCS3 (PS3), and Azahar (Nintendo 3DS). You run a compatible emulator bridge on your PC, open the app on your phone, and the two talk over Wi-Fi. Placing a Skylander in the app puts it on the portal in-game.

You don't need the real portal or the real figures. The app ships with `.dump` files for the whole collection, and progress (XP, gold, upgrades) is saved back into those files as you play, the same way a real figure stores it. It handles Skylanders, traps, Creation Crystals and vehicles. You can also send a levelled-up character or a custom Creation Crystal to a friend as a QR code.

If you do have real figures, the app can use them too. Put one on the back of your phone and it shows up in the game. Take it off and it leaves. See [Using real figures](#using-real-figures) below.

## Setup

Download the two files:

- [Cemu_4_virtport.zip](https://github.com/Jexxad/SkylandersVirtualPortal/releases/latest/download/Cemu_4_virtport.zip) for your PC
- [VirtPort.apk](https://github.com/Jexxad/SkylandersVirtualPortal/releases/latest/download/VirtPort.apk) for your phone (always the latest version)

Older versions are on the [Releases](../../releases) page.

On your PC, extract the zip somewhere, run `Cemu.exe` and start a Skylanders game.

On your phone, install `VirtPort.apk`. Android will probably ask you to allow installs from unknown sources. Make sure the phone and the PC are on the same Wi-Fi network.

Open the app and it'll scan the network for a compatible Cemu, Dolphin, RPCS3, or Azahar bridge. Tap your PC's IP address when it shows up (or use "Connect Manually" if it doesn't). From the portal screen, tap a Skylander in the library to place it in the game.

### Dolphin and RPCS3

Dolphin and RPCS3 bridges use the same VirtPort Wi-Fi protocol and port (`5678`) as Cemu and Azahar. The app automatically reads each bridge's `/info` metadata and displays whether it found Dolphin or RPCS3. The bridge must report a valid `slotCount` (from 1 to 8) for its supported portal slots.

Use a Dolphin or RPCS3 build with the VirtPort portal bridge enabled, start the matching Skylanders game, and connect the phone and PC to the same Wi-Fi network. Then select the Dolphin or RPCS3 entry shown by VirtPort.

The companion source patches are in `Source/Dolphin/` and `Source/RPCS3/`. They target the official repositories:

- [dolphin-emu/dolphin](https://github.com/dolphin-emu/dolphin)
- [RPCS3/rpcs3](https://github.com/RPCS3/rpcs3)

Both patches add the same HTTP endpoints used by the app:
`/ping`, `/info`, `/heartbeat`, `/slots`, `/claim`, `/upload`, `/download`,
and `SUMMON`/`CLEAR`.

Windows x64 builds with the bridge enabled are produced by
[Build Windows Emulators](.github/workflows/emulator-windows.yml). Run it from
the repository's Actions tab and download the `Dolphin-VirtPort-Windows-x64`
and `RPCS3-VirtPort-Windows-x64` artifacts when both jobs finish. The workflow
pins the upstream source revisions in its checkout steps; update the matching
integration patches and pins together when upgrading either emulator.

### 3DS games with Azahar

The 3DS games use an infrared Portal of Power, not the USB portal used by Cemu. Use an Azahar build with the VirtPort bridge enabled; the bridge listens on port `5678` and exposes one figure slot. Start a 3DS Skylanders game, connect the phone and PC to the same Wi-Fi, then select the Azahar (3DS) entry in VirtPort. Tapping a figure places it on the emulated portal; the app downloads updated figure data while you play and saves it back into that library entry. The 3DS game's own progress remains in Azahar's game save.

The Azahar integration is in `src/citra_qt/skylanders_portal_server.*` and `src/core/hle/service/ir/skylanders_portal.*` in the companion [Azahar Skylanders fork](https://github.com/tsapZ/azahar/tree/skylanders). The emulator bridge and app must both be installed; this repository's Cemu release does not include Azahar. Use your own legally obtained game dump.

If you already have the original VirtPort app installed, you'll need to uninstall it before installing this one, because the two builds are signed differently. Uninstalling deletes the progress stored in the app, so send anything you want to keep to yourself with QR first.

## Using real figures

This needs a phone that can read MIFARE Classic tags, which is what Skylanders figures use. That means a phone with an NXP NFC chip. Most Samsung phones have one. A lot of Pixels and other phones don't, and the app will tell you if yours can't read them.

To play with a figure, connect to Cemu as usual, tap 📡 in the top bar and start the NFC Portal. Put the figure flat on the back of the phone. The first time, the app gives it its own copy in your library, named after the figure's nickname, and places it on the portal. Take it off the phone and it's removed from the portal, with its progress synced into the app first.

If you tick "Save progress back to the figure", new progress from the game gets written to the toy every few seconds while it's sitting on the phone, like a real portal does. The bar above the portal shows when it last saved. Only the save data is ever written. The figure's ID and lock settings are never touched (Skylanders figures don't allow it anyway), so if a save gets cut off, put the figure back and it'll finish.

The phone has one NFC antenna, so it reads one figure at a time. You can still add other characters from the library by hand. If the progress on a figure and the progress in the app don't match when you put it down, for example because you played it on a real console in between, the app asks which one to keep.

To copy a figure into your library without playing, use "Import Real Figure" on the start screen (or 📡, then "Import a figure instead"). Hold the figure on the phone for a second or two, then save it as a new copy or replace the existing library entry. Importing only reads the figure.

## What's in this repo

`Source/SkylandersApp/` is the Cordova app. Two parts of it are specific to real figures:

- `local-plugins/cordova-plugin-skylander-nfc/` is a small native Android plugin that reads and writes figures. Each sector on a figure is locked with a key derived from the tag's ID, and the plugin works those keys out. It also handles the live portal mode, including noticing when a figure is lifted off.
- `tools/build-figure-index.js` regenerates `www/assets/dump/figure_index.json`, which maps a figure's character and variant ID to its library file. That's how a scanned figure gets recognised. Run it again if you add or rename dumps.

`Source/Cemu/` is the modified Cemu source. GitHub Actions builds a debug APK on every push that changes the app (see `.github/workflows/android.yml`).

## Cemu changes

These files were added or changed in Cemu:

- `src/Cafe/OS/libs/nsyshid/Skylander.cpp`, which also sets the USB polling rate to 33 ms to match the real portal
- `src/Cafe/OS/libs/nsyshid/SkylanderXbox360.cpp`
- `src/gui/wxgui/EmulatedUSBDevices/SkylanderServer.cpp`
- `src/gui/wxgui/EmulatedUSBDevices/SkylanderServer.h`

`SkylanderServer` is a small HTTP server inside Cemu's emulated USB devices module. The phone uses it to upload `.dump` files into portal slots, place and remove figures, and download the updated saves.

To port this to a newer Cemu, clone the version you want from the [Cemu repo](https://github.com/cemu-project/Cemu), copy those four files from `Source/Cemu/src/` into the same paths, add `SkylanderServer.cpp` to the relevant `CMakeLists.txt` and make sure the networking libraries it needs are linked. Then build as described in Cemu's [BUILD.md](https://github.com/cemu-project/Cemu/blob/main/BUILD.md).

## Planned

- Achievements in the app
- A lighter mode for older or slower phones

## Credits

VirtPort was originally created by [TonyHacker03](https://github.com/TonyHacker03/SkylandersVirtualPortal). This repository adds support for real figures over NFC.

Element symbols are by Inklander, used with credit as their terms ask.

Cemu is made by the Cemu team (Exzap and contributors) and is licensed under the Mozilla Public License 2.0. See [cemu.info](https://cemu.info/) and the [Cemu GitHub repo](https://github.com/cemu-project/Cemu).
