# Hughes & Kettner GM40Remote — Linux

A native Linux desktop control interface and preset library manager for the **Hughes & Kettner GrandMeister Deluxe 40** guitar amplifier, built with **C++ / Qt 6** and **ALSA MIDI**.

## Features

* **Real-Time Amp Control**: Bidirectional SysEx & MIDI Program Change synchronization (Gain, Volume, 3-Band EQ, Presence, Resonance, Reverb, Delay with Tap Tempo & BPM sync, Modulation, Boost, Noise Gate, FX Loop, Power Soak, Global Mute).
* **Preset Management**:
  * Browse, rename, compare and revert any of the 128 presets.
  * Save active settings directly to disk or write them to the amplifier's internal flash memory.
  * Automatic prompt when leaving an unsaved modified preset.
* **Dual Library Editor & Live Inspectors**: Side-by-side `.gm40` bank organizer with color-coded parameter bar inspectors for both libraries, drag-and-drop, multi-select batch copy, slot swapping, and Auto-Audition on click.
* **Library Creation Wizard**: Create a new `.gm40` library from scratch (128 clean templates), from an existing library, or from the factory bank, and open it directly in Inspector A or B.
* **Centralized Working Folder**: Configurable default folder in Settings (`~/.config/GM40Remote/` by default) with automatic migration of configuration (`GM40Remote.conf`) and `.gm40` / `.gmp` files when changed.
* **Full Backup & Restore**: One-click 128-preset dump from/to the amplifier and Factory Reset support.
* **Global Settings & Custom Shortcuts**: Configurable MIDI channel (1–16 or OMNI), Global Power Soak / Global Power Amp EQ toggles, and customizable multi-key shortcuts.
* **Single Preset Import/Export (`.gmp`)**: Export or import individual presets with overwrite confirmation.
* **Synchronized Disk & Amp Workflow**: Unified Save / Save As actions that keep your local `.gm40` library and amplifier flash memory in sync.
* **24 Keyboard shortcuts**

## Download (AppImage)

No compilation required! You can download the standalone Linux x86_64 AppImage directly from the https://github.com/altern67/GM40Remote/releases

```bash
wget https://github.com/altern67/GM40Remote/releases/download/v0.9/GM40Remote-0.9-x86_64.AppImage
chmod +x GM40Remote-0.9-x86_64.AppImage
./GM40Remote-0.9-x86_64.AppImage
```

## Build from source

To build from source on Linux, you need a C++17 compiler, **Qt 6** (`Core`, `Gui`, `Widgets`), and **ALSA** development libraries:

### Debian / Ubuntu / Linux Mint
```bash
sudo apt update
sudo apt install build-essential qt6-base-dev qt6-declarative-dev libasound2-dev
```

### Fedora
```bash
sudo dnf install gcc-c++ make qt6-qtbase-devel qt6-qtdeclarative-devel alsa-lib-devel
```

### Arch Linux / Manjaro
```bash
sudo pacman -S base-devel qt6-base qt6-declarative alsa-lib
```

## Build & Run

```bash
git clone https://github.com/altern67/GM40Remote.git
cd GM40Remote
qmake6
make -j4
./GM40_Remote
```

*(Note: On first launch, configuration (`GM40Remote.conf`) and factory bank files (`factory.gm40`) are automatically initialized in `~/.config/GM40Remote/`. You can change and migrate this folder at any time via **Settings**).*

## Author & License

* **Author**: altern67 ([altern67@yahoo.com](mailto:altern67@yahoo.com))
* **Credits**: Inspired by the original Windows version (*GrandMeister Desktop Remote*) created by **Frédéric Borry**.
* **License**: GNU General Public License v3.0 (GPLv3)

