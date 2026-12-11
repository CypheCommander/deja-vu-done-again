# Déjà Vu: Done Again

A widescreen remaster of the NES classic *Déjà Vu* for PC, featuring overhauled notebook and command panels, point-and-click mouse support, and full controller parity.

## Current Version: v0.6
- **Widescreen Split Layout:** Expands the classic viewport into a full widescreen layout with a dedicated right-hand interface column.
- **Overhauled Notebook & Command Panels:** Redesigned inventory notebook and command/exits panels with cleaner typography and spacing.
- **Native Point-and-Click Mouse Support:** Smooth cursor tracking across the title screen, case file selection, inventory notebook, commands, and narrative/journal text prompts (including click-to-advance and hold-to-fast-forward).
- **Controller & Keyboard Parity:** Full support for gamepad and keyboard navigation alongside mouse input.

## Screenshots
<img width="1920" height="1080" alt="SaveSelect" src="https://github.com/user-attachments/assets/8284ef84-c18a-4206-aeff-aa0ddbd8c8f5" />

<img width="1920" height="1080" alt="MainScreen" src="https://github.com/user-attachments/assets/74eca6ec-67b7-496d-8e23-f7d05e88c4a5" />

<img width="1920" height="1080" alt="Menu" src="https://github.com/user-attachments/assets/6e1fa627-2142-4143-9bdd-df239d0ef8bf" />

## Installation & Setup
1. Download and extract the release archive into a folder of your choice (ensuring `dejavu.exe` and `SDL2.dll` remain in the same directory).
2. Launch `dejavu.exe`. On your first run, you will be prompted to select your own legally obtained *Déjà Vu* (USA) NES ROM file via the file picker (or you can place `Deja Vu (USA).nes` directly next to `dejavu.exe` before launching).
3. Once selected, the game extracts the required assets into `dejavu_assets.dat` in the same folder. After that, the ROM file is no longer needed for subsequent launches.

### Tested ROM Compatibility
- **Standard USA Release:** The official *Déjà Vu* (USA) NES ROM.
- **Uncensored Patch:** The *Déjà Vu* (USA) ROM pre-patched with `Deja Vu_Uncensored (USA).bps`.

## Building from Source
### Prerequisites
- CMake (3.20+)
- C/C++ compiler (MSVC / Visual Studio Build Tools on Windows)
- Python 3 (to fetch SDL2 via `python tools/fetch_sdl2.py`)
- A legally obtained *Déjà Vu* (USA) NES ROM file (not included in this repository)

### Compile (Windows / MSVC)
```powershell
python tools/fetch_sdl2.py
cmake -B build
cmake --build build --config Release
```

## Credits & Attribution
- Built on [deja-vu](https://github.com/geno55/deja-vu) by geno55 (MIT License).
- Windowing, input, and audio powered by [SDL2](https://www.libsdl.org/) (zlib License).
- *Déjà Vu* was originally developed by ICOM Simulations and published for the NES by Kemco. This is an unofficial fan remaster and includes no copyrighted game assets or ROM data.
