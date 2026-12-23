# Open GameBoy Player app

The standalone program: `make` here builds `open-gameboy-player.dol` (and `../libgbp`).
Boot it from Swiss, a loader, or an SD card, with a Game Boy Player attached
and a cartridge in it.

## Controls

| Button | Does |
|---|---|
| A, B, Start, D-pad / stick | the same GBA buttons |
| Z or Y | Select |
| L, R | L, R (not passed in GB mode; see Settings) |
| X (pressed and released alone), or L + R or R + Z together | the menu |
| the console's Reset button | the GBA's power switch: off while held, so swap the cartridge then and release |
| B + X + Start | the same (a tap power-cycles the GBA); held for half a second, exit |
| hold B while starting | 480i at the console's own timing, if the saved mode doesn't show |

Press B, Start, X or a fresh L + R or R + Z chord to resume from the main menu.

The game keeps running while the menu is open: it's on real hardware, which
can't be paused. Holding L + R (or R + Z) keeps those buttons from the GBA.

## Settings

Saved in `apps/open-gameboy-player/settings.ini`, next to the .dol in Swiss's `apps/`
folder. That is on the GC Loader's card when Swiss booted the app from it (it passes
a `dvd:/` path), otherwise on the first SD card found (SD2SP2, then slot A, then slot B).

In the menu, settings are in pages (Profiles, Video, Picture, Sound, Controls, More),
switched with L and R; the line under the list says what the selected setting does and
when it takes effect. The .cli import is under More.

| Setting | Values |
|---|---|
| Profile | Standard, Speedrun or High-Fidelity: each sets a bundle of the settings below, after Game Boy Interface's three editions. Changing one of them afterwards shows *Custom* |
| Display preset | what a display chain needs (GCVideo HDMI 480p or HD, CRT/VGA, component HDTV, OSSC, OSSC HD, OSSC + Carby, XRGB-mini, RetroTINK-4K, RetroTINK-5X + Carby, RetroGEM SDR or HDR, Datapath Vision). The profile leaves its settings alone |
| Import GBI .cli file... | reads a `.cli` from `apps/open-gameboy-player/`, `GBI/`, GBI's `apps/gbi/`, `apps/gbisr/` and `apps/gbihf/`, or the card's root and maps what it can onto these settings, listing each argument applied (`+`) or ignored (`-`) |
| Scan mode, Refresh rate, 54 MHz clock, Double width, Aspect ratio | as SameBoy GC (scan mode and aspect *Auto*: 480p and 16:9 when Swiss or the console was showing 480p, else 480i and 4:3); the default refresh is the GBA's own 59.73 Hz. Next launch |
| Strobe (BFI) | black frame insertion, in 120 Hz modes |
| Video buffering | GBI's `--delay-video`: 0 copies into the framebuffer on show (lowest latency, may tear), 1 (default) shows the picture at the next retrace, 2 queues one more |
| Lock to Game Boy Player | off by default. The display follows the Game Boy Player's own clock, by adding or leaving out one blank line now and then, so every picture is shown exactly once and a few milliseconds after it arrives. Without it the two clocks drift apart, and pictures wait up to a whole refresh longer. Needs the 59.73 Hz refresh rate; uses one buffer and no interpolation. Some TVs and scalers may not accept the changing line count: turn it off if the picture drops out |
| Copy filter | the EFB copy's vertical filter (GBI's `--vfilter`/`--gamma`): Auto, Pass-through, 2:1, Deflicker, Scanlines, Hybrid. Scanlines and Hybrid copy the odd lines separately; Dolphin can't, so there they fall back to one copy |
| Blend (LCD trail) | GBI SR's `--blend`: each picture over the last by 0.75, 0.5 or 0.25 |
| Screen size, Filter, Scaler, Dither | as SameBoy GC (emgba), plus the Scale3x filter (pixel-art upscaling to exactly 480 lines) and the Sharp bilinear scaler (whole-pixel enlargement up to 3x, then a thin blended edge, so sizes such as 2.5x look even) |
| Interpolation | temporal interpolation in the manner of Game Boy Interface's Standard Edition: each picture blends the frames that arrived during the last display interval, by arrival time, in linear light. Off shows the newest frame |
| Colour profile | emgba's colour profiles: None (sRGB), Gambatte, Game Boy Advance, GBA SP, Game Boy Color, Game Boy Interface, HiColour, higan, Nintendo DS, Palm, PSP |
| Game Boy crop | in GB mode, show only the 160x144 Game Boy picture. Auto does so unless the GBA is stretching it; Black lines only (GBI HF's crop-auto) drops just the black lines above and below, 240x144 |
| Colour space, Picture writer, Chroma siting | GBI HF's `--colorspace`, `--output-matrix` and `--chroma-location`. BT.601 and BT.709 YCbCr work through GX; RGB, BT.2020 and HLG (the RetroGEM HDR preset) need the CPU writer, which puts the newest frame straight into the framebuffer by integer line replication (exact 4:4:4 where pixel pairs come from one GBA pixel). High-Fidelity uses it; it skips filters, interpolation and colour profiles, and draws the menu directly into the same framebuffer |
| Frame rate, Input viewer, Frame counter | the on-screen readout; GBI SR's input viewer (drawn into the picture, so captures show it) in five positions; frames and time since power-on or reset |
| Sound | stereo or mono |
| Sound decoder | the PWM averaging window: Auto (512 GBA cycles in GBA mode, 256 in GB mode), 256 or 512 |
| Swap left/right | swaps the two PWM streams, in case they turn out to be the other way round |
| Sound buffer | how much sound is held ready before playback starts: 32 ms (Normal) or 16 ms (Low). The DSP's own queue adds up to 16 ms, and a backlog 24 ms over the amount is dropped |
| L/R in GB mode | Off (the default: the Game Boy picture stays 1:1) or On, which lets the GBA's own L/R stretch toggle work |
| Rumble | On (the default) or Off. For GBA games made with Game Boy Player rumble (Pokémon Pinball: Ruby & Sapphire, Super Mario Advance 4, Mario & Luigi and others). They show the Game Boy Player logo when they start; from then on, the GameCube pad used last shakes when the game asks. Holding a direction during the logo leaves it off. Not yet tried on real hardware |
| Opposite directions | Neutral cancels Left+Right and Up+Down coming from different sources (GBI SR's relaxed rule); one D-pad reporting both passes through |
| Controller polling | GBI's `--poll`: Auto, once a field, 1000 … 100 Hz |
| Reset hold | GBI's `--delay-reset`: after Reset the GBA stays off for 63 or 73 frames, and until Reset is let go |

### Settings for one game

**Game** in the in-game menu (X) gives a game its own settings. Choose *New game...* and
name it once; after that, pick it from the list when you change cartridges, because the
program can't tell which cartridge is in. The choice is kept until you change it, and
*None* goes back to the normal settings.

A game has its own LCD match, scale, screen size, filter, scaler, dither, interpolation,
blend, colour profile, Game Boy crop, L/R in GB mode and opposite directions. Everything
else is about the TV or the console and stays shared. The files are
`apps/open-gameboy-player/games/<name>.ini`; delete one on a computer to forget a game.

The menu shows frame rate, audio rate, interrupts per second (or polling
passes when no interrupts arrived) and CONTROL before power-on and now.
The next line counts skipped captures (Skip), audio voice restarts (Gaps),
capture interrupt wait timeouts (T), mid-frame resynchronisations (R) and
DSP interrupts with no message ready (DSP). The player checks for late DSP
messages at the next audio flush. Capture rates read zero during warmup or
after 250 ms without data. Watch for changes during a slowdown. See
`../docs/hardware-tests.md`.

## Quick settings and recovery

In Settings, choose a Quick preset with A. L and R open the detailed pages. The six choices cover LCD colour and motion trails, 2x nearest scaling, CRT scanlines, lower audio latency, smooth motion and direct CPU output. Match cartridge LCD on the Picture page uses the GB/GBC or GBA hardware mode to choose the GX colour profile.

Power off and Exit ask for confirmation while the cartridge is running. Wait for the power-off indication before changing cartridges. The menu reports skipped capture frames and audio restarts. If video stalls, the session waits for incoming frames without automatically resetting the cartridge. Settings are verified before replacement and the prior file is kept as a backup.

## Layout

| Path | What |
|---|---|
| `source/` | the app: session (capture, timing), keys, audio, menus, settings |
| `source/present.c` | the only bridge to the presentation layer |
| `../frontend/` | libgcfrontend, shared with SameBoy GC: the VI modes, the emgba video pipeline and its frame ring for interpolation, colour profiles, controllers and the menu drawing |

## Test builds

`make clean && make GBP_CFLAGS=-DGBP_SIMULATE=2` builds with a simulated
Game Boy Player (see `../libgbp/README.md`), for trying the app in Dolphin.

`EXTRA_CFLAGS='-DOGBP_TEST_SETTINGS=\"profile=speedrun,osd=on\"'` applies
`settings.ini` lines (comma-separated) after the file's, for trying profiles in
Dolphin without a card image.

`make EXTRA_CFLAGS=-DOGBP_PROBE_SELFTEST` fills the first 64 KB of ARAM with
a pattern, probes ten times, and shows on the start screen whether ARAM
changed. In Dolphin (which has no Game Boy Player) it reads "no echo", ARAM
intact.
