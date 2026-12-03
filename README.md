<div align="center">
  <h1>VirtPort (Virtual Portal for Cemu)</h1>
  <p>A mobile companion app and custom Cemu build that turns your Android device into a wireless Skylanders Portal of Power.</p>
</div>

## 🌟 Overview

**VirtPort** completely replaces the need for a physical Skylanders Portal of Power and physical figures when playing Skylanders games on the Wii U emulator. 

By running a custom build of **Cemu** and the **VirtPort Android App**, your Android phone becomes a fully functional, real-time virtual portal over Wi-Fi!

### ✨ Features
- **📱 Phone as a Portal**: No more physical hardware required. Connect your Android device directly to Cemu via your local Wi-Fi network.
- **⚡ Real-Time Syncing**: Instantly place or remove Skylanders, Traps, Creation Crystals, and Vehicles. Changes reflect instantly in-game.
- **📂 Preloaded Library**: The app comes preloaded with the entire collection of Skylander `.dump` files. No need to manually download or transfer any files!
- **🔄 Progress Saving**: Experience, Gold, and Upgrades are automatically saved back to your `.dump` files just like the real figures!
- **📤 QR Sharing**: Send your fully upgraded Skylanders or custom Creation Crystals to friends instantly via compressed QR codes.
- **📡 NFC Portal (Real Figures)**: Put a physical Skylander on the back of your phone and it appears in-game; take it off and it leaves. Progress can be saved back to the real figure, just like a real portal.

---

## 📥 Installation & Setup

You can find the compiled Cemu build and the Android APK in the **[Releases](../../releases)** section of this repository.

### Step 1: Setup Cemu
1. Go to the **Releases** page and download **`Cemu_4_virtport.zip`**.
2. Extract the zip file to a folder of your choice on your PC.
3. Open `Cemu.exe`. 
4. Launch your Skylanders game of choice.

### Step 2: Setup the VirtPort App
1. From the **Releases** page, download **`VirtPort.apk`** to your Android device and install it.
2. *Note: You may need to enable "Install from Unknown Sources" in your Android settings.*
3. Ensure your Android device and your PC are connected to the **same Wi-Fi network**.

### Step 3: Connect and Play!
1. Open the **VirtPort** app on your phone.
2. The app will automatically scan your local network for your running Cemu instance. 
3. Tap on your PC's IP address when it appears.
4. You will see the main Portal interface. Tap any slot to add a Skylander from your library. The Skylander will instantly appear in the game!

### Using Real Figures (NFC Portal)
1. Turn on NFC on your phone and connect to Cemu as usual.
2. Tap the **📡** button in the top bar and press **Start NFC Portal**. Tick **Save progress back to the figure** if you want your real toy to keep the progress you make in-game.
3. Put a figure on the back of your phone. It's added to your library (as its own copy, named after the figure's nickname) and placed on the portal.
4. Play! With saving turned on, new levels, gold and upgrades are written to the figure every few seconds while it's on the phone. The bar above the portal shows when it last saved.
5. Take the figure off the phone and it's removed from the portal.

The phone can only read one figure at a time. You can still add more characters from the library by hand.

If a figure's progress on the toy and in the app have drifted apart (for example you played on a real console), the app asks which one to keep.

> Writing only touches the save data on the figure. The figure's identity and lock settings are never changed, and Skylanders figures don't allow them to be changed anyway. So if a save gets interrupted, put the figure back on the phone and it will finish saving.

### Importing a Figure Without Playing
1. Turn on NFC on your phone.
2. Tap **📡 Import Real Figure (NFC)** on the start screen, or tap **📡** in the portal screen's top bar and choose **Import a figure instead**.
3. Hold the figure flat against the back of the phone (where the NFC antenna is) until it reads, usually a second or two.
4. The app recognises the figure and shows its level and gold. Choose **Save as new copy** to keep it next to the library version, or **Replace** to overwrite the library version. If you scan the same figure again later, the app offers to update the copy you saved last time.

> **Phone compatibility:** Skylanders figures use MIFARE Classic tags, which need an NXP NFC chip. Most Samsung phones can read them. Many Google Pixel and other phones with non-NXP NFC chips can't, and the app will tell you if yours is one of them.
>
> Importing only reads the figure. Only the NFC Portal's "Save progress back to the figure" option ever writes to it.

---

## 🛠️ Repository Structure

- **`/SkylandersApp/`** - The Cordova source code for the Android Application.
  - `local-plugins/cordova-plugin-skylander-nfc/` - Native Android plugin that reads and writes figures over NFC. It works out each sector's key from the tag's ID, and handles one-off scans as well as the live portal mode (detects when a figure is placed or removed, and saves progress back).
  - `tools/build-figure-index.js` - Regenerates `www/assets/dump/figure_index.json` (figure ID → library file), used to recognise scanned figures. Re-run it after adding or renaming dumps.
- **`/Cemu/`** - The modified Cemu source code (C++) containing the custom EmulatedUSBDevice server logic.

---

## 🧩 Cemu Source Modifications

To implement the virtual portal logic and enable real-time communication with the Android application, the following files have been added/modified within the Cemu source code:

1. **`src/Cafe/OS/libs/nsyshid/Skylander.cpp`** (Contains the crucial 33ms USB polling rate adjustment to match physical hardware)
2. **`src/Cafe/OS/libs/nsyshid/SkylanderXbox360.cpp`**
3. **`src/gui/wxgui/EmulatedUSBDevices/SkylanderServer.cpp`**
4. **`src/gui/wxgui/EmulatedUSBDevices/SkylanderServer.h`**

These files implement a local HTTP REST API server (`SkylanderServer`) within the `EmulatedUSBDevices` module, which handles the USB hardware emulation of the portal and receives modifications and `.dump` files directly from the phone.

### How to Rebuild for Newer Cemu Versions
If you want to compile VirtPort for a more updated version of Cemu, follow these steps:
1. Clone the desired Cemu source code version from the [official repository](https://github.com/cemu-project/Cemu).
2. Copy the four files listed above (found inside the project's source .zip or in the `Cemu/src/` folder) to the corresponding paths in the new Cemu source tree.
3. Modify the `CMakeLists.txt` files to include `SkylanderServer.cpp` and ensure any necessary networking libraries for the HTTP server are linked.
4. Proceed with the normal CMake compilation as indicated in the [official Cemu build guide](https://github.com/cemu-project/Cemu/blob/main/BUILD.md).

---

## 🚀 Upcoming Features (TODO)

- **🏆 In-App Achievements**: A complete achievement system to track your progress and unlock rewards within the app.
- **⚡ Lite Mode**: An optimized, lightweight rendering mode to ensure perfectly smooth performance on older or lower-end Android devices.
- **🐬 Dolphin Emulator Support**: Bring VirtPort to Nintendo Wii by integrating with the Dolphin Emulator.
- **🎮 RPCS3 Emulator Support**: Bring VirtPort to the PlayStation 3 by integrating with the RPCS3 Emulator.

---

## ⚖️ Credits & Copyright Attribution

VirtPort was originally created by [TonyHacker03](https://github.com/TonyHacker03/SkylandersVirtualPortal). This repository adds the NFC Portal (real figure support).

**VirtPort** relies on a custom fork of **Cemu**, the incredible open-source Wii U emulator.

- **Cemu** is created and maintained by the Cemu Team (Exzap and contributors).
- Cemu is licensed under the **Mozilla Public License 2.0 (MPL 2.0)**.
- For more information on Cemu, visit the official [Cemu Website](https://cemu.info/) or their [GitHub Repository](https://github.com/cemu-project/Cemu).

The modifications made to the Cemu source code in this project specifically implement a local WebSocket server (`SkylanderServer`) within the `EmulatedUSBDevices` module to allow bidirectional communication with the Android application.
