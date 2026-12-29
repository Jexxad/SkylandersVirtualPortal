# VirtPort for Skylanders Battlegrounds (revival)

These files put a Wi-Fi Portal of Power inside the [Battlegrounds revival](https://github.com/ilikeskylandersidk/Skylanders-Battlegrounds-Revival) game. The tablet runs only the game: no Termux, no Battlegrounds Manager. VirtPort phones on the same Wi-Fi are the portal.

## One APK for a tablet (easiest)

`oneapk/one_apk.py` turns the phone build into **one APK with the game data inside**. Copy it to the tablet, tap it, install. On the first launch it shows "Setting up the game" for about a minute while it copies its data into place, then the game starts.

```
py -I build.py --phone "Skylanders Battlegrounds 1.3.3.xapk"
py -I VIRTPORT\Source\Battlegrounds\oneapk\one_apk.py BattlegroundsManager\game\Battlegrounds-phone.apk BattlegroundsManager\game\main.29.com.activision.skylanders.battlegrounds.obb patcher\key\bg-test.jks patcher\key\bg-test-key.txt Battlegrounds-tablet.apk
```
(Run from the Revival folder, with `VIRTPORT` your VirtPort folder, after step 1 of "Android setup" below; needs the JDK's `jarsigner` and the Android build-tools' `zipalign` on PATH.)

- **Size:** about 670 MB, and the tablet needs about 1.4 GB free (the APK plus the copied data).
- **Android 14+:** it targets Android 6 (API 23), the lowest Android 14 lets you install with a tap. The usual build targets 17 and needs `adb install --bypass-low-target-sdk-block`.
- **The setup screen:** `oneapk/src/`, built into `oneapk/classes2.dex` with `javac --release 8` and `d8 --min-api 23`. It takes the launcher's place in the manifest and starts the game's own activity when the data is there.

## Android setup (about 20 minutes)

Our version of the Revival's [Android setup](https://github.com/ilikeskylandersidk/Skylanders-Battlegrounds-Revival#android-setup): the same game, but the portal is inside it, so **no Termux and no Manager**. The phones with VirtPort are the portal.

**You need:**
- A tablet or phone that runs 32-bit ARM apps (`armeabi-v7a`): most do. It runs the game.
- One or two phones with VirtPort, on the same Wi-Fi.
- A PC with the Revival's build tools, [platform-tools](https://developer.android.com/tools/releases/platform-tools) (`adb`) and a USB cable.

### 1. Build the game

1. Copy `libportalbridge_arm.so` from here over `patcher/bridge/libportalbridge_arm.so` in your Revival folder.
2. In the Revival folder, run `py -I build.py --phone "Skylanders Battlegrounds 1.3.3.xapk"`.

This makes `BattlegroundsManager\game\Battlegrounds-phone.apk` and the OBB next to it.

To build the library yourself instead of step 1: run `git apply revival.patch` in the Revival folder (made against commit `d65f13e`), then `make_patches_arm.py` (needs Zig 0.13.0 and pyelftools).

### 2. Turn on USB debugging on the tablet

1. Settings > About > tap **Build number** 7 times.
2. Settings > System > Developer options > turn on **USB debugging**.
3. Plug it into the PC and tap **Allow**. `adb devices` should list it.

### 3. Install the game and its data

In the Revival folder, run:
```
adb install -r --bypass-low-target-sdk-block BattlegroundsManager\game\Battlegrounds-phone.apk
adb push BattlegroundsManager\game\main.29.com.activision.skylanders.battlegrounds.obb /data/local/tmp/bg.obb
adb shell "mkdir -p /sdcard/Android/obb/com.activision.skylanders.bgrnds.revive && cp /data/local/tmp/bg.obb /sdcard/Android/obb/com.activision.skylanders.bgrnds.revive/main.29.com.activision.skylanders.bgrnds.revive.obb && rm /data/local/tmp/bg.obb && chmod 775 /sdcard/Android/obb/com.activision.skylanders.bgrnds.revive && chmod 664 /sdcard/Android/obb/com.activision.skylanders.bgrnds.revive/*.obb"
```
- **`--bypass-low-target-sdk-block`:** Android 14 and later refuse the game without it (`INSTALL_FAILED_DEPRECATED_SDK_VERSION`). If your adb doesn't know the flag, update platform-tools.
- **Why the copy and `chmod`:** Android 11+ won't let `adb push` write into `Android/obb`, and without the `chmod` the game loads to the end and starts again from 0.

### 4. Play

1. Start the game on the tablet.
2. Open VirtPort on each phone and tap **Battlegrounds (Mobile)**.

The portal answers from the moment the game starts, even during the tutorial (the game itself reads figures only once its portal is on, after the tutorial). If the game restarts, the phones find it again within seconds.

## How it works

- The game's bridge (`libportalbridge.so`) first looks for a Battlegrounds Manager on port 7777, as before. If one answers, the game uses it, as before.
- If no Manager answers, the bridge is the portal itself. It answers the game's portal commands and serves VirtPort on port 5678 (`virtport.c`).
- What the game saves to a figure stays in memory on the tablet. VirtPort downloads it back to the phone, the same as with the emulators.
- A phone that stops responding for 10 seconds has its figures taken off.
- Six requests are answered at once, so one slow phone doesn't hold up the other.

## Slots

| Slot | Holds |
|---|---|
| 1, 2 | The two Skylanders the game allows |
| Chest | The Treasure Chest (magic item) |
| 1 · other half, 2 · other half | Swapper Mode only: the other half of the Swap Force figure in slot 1 / 2 |

- **Swapper Mode:** the swap button in VirtPort's header. A top and a bottom count as one Skylander.
- **Two phones, one Swapper:** one phone puts the top in slot 1. The other turns on Swapper Mode and puts the bottom in; it lands in "1 · other half".
- **Achievements:** the trophy button. It shows all 31 with progress, plus a pop-up when one is earned.

## Endpoints

The same API as the other bridges on port 5678. `/info` returns `{"emulator":"Battlegrounds","portal":"skylanders-mobile","slotCount":3,"swapperSlotCount":5}`. `/achievements` returns the 31 achievements with `pct` and `done`.

## Test

`test/harness.c` runs `virtport.c` on Windows with a fake game. Build it with Zig, then run `py -I test/run_test.py PATH\TO\harness.exe` (prints `ALL OK`) and `py -I test/stall_test.py PATH\TO\harness.exe` (phones that go quiet don't block the others; prints `STALL OK`):

```
zig cc -target x86-windows-gnu -O1 -w -I. -o harness.exe test/harness.c -lws2_32
```


## BlueStacks on a PC

Build the BlueStacks game instead (`py -I build.py "Skylanders Battlegrounds 1.3.3.xapk"`). It has the same portal inside, but BlueStacks hides it from the Wi-Fi, so the PC passes it on:

1. In BlueStacks: Settings > Advanced > turn on **Android Debug Bridge**. It shows the port (often 5555).
2. Once, in an admin terminal (lets the phones reach port 5678 on the PC):
   ```
   netsh interface portproxy add v4tov4 listenport=5678 listenaddress=0.0.0.0 connectport=5679 connectaddress=127.0.0.1
   netsh advfirewall firewall add rule name="VirtPort Battlegrounds" dir=in action=allow protocol=TCP localport=5678 profile=private
   ```
3. Each time BlueStacks starts: `adb connect 127.0.0.1:5555`, then `adb forward tcp:5679 tcp:5678`.
4. Start the game, then tap **Battlegrounds (Mobile)** in VirtPort.
