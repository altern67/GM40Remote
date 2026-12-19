# Hughes & Kettner GM40Remote — Linux (v0.13)

A native, free and open-source Linux remote control and preset library manager for the **Hughes & Kettner GrandMeister Deluxe 40** guitar amplifier, written in **C++17 / Qt 6** with direct **ALSA MIDI** (`libasound`) communication.

> *Inspired by the Windows application (GrandMeister Desktop Remote) created by **Frédéric Borry** and the official Hughes & Kettner iPad app.*

---

## Features

* **Native ALSA MIDI & SysEx Engine (`Gm40MidiController`):**
  * Direct hardware MIDI connection via ALSA Sequencer (`snd_seq`) with **auto-connect on startup**, port auto-restoration, and dual status LEDs (**MIDI Port** & **Amp Sync**).
  * Bidirectional real-time control of all 13 rotary knobs (with mouse-wheel fine adjustment), Channel selector (*Clean, Crunch, Lead, Ultra*), switches (*Boost, Noise Gate, FX Loop, Reverb, Delay, Modulation, Global Mute*), and Power Soak (*No Speaker, 1W, 5W, 20W, 40W*).
  * Built-in MIDI echo filtering, XOR checksum verification, SysEx buffer overflow protection, and unsaved-changes guard on exit.
* **Smart Channel Switching & Tempo Sync:**
  * Configurable **Gain/Volume Compensation** (default `50%`) when switching between *Clean/Crunch* and *Lead/Ultra* channels in the app, preserving EQ and FX settings without sudden volume jumps.
  * **Tap Tempo & Exact BPM Sync** (`44–1176 BPM`) synchronized with Delay Time (`51–1360 ms`).
* **Fast Full-Bank Backup (`Backup Amp → HD`) & ACK-Verified Restore (`Restore HD → Amp`):**
  * Single-block **4108-byte SysEx dump** to back up all 128 presets from the amplifier in less than a second.
  * **ACK-synchronized (`0x4F`)** upload with retry protection and live `X/128` progress indicator when writing libraries or performing a Factory Reset.
* **Dual-Bank Library Editor (`LibraryEditorDialog`):**
  * Side-by-side `.gm40` bank organizer (**Library A** active + **Library B** secondary) with live color-coded bar inspectors.
  * Multi-select drag-and-drop (internal reordering `1–128` and cross-bank copying), batch **Move Up / Down**, batch **Auto-Numbered Rename**, slot swapping, live **Audition / Auto-Audition** on the amp, single preset `.gmp` import/export, and a **Create New Library** wizard.
* **Atomic Storage (`Gm40Storage`), Protocol Docs & Unit Tests:**
  * Crash-safe atomic file writes via `QSaveFile` for `.gm40` banks and `.gmp` single presets.
  * Full reverse-engineered protocol specification documented in [`PROTOCOL.md`](PROTOCOL.md).

---

## Quick Start (Standalone AppImage)

Download the latest **`GM40Remote-0.13-x86_64.AppImage`** from the [Releases](https://github.com/altern67/GM40Remote/releases) page:

```bash
chmod +x GM40Remote-0.13-x86_64.AppImage
./GM40Remote-0.13-x86_64.AppImage
```

---

## Building from Source

### Dependencies
* **Debian / Ubuntu / Linux Mint:**
  ```bash
  sudo apt install build-essential qt6-base-dev qt6-declarative-dev qml6-module-qtquick libasound2-dev libgl1-mesa-dev
  ```
* **Fedora:**
  ```bash
  sudo dnf install gcc-c++ qt6-qtbase-devel qt6-qtdeclarative-devel alsa-lib-devel mesa-libGL-devel
  ```
* **Arch / CachyOS:**
  ```bash
  sudo pacman -S base-devel qt6-base qt6-declarative alsa-lib
  ```

### Compile Application & Run Unit Tests
```bash
git clone https://github.com/altern67/GM40Remote.git
cd GM40Remote

# Build GM40Remote
mkdir -p build && cd build
qmake6 ../GM40Remote.pro
make -j$(nproc)
./GM40Remote

# Run QtTest suite
cd ../tests
qmake6 GM40_Tests.pro
make -j$(nproc)
./GM40_Tests
```

*(Note: On first launch, configuration (`GM40Remote.conf`) and factory bank files (`factory.gm40`) are automatically initialized in `~/.config/GM40Remote/`. You can change and migrate this folder at any time via **Settings**).*

---

## Author & License

* **Author**: altern67 ([altern67@yahoo.com](mailto:altern67@yahoo.com))
* **License:** [GNU General Public License v3.0 (GPLv3)](LICENSE)
* *Disclaimer: This is an independent, unofficial community project and is not affiliated with or endorsed by Hughes & Kettner.*
* **Credits**: Inspired by the original Windows version (*GrandMeister Desktop Remote*) created by **Frédéric Borry**.

* **Fonts:** DSEG7 & DSEG14 Classic by [Keshikan](https://keshikan.net), licensed under the [SIL Open Font License 1.1](fonts/OFL.txt).
* **Trademarks:** *Hughes & Kettner* and *GrandMeister* are registered trademarks of Music & Sales P.E. GmbH. Product graphics and brand references are used strictly for visual identification and hardware compatibility.



