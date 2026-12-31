# Cloud Patrol 1.9.6 with a VirtPort Wi-Fi portal

`build.py` turns the game's APK and OBB into one signed APK that needs no server, no OBB folder and no
Bluetooth portal. Its docstring lists the steps and the tools it needs. No game file or key is kept here.

    py -I build.py GAME.apk MAIN.obb KEY.jks KEY.txt OUT.apk
    py -I check.py HOST:5678 FIGURE.dump          (checks the portal of a running game)

| File | What it is |
|---|---|
| `portal.c` | `libPortalController.so`: the portal library the game's C# code calls, on `../Battlegrounds/virtport.c` |
| `patch.cs` | the changes to the game's C# code |
| `src/` | the game's activity, plus the portal at start and a hidden navigation bar (`stubs/` is for javac only) |
| `cloudpatrol_achievements.h` | the 31 achievements for `/achievements` |

**Linking a toy.** Open a Skylander or a Magic Item in the game, press the portal button, then place that toy in
VirtPort. The game compares the toy's id and variant with its own list and unlocks it in the local save. Characters
from Swap Force and later are refused, except Mega Ram Dark Spyro, for which the game has a rule of its own.

**Typed codes** can't work: only Activision's server knew which toy a code belonged to. They get the game's
"could not connect to the server" message at once.

**Achievements.** Titles and totals are the game's own. The game has no descriptions or pictures for them: the
descriptions say what the code checks, and the icons in the app are the game's goal and upgrade icons.
