<p align="center">
  <img src=".github/readme/icon.png" width="112" alt="Vista">
</p>

<h1 align="center">Vista</h1>

<p align="center">
  The PlayStation Vita, running natively on the original Nintendo Switch.
</p>

<p align="center">
  <img src=".github/readme/home.jpg" alt="Vista's home screen">
</p>

Vista runs PlayStation Vita games and homebrew on the Nintendo Switch (Switch 1).
The Vita's ARM code runs directly on the Switch's CPU, in a 32-bit process on
Horizon, the Switch's own system, with a home screen made in the Vita's image:
its bubbles, LiveAreas, quick menu and Store.

Vista is a 32-bit build of the [Vita3K](https://github.com/Vita3K/Vita3K)
emulator and continues [NaGaa95's Vita3K-nx](https://github.com/NaGaa95/Vita3K-nx)
for the Switch 1.

## Highlights

- **Native.** No recompiler: games run as the 32-bit ARM code they are, on a
  kernel that gives them the Vita's memory layout
  ([Xenosphere](https://github.com/aks796/xenosphere)).
- **A home screen of its own.** Bubbles and LiveAreas, themes and wallpapers,
  an in-game quick menu, HOME menu shortcuts for each game, and the Vita's 20
  languages.
- **A Store for ports.** Over 200 homebrew ports, decompilations and Android
  ports, each with what it needs from your own copy of the game, installed in
  one press and followed for updates.
- **More of what runs on a Vita.** Android game ports (so_loader), vitaGL
  homebrew (with Sony's shader compiler, fetched for you), and ports that bring
  the PowerVR driver (PVR_PSP2), answered with the Switch's own OpenGL ES.
- **Set up in minutes.** The first start downloads the Vita's system software
  from PlayStation's servers and the shader compiler from GitHub, or takes them
  from the SD card when the Switch is offline.
- **Vulkan or OpenGL**, with separate handheld and docked resolutions (720p
  docked by default).

## Screenshots

| | |
| :---: | :---: |
| ![Store](.github/readme/store-livearea.jpg) | ![Store: Discover](.github/readme/store-discover.jpg) |
| The Store's LiveArea | Discover: new releases and updates |
| ![Store: all ports](.github/readme/store-ports.jpg) | ![A port's page](.github/readme/store-port.jpg) |
| Every port, by downloads | A port: what it needs, its versions |
| ![Library](.github/readme/library.jpg) | ![Graphics settings](.github/readme/settings-graphics.jpg) |
| The Library | Settings |

<p align="center">
  <img src=".github/readme/setup.jpg" width="49%" alt="Setup">
</p>

## What you need

- A Nintendo Switch (Switch 1) running **Atmosphère 1.9.1 to 1.12.2** with the
  **Xenosphere** made for that version: Atmosphère with the Vita's memory layout
  added. [Which one do I need?](https://aks796.github.io/xenosphere/)
- **Signature patches**: Vista's own icon and its game shortcuts are installed
  titles.
- **A HOME menu icon for Vista**, for example from sphaira (Homebrew › Vista ›
  Install Forwarder). Vista runs from its icon, not from the Homebrew Menu.
- **Your own games**: Vita games you dumped (`.pkg` with its `work.bin`), and
  homebrew (`.vpk`).

## Installing

1. Copy `switch/vista/vista.nro` onto the SD card.
2. Install the Xenosphere for your Atmosphère version and restart the Switch.
   (System Settings › System shows the version: the number after `AMS`.)
3. Make Vista's HOME menu icon and start it. Setup does the rest.

To update, replace `vista.nro`: Vista installs the new build on its next start.
Where everything goes on the SD card is in
[`switch32/SD_README.txt`](switch32/SD_README.txt).

## Reporting a problem

Open an [issue](https://github.com/aks796/Vista/issues) (the Settings
LiveArea's *Report a problem* card opens it) with `vita3k.log` and `boot.log` from `sdmc:/switch/vista/`,
the game and its title ID, and your Atmosphère and Xenosphere versions.

## Building

The 32-bit Switch build is made in Docker (devkitARM and the patched libnx32),
against a Mesa build with NVK:

```sh
MESA32=<mesa prefix with NVK> ./build32.sh build   # build32/
./switch32/package.sh <out dir>                   # <out dir>/SD_CARD
```

The home screen can be run on a desktop with `switch32/frontend_preview/`
(`build.sh`, then `build/preview`). Notes for contributors, people and AI agents
alike, are in [`AGENTS.md`](AGENTS.md).

## Credits

- The [Vita3K](https://github.com/Vita3K/Vita3K) team and its contributors: the
  emulator.
- [NaGaa95](https://github.com/NaGaa95): Vita3K-nx, the Switch port Vista
  continues, its HOME menu shortcuts and the Switch's Mesa.
- [xerpi](https://github.com/xerpi): vita2hos, which showed Vita code can run on
  Horizon.
- The [Mesa](https://mesa3d.org/) developers (NVK, nouveau),
  [devkitPro](https://devkitpro.org/) (libnx) and
  [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere).
- [GrapheneCt](https://github.com/GrapheneCt): PVR_PSP2, whose function tables
  Vista answers for PowerVR ports.
- The authors of every port in the Store.

## License

GNU General Public License, version 2 or later ([`COPYING.txt`](COPYING.txt)).
