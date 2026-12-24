# Open GameBoy Player

Open source software for the GameCube's Game Boy Player. Use it instead of the start-up disc to play Game Boy, Game Boy Color and GBA cartridges.

Still early. The latest release runs on a real GameCube, but I haven't checked every feature on it.

## Features

- Standard, Speedrun and High-Fidelity profiles
- 240p, 480i, 480p, 960i
- Filters and colour profiles
- Rumble in GBA games that support it
- Input viewer and frame counter
- Can import Game Boy Interface `.cli` files
- GameCube pad, N64 pad, or a GBA on a link cable

## Install

1. Download `open-gameboy-player-*.zip` from [Releases](https://github.com/999sian/open-gameboy-player/releases).
2. Extract it to the root of your SD card.
3. Start `apps/open-gameboy-player/default.dol` from Swiss or another loader, with a cartridge in the Game Boy Player.

Flash carts work too. It can't load ROMs from the SD card. For Game Boy and Game Boy Color ROMs use [SameBoy GC](https://github.com/999sian/sameboy-gc).

## Main controls

| Button | Does |
|---|---|
| A, B, L, R, Start, D-pad or stick | the same GBA buttons |
| Z or Y | Select |
| X (C left on an N64 pad) | menu (the game keeps running) |
| L + R, or R + Z | in Game Boy mode, also the menu; GBA games get these buttons themselves |
| B + X + Start, or the Reset button | restart the GBA |
| hold B at power-on | start in 480i if the picture doesn't show |

All settings are in the [app guide](app/README.md).

## Reporting a slowdown or freeze

Turn on **Speed check** (Settings, Picture page) and play until it slows down. If it says `Cartridge 45/60` and `GameCube OK`, the game or flash cart is slow. If the GameCube line shows lost pictures or sound gaps, open an issue with a photo of it.

A photo of the numbers in the menu helps too. Say which game, profile and cartridge you used.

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

Game Boy Interface (GBI) is closed source. Its binaries were reverse engineered to find out how the Game Boy Player and GBI's features work, and notes were made from that. This code is written from those notes, plus open source code from emgba (MPL 2.0) and libogc-rice (BSD 3-clause). The notes aren't published. Comments in the code call them `gbi-notes`.

## Licence

[Mozilla Public License 2.0](LICENSE). A few files have a different licence, stated in their headers: `frontend/video/vi_rice.*` (BSD 3-clause) and `frontend/gba/` (MIT). Library notices are in `apps/open-gameboy-player/licenses/` in each release.

Open GameBoy Player isn't affiliated with Nintendo or Extrems. Nintendo and Game Boy are trademarks of Nintendo.
