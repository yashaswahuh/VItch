<p align="center">
  <img src="assets/VItch_logo.png" alt="VItch" width="680">
</p>

<p align="center">
  <strong>Save-Safe GTA VI Story-Mode Trainer & Android Companion</strong><br>
  Version <code>0.5.0</code> · Powered by <a href="https://github.com/0x000NULL/vicehook">ViceHook SDK</a> (v0.32.0+, bundles v0.36.0) · <a href="LICENSE">MIT License</a>
</p>

---

## Table of Contents
1. [Overview & Compatibility](#overview--compatibility)
2. [Architecture & Performance](#architecture--performance)
3. [Screenshots](#screenshots)
4. [Feature Breakdown](#feature-breakdown)
5. [What's Inside `VItch.zip`](#whats-inside-vitchzip)
6. [Installation Guide](#installation-guide)
7. [Android Companion Setup](#android-companion-setup)
8. [In-App Updates & What's New](#in-app-updates--whats-new)
9. [Controls & Hotkeys](#controls--hotkeys)
10. [Mod Logs & Crash Diagnostics](#mod-logs--crash-diagnostics)
11. [Lua Extensions](#lua-extensions)
12. [Building from Source](#building-from-source)
13. [Credits & License](#credits--license)

---

## Overview & Compatibility

**VItch** is a C++20 `.asi` story-mode trainer for GTA VI paired with a native **Android Companion** app (`vitch-0.5.0.apk`). It is designed to stay lightweight, clean, and save-safe — writing zero game files and isolating every module under Win32 SEH fault guards.

> **Build Compatibility:** VItch is built to work across **all GTA VI builds and launchers that support ViceHook mods**. It has currently been tested on **Tequila**, and should work on other mod-capable builds and launchers (such as Vodka, VIctory, larp, darner, etc.) as well.

---

## Architecture & Performance

- **No DX12 Present hooks, no SafetyHook detours, no blur passes:** Pure script-fiber overlay execution taking only a few microseconds per tick (verifiable live under **Settings → VItch Tick Cost**).
- **Cached ViceHook Layers:** When the menu, Command Palette, Speedometer, or Status Bar HUD is visible and static, VItch submits a single cached `layerDraw` per frame.
- **Lazy Module Guards:** Idle toggles skip SEH frames and native calls completely.
- **WASD Pass-Through:** Drive and walk normally with WASD while navigating the menu; only menu navigation keys are held from the game, and the mouse cursor releases automatically while VItch is open.
- **Optional Companion Server:** The local LAN HTTP/SSE server thread only runs when Android Companion is enabled in Settings.

---

## Screenshots

### Android Companion (`v0.5.0`)

| Home | Interactive Map | Ops (Garage & Arsenal) | World & Sandbox |
| :---: | :---: | :---: | :---: |
| <img src="assets/screenshots/android_home.png" alt="VItch Android Home" width="210"> | <img src="assets/screenshots/android_map.png" alt="VItch Android Map" width="210"> | <img src="assets/screenshots/android_ops.png" alt="VItch Android Ops" width="210"> | <img src="assets/screenshots/android_world.png" alt="VItch Android World" width="210"> |

### In-Game PC Menu (`VItch.asi`)
> *In-game menu screenshots will be added shortly.*

---

## Feature Breakdown

### 1. Player, Wardrobe & QoL
- **Survivability & Movement:** God Mode, Fast Health Regen, Armour Vest Refill, Fill & Infinite Consumables, Infinite Stamina, No Ragdoll, Always Clean, Unified Clear Wanted + Police Heat, NoClip (with live `,`/`.` speed keys), Super Jump + Explosive Landing, Dash Boost, Move Speed Multiplier, Walk on Water.
- **Character & Wardrobe:** Save-Safe Model Changer with **Phone Guard**, Body Sculptor (baseline-safe proportions with save-reload cleanup), Piece-by-Piece Wardrobe, Copy Nearest NPC, Persistent Outfits.
- **Economy & QoL:** Wallet / Story Cash / BuckMe Checking deposits, **Remember Options**, **Universal Favorites (`=` to pin)**.

### 2. Vehicles & Garage
- **325+ Categorized Vehicles & Add-Ons:** Instant spawn with 3D model previews and Persistent Garage save/spawn slots.
- **Live Mod Shop:** Full Performance Upgrade, compatible part browser (spoilers, rims, neon, liveries), Random Look, Restore Stock, **Vehicle Armour Kit**, and plate-safe **Police Siren Kit**.
- **Paint, Plate & Handling:** 5-slot Paint Studio, Custom License Plates, Full Handling Tuner with **Per-Model Memory**, Downforce Grip, Brake Power Boost, Engine Power (clean exit release).
- **Driving & Fun:** Refuel / Infinite Fuel, Unlock & Hotwire, Always Clean, Smart Auto-Repair (GTA VI 0–1 health scale), Nitrous, Vehicle Fly, Vehicle Jump, Horn Boost, Ejector Seat, **Auto-Drive v2** (speed slider, WASD/stick takeover, arrival stop, waypoint re-route).
- **Audio & HUD:** **VItch FM Radio** & 3D Boombox (`VItch\radio`), Digital Speedometer (KM/H or MPH).

### 3. Weapons & Arsenal
- **117 Categorized Weapons:** 3D previews, Tactical & Saved Loadouts, Weapon Stat Lab.
- **Combat Modifiers:** Infinite Ammo, No Reload, Remove All Ammo, Sticky Zero Recoil, One-Shot Kill, **Aim Assist** (configurable FOV circle & target filter).
- **10-Mode Gun Lab:** Explosive, Teleport, Delete, Push, Freeze, Ignite, Gravity Hold, Vehicle Gun, Ragdoll Gun.

### 4. World, Atmosphere & Sandbox v2
- **Time & Weather:** Clock & Weather control, Freeze Clock, Sync PC Clock, Random Weather cycle, Snow/Rain/Wind/Wetness/Waves overrides, Timecycles, **Slow/Freeze Time in Menu**, **Filtered Clear Area**.
- **Sandbox v2 (12+ Toys):** Black Hole, Vortex, Repulsor, Super Punch, Shockwave Pulse, Ground Slam, Gravity Inverter, Car Rain, Fire Trail, Earthquake, Freeze Traffic, Street Riot, Peds Flee.

### 5. Spooner v2, Director & Squad
- **Crosshair Spooner Cam:** Grab, drag, rotate, and snap-to-ground any world entity, plus 50+ curated props and `.vscene` save/load.
- **Director & Camera:** Keyframe Dolly, Orbit Cam, Scenarios, Pose Studio (`pedBonesSet`), Freecam, Clean Screenshots, **Clean Recording Mode (`F9`)**, World ESP, Aim Inspector.
- **Squad & NPC:** Armed Bodyguards (Heal & Rally), Escort Convoy, Dual Aim / Nearest NPC Controller.

### 6. Mods, Safety & Diagnostics
- **Save Safety:** Zero game-file writes, mandatory Model-Swap Save Guard (`holdGameSaves` + `holdPauseSave`), Auto-Backup before mods, Save Backup Browser & Restore, one-click **Reset All Cheats (`F8`)**.
- **Mod Host & Diagnostics:** Native ViceHook Mod Host, Plugin Profiler, Keybind Conflict Inspector, ViceHook Feature Capability Matrix, Support Bundle Export, and rolling crash logs (`VItch\logs\`).

### 7. Android Companion App (`vitch-0.5.0.apk`)
- **5-Tab Interface:** Home (quick toggles, telemetry, pinned favorites), Interactive Leonida GPS Map (teleport, waypoint, bookmarks, entity scan), Ops (Vehicle Studio, Mod Shop, 5-Slot Paint, Arsenal, Squad, Bank), World (Weather, Sandbox v2, Radio, Director, Camera & Gallery), and Phone (In-game Comms, Remote, Wardrobe, Body Sculptor).
- **Connection:** LAN Wi-Fi, Hotspot, or USB ADB with 6-digit OTP & QR code pairing, plus 1:1 PC-synced themes and Offline Preview (`000000`).

---

## What's Inside `VItch.zip`

When you download `VItch.zip` from Releases (or install via TEQUILA), you get a single ready-to-use archive with these files:

```text
VItch.zip
├── ViceHook.dll                  # Official ViceHook v0.36.0 runtime loader
├── VItch.asi                     # VItch trainer plugin (x64 C++20)
├── VItch.manifest.ini            # Plugin version & required ViceHook exports manifest
├── vicerpf_mods.dll              # ViceRPF mod loader companion DLL
└── VItch/
    ├── README.md                 # Offline quick reference
    ├── VItch_header.png          # Menu header artwork
    ├── VItch_icon.png            # Plugin icon
    └── lua-extension-example/    # Zero-compile Lua extension template
```

> **Note:** `VItch.ini` (your saved settings, outfits, garage, and favorites) is never included in `VItch.zip`, so updating never overwrites your config.

---

## Installation Guide

### Option A: Add VItch as a TEQUILA Mod Source (Recommended)
1. Open **TEQUILA** and go to the **Mods / Sources** tab.
2. Click **Add Source URL**.
3. Paste the VItch repository URL:
   ```text
   https://github.com/yashaswahuh/VItch
   ```
   *(You can also use the direct JSON catalog URL: `https://raw.githubusercontent.com/yashaswahuh/VItch/main/catalog.json`)*
4. Select **VItch** from the source list and click **Install**. TEQUILA will keep it updated automatically.

### Option B: Manual Install (TEQUILA Add Folder / Other Launchers)
1. Download **`VItch.zip`** from the [Releases](https://github.com/yashaswahuh/VItch/releases) page.
2. Extract `VItch.zip` into a clean folder (e.g., `Mods\VItch\`) or directly into your launcher's `mods\` directory.
3. In **TEQUILA**, click **Add Folder...** and select the extracted folder containing `ViceHook.dll`, `VItch.asi`, and `VItch.manifest.ini`.
4. Launch GTA VI. Once loaded, you will see a confirmation toast: `VItch v0.5.0 loaded (F6 Menu, F5 Search, F8 Reset)`.

---

## Android Companion Setup

1. Download **`vitch-0.5.0.apk`** from [Releases](https://github.com/yashaswahuh/VItch/releases) and install it on your Android phone (Android 8.0+).
2. In GTA VI, press **`F6` → Settings & Safety → Android Phone Companion** and enable the companion server.
3. Click **Generate Pairing Code** — a 6-digit code and QR code will appear beside the menu.
4. Open **VItch** on your phone:
   - **Wi-Fi / Hotspot:** Your PC appears automatically via LAN discovery (or type your PC's local IP), then enter the 6-digit code or scan the QR code.
   - **USB ADB:** Connect via USB and run `adb reverse tcp:47620 tcp:47620`, then connect to `127.0.0.1:47620`.
   - **Offline UI Preview:** Enter code `000000` on the pairing screen to explore the app without a running game.

---

## In-App Updates & What's New

- **PC Trainer (`VItch.asi`):** Checks GitHub Releases once in the background on startup (toggleable under **Settings → Auto-Check Updates on Launch**). When a new release is found, go to **Settings → Install Update In-App** — VItch downloads `VItch.zip`, swaps `VItch.asi` atomically, and applies the update on your next game launch.
- **Android Companion:** Automatically checks GitHub Releases on launch and in **Settings → About & Updates**, downloads the signed APK in-app, and hands it straight to Android's installer.
- **What's New Cards:** After every update, both the Android app and the in-game menu display a compact, non-invasive **What's New** summary once (always re-openable from Settings).

---

## Controls & Hotkeys

| Key / Combo | Action |
| :--- | :--- |
| **`F6`** (or Controller **`RB + A`**) | Toggle VItch Menu |
| **`F5`** or **`Ctrl + K`** | Command Palette (fuzzy search + `spawn <model>`, `tp x y z`, `time hh`, `cash amt`, `speed 0.5`) |
| **`=`** | Pin / Unpin Vehicle or Weapon to Favorites |
| **`F8`** | Reset All Cheats & Clean Save State |
| **`F9`** | Clean Recording Mode (hide all VItch UI/HUDs for OBS) |
| **`,` / `.`** | Adjust NoClip speed live |

---

## Mod Logs & Crash Diagnostics

VItch writes rolling diagnostic logs beside the mod in `VItch\logs\`:
- **`VItch.log`** — Current session log (previous runs rotate to `VItch.prev.log` and `VItch.prev2.log`).
- **`crash-YYYYMMDD-HHMMSS.log`** — Written automatically if a guarded module or VItch image encounters an exception. Includes the exception code, owning `module+RVA` fault address, a 16-frame stack backtrace, active mod state, and the last 32 action breadcrumbs.
- Toggle **Mod Log Verbosity** (`Normal` / `Verbose`) or export a full diagnostic zip via **Settings → ViceHook Feature Diagnostics → Export Support Bundle**.

---

## Lua Extensions

Zero-compile Lua scripts can register commands into VItch via `vitch:register_cmd` — see [`examples/vitch-lua-extension/main.lua`](examples/vitch-lua-extension/main.lua).

---

## Building from Source

### PC Trainer (`VItch.asi`)
- **Requirements:** Windows 10/11 (x64), Visual Studio 2022/2026 C++20 Build Tools, CMake 3.21+, and the official [ViceHook SDK](https://github.com/0x000NULL/vicehook/releases) extracted into `third_party/vicehook/`.
```powershell
cmake -B build -A x64
cmake --build build --config Release
.\build\Release\vitch_companion_tests.exe
.\tests\run_vhsim_tests.ps1
.\scripts\package.ps1 -SkipMirror
```

### Android Companion (`vitch-0.5.0.apk`)
- **Requirements:** JDK 21 and Android SDK (API 36).
```bash
cd android
./gradlew testDebugUnitTest assembleRelease
```

---

## Credits & License

- **[ViceHook](https://github.com/0x000NULL/vicehook)** (MIT) by `0x000NULL` — GTA VI script hook, overlay, and SDK.
- **[Kerosene](https://github.com/ACDevkit/Kerosene)** (MIT) by `ACDevkit` and contributors — GTA VI native techniques and UX inspiration.
- **ScriptHook VI GTA VI NativeDB** (CC BY 4.0) — native names and signatures.
- **[gtadb.org](https://map.gtadb.org)** (CC BY 4.0) — GTA VI Leonida landmark coordinates.

Released under the **[MIT License](LICENSE)** — free to use, modify, and build on with credit (`Copyright (c) 2026 yashaswahuh`).
