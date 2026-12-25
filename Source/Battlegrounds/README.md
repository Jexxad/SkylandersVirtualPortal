# VirtPort for Skylanders Battlegrounds (revival)

These files put a Wi-Fi Portal of Power inside the [Battlegrounds revival](https://github.com/ilikeskylandersidk/Skylanders-Battlegrounds-Revival) game. The tablet runs only the game: no Termux, no Battlegrounds Manager. VirtPort phones on the same Wi-Fi are the portal.

## Install (about 15 minutes)

1. Copy `libportalbridge_arm.so` from here over `patcher/bridge/libportalbridge_arm.so` in your Revival folder.
2. Build the game: `py -I build.py --phone "Skylanders Battlegrounds 1.3.3.xapk"`
3. Install the APK and the OBB on the tablet, as in the Revival README ("Install the game and its data").
4. Start the game on the tablet.
5. Open VirtPort on each phone, on the same Wi-Fi, and tap **Battlegrounds (Mobile)**.

To build the library yourself instead of step 1: run `git apply revival.patch` in the Revival folder (made against commit `d65f13e`), then `make_patches_arm.py` (needs Zig 0.13.0 and pyelftools).

## How it works

- The game's bridge (`libportalbridge.so`) first looks for a Battlegrounds Manager on port 7777, as before. If one answers, the game uses it, and BlueStacks setups work as before.
- If no Manager answers, the bridge is the portal itself. It answers the game's portal commands and serves VirtPort on port 5678 (`virtport.c`).
- What the game saves to a figure stays in memory on the tablet. VirtPort downloads it back to the phone, the same as with the emulators.
- A phone that stops responding for 10 seconds has its figures taken off.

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

`test/harness.c` runs `virtport.c` on Windows with a fake game. Build it with Zig, then run `py -I test/run_test.py PATH\TO\harness.exe`; it prints `ALL OK`:

```
zig cc -target x86-windows-gnu -O1 -w -I. -o harness.exe test/harness.c -lws2_32
```


## BlueStacks on a PC

In BlueStacks the game can't be reached from the phones, so the Battlegrounds Manager on the PC is the portal, and `bluestacks/` adds VirtPort to it:

1. Copy `bluestacks/virtport_server.py` into the Revival's `BattlegroundsManager/` and run `git apply bluestacks/integration.patch` in the Revival folder.
2. Build the BlueStacks game: `py -I build.py "Skylanders Battlegrounds 1.3.3.xapk"`
3. Start `Battlegrounds Manager.bat`. Click **Allow** when Windows asks about the firewall.
4. Open VirtPort on the phones and tap **Battlegrounds (Mobile)**.
