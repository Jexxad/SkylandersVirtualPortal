<p align="center"><img src="Source/SkylandersApp/www/assets/icon.png" alt="VirtPort icon" width="180"></p>

# VirtPort

VirtPort turns an Android phone into the Skylanders Portal of Power for a game running on an emulator, or on an Android tablet. Drag a Skylander onto the portal in the app and it lands in the game over Wi-Fi.

You don't need a real portal or any figures, because the app comes with the whole collection. Progress like XP, gold and upgrades is saved back into each figure, the same as a real toy. If you do have real figures, hold one against the back of the phone and it shows up in the game. You can also send a levelled-up character to a friend as a QR code.

## Quick start

1. Download the app for your phone, [VirtPort.apk](https://github.com/Jexxad/SkylandersVirtualPortal/releases/latest/download/VirtPort.apk), and the emulator for your game:

   | Console | Download for your PC | Start it with |
   |---|---|---|
   | Wii U | [Cemu_4_virtport.zip](https://github.com/Jexxad/SkylandersVirtualPortal/releases/latest/download/Cemu_4_virtport.zip) | `Cemu.exe` |
   | Wii | [Dolphin_virtport_windows_x64.zip](https://github.com/Jexxad/SkylandersVirtualPortal/releases/latest/download/Dolphin_virtport_windows_x64.zip) | `Dolphin.exe` |
   | PS3 | [RPCS3_virtport_windows_x64.7z](https://github.com/Jexxad/SkylandersVirtualPortal/releases/latest/download/RPCS3_virtport_windows_x64.7z) (open with 7-Zip) | `rpcs3.exe` |
   | 3DS | [Azahar_virtport_windows_x64.zip](https://github.com/Jexxad/SkylandersVirtualPortal/releases/latest/download/Azahar_virtport_windows_x64.zip) | `azahar.exe` |
   | Android (Battlegrounds) | Nothing here. You build the game from your own copy, see [Source/Battlegrounds](Source/Battlegrounds/) | the game, on a tablet |
   | Android (Lost Islands, Cloud Patrol) | Nothing here either, see [Source/LostIslands](Source/LostIslands/) and [Source/CloudPatrol](Source/CloudPatrol/) | the game, on a tablet |

2. On the PC, extract the emulator, run it and start a Skylanders game. If Windows asks about network access, click Allow.
3. Install `VirtPort.apk` on the phone. Android may ask you to allow installs from unknown sources.
4. Put the phone and the PC (or tablet) on the same Wi-Fi.
5. Open the app and tap your PC when it appears, then hold a Skylander and drag it onto the portal.

Games aren't included, so use copies you own.

If your PC doesn't show up, tap "Enter IP address manually" and type its IP address. If that fails too, the Windows firewall is probably blocking the emulator.

If you had the original VirtPort app, uninstall it first, because the two are signed differently. Uninstalling deletes its saved progress, so send anything you want to keep to yourself by QR code before you do.

The Dolphin, RPCS3 and Azahar builds are newer and haven't been tested with every game. Older versions are on the [Releases](../../releases) page.

## Skylanders Battlegrounds

The Battlegrounds mobile game can run again thanks to the [Battlegrounds revival](https://github.com/ilikeskylandersidk/Skylanders-Battlegrounds-Revival). [Source/Battlegrounds](Source/Battlegrounds/) puts a VirtPort portal inside it, so a tablet runs the game and the phones are the portal, with no PC needed while you play. It can also build the game as a single APK with its data inside, which installs with a tap. The app gets two extras for this game: Swapper Mode for Swap Force halves, and an achievements screen.

## Lost Islands and Cloud Patrol

Both games can link figures again, with no PC and no Activision server. The tablet runs the game, your phone is the portal, and the app shows the game's achievements.

You build the game's APK once, from your own copy:

| Game | What you need | Script |
|---|---|---|
| Lost Islands 2.0.2 | GooglyBlox's offline APK | [Source/LostIslands](Source/LostIslands/) |
| Cloud Patrol 1.9.6 | The game's APK and its OBB file | [Source/CloudPatrol](Source/CloudPatrol/) |

Install it on the tablet, start the game, then open VirtPort on a phone on the same Wi-Fi.

- **Lost Islands:** the portal unlocks at kingdom level 2. Open the Skylanders screen in the game and place a figure in VirtPort. The app only finds the game once your island is on screen.
- **Cloud Patrol:** open Collection, pick a Skylander or Magic Item, tap the crown button and then the portal button, and place that same toy in VirtPort. It takes characters from Spyro's Adventure and Giants.

The game's typed toy codes don't work any more, because only Activision's server could check them. If another copy of the game is installed, Android may ask you to uninstall it first, which deletes its save.

Lost Islands has been played on a real tablet. Cloud Patrol has only been tested on an Android 9 emulator so far.

## Using real figures

Your phone has to read MIFARE Classic tags, which needs an NXP NFC chip. Most Samsung phones have one and many Pixels don't. The app tells you if yours can't.

To play with a figure, connect to your emulator as usual, tap the portal button in the top bar to start the NFC portal, and lay the figure flat on the back of the phone. The first time, the app makes a library copy named after the figure and puts it on the portal. When you lift the figure off, its progress is synced into the app and it leaves the portal.

- "Save progress back to the figure" writes new progress to the toy every few seconds while it's on the phone. Only save data is written, never the figure's ID or locks, and if a write is cut off it finishes the next time the figure is on the phone.
- The phone has one NFC antenna, so only one real figure at a time. You can still add others from the library.
- If the figure and the app disagree about progress, for example because you played it on a real console, the app asks which one to keep.

To copy a figure without playing, tap "Import a real figure" on the start screen and hold the figure on the phone for a second or two. Then save it as a new copy or replace the library entry. This only reads the figure.

## For developers

| Folder | What's in it |
|---|---|
| `Source/SkylandersApp/` | The Cordova app. GitHub Actions builds the APK on every push ([android.yml](.github/workflows/android.yml)). |
| `Source/SkylandersApp/local-plugins/cordova-plugin-skylander-nfc/` | The Android plugin that reads and writes real figures (it works out each sector's key from the tag ID) and runs the NFC portal. |
| `Source/SkylandersApp/tools/build-figure-index.js` | Rebuilds `www/assets/dump/figure_index.json`, which matches a scanned figure to its library file. Run it after adding or renaming dumps. |
| `Source/Cemu/` | Cemu's source with the Wi-Fi bridge added. |
| `Source/Dolphin/`, `Source/RPCS3/`, `Source/Azahar/` | Each emulator's bridge, plus a patch that hooks it in. |
| `Source/Battlegrounds/` | The portal inside the Battlegrounds revival, and the one-APK build. |
| `Source/LostIslands/`, `Source/CloudPatrol/` | The portal inside each game, and the script that builds its APK. |

### The Wi-Fi bridge

Every emulator runs the same small HTTP server on port `5678`, and the app uses these endpoints:

- `/ping` finds emulators on the network (the answer is `PONG`).
- `/info` names the emulator and its slot count, for example `{"emulator":"Azahar","portal":"skylanders-3ds","slotCount":1}`.
- `/upload` and `/download` send a figure to a slot and fetch its updated save.
- `/?cmd=SUMMON` and `/?cmd=CLEAR` place or remove a figure.
- `/heartbeat`, `/claim` and `/slots` track which phone owns which slot. A figure comes off when its phone has been quiet for 10 seconds.

### Building the emulators

[Build Windows Emulators](.github/workflows/emulator-windows.yml) builds Dolphin, RPCS3 and Azahar for Windows whenever a push changes one of their bridges, which takes about 45 minutes. It checks out a pinned commit of each upstream project, copies the bridge in, applies the patch and uploads the `Dolphin-`, `RPCS3-` and `Azahar-VirtPort-Windows-x64` artifacts.

The upstream sources are [dolphin-emu/dolphin](https://github.com/dolphin-emu/dolphin), [RPCS3/rpcs3](https://github.com/RPCS3/rpcs3) and [tsapZ/azahar](https://github.com/tsapZ/azahar/tree/skylanders), the Azahar fork that emulates the 3DS portal. To move one to a newer version, change its pinned commit and update its patch in the same change.

### Cemu changes

These files in Cemu were added or changed:

- `src/Cafe/OS/libs/nsyshid/Skylander.cpp`, which also sets USB polling to 33 ms like the real portal
- `src/Cafe/OS/libs/nsyshid/SkylanderXbox360.cpp`
- `src/gui/wxgui/EmulatedUSBDevices/SkylanderServer.cpp` and `.h`, the Wi-Fi bridge

To port them to a newer Cemu:

1. Clone [cemu-project/Cemu](https://github.com/cemu-project/Cemu).
2. Copy those four files from `Source/Cemu/src/` to the same paths.
3. Add `SkylanderServer.cpp` to the matching `CMakeLists.txt` and link the networking libraries it needs.
4. Build it as Cemu's [BUILD.md](https://github.com/cemu-project/Cemu/blob/main/BUILD.md) describes.

## Planned

- A lighter mode for older or slower phones

## Credits

- VirtPort was created by [TonyHacker03](https://github.com/TonyHacker03/SkylandersVirtualPortal). This repository adds real figures over NFC and the Dolphin, RPCS3, Azahar and Battlegrounds bridges.
- The Dolphin and RPCS3 bridges were started by a contributor.
- 3DS portal emulation in Azahar is by [tsapZ](https://github.com/tsapZ/azahar/tree/skylanders).
- The Skylanders Battlegrounds revival is by [ilikeskylandersidk](https://github.com/ilikeskylandersidk/Skylanders-Battlegrounds-Revival).
- The element symbols are by Inklander, credited as their terms ask.
- Cemu is by the Cemu team (Exzap and contributors) under the Mozilla Public License 2.0, see [cemu.info](https://cemu.info/).
- Dolphin, RPCS3 and Azahar are made by their own teams under the GPL.
