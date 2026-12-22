# XMB3DS

**XMB3DS** is a CrossMediaBar (XMB)-inspired homebrew launcher for the **Nintendo 3DS** family (Old 3DS, New 3DS, and 2DS), built with `libctru`, `citro2d`, and `citro3d` to target smooth 60 FPS hardware-accelerated rendering on the PICA200 GPU.

> [!NOTE]
> The user interface is currently in **French** (`Parametres`, `Cartouche`, `Jeux 3DS`, `Carte SD`, `Favoris`), with English support planned.

## Features

- **Five XMB Categories**:
  - **Settings (`Parametres`)** — Configure Luma3DS autoboot, HOME button interception, color theme, dynamic wave quality, SFX volume, screen brightness, stereoscopic 3D mode, return to HOME Menu, and console reboot.
  - **Game Card (`Cartouche`)** — Detects inserted 3DS and DS cartridges with hot-plug support (`FSUSER_CardSlotIsInserted`).
  - **Installed Titles (`Jeux 3DS`)** — Enumerates installed 3DS and DSiWare titles with SMDH metadata and GPU-converted icons.
  - **SD Card Explorer (`Carte SD`)** — Browse directly from `sdmc:/`, with a loading progress screen for large directories, sorting (name, type, date), SMDH icon extraction from `.3dsx` files, and 4bpp banner icon decoding from `.nds` ROMs.
  - **Favorites (`Favoris`)** — Persistent unified favorites list (`sdmc:/3ds/XMB3DS/favorites.cfg`) supporting installed titles, `.3dsx` homebrews, and `.nds` ROMs.
- **Dynamic Wave & Theme Engine** (`source/wave.c`):
  - Multi-layered translucent Gouraud-shaded ribbons with harmonic undulation and torsion.
  - 4 quality levels: `High`, `Medium`, `Low`, and `Off`.
  - 5 color themes: `Auto` (12 seasonal monthly hues combined with circadian day/night brightness), `Classic Blue`, `Midnight Purple`, `Crimson Red`, and `Onyx Black`.
- **Stereoscopic 3D Parallax**: Real-time depth separation linked to the physical 3D slider (`osGet3DSliderState`).
- **Multi-Format Launching** (`source/sd_explorer.c`):
  - Launches `.3dsx` executables via Luma3DS/Rosalina `hb:ldr`.
  - Direct-boots `.nds` ROMs through TWiLight Menu++ and `nds-bootstrap` (automatically updates `nds-bootstrap.ini` and `_nds/TWiLightMenu/settings.ini` with `AUTORUNGAME = 1` and detects `saves/` subdirectories).
- **Contextual Options Submenu & Quick Settings** (`source/options_menu.c`):
  - Slide-in options panel (`X` button) offering a detailed title info modal, sorting, favorite toggling, and hardware quick settings (backlight brightness levels 1–5, audio volume, 3D mode).
- **Hardware Audio & Hot-Swappable Themes**:
  - Multi-channel UI sound effects (`cursor`, `decide`, `cancel`, `error`, `boot`) via `ndsp`, with a safe fallback when `dspfirm.cdc` is absent.
  - SD card theme overrides loaded from `sdmc:/3ds/XMB3DS/theme/` without recompiling.
- **Status Bar & Debug HUD**:
  - Real-time clock and hardware battery indicator with charging animation (`PTMU`).
  - Toggleable real-time FPS, frame-time, and draw-call overlay (`SELECT`).

## Controls

| Input | Action |
| :--- | :--- |
| **D-Pad / Circle Pad (Left / Right)** | Switch XMB category |
| **D-Pad / Circle Pad (Up / Down)** | Scroll items (with continuous acceleration & inertia) |
| **A** | Launch title / open folder / toggle setting |
| **B** | Go to parent directory (SD Explorer) / close modal or submenu |
| **X** | Open contextual Options submenu (Info, Sort, Favorites) |
| **Y** | Add / remove selected item from Favorites |
| **SELECT** | Toggle real-time Debug HUD (FPS & frame time) |
| **START** | Tap for hint; **hold 2 seconds** for emergency exit |
| **HOME** | Configurable interception (returns to Games or standard HOME Menu) |
| **Touchscreen** | Quick action buttons (`Launch`, `Options`, etc.) and item info panel |

## Getting the App Running Properly

This repository contains the source code and procedural asset generators only (no proprietary assets or prebuilt binaries). Follow the steps below to build and set up XMB3DS on your console.

### 1. Required & Recommended 3DS SD Card Setup
- **Custom Firmware**: A modded **Nintendo 3DS / 2DS** running **Luma3DS**.
- **UI Sound Effects (`dspfirm.cdc`)**: Run **DSP1** once on your 3DS to dump `sdmc:/3ds/dspfirm.cdc`. Without it, XMB3DS runs normally in silent mode.
- **Nintendo DS ROM Direct Boot** *(optional)*: Install **TWiLight Menu++** and **nds-bootstrap** on your SD card (`sdmc:/_nds/TWiLightMenu/` and `sdmc:/_nds/nds-bootstrap.ini`).
- **Install XMB3DS**:
  - **CIA (recommended)**: Copy `XMB3DS.cia` to `sdmc:/cias/XMB3DS.cia` and install it with **FBI**.
    - Title ID: `0x000400000F800100`
    - Product Code: `CTR-P-XMB3`
  - **3DSX (Homebrew Launcher)**: Copy `XMB3DS.3dsx` (and optionally `XMB3DS.smdh`) to `sdmc:/3ds/XMB3DS/`.

### 2. Assets & Custom Theme Setup
1. **Out-of-the-box procedural build (no extra files needed)**  
   Running `make all` or `make cia` automatically invokes `scripts/generate_xmb_assets.py` to generate original procedural vector icons, synthesized PCM16 WAV UI sound effects, and the `romfs/gfx/icons.t3x` GPU spritesheet.
2. **Optional battery icon (`assets/psp_battery.png`)**  
   Because `assets/` is excluded from Git, if `assets/psp_battery.png` is missing during compilation, the generator creates transparent placeholders for the battery bar frames (while still drawing the procedural lightning bolt for charging). To display a complete battery indicator, either:
   - Place your own `24×12` RGBA PNG (3-bar battery layout) at `assets/psp_battery.png` before running `make`, **or**
   - Include custom `battery_0.png`, `battery_1.png`, `battery_2.png`, `battery_3.png`, and `battery_charge.png` files when compiling a runtime override `icons.t3x` spritesheet.
3. **Optional custom icon & sound pack (build-time or runtime)**  
   - **Build-time**: Place custom PNG icons and mono 16-bit PCM WAV files (`22050 Hz`) in the folders below before running `make`:
     - `assets/ps3_pack/icons/` — `80×80` category icons (`cat_settings.png`, `cat_cartridge.png`, `cat_games.png`, `cat_sd.png`, `cat_favorites.png`) and `64×64` item icons (`item_autoboot.png`, `item_home.png`, `item_theme.png`, `item_wave.png`, `item_homemenu.png`, `item_reboot.png`, `item_folder.png`, `item_3dsx.png`, `item_nds.png`).
     - `assets/ps3_pack/sounds/` — `cursor.wav`, `decide.wav`, `cancel.wav`, `error.wav`, `boot.wav`.
   - **Runtime (no rebuild required)**: Place a compiled `icons.t3x` in `sdmc:/3ds/XMB3DS/theme/gfx/icons.t3x` and WAV files in `sdmc:/3ds/XMB3DS/theme/sounds/*.wav`.

## Building from Source

### Toolchain & Dependencies
- [devkitPro](https://devkitpro.org/) with `devkitARM`, `libctru`, `citro2d`, and `citro3d`
- Build tools: `tex3ds`, `3dsxtool`, `smdhtool`, `bannertool`, `makerom`, `mkromfs3ds`
- `Python 3` with `Pillow` (`PIL`)

### Commands
```bash
# Build XMB3DS.3dsx (auto-generates RomFS assets)
make all

# Build XMB3DS.cia
make cia

# Clean rebuild of both targets
make clean && make all cia
```

## Project Structure

```text
.
├── source/          # C source & headers (UI, wave engine, audio, SD explorer, APT, titles, options)
├── scripts/         # Procedural asset & banner generators (generate_xmb_assets.py, make_assets.py)
├── Makefile         # Builds .3dsx and .cia targets
├── app.rsf          # Makerom configuration (Title ID, services, memory mappings)
└── .gitignore       # Excludes build outputs and generated/user assets
```

## Disclaimer

XMB3DS is provided as-is as an independent, non-commercial homebrew project inspired by the CrossMediaBar (XMB) interface. It is **not** affiliated with, endorsed by, or sponsored by **Sony Interactive Entertainment Inc.** or **Nintendo Co., Ltd.** All product names, logos, and trademarks are the property of their respective owners.

## License

Released under the [MIT License](./LICENSE).
