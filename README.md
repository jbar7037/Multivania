<p align="center">
  <img src="docs/images/banner.png" alt="Multivania: a native NES recompilation with co-op for up to 8 players" width="100%">
</p>

<p align="center">
  <a href="LICENSE"><img alt="License: GPL-3.0-or-later" src="https://img.shields.io/badge/license-GPL--3.0--or--later-blue"></a>
  <img alt="Platforms: macOS, Windows, Linux" src="https://img.shields.io/badge/platforms-macOS%20%7C%20Windows%20%7C%20Linux-6f42c1">
  <img alt="Players: 1 to 8" src="https://img.shields.io/badge/players-1%E2%80%938-orange">
  <img alt="No ROM included" src="https://img.shields.io/badge/ROM-not%20included-critical">
</p>

<p align="center">
  <a href="#-quick-start"><b>Quick start</b></a> ·
  <a href="#-getting-the-rom"><b>Getting the ROM</b></a> ·
  <a href="#-building"><b>Building</b></a> ·
  <a href="docs/GUIDE.md#controls"><b>Controls</b></a> ·
  <a href="#-faq"><b>FAQ</b></a> ·
  <a href="https://github.com/jbar7037/Multivania/issues"><b>Report a bug</b></a>
</p>

> [!NOTE]
> **Built with AI.** Most of the code, tools and documentation here were written by an AI assistant (Claude),
> directed and play-tested by a person.

**Multivania** is a study in static recompilation. It turns the NES game *Castlevania* into a native program for
macOS, Windows and Linux, and extends it to co-op for up to eight players. It is **not an emulator**: a tool reads
the game's 6502 machine code from **your own ROM** and translates it into C on your computer, which is then compiled
together with this project's own runtime, a stand-in for the console's graphics chip, sound chip and controllers.

> [!IMPORTANT]
> **This repository contains no game files.** No ROM, graphics, music, levels, text or game code. You need your own
> legally obtained copy of the game, and the build turns it into the app on your computer. See the
> [disclaimer](#-disclaimer).

## ✨ Features

| | |
|---|---|
| 🖥️ **Native everywhere** | Real apps for macOS (Apple Silicon), Windows and Linux. No emulator, no ROM loader menus. |
| 👥 **Up to 8-player co-op** | 4 players as standard, 6 or 8 as an experimental option, each with their own controller, colour and health bar. Anyone still standing keeps the game going. |
| ⚡ **No slowdown, no flicker** | Busy rooms no longer lag and sprites don't flicker. Both can be turned back on for the original feel. |
| 💾 **Save states with pictures** | Nine slots, each showing where you saved, plus quick save and load hotkeys. |
| 🎮 **Remap everything** | Two keyboard keys and two controller buttons per action, per player. Xbox, PlayStation, Switch Pro and most other pads work. |
| 🎨 **Picture options** | Presets (Vivid, Retro TV, Old Film…), saturation, brightness, scanlines, smoothing, pixel shape. |
| ⏱️ **Extras** | Optional no time limit, boss health bar and FPS counter. |

## 🧭 Where to go

| I want to… | Go here |
|---|---|
| Build and play it | [Quick start](#-quick-start), then [Building](#-building) for details |
| Find the exact ROM it needs | [Getting the ROM](#-getting-the-rom) |
| Learn the controls and settings | [Guide: Controls](docs/GUIDE.md#controls) |
| Play with 3–8 people | [Guide: Four-player co-op](docs/GUIDE.md#four-player-co-op) and [Six and eight players](docs/GUIDE.md#six-and-eight-players-experimental) |
| Use the Windows/Linux version | [Guide: Windows and Linux](docs/GUIDE.md#windows-and-linux) |
| Change the app icon | [Changing the app icon](#-changing-the-app-icon) |
| Fix a problem | [Troubleshooting](#-troubleshooting), then [open an issue](https://github.com/jbar7037/Multivania/issues/new/choose) |
| Understand how it works | [How it works](#-how-it-works) and [Guide: Layout](docs/GUIDE.md#layout) |
| Contribute code | [Contributing](#-contributing) |

## 🚀 Quick start

1. **Get the code:** `git clone https://github.com/jbar7037/Multivania.git`, or click the green **Code ▸ Download ZIP** button above.
2. **Add your ROM:** copy your patched ROM into the `rom` folder (it's already there, empty except for a README) and
   name it `cv.nes`. See [Getting the ROM](#-getting-the-rom) for which version.
3. **Build:**
   - **macOS:** double-click **Build Multivania.command**, or run `./build.sh` in Terminal.
   - **Linux:** `./build_sdl.sh linux`
   - **Windows:** cross-compile with `./build_sdl.sh windows` ([details](#-building)).

The game opens when the build finishes. Press **Esc** for Settings.

## 📀 Getting the ROM

Multivania hooks into specific places in the game's code, so it needs one of these exact versions:

1. **Castlevania (USA), revision PRG1**, dumped from a cartridge you own,
2. with the **two-player co-op hack** applied:
   [Castlevania Co-Op by MateriaShrine](https://www.romhacking.net/hacks/10140/) on romhacking.net.
3. *(Optional)* the **Portuguese translation** underneath the hack also works. Its title screen is shown in English.

The patches aren't distributed here; get them from their authors' pages. Then check your file against one of these.
The hash covers everything after the 16-byte iNES header, because patching and dumping tools write that header
differently:

| Version | SHA-1 (without the header) | CRC32 (without the header) |
|---|---|---|
| **English** (PRG1 + Castlevania Co-Op) | `3ea69dddb5899fa7c5dfdb8e0955d3b92a5db507` | `809D0B14` |
| Portuguese (PRG1 + translation + Castlevania Co-Op) | `b50b970f0806094d1c9f3a7dfe08bbce2bd302b6` | `BBBF38A6` |

Both are 262,160 bytes with the header.

```sh
tail -c +17 cv.nes | shasum -a 1        # macOS / Linux (on Linux, sha1sum works too)
```

> [!TIP]
> Apply only the co-op hack, once, to a clean PRG1 ROM. Stacking other patches on top (for example a separate
> "Coop + CPU" release) produces a ROM that doesn't start at all, even in an emulator, and the build will refuse it.

Copy it into the **`rom`** folder that comes with the project and name it **`cv.nes`** (so it's `rom/cv.nes`). Git
ignores everything in that folder except its README, so your ROM is never uploaded.

The build stops with a clear message if the ROM doesn't match, and a finished build won't start with any other ROM.

## 🔨 Building

Every build reads `rom/cv.nes`, translates its code into C in `gen/` (about ten seconds), and compiles that together
with this project's code. Pick your system:

<details open>
<summary><b>🍎 macOS</b> (Apple Silicon, macOS 11 or later)</summary>

You need Apple's Command Line Tools, which include Python 3. Install them once with `xcode-select --install`.

```sh
./build.sh
open Multivania.app
```

Or double-click **Build Multivania.command** in Finder. It builds and opens the app.
</details>

<details>
<summary><b>🐧 Linux</b></summary>

You need gcc, Python 3 and SDL2's development files. On Debian/Ubuntu:

```sh
sudo apt install build-essential python3 libsdl2-dev
./build_sdl.sh linux
dist/linux/multivania
```
</details>

<details>
<summary><b>🪟 Windows</b> (cross-compiled)</summary>

The Windows build is made on Linux, macOS or WSL with MinGW-w64, using SDL2's MinGW package
(`SDL2-devel-2.30.9-mingw.tar.gz` from [SDL's releases](https://github.com/libsdl-org/SDL/releases)):

```sh
sudo apt install mingw-w64                 # or: brew install mingw-w64
tar xzf SDL2-devel-2.30.9-mingw.tar.gz     # in the project folder
./build_sdl.sh windows SDL2-2.30.9
```

Copy the `dist/windows` folder (`Multivania.exe`, `SDL2.dll`, `cv.nes`) to your PC and run `Multivania.exe`.
It isn't signed, so Windows may warn about an unknown publisher: choose **More info ▸ Run anyway**.
</details>

`gen/`, `build/`, `dist/` and the app are all made from your ROM. Git ignores them, and they stay on your computer.

## 🎨 Changing the app icon

Multivania comes with a placeholder icon. To use your own:

1. **Make a square PNG image**, ideally **1024 × 1024 pixels**. A transparent background, or one with rounded corners,
   looks best on macOS.
2. **Name it `icon.png`** and put it in the **`icon`** folder (next to `icon/README.md`):
   ```
   icon/
   ├── README.md
   └── icon.png    ← your image
   ```
3. **Rebuild** (`./build.sh` on macOS, or `./build_sdl.sh windows SDL2-2.30.9` for Windows). The build turns the PNG
   into the right icon file for each system:
   - **macOS:** with the `sips` and `iconutil` tools that come with macOS. Nothing to install.
   - **Windows:** with Python's Pillow (`pip install pillow`) or ImageMagick, whichever is installed.
   - **Linux:** the Linux build has no app icon of its own; your desktop shows its default.
4. **On macOS,** if the Dock or Finder still shows the old icon, drag the old app to the Trash, then open the new one.
   macOS caches icons.

<details>
<summary>More icon options</summary>

- **Ready-made icon files:** put `AppIcon.icns` (macOS) and/or `multivania.ico` (Windows) in `icon/` instead. They
  are used as they are and take priority over `icon.png`.
- **An icon just for you:** put your files in `mac/local/` instead of `icon/`. Git ignores that folder, so the icon
  is only used by your own builds and is never uploaded, which is right for artwork you can't share, such as box art.
- **Order the builds look in** (the first one found wins): `mac/local/` → `icon/AppIcon.icns` or `icon/multivania.ico`
  → `icon/icon.png` → the placeholder in `mac/icon/`.
- **Sharing your icon:** anything in `icon/` is uploaded with the project, so only commit artwork you made yourself or
  have the right to share (not the game's box art, logo or sprites).
</details>

## ❓ FAQ

<details>
<summary><b>Can I download a ready-made app?</b></summary>

No. Any build contains code translated from the game, and the Mac app also carries the ROM itself, so builds can't
be shared. Building takes a couple of minutes and the scripts do everything.
</details>

<details>
<summary><b>Which versions of the game work?</b></summary>

Not the unpatched game: Multivania builds on the co-op hack's code. It works with the co-op hack in English or over the
Portuguese translation (see [Getting the ROM](#-getting-the-rom)); the build refuses anything else.
</details>

<details>
<summary><b>How do players 2–8 join?</b></summary>

Press **Start** on that player's controller (or their Start key) during a stage. Players 5–8 need the 6- or
8-player mode, which you can choose in **Settings ▸ Players**. More in the [guide](docs/GUIDE.md#four-player-co-op).
</details>

<details>
<summary><b>Where are my settings and save states?</b></summary>

- macOS: `~/Library/Application Support/Multivania` (Settings ▸ Save States ▸ **Show Folder** opens it)
- Windows: `%APPDATA%\Multivania`
- Linux: `~/.local/share/Multivania`
</details>

<details>
<summary><b>Is this an emulator?</b></summary>

No. The game's machine code is translated ahead of time into C and compiled into a native program. Only the
console's hardware (graphics, sound, controllers) is recreated, by the runtime in `src/runtime.c`.
</details>

## 🩺 Troubleshooting

| Problem | What to do |
|---|---|
| `Missing rom/cv.nes` | Put your ROM in the `rom` folder and name it exactly `cv.nes`. |
| `this ROM is not one of the versions the port works with` | Check the SHA-1 [above](#-getting-the-rom). Start from a clean PRG1 ROM and apply only the co-op hack (and, if you want, the Portuguese translation first). |
| macOS says the app "can't be opened" | Right-click the app ▸ **Open**, then **Open** again. It's built on your Mac but not notarized by Apple. |
| `xcode-select: command not found` or no `clang` | Run `xcode-select --install` and try again. |
| Linux: `sdl2-config: not found` | Install SDL2's development package (`libsdl2-dev`). |
| A controller isn't detected | Connect it before starting the game, then check **Settings ▸ Controls ▸ Controller**. |
| Something else | [Open an issue](https://github.com/jbar7037/Multivania/issues/new/choose) with your system, what you did and what happened. **Never attach a ROM.** |

## 🔧 How it works

<details>
<summary>The pieces</summary>

- **`tools/recomp.py`:** the static recompiler (6502 → C). It reads the ROM you give it. Its hook table refers to the
  game only by address, and `tools/profile_t2.txt` is a list of code addresses (no code or data) that tells it where
  code starts.
- **`src/runtime.c`:** the console: graphics, sound, input, bank switching and interrupts, written from public hardware
  documentation. Its tables (sound timer periods, duty patterns, the 64-colour palette) describe the console, not
  the game.
- **`src/extra_players.c`:** players 3–8, run through the co-op hack's own player-2 code, with their HUD, colours
  and rules.
- **`src/main_mac.m`** and friends: the macOS app (AppKit, Core Audio, GameController).
- **`src/main_sdl.c`:** the Windows and Linux app (SDL2).

There are no console SDKs involved: NES games drive the hardware directly, and the runtime provides that hardware.
The [guide](docs/GUIDE.md) goes into the details.
</details>

## 🤝 Contributing

Bug reports, fixes and ideas are welcome: use [Issues](https://github.com/jbar7037/Multivania/issues). If you send
code, keep the repository free of game material. `.gitignore` keeps ROMs, `gen/`, builds and save states out, and
before every push you should run:

```sh
python3 tools/check_clean.py rom/cv.nes
```

It checks every file git would commit for ROM data, byte tables from the ROM and the game's text, and must end with
`0 problem(s)`. Contributions are accepted under the project's license (GPL-3.0-or-later).

## 🛑 Disclaimer

- **No copyrighted game material is included.** No ROM, graphics, music, sound effects, level data or text from the
  game, and none of its program code, original or translated. All of it comes from the ROM you supply, at build
  time or while the program runs, and stays on your computer.
- You need your own copy of the game and are responsible for obtaining it legally, for example by dumping a cartridge
  you own. This project does not provide, link to or help find ROMs; issues asking for them will be closed. The
  patches it builds on are their authors' work, available from their own pages.
- **Builds are for your own use.** They contain code translated from your ROM, and the Mac app contains the ROM itself.
  Share the source, not builds.
- *Castlevania* is a trademark of Konami. Nintendo and NES are trademarks of Nintendo. Multivania is an unofficial,
  non-commercial fan project, not affiliated with, endorsed by or sponsored by Konami, Nintendo, or the authors of
  the translation and hack it builds on. Their names are used only to say which game this works with.
- The software is provided as-is, without warranty of any kind.

## 📜 License

Multivania is free software: you can redistribute it and/or modify it under the terms of the **GNU General Public
License, version 3 or (at your option) any later version**, as published by the Free Software Foundation. It is
distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. The full text is in [`LICENSE`](LICENSE).

The license covers Multivania's own code, tools, artwork and documentation only. It does not cover, and grants no
rights to, the game, its ROM, or the translation and co-op hack it builds on.

<details>
<summary>Third-party components (all compatible with GPL-3.0)</summary>

| Component | Used for | License | In this repository? |
|---|---|---|---|
| [SDL2](https://www.libsdl.org/) | Windows/Linux window, sound, input | zlib | No, installed or downloaded for building |
| [GNU FreeFont](https://savannah.gnu.org/projects/freefont/) | Menu font in the Windows/Linux app (generated bitmap, `src/font_sdl.h`); banner text | GPL-3.0-or-later with the font exception | Yes, generated; notice in `third_party/` |
| MinGW-w64 runtime, libgcc | Linked into the Windows build | Permissive (designated GPL-compatible by the FSF); GCC Runtime Library Exception | No |
| Apple frameworks | macOS app | System libraries (GPL system library exception) | No |
| Pillow | `tools/mkicon.py`, `tools/mkbanner.py`, `tools/mkfont.py` (development only) | MIT-CMU (HPND) | No |
| NumPy, nes-py | `tools/ref_run.py` reference tests (development only) | BSD-3-Clause, MIT | No |

The default app icon and the banner are original drawings, made by `tools/mkicon.py` and `tools/mkbanner.py`.
</details>

## 🙏 Credits

- **[Castlevania Co-Op](https://www.romhacking.net/hacks/10140/) by MateriaShrine:** the two-player hack that
  Multivania builds its extra players on.
- **The Portuguese translation** (optional), credited on its title screen to Pedro Monteiro / Nintendo Web Source.
- **The [NESdev community](https://www.nesdev.org/wiki/)** for its NES hardware documentation.
- **[SDL](https://www.libsdl.org/)** and **[GNU FreeFont](https://savannah.gnu.org/projects/freefont/)**.
<<<<<<< HEAD
=======
<<<<<<< HEAD
=======
## Credits
- Credit MateriaShrine for the co-op hack
- The Portuguese translation, credited on its title screen to Pedro Monteiro / Nintendo Web Source.
- The two-player co-op hack that Multivania builds its extra players on: [Castlevania Co-Op](https://www.romhacking.net/hacks/10140/) by MateriaShrine.
- The NES hardware documentation of the [NESdev community](https://www.nesdev.org/wiki/).
- [SDL](https://www.libsdl.org/) and [GNU FreeFont](https://savannah.gnu.org/projects/freefont/).
>>>>>>> 29fe90c1ab213f217197fd564aadb398b071f4fa
