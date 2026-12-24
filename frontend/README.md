# libgcfrontend

The GameCube presentation layer that Open GameBoy Player (`../app`) and
[SameBoy GC](https://github.com/999sian/sameboy-gc) share: the VI modes, the emgba GX video
pipeline, frame interpolation, colour profiles, the on-screen display,
controller input (including a GBA on the link cable), and the menu font and
list drawing. It knows nothing about Game Boy emulation or the Game Boy
Player: a program hands it RGB5A3 frames and draws menus with it.

```sh
make            # lib/libgcfrontend.a (needs devkitPPC, libogc2, and devkitARM for gba/)
make -C tests   # host tests of settings/ (tables, presets, the .cli importer, SOCD, reset hold)
```

A program adds `-I` for `video/`, `input/`, `ui/`, `settings/`, `audio/` and `gba/`,
and links `-lgcfrontend` before `-logc`. Both programs build the library
into their own build directory with their own flags (see the top of the
`Makefile`): `GCF_OPT` passes SameBoy GC's `-flto` flags through, so the
library inlines into the emulator as the files did before they moved, and
`GBA_TITLE` sets the name the GBA controller program shows.

## API

| Header | What |
|---|---|
| `video/display.h` | The display settings both programs have (scan mode, refresh rate, 54 MHz clock, double width, aspect; screen size, filter, scaler, dither) with their `settings.ini` tokens and menu names, and `DisplaySetup()`, which sets the VI up from them (with the hold-B safe mode and the 480p-without-cable fallback) and describes the mode |
| `video/video.h`, `video/vi_rice.h` | The VI underneath: libogc-rice's modes (GBI's `--format`/`--scan-mode`, the 59.7275 Hz Game Boy timings, HD, 960i), refresh rate, retrace helpers, picture offset |
| `video/frontend.h` | The picture. `FrontendInit`; `FrontendAllocSource(w, h)` gives the RGB5A3 texture a frame is written into; per displayed frame `FrontendDrawStart`, then `FrontendDrawFrame` (or, for interpolation, `FrontendFilterFrame` per ring slot and `FrontendComposite`), an optional overlay (`FrontendOverlayBegin/End`), and `FrontendDrawEnd`. Also the source's frame rate (`FrontendSetSourceRate`), the flip clock (`FrontendFlipTime`), strobe, screen size |
| `video/interp.h` | GBI Standard Edition's frame interpolation over the frontend's ring: frames weighted by when they completed within each display interval, from a virtual clock (an emulator) or real arrival times (a capture) |
| `video/profile.h` | emgba's / GBI's colour profiles and rendering intents (`ProfileSet`, `ProfileCommit`) |
| `video/osd.h` | On-screen display: messages, a status line, a corner tag, a frame-rate / speed readout (`OSDFrameRun` per source frame), a program-supplied info line, the input viewer (`OSDSetInput`, GBA KEYPAD bits) and the frame counter |
| `video/state.h`, `gx.h` | emgba's renderer state and GX passes (filters, scalers, dithering) |
| `audio/gcaudio.h` | Sound output: 16-bit stereo at any rate, through ARAM to the DSP, which resamples it (libansnd). It holds the buffer at a target by trimming the rate, and counts gaps. It uses internal ARAM from 16 KB to 128 KB. Link `-lansnd` |
| `input/input.h` | emgba's controller reading: GameCube pads, WaveBird, wheels, bongos, N64 pads |
| `input/gba.h` | A GBA on the link cable as a controller: multiboots `gba/` and reads its keys (`GBAInit`, `GBAKeys`) |
| `ui/ui_draw.h`, `ui/menu.h`, `ui/ui_input.h` | The menus: an 8x16 font and rectangles in the overlay list, a scrolling text list with sections and values, and menu navigation from every controller with key repeat |
| `settings/options.h` | A settings table (`option_t`: key, label, section, value, tokens, menu names, apply rule, availability, value-name override) and `key = value` reading and writing against it |
| `settings/tables.h` | The settings both programs share beyond the display ones, with their tokens and menu names: interpolation, colour profile, and the Speedrun / High-Fidelity options (video buffering, copy filter, blend, polling, input viewer, SOCD, sound buffer, reset hold, colour space, chroma siting, picture writer), plus the numbers behind them (`TableVFilterTaps` with GBI's formulas, `TablePollRate`, `TableBlendWeight`, `TableResetHoldFrames`) |
| `settings/presets.h` | Profiles (Standard, Speedrun, High-Fidelity) and display presets as bundles of `key = value` pairs, per program (`PRESET_HOST_EMU`, `PRESET_HOST_GBP`). `PresetsInit` with the program's table; `PresetsOptionChanged` after a menu change, `PresetsSet` for `settings.ini` lines (a `profile` line applies its bundle where it stands); `PresetsProfileValueName` shows *Custom* when a setting differs |
| `settings/cli.h` | `CLIImport`: a GBI `.cli` file onto a settings table, reporting each argument applied or ignored |
| `settings/safe_file.h` | Writing settings, saves and the program itself so that a power cut or a card that refuses to write leaves the old version or the new one, and the next try works: `StorageReplace`, `StorageRecover` before reading, `StorageInstall`, `StorageForget` before the card is unmounted |
| `video/colour.h` | Output colour spaces (GBI HF): BT.709 on the GX path by pre-compensating the picture, and the CPU writer (`ColourWrite`) for the others, with chroma siting |
| `input/socd.h`, `input/reset_hold.h` | Opposite-direction cancelling (GBI SR's relaxed rule) and the reset hold (`--delay-reset`) |

The program keeps its own settings, storage, menus and main loop.

## Licences

Everything here is under the Mozilla Public License 2.0 except where noted. Each file's header is the authority.

- `video/` and `input/`: mostly derived from [emgba](https://github.com/extremscorner/emgba)
  by Extrems, MPL 2.0. Modified files say so in their headers.
- `ui/ui_draw.c`: its texture and blend setup is derived from emgba's `gx_font.c`, MPL 2.0.
- `video/vi_rice.c`, `vi_rice.h`: derived from libogc-rice's `video.c` and `si.c`, BSD 3-clause licence.
- `gba/`: the GBA controller program, MIT licence (`gba/LICENSE`). Its font is public domain.
- `ui/`, `video/interp.*`, `video/osd.*`: written for SameBoy GC and moved here under MPL 2.0.
