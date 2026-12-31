# Lost Islands 2.0.2 with a VirtPort Wi-Fi portal

`build.py` puts a Wi-Fi Portal of Power inside GooglyBlox's offline build of the game and signs it as one APK.
Its docstring lists the steps and the tools it needs. No game file or key is kept here.

    py -I build.py SkylandersLostIslands-2.0.2-offline.apk KEY.jks KEY.txt OUT.apk

| File | What it is |
|---|---|
| `bridge.c` | the game's portal and achievement calls, on `../Battlegrounds/virtport.c` |
| `loader.S` | loads the bridge when the game's library starts |
| `lostislands_achievements.h` | the 5 achievements for `/achievements` |

**Linking a figure.** The game turns its portal on at kingdom level 2. VirtPort finds the game once the island is on
screen, not on the title. Open the Skylanders screen and place the figure: the game opens its portal and links it.

**Web codes** can't work without Activision's server, so the button that asked for one is not drawn.

**Achievements** used to go to Google Play; they go to VirtPort instead. The app's pictures for them are other art
from the game: the originals were only on Google Play.

**Installing** over an APK signed with another key (GooglyBlox's own, for one) needs an uninstall, which deletes its save.
