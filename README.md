<p align="center">
  <img src="assets/VItch_logo.png" alt="VItch" width="420">
</p>

<p align="center">
  GTA VI story-mode trainer (<code>.asi</code>) and Android companion app.<br>
  Version <code>0.5.1</code> · <a href="https://github.com/0x000NULL/vicehook">ViceHook SDK</a> (v0.32.0+, bundles v0.40.1) · <a href="LICENSE">MIT</a>
</p>

<p align="center">
  <a href="https://github.com/yashaswahuh/VItch/releases/latest">
    <img src="https://img.shields.io/badge/Download-v0.5.1-2ea44f?style=for-the-badge&logo=github" alt="Download">
  </a>
  <a href="https://gta6modding.net/forum/resources/vitch.2405/">
    <img src="https://img.shields.io/badge/GTA6Modding-Forum-8A2BE2?style=for-the-badge" alt="GTA6Modding">
  </a>
  <a href="https://www.virustotal.com/gui/file/3ec7a40d35a6f72079bb8873dd3d0323a61531ea2c96a5ad24a7441ab4fea8af">
    <img src="https://img.shields.io/badge/VirusTotal-Scan-394EFF?style=for-the-badge&logo=virustotal" alt="VirusTotal">
  </a>
  <a href="https://discord.gg/JT6SBQujfD">
    <img src="https://img.shields.io/badge/Discord-Join%20Server-5865F2?style=for-the-badge&logo=discord&logoColor=white" alt="Join Discord">
  </a>
</p>

---

**VItch** is a C++20 story-mode trainer for GTA VI (`VItch.asi`) with an optional Android app (`vitch-0.5.1.apk`) for controlling the mod over Wi-Fi or USB.

- **Build compatibility:** Built to work on any GTA VI build/launcher that supports ViceHook mods (v0.32.0+). Bundled ViceHook v0.40.1 adds CNF 2.0 (back up saves manually; `F10`/`F11` reserved by CNF) and EngineHook support, while optional v0.37+ features degrade gracefully on older ViceHook versions.
- **Save-safe:** Never writes to game files. Model swaps and unsafe states automatically hold game saves (`holdGameSaves` / `holdPauseSave`) until you restore.
- **Low overhead:** Runs on the script fiber using cached ViceHook layers (`layerDraw`) with zero DX12 Present hooks, zero detours, and zero blur passes. Idle features skip native calls completely.
- **WASD stays free:** You can walk and drive normally while the menu is open; only navigation keys are blocked from the game.

---

## Screenshots

### Android App (`v0.5.1`)

| Home | Map |
| :---: | :---: |
| <img src="assets/screenshots/android_home.png" alt="Home" width="280"> | <img src="assets/screenshots/android_map.png" alt="Map" width="280"> |

| Ops | World |
| :---: | :---: |
| <img src="assets/screenshots/android_ops.png" alt="Ops" width="280"> | <img src="assets/screenshots/android_world.png" alt="World" width="280"> |

### In-Game Menu (`VItch.asi`)
*In-game screenshots coming soon.*

---

## What's in the Mod

### Player & Wardrobe
- God mode, fast health regen, armour refill, infinite stamina, fill/infinite consumables, no ragdoll, always clean, walk on water.
- Clear wanted level / police heat, never wanted, police ignore, everyone ignore.
- NoClip (adjust speed on the fly with `,` and `.`), super jump + explosive landing, dash boost, move speed multiplier.
- Save-safe model changer (with Phone Guard), body proportions editor, piece-by-piece wardrobe, copy nearest NPC, saved outfits.
- Wallet / story cash / BuckMe checking deposits, Remember Options, and `=` to pin favorites.

### Vehicles & Garage
- **325+ vehicles + add-ons** with 3D model previews and persistent garage slots.
- **Mod Shop:** Full performance upgrade, compatible part browser (spoilers, rims, neon, liveries), random look, restore stock, vehicle armour kit, and plate-safe police siren kit.
- **Paint, Plates & Handling:** 5-slot paint studio, custom license plates, handling editor with per-model memory, downforce grip, brake boost, engine power multiplier.
- **Extras:** Refuel / infinite fuel, unlock & hotwire, always clean, auto-repair (0–1 GTA VI health scale), nitrous, vehicle fly, vehicle jump, horn boost, ejector seat, Auto-Drive v2 (speed slider, manual takeover, arrival stop, waypoint re-route).
- **Audio & HUD:** VItch FM radio & 3D boombox (`VItch\radio`), digital speedometer (KM/H or MPH).

### Weapons & Combat
- **117 weapons** with 3D previews, preset/saved loadouts, and weapon stat tuning.
- Infinite ammo, no reload, remove all ammo, zero recoil, one-shot kill, aim assist (configurable FOV circle & target filter).
- **10 Gun Modes:** Explosive, Teleport, Delete, Push, Freeze, Ignite, Gravity Hold, Vehicle Gun, Ragdoll Gun, plus normal.

### World, Sandbox & Camera
- **Time & Weather:** Time of day, freeze clock, sync PC clock, random weather cycle, snow/rain/wind/wetness/wave overrides, timecycles, slow/freeze time while menu is open, filtered clear area.
- **Sandbox:** Black hole, vortex, repulsor, super punch, shockwave pulse, ground slam, gravity inverter, car rain, fire trail, earthquake, freeze traffic, street riot, peds flee.
- **Spooner & Props:** Crosshair Spooner cam to grab, drag, rotate, and snap any world entity to ground, 50+ props, `.vscene` save/load.
- **Director & Camera:** Keyframe dolly, orbit cam, scenarios, pose studio (`pedBonesSet`), freecam, screenshots, Clean Recording Mode (`F9` hides all VItch UI for OBS), World ESP, aim inspector.

### Squad, Mods & Safety
- Armed bodyguards (heal & rally), escort convoy, aim/nearest NPC controller.
- ViceHook Mod Host, plugin profiler, keybind conflict checker, capability diagnostics, save backup manager & restore, `F8` reset all cheats.

### Android Companion (`vitch-0.5.1.apk`)
- **5 Tabs:** Home (quick toggles, live speed/RPM telemetry, pinned favorites), Map (interactive Leonida map, teleport, waypoint, bookmarks, nearby entity scan), Ops (vehicles, mod shop, 5-slot paint, weapons, squad, bank), World (weather, sandbox, radio, director, camera & gallery), and Phone (in-game messages, phone remote, wardrobe, body editor).
- Connects over LAN Wi-Fi, hotspot, or USB ADB with QR / 6-digit code pairing. Supports offline preview with code `000000`.

---

## What's Inside `VItch.zip`

```text
VItch.zip
├── ViceHook.dll                  # Official ViceHook v0.40.1 loader
├── VItch.asi                     # VItch trainer (x64 C++20)
├── VItch.manifest.ini            # Plugin version & ViceHook exports list
├── vicerpf_mods.dll              # ViceRPF mod loader DLL
└── VItch/
    ├── README.md                 # Quick reference
    ├── VItch_header.png          # Menu header image
    ├── VItch_icon.png            # Plugin icon
    └── lua-extension-example/    # Example Lua extension
```

`VItch.ini` (your saved settings, garage, outfits, and favorites) is never included in `VItch.zip`, so updating won't wipe your config.

---

## How to Install

### Method 1: Add as a TEQUILA Mod Source (Recommended)
1. Open **TEQUILA** and go to **Mods / Sources**.
2. Click **Add Source URL**.
3. Enter:
   ```text
   https://github.com/yashaswahuh/VItch
   ```
   *(Or use the JSON catalog directly: `https://raw.githubusercontent.com/yashaswahuh/VItch/main/catalog.json`)*
4. Find **VItch** in the list and hit **Install**. TEQUILA will handle updates from there.

### Method 2: Manual Install (TEQUILA Add Folder / Other Launchers)
1. Download **`VItch.zip`** from [Releases](https://github.com/yashaswahuh/VItch/releases).
2. Extract it into its own folder (e.g. `Mods\VItch\`) or into your launcher's `mods\` folder.
3. In **TEQUILA**, click **Add Folder...** and pick the folder containing `ViceHook.dll`, `VItch.asi`, and `VItch.manifest.ini`.
4. Launch GTA VI. You should see a toast: `VItch v0.5.1 loaded (F6 Menu, F5 Search, F8 Reset)`.

### Android Companion Setup
1. Install **`vitch-0.5.1.apk`** from [Releases](https://github.com/yashaswahuh/VItch/releases) (Android 8.0+).
2. In-game, press **`F6` → Settings & Safety → Android Phone Companion**, turn it on, and generate a pairing code.
3. Open the app on your phone:
   - **Wi-Fi / Hotspot:** Pick your PC from the list (or type its local IP), then enter the 6-digit code or scan the QR code.
   - **USB ADB:** Run `adb reverse tcp:47620 tcp:47620` and connect to `127.0.0.1:47620`.

---

## In-App Updates & What's New

- **PC (`VItch.asi`):** Checks GitHub Releases once in the background on startup (can be toggled in **Settings → Auto-Check Updates on Launch**). When an update is out, open **Settings → Install Update In-App** — it downloads `VItch.zip`, swaps `VItch.asi` atomically, and applies on your next game launch.
- **Android:** Checks GitHub Releases on launch and in **Settings → About & Updates**, downloads the APK, and opens Android's package installer.
- **What's New:** After updating, both the Android app and the in-game menu show a small What's New card once (also viewable anytime in Settings).

---

## Custom Radio & Music

You can add your own music to the in-game GTA VI radio wheel:
1. Create a folder at `VItch\radio\` next to `VItch.asi` (or subfolders like `VItch\radio\MyStation\` for separate stations, up to 16).
2. Drop your `.mp3`, `.wav`, `.flac`, or `.ogg` files inside.
3. Launch the game — VItch registers them onto the radio wheel automatically, and you can also play them via the 3D boombox or control stations from the Android app.

---

## Controls

| Key / Combo | Action |
| :--- | :--- |
| **`F6`** (or **`RB + A`**) | Open / Close VItch |
| **`F5`** or **`Ctrl + K`** | Search / Command Palette (`spawn <model>`, `tp x y z`, `time hh`, `cash amt`, `speed 0.5`) |
| **`=`** | Pin / Unpin vehicle or weapon to Favorites |
| **`F8`** | Reset all cheats & clean save state |
| **`F9`** | Clean Recording Mode (hides all VItch UI for OBS) |
| **`,` / `.`** | Adjust NoClip speed |

---

## Logs & Crash Reports

VItch keeps rolling logs in `VItch\logs\` next to `VItch.asi`:
- **`VItch.log`** — Current session log (rotates older runs to `VItch.prev.log` and `VItch.prev2.log`).
- **`crash-YYYYMMDD-HHMMSS.log`** — Written automatically if a guarded module or `VItch.asi` hits an exception. Logs the exception code, `module+RVA` fault address, 16-frame stack backtrace, active state, and the last 32 actions.
- You can switch **Mod Log Verbosity** (`Normal` / `Verbose`) or export a zip via **Settings → ViceHook Feature Diagnostics → Export Support Bundle**.

---

## Lua Extensions

Lua scripts can register commands into VItch using `vitch:register_cmd` — see [`examples/vitch-lua-extension/main.lua`](examples/vitch-lua-extension/main.lua).

---

## Building from Source

### PC (`VItch.asi`)
Requires Windows 10/11 (x64), MSVC C++20 Build Tools, CMake 3.21+, and [ViceHook SDK](https://github.com/0x000NULL/vicehook/releases) extracted into `third_party/vicehook/`.
```powershell
cmake -B build -A x64
cmake --build build --config Release
.\build\Release\vitch_companion_tests.exe
.\tests\run_vhsim_tests.ps1
.\scripts\package.ps1 -SkipMirror
```

### Android (`vitch-0.5.1.apk`)
Requires JDK 21 and Android SDK (API 36).
```bash
cd android
./gradlew testDebugUnitTest assembleRelease
```

---

## Credits & License

- **[ViceHook](https://github.com/0x000NULL/vicehook)** (MIT) by `0x000NULL` — GTA VI script hook, overlay, and SDK.
- **[Kerosene](https://github.com/ACDevkit/Kerosene)** (MIT) by `ACDevkit` and contributors — native research and UX ideas.
- **ScriptHook VI GTA VI NativeDB** (CC BY 4.0) — native names and signatures.
- **[gtadb.org](https://map.gtadb.org)** (CC BY 4.0) — Leonida landmark coordinates.

Licensed under **[MIT](LICENSE)** — free to use and modify with credit (`Copyright (c) 2026 yashaswahuh`).
