# VirtPort for Skylanders Battlegrounds (revival)

These files connect VirtPort phones to the [Battlegrounds revival](https://github.com/ilikeskylandersidk/Skylanders-Battlegrounds-Revival) over Wi-Fi.

The bridge runs inside the revival's **Battlegrounds Manager**, which is already the game's portal. The game APK itself is not changed, so you don't rebuild it.

## Install (about 5 minutes)

1. In your Revival folder, copy `virtport_server.py` into `BattlegroundsManager/`.
2. Apply the patch from the Revival folder: `git apply path/to/integration.patch`. It adds 3 lines to `BattlegroundsManager/portal_app.pyw`.
3. Copy the updated Manager to the tablet: the same `adb push` as in the Revival README, with `virtport_server.py` added to the list.
4. Start the Manager on the tablet with the Termux widget, as usual. Its log should say `VirtPort bridge listening on port 5678`.
5. Open VirtPort on each phone, on the same Wi-Fi. Tap **Battlegrounds (Mobile)**.

On a Windows PC with BlueStacks, steps 1 and 2 are enough. Click **Allow** when Windows asks about the firewall.

## Slots

| Slot | Holds |
|---|---|
| 1, 2 | The two Skylanders the game allows |
| Chest | The Treasure Chest (magic item) |
| 1 · other half, 2 · other half | Swapper Mode only: the other half of the Swap Force figure in slot 1 / 2 |

- **Swapper Mode** is the swap button in VirtPort's header. A top and a bottom count as one Skylander.
- **Two phones, one Swapper:** one phone puts the top in slot 1. The other turns on Swapper Mode and puts the bottom in. It lands in "1 · other half" automatically.
- **Achievements** is the trophy button. It shows all 31, with progress, and a pop-up when you earn one.

## Endpoints

The same API as the other bridges on port 5678. `/info` returns `{"emulator":"Battlegrounds","portal":"skylanders-mobile","slotCount":3,"swapperSlotCount":5}`. `/achievements` returns the Manager's achievement list with `pct`, `done` and `when`.

Figures from phones are kept in `BattlegroundsManager/virtport/` and saved back to the phone as the game writes to them. A phone that stops responding for 10 seconds has its figures taken off.

## Test

`py -I test_virtport_server.py PATH\TO\Revival\BattlegroundsManager` prints `ok`.

The patch was made against Revival commit `d65f13e`.
