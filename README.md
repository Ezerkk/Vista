<p align="center">
  <img src=".github/readme/icon.png" width="160" alt="Vista's icon">
</p>

<h1 align="center">Vista</h1>

<p align="center">
  <a href="https://github.com/aks796/Vista/releases"><img src="https://img.shields.io/github/v/release/aks796/Vista?include_prereleases&label=release" alt="Latest release"></a>
  <a href="https://aks796.github.io/vista/"><img src="https://img.shields.io/badge/Setup-guide-2ea44f" alt="Setup guide"></a>
  <a href="COPYING.txt"><img src="https://img.shields.io/badge/License-GPL%20v2%2B-red" alt="License: GPL v2 or later"></a>
  <a href="https://aks796.github.io/xenosphere/"><img src="https://img.shields.io/badge/needs-Xenosphere-6f42c1" alt="Needs Xenosphere"></a>
  <a href="https://discord.gg/aZfS5TEeTh"><img src="https://img.shields.io/badge/Discord-Vista-5865F2?logo=discord&logoColor=white" alt="Discord"></a>
  <a href="https://ko-fi.com/aks796"><img src="https://img.shields.io/badge/Ko--fi-aks796-FF5E5B?logo=kofi&logoColor=white" alt="Ko-fi"></a>
</p>

Vista runs PlayStation Vita games and homebrew on the original Nintendo Switch.
It is a 32-bit build of the Vita3K emulator that runs the Vita's code natively,
on a kernel that gives it the Vita's memory layout
([Xenosphere](https://github.com/aks796/xenosphere)), with a home screen of its
own in the style of the Vita's: bubbles, LiveAreas, a quick menu and a Store for
homebrew ports.

![Vista's home screen](.github/readme/home.jpg)

## Performance

Vita3K-nx, the Switch port Vista continues, runs the Vita's code through a JIT
recompiler (dynarmic) in a 64-bit process. Vista runs it as it is, in a 32-bit
process, so none of the CPU goes into translating code. That is why it needs no
overclock:

- **Handheld:** native resolution. Vista asks the system for its 460.8 MHz GPU
  profile, the fastest one it offers games; the CPU and memory stay at 1020 and
  1600 MHz.
- **Docked:** 720p by default (1.33x), at the Switch's docked clocks.

## Games and homebrew

| | |
| :---: | :---: |
| ![God of War](.github/readme/god-of-war.jpg) | ![Run Sackboy! Run!](.github/readme/run-sackboy-run.jpg) |
| God of War Collection, 60 fps | Run Sackboy! Run!, 60 fps |
| ![Gravity Rush](.github/readme/gravity-rush.jpg) | ![Sonic & All-Stars Racing Transformed](.github/readme/sonic-transformed.jpg) |
| Gravity Rush, full speed (30 fps, as on the Vita) | Sonic & All-Stars Racing Transformed, 30 fps |
| ![Madden NFL 13](.github/readme/madden-nfl-13.jpg) | ![J-Stars Victory VS+](.github/readme/j-stars-victory-vs.jpg) |
| Madden NFL 13 | J-Stars Victory VS+, 27 fps average |
| ![Cuphead](.github/readme/cuphead.jpg) | ![Minecraft PE](.github/readme/minecraft-pe.jpg) |
| Cuphead (port), earning a trophy | Minecraft PE (PowerVR port), 60 fps at native resolution |

The shots with Status Monitor's overlay are handheld, at the clocks above: it
shows the CPU at 1020 MHz, the GPU at 460.8 MHz and memory at 1600 MHz.

## Features

- A home screen in the Vita's style, in the Vita's 20 languages: bubbles,
  LiveAreas, themes and wallpapers, and an in-game quick menu.
- Vita themes: get one from the Store's Themes tab or install one like a game,
  then choose it in Settings › Theme. The home screen takes its pictures (one
  for each page), its music, its Settings icon and its colours, and the accent
  colour nearest them (Settings can change it after).
- A Store with over 200 homebrew ports and decompilations. Each page says what
  the port needs from your own copy of the game; installs and updates take one
  press.
- HOME menu shortcuts that start a game directly (optional: they need
  sigpatches).
- Touch buttons: for games that want a tap on the screen or the rear touchpad,
  put any button on that spot (quick menu › Settings › Touch buttons). Each
  game keeps its own.
- The rear touchpad on ZL, ZR and the stick clicks, on the touchscreen while ZL
  or ZR is held, or on the right stick (Settings › Controls › Rear touchpad).
- Cheats for over 600 games built in, plus your own in `switch/vista/cheats`,
  turned on from the quick menu.
- Android game ports (so_loader), vitaGL homebrew, and ports built on the
  PowerVR driver (PVR_PSP2), which Vista runs on the Switch's own OpenGL ES.
- A first-start setup that downloads the Vita's system software from
  PlayStation's servers, or installs it from the SD card when the Switch is
  offline.
- Software Update: new releases install from Settings › Software Update, each
  checked against its signature first.
- Vulkan and OpenGL renderers, with separate handheld and docked resolutions.
- Shader preparation: a game's shaders are prepared before it starts, so they
  aren't built while you play. Hold A to start the game straight away or B to
  go back; the next start carries on from where it stopped.

## Screenshots

| | |
| :---: | :---: |
| ![The Store](.github/readme/store-livearea.jpg) | ![Discover](.github/readme/store-discover.jpg) |
| The Store | Discover |
| ![All ports](.github/readme/store-ports.jpg) | ![A port's page](.github/readme/store-port.jpg) |
| All ports | A port's page |
| ![Themes](.github/readme/store-themes.jpg) | ![A theme on the home screen](.github/readme/home-theme.jpg) |
| Themes | A theme on the home screen |
| ![Library](.github/readme/library.jpg) | ![Controls](.github/readme/settings-controls.jpg) |
| Library | Controls |

## Requirements

- A Nintendo Switch (Switch 1) on Atmosphère 1.9.1 to 1.12.2, with the
  Xenosphere made for that version.
  [Which one do I need?](https://aks796.github.io/xenosphere/)
  Packs such as HATS ship the official Atmosphère: install Xenosphere over the
  pack, and again after updating it.
- A game of your own on the Switch to start Vista over: hold R while starting
  it, then open Vista in the Homebrew Menu. Vista runs in that game's place
  until you close it, with nothing installed, so it needs no sigpatches.
- Your own games: Vita games you dumped (`.pkg` with `work.bin`, or a NoNpDrm
  or FAGDec dump, zipped or not) and homebrew (`.vpk`).

## Installing

New to Vista? The [setup guide](https://aks796.github.io/vista/) goes through
each step, and [questions and problems](https://aks796.github.io/vista/faq.html)
covers what people run into most.

1. Copy `switch/vista/vista.nro` to the SD card.
2. Install the Xenosphere for your Atmosphère version and restart. System
   Settings › System shows the version: the number after `AMS`. Copy what's in
   its `atmosphere` folder into the SD card's `atmosphere` folder: never replace
   or delete that folder itself, your settings and mods are in it.
3. Hold R while starting any game, then open Vista in the Homebrew Menu.
   Setup does the rest.

Vista can also have a HOME menu icon of its own (sphaira: Homebrew › Vista ›
Install Forwarder), and give games HOME menu shortcuts (Settings › System ›
HOME Menu shortcuts). Both are installed titles, so they need sigpatches; the
shortcuts setting is off unless Vista was started from its own icon.

Copy files with a card reader or Hekate's USB mode (Hekate › Tools › USB Tools
› SD Card, then plug the Switch into the PC), not DBI or another MTP app: an
MTP copy can leave the old file in place without an error, so the official
`package3` keeps booting and Vista says Xenosphere is missing.

Games, homebrew, themes and the system software go in `switch/vista/install`
(its folders Games, Homebrew, Themes and System software are there to sort
things in; any of them works for anything) and show up in Vista's Library.

To update, open Settings › Software Update: from RC2 on, Vista checks GitHub
for a new release each time it starts and installs it from there. Or replace
`vista.nro`; Vista installs the new build when it next starts. The SD card layout is in [`switch32/SD_README.txt`](switch32/SD_README.txt).

## Community and problems

Vista has a [Discord](https://discord.gg/aZfS5TEeTh): the guide, new builds,
how each game runs, and problems. Tell it how a game runs even when it runs
well: those ratings go into [Vista's own list](https://github.com/aks796/vista-compatibility),
which the Library shows in place of Vita3K's PC one.

For a problem, post in the Discord or open an
[issue](https://github.com/aks796/Vista/issues). Attach `vista.log` and
`boot.log` from `sdmc:/switch/vista/`, and give the game, its title ID and your
Atmosphère and Xenosphere versions. *Report a problem* on the Settings LiveArea
shows the Discord link too.

## Building

The 32-bit build is made in Docker with devkitARM, libnx32 and a Mesa build with
NVK:

```sh
MESA32=<mesa prefix with NVK> ./build32.sh build
./switch32/package.sh <out dir>
```

`switch32/frontend_preview/` runs the home screen on a desktop. Notes for
contributors are in [`AGENTS.md`](AGENTS.md).

## Support

Vista is part of aks796's work bringing 32-bit software to the Switch, running
natively: the 32-bit toolchain it is built on,
[Xenosphere](https://github.com/aks796/xenosphere) and the
[android32](https://github.com/aks796/android32) ports. It is all free. If it is
useful to you, you can support it on [Ko-fi](https://ko-fi.com/aks796).

## Credits

- [aks796](https://github.com/aks796): Vista, and the 32-bit Switch toolchain it
  is built on: [libnx32](https://github.com/aks796/libnx32),
  mesa-switch32,
  [ffmpeg32](https://github.com/aks796/ffmpeg32) and
  [Xenosphere](https://github.com/aks796/xenosphere).
- The [Vita3K](https://github.com/Vita3K/Vita3K) team and contributors: the
  emulator.
- [NaGaa95](https://github.com/NaGaa95): [Vita3K-nx](https://github.com/NaGaa95/Vita3K-nx),
  the Switch port Vista continues, and its Mesa for the Switch.
- [nckstwrt](https://github.com/nckstwrt): [Vita3K-Plus](https://github.com/nckstwrt/Vita3K-Plus),
  whose game fixes many of Vista's come from.
- [xerpi](https://github.com/xerpi): [vita2hos](https://github.com/xerpi/vita2hos),
  which first ran Vita code on Horizon.
- [GrapheneCt](https://github.com/GrapheneCt): [PVR_PSP2](https://github.com/GrapheneCt/PVR_PSP2).
- [Mesa](https://mesa3d.org/), [devkitPro](https://devkitpro.org/) and
  [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere).
- The authors of the ports in the Store, and
  [es0tericsnake](https://github.com/es0tericsnake), whose
  [Vita Ports](https://github.com/stars/es0tericsnake/lists/vita-ports) list it is
  made from.
- Red Squirrel's [PSVita Custom Themes](https://psvt.ovh), where the Store's
  themes come from, and the themes' makers.

## License

GNU General Public License, version 2 or later. See [`COPYING.txt`](COPYING.txt).
