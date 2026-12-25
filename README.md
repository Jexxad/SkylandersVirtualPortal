<p align="center"><img src="Source/SkylandersApp/www/assets/icon.png" alt="VirtPort icon" width="180"></p>

# VirtPort

**Your Android phone becomes the Skylanders Portal of Power for an emulator on your PC.** Tap a Skylander in the app and it lands in the game, over Wi-Fi.

- No real portal or figures needed. The app comes with the whole collection.
- Progress (XP, gold, upgrades) saves back into each figure, like a real toy.
- Got real figures? Put one on the back of your phone and it shows up in the game.
- Send a levelled-up character to a friend as a QR code.

## Quick start

1. Download the app and the emulator for your game:

   | Game console | Download for your PC | Start it with |
   |---|---|---|
   | Wii U | [Cemu_4_virtport.zip](https://github.com/Jexxad/SkylandersVirtualPortal/releases/latest/download/Cemu_4_virtport.zip) | `Cemu.exe` |
   | Wii | [Dolphin_virtport_windows_x64.zip](https://github.com/Jexxad/SkylandersVirtualPortal/releases/latest/download/Dolphin_virtport_windows_x64.zip) | `Dolphin.exe` |
   | PS3 | [RPCS3_virtport_windows_x64.7z](https://github.com/Jexxad/SkylandersVirtualPortal/releases/latest/download/RPCS3_virtport_windows_x64.7z) (open with 7-Zip) | `rpcs3.exe` |
   | 3DS | [Azahar_virtport_windows_x64.zip](https://github.com/Jexxad/SkylandersVirtualPortal/releases/latest/download/Azahar_virtport_windows_x64.zip) | `azahar.exe` |
   | Android (Battlegrounds) | No download: add [the bridge](Source/Battlegrounds/) to the [Battlegrounds revival](https://github.com/ilikeskylandersidk/Skylanders-Battlegrounds-Revival) Manager | the Manager |

   Phone: [VirtPort.apk](https://github.com/Jexxad/SkylandersVirtualPortal/releases/latest/download/VirtPort.apk)

2. On the PC: extract the emulator, run it, and start a Skylanders game. If Windows asks about network access, click **Allow**.
3. On the phone: install `VirtPort.apk` (allow installs from unknown sources if asked).
4. Put the phone and PC on the same Wi-Fi.
5. Open the app and tap your PC when it shows up. Then tap a Skylander to place it.

Games are not included. Use your own legally obtained copies.

**PC not showing up?** Tap "Connect Manually" and type the PC's IP address. Still nothing: check the Windows firewall allows the emulator.

**Had the original VirtPort app installed?** Uninstall it first; the two are signed differently. That deletes its saved progress, so QR-send anything you want to keep to yourself before you do.

The Dolphin, RPCS3 and Azahar builds are new and not fully tested with every game yet. Older versions are on the [Releases](../../releases) page.

## Using real figures

You need a phone that reads MIFARE Classic tags (an NXP NFC chip). Most Samsung phones do; many Pixels don't. The app tells you if yours can't.

**Play with a figure**

1. Connect to your emulator as usual.
2. Tap 📡 in the top bar and start the NFC Portal.
3. Put the figure flat on the back of the phone.

The first time, the app makes a library copy named after the figure and places it on the portal. Lift the figure off and it leaves the portal, with its progress synced into the app first.

- **"Save progress back to the figure"** writes new progress to the toy every few seconds while it's on the phone. Only save data is written, never the figure's ID or locks. If a save is cut off, put the figure back and it finishes.
- **One figure at a time.** The phone has one NFC antenna. You can still add others from the library by hand.
- **Progress doesn't match?** (say you played it on a real console) The app asks which one to keep.

**Copy a figure without playing:** tap "Import Real Figure" on the start screen, hold the figure on the phone for a second or two, then save it as a new copy or replace the library entry. This only reads the figure.

## For developers

| Folder | What it is |
|---|---|
| `Source/SkylandersApp/` | The Cordova app. GitHub Actions builds the APK on every push ([android.yml](.github/workflows/android.yml)). |
| `Source/SkylandersApp/local-plugins/cordova-plugin-skylander-nfc/` | Native Android plugin that reads and writes real figures (works out each sector's key from the tag ID) and runs the live NFC portal. |
| `Source/SkylandersApp/tools/build-figure-index.js` | Rebuilds `www/assets/dump/figure_index.json`, which matches a scanned figure to its library file. Run it after adding or renaming dumps. |
| `Source/Cemu/` | Modified Cemu source with the Wi-Fi bridge. |
| `Source/Dolphin/`, `Source/RPCS3/`, `Source/Azahar/`, `Source/Battlegrounds/` | The bridge for each emulator plus a patch that hooks it in. |

### The Wi-Fi bridge

Every emulator runs the same small HTTP server on port `5678`. The app uses:

- `/ping`: finds emulators on the network (answers `PONG`)
- `/info`: names the emulator and its slot count, for example `{"emulator":"Azahar","portal":"skylanders-3ds","slotCount":1}`
- `/upload`, `/download`: send a figure to a slot, fetch its updated save
- `/?cmd=SUMMON`, `/?cmd=CLEAR`: place or remove a figure
- `/heartbeat`, `/claim`, `/slots`: which phone owns which slot. A figure comes off if its phone goes quiet for 10 seconds.

### Building the emulators

[Build Windows Emulators](.github/workflows/emulator-windows.yml) builds Dolphin, RPCS3 and Azahar for Windows on every push that changes their bridge. It checks out a pinned commit of each upstream project, copies the bridge in, applies the patch, and uploads `Dolphin-`, `RPCS3-` and `Azahar-VirtPort-Windows-x64` artifacts. Takes about 45 minutes.

Upstream sources: [dolphin-emu/dolphin](https://github.com/dolphin-emu/dolphin), [RPCS3/rpcs3](https://github.com/RPCS3/rpcs3), [tsapZ/azahar](https://github.com/tsapZ/azahar/tree/skylanders) (the Azahar fork that emulates the 3DS portal). To upgrade one, change its pinned commit and fix its patch together.

### Cemu changes

Added or changed in Cemu:

- `src/Cafe/OS/libs/nsyshid/Skylander.cpp` (also sets USB polling to 33 ms, like the real portal)
- `src/Cafe/OS/libs/nsyshid/SkylanderXbox360.cpp`
- `src/gui/wxgui/EmulatedUSBDevices/SkylanderServer.cpp` and `.h` (the Wi-Fi bridge)

To port to a newer Cemu:

1. Clone it from [cemu-project/Cemu](https://github.com/cemu-project/Cemu).
2. Copy those four files from `Source/Cemu/src/` to the same paths.
3. Add `SkylanderServer.cpp` to the matching `CMakeLists.txt` and link the networking libraries it needs.
4. Build with Cemu's [BUILD.md](https://github.com/cemu-project/Cemu/blob/main/BUILD.md).

## Planned

- Achievements in the app
- A lighter mode for older or slower phones

## Credits

- VirtPort was created by [TonyHacker03](https://github.com/TonyHacker03/SkylandersVirtualPortal). This repository adds real figures over NFC and the Dolphin, RPCS3 and Azahar bridges.
- Dolphin and RPCS3 bridges started by vishnuduttvipin11-sys.
- 3DS portal emulation in Azahar by [tsapZ](https://github.com/tsapZ/azahar/tree/skylanders).
- Skylanders Battlegrounds revival by [ilikeskylandersidk](https://github.com/ilikeskylandersidk/Skylanders-Battlegrounds-Revival).
- Element symbols by Inklander, used with credit as their terms ask.
- Cemu is by the Cemu team (Exzap and contributors), licensed under the Mozilla Public License 2.0. See [cemu.info](https://cemu.info/).
- Dolphin, RPCS3 and Azahar are made by their own teams and licensed under the GPL.
