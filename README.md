# Open GameBoy Player

Free, open-source software for the Game Boy Player on the Nintendo GameCube. It runs Game Boy, Game Boy Color and Game Boy Advance cartridges on the real hardware and handles the picture, sound and controllers.

**Status:** early development. Earlier builds have run on a real GameCube with a Game Boy Player. The current release has been tested in Dolphin and by the host tests only.

## Features

- Standard, Speedrun and High-Fidelity profiles
- 240p, 480i, 480p and 960i, including the Game Boy's own 59.73 Hz refresh rate
- Filters, colour profiles, frame interpolation and presets for common scalers
- Input viewer, frame counter and live diagnostics
- Import of Game Boy Interface `.cli` files
- GameCube and N64 controllers, or a Game Boy Advance on a link cable

## Install

1. Download `open-gameboy-player-*.zip` from [Releases](https://github.com/999sian/open-gameboy-player/releases).
2. Extract it to the root of your SD card.
3. Start `apps/open-gameboy-player/default.dol` from Swiss or another loader, with a cartridge in the Game Boy Player.

It plays cartridges, including flash carts. It can't run ROM files from the GameCube's SD card. For Game Boy and Game Boy Color ROMs, use [SameBoy GC](https://github.com/999sian/sameboy-gc).

## Main controls

| Button | Does |
|---|---|
| A, B, L, R, Start, D-pad or stick | the same GBA buttons |
| Z or Y | Select |
| X (C left on an N64 pad) | menu (the game keeps running) |
| L + R, or R + Z | in Game Boy mode, also the menu; GBA games get these buttons themselves |
| B + X + Start, or the Reset button | restart the GBA |
| hold B at power-on | start in 480i if the picture doesn't show |

The [app guide](app/README.md) covers every setting.

## Reporting a slowdown or freeze

Turn on **Speed check** (Settings, Picture page) and play until it slows down. `Cartridge 45/60` with `GameCube OK` means the game or the flash cart is slow, not Open GameBoy Player. If the GameCube line reports lost pictures or sound gaps, please open an issue with a photo of it.

Also open the menu and take a photo of the counters under the frame rate, then another a few seconds later. Include the game, the profile, and your cartridge or flash cart.

## Build

You need devkitPPC, libogc2, libansnd (`libogc2-libansnd`) and devkitARM.

```sh
git clone https://github.com/999sian/open-gameboy-player.git
cd open-gameboy-player
make -C app              # app/open-gameboy-player.dol
make -C app test         # host tests
make -C libgbp test
make -C frontend/tests test
```

| Folder | Contents |
|---|---|
| [`app/`](app/README.md) | the program |
| [`libgbp/`](libgbp/README.md) | the Game Boy Player driver |
| [`frontend/`](frontend/README.md) | video, controllers, menus and settings, shared with SameBoy GC |
| [`docs/`](docs/hardware-tests.md) | hardware test checklist |

## How it was written

Game Boy Interface is closed source. Its binaries were studied to work out how the Game Boy Player hardware and GBI's features behave, and that was written down as notes covering register maps, data formats, timings and algorithms. Open GameBoy Player is written from those notes and from open-source code: emgba (MPL 2.0) and libogc-rice (BSD 3-clause). Comments that cite `gbi-notes` refer to those notes, which aren't published here.

## Licence

[Mozilla Public License 2.0](LICENSE). A few files have a different licence, stated in their headers: `frontend/video/vi_rice.*` (BSD 3-clause) and `frontend/gba/` (MIT). Library notices are in `apps/open-gameboy-player/licenses/` in each release.

Open GameBoy Player isn't affiliated with Nintendo or Extrems. Nintendo and Game Boy are trademarks of Nintendo.
