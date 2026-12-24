# Hardware test checklist

Earlier builds have run on a real Game Boy Player, but these checks haven't been
worked through one by one. Each step depends on the ones before it; within that
order, the riskiest unknowns come first.

Record for every session: the console model, the Game Boy Player revision,
the loader used (Swiss, SD Media Launcher, PicoBoot, GC Loader, Start-up
Disc), the cartridge, and the Open GameBoy Player commit.

Where a test needs raw data, log whole 32-byte lines, not only decoded
values, and write the log to the memory card or SD card **after** the
session, never from the service thread: one synchronous SD write during a
session loses about 100 audio blocks.

The in-game menu (X) shows two status lines: what the GBA is running and
whether it is powered; then the measured frame rate, audio rate, interrupts
per second, CONTROL before power-on and now, and, once there are any, the
number of sleeps answered ("sleep"). A line such as *Cart out 3x, up to 25ms,
irq 1* appears once the cartridge's signal has gone away while the GBA was
on: how often, for how long at most, and how many cartridge interrupts came.

| # | Test | How | Pass | Risk it covers |
|---|---|---|---|---|
| T1 | **Detection**, without and then with a Game Boy Player | Boot `open-gameboy-player.dol`. The "not found" screen shows how long the check took and why it failed; the `OGBP_PROBE_SELFTEST` build also shows whether ARAM survived | No GBP: "no echo" in microseconds, ARAM intact. GBP: goes straight to the game | ARAM base and Hi-Speed Port routing under libogc2 |
| T2 | **Expansion code and CONTROL** | Menu, end of the second line: `92>8E` is CONTROL before power-on, then now | `90` without a cartridge, `92` with one; after power-on bits 2-3 set, bit 4 clear (e.g. `8E`, `8F` with a GB cartridge) | the ARAM expansion-size write (code 3) |
| T3 | **Power-on and the first pass** | Start a session; check that the picture appears | The first audio source about 0.1 s after power-on; CONTROL bit 0 settles about 1 ms after it | power sequence; IRQ register protocol; the first-pass re-arm |
| T4 | **Interrupt delivery** | Menu: irq/s | About 6500 a second, steady for 60 s, no stall | libogc2 IRQ 26, semaphore and thread priority; ARQ high queue |
| T5 | **Audio drain** | Menu: Hz | 65536 ± 16 (4096 blocks a second) for 60 s | service latency, the main risk for audio |
| T6 | **Video framing** | Menu: fps; resyncs stay at 0 after the first frame | About 59.73 fps; 40 chunks between frame starts | frame-start marker (byte 1 test) |
| T7 | **Picture** | GBA BIOS logo, then a colour-bar ROM | White field; red where red belongs | red/blue order (`GBP_PIXEL_SWAP_RB`); the opaque bit |
| T8 | **Keys** | A key-tester ROM; press each button | A B Select Start Right Left Up Down, and L = bit 8, R = bit 9 | KEYPAD L/R order |
| T9 | **Audio decode** | Settings → Sound decoder: Auto, 256 and 512, on a GBA game and on a GB game. Settings → Swap left/right if the sides are reversed | A clean tone at the right pitch; no drift over 10 minutes | stream choice (3/7); the GBA-mode window; the pitch loop |
| T10 | **GB mode** | A DMG and a CGB cartridge | "Game Boy Game Pak"; 160x144 picture at (40, 8); L/R do nothing | GB geometry; L/R masking |
| T11 | **Power cycle / cartridge swap** | Hold the console's Reset button, swap the cartridge, release. Also tap B+X+Start, and choose Reset in the menu. Never while a game or the flash cart is saving | The GBA cold-boots with the new cartridge; no hang. It is off for as long as Reset is held, and for at least a second | teardown order (interrupt masked before touching the device) |
| T12 | **Sleep** | A GBA game with a sleep feature | Menu: "sleep 1"; the game wakes at once | status bit 4 meaning; the 0x0304/0x0300 wake write |
| T13 | **Rumble** | Settings → Controls → Rumble = On (the default), a GameCube controller with a motor, and a game with Game Boy Player rumble: Pokémon Pinball: Ruby & Sapphire, Super Mario Advance 4, Mario & Luigi: Superstar Saga, Drill Dozer. Play with the controller in port 1, then in port 2. While it shakes, plug something into the Game Boy Player's link port (note what), then unplug it | The game shows the Game Boy Player logo at start-up; the menu (X) then says "rumble ready"; the controller shakes and stops with the game in both ports, and never sticks on. Plugging something in stops it at once; unplugged, "rumble ready" and the shaking come back. Hz, T and R as in T5 | logo colours as the hardware delivers them; link word layout; CONTROL bit 7 / SIOCTL bit 7 handshake; CONTROL bit 6 meaning something on the link port |
| T14 | **Exit and relaunch** with the GBA left running (`gbp_detach`) | Exit, start Open GameBoy Player again | Record whether the game resumes or the GBA reboots | power-edge semantics |
| T15 | **Cartridge signal** | Cartridge watch = Off (the default). Play for an hour or more with each cartridge, the flash cart above all, also while it loads and saves. Open the menu now and then | No *Cart out* line. If there is one, write it down, and leave the watch off with that cartridge | whether CONTROL bit 1 is steady during play. **Unknown on hardware** |
| T16 | **Cartridge watch** | Only if T15 never showed the line. Not with the flash cart, and with a cartridge whose save you don't need. Cartridge watch = On, start a game, wait ten seconds, pull the cartridge out, wait five seconds, put it back. Five times in a row, then once more with Cartridge watch = Off | On: within a second "Cartridge out. Put one in to start.", and once it is back the game starts by itself, every time. Off: the GBA runs on. Note the *Cart out* line after each pull: the count goes up by one, or by a few if the contacts bounce, and "irq" may go up too | CONTROL bit 1 and interrupt 0x0004 during a change |

## Sound output

The sound output was rewritten for the DSP library libansnd, and has only run in
Dolphin. Do T1 to T5 first: they show that the Game Boy Player itself is
delivering sound. Then work through these in order, and stop at the first
failure that makes the rest meaningless.

The third status line in the in-game menu (X) reads, for example,
`Skip 0 T0 R0 Gaps 0 Buf 42ms DSP 8% E0`:

- **Gaps**: times playback ran out of sound. Resets when the cartridge is powered off.
- **Buf**: sound waiting to be played.
- **DSP**: how busy the sound processor is.
- **E**: DSP interrupts that arrived with no message. Not a fault alone.

| # | Test | How | Pass | Risk it covers |
|---|---|---|---|---|
| A1 | **Sound at all** | Boot with a cartridge, Sound buffer = Normal | Music within a second of the picture; no hang at start | DSP start-up; ARAM playback |
| A2 | **Shares the bus** | Play 5 minutes. Note Hz, irq/s, T, R and Gaps at the start and end | Hz 65536 ± 16, irq/s as in T4, T and R not climbing, Gaps still 0 | sound uploads and Game Boy Player traffic use the same ARAM bus. **The main risk** |
| A3 | **Clean tone** | The `tone-1000`, `tone-5000`, `tone-10000` builds, against `old-tone-*` | New: one pure note. Old: the same note with a rough, buzzy edge | DSP resampling |
| A4 | **No false notes** | `tone-30000`, against `old-tone-30000` | New: much quieter than the old build's whistle (about 10 dB), but not silent | filtering of treble above hearing |
| A5 | **Steady buffer** | Play 30 minutes. Note Buf every 10 minutes | Within about 10 ms of 42 ms throughout; Gaps 0 | clock matching |
| A6 | **Low buffer** | Sound buffer = Low, 10 minutes | Buf about 26 ms; Gaps 0 | the smaller safety margin |
| A7 | **Interruptions** | Open and close the menu 10 times; power off and on; hold Reset and swap cartridges; sleep and wake a game | Sound returns each time within a second of the picture, with no loud pop or stuck note | stop and restart |
| A8 | **Left and right** | A game or test ROM with stereo sound; Swap left/right off | Left is left | channel order through ARAM |
| A9 | **Exit** | Exit to Swiss, then start a commercial game | The game's own sound works | leaving the DSP and ARAM usable |

What failures mean:

- **A1 hangs on a black screen:** the DSP never started. Record the console model.
- **A1 is silent but Buf moves:** the DSP is running and not reading ARAM properly.
- **A2 has Hz low, or T or R climbing:** sound uploads are holding up the bus.
  Try `GCAUDIO_SLOT_FRAMES` blocks split smaller with `ARQ_SetChunkSize`.
- **A5 drifts steadily one way:** the rate trim isn't holding; note the direction.
- **Gaps climb only in A6:** Low is too low for real hardware. Raise `PRIME_LOW_MS`.

Build a tone program with
`make EXTRA_CFLAGS=-DOGBP_TEST_TONE=1000`. It replaces the cartridge's sound,
so a Game Boy Player with a cartridge still has to be running.

### Report

Copy this for each session:

```
Console / region:            Game Boy Player revision:
Loader:                      Video cable or adapter:
Sound path (TV, HDMI adapter, amplifier):
Commit:                      Cartridge:

A1 pass/fail:
A2 pass/fail:   start Hz ____ irq/s ____ T__ R__ Gaps__   end Hz ____ irq/s ____ T__ R__ Gaps__
A3 pass/fail:   1000 __  5000 __  10000 __
A4 pass/fail:
A5 pass/fail:   Buf 0 min __  10 min __  20 min __  30 min __   Gaps __
A6 pass/fail:   Buf __  Gaps __
A7 pass/fail:   which step:
A8 pass/fail:
A9 pass/fail:
DSP % (highest seen):        E (at end):
What it sounded like, and when it happened:
```

A phone recording held to the speaker is enough for a crackle or wrong pitch.

## Picture scaling and speed

The Scale3x filter, the Sharp bilinear scaler and the faster decoder have only
run in Dolphin and an emulated CPU. V1 to V4 can be repeated in SameBoy GC with a ROM.

| # | Test | How | Pass | Risk it covers |
|---|---|---|---|---|
| V1 | **Scale3x** | Filter = Scale3x, Integer scale = 3x, 480p, a GBA game, 5 minutes | Smooth diagonals; no seam or shift about 640 pixels across; steady frame rate | the GBA picture is drawn in two strips, and its planes go through the texture cache |
| V2 | **Scale3x with interpolation** | As V1 with Interpolation = On | Frame rate as with Filter = None | fill rate; Dolphin doesn't model it |
| V3 | **Sharp bilinear** | Filter = None, Scaler = Sharp bilinear, Screen size = Default, then Full | Pixels of even width with thin soft edges; frame rate as with Area | fill rate |
| V4 | **Switching** | Step through every Filter and Scaler with a game running, twice | No black, torn or garbled picture; no "Video memory full" | texture memory reuse |
| V5 | **Decoder** | Play 10 minutes, no filter. Watch for wrong pixels; note T, R, resyncs and Gaps | No stray 8-pixel or 4-line blocks; no clicks; counters not climbing | cache prefetch beside live DMA. **The main risk** |
| V6 | **CPU picture writer** | Picture writer = CPU, 5 minutes, menu opened and closed | Picture identical to before, no stray lines | the cache-line clears in `colour.c` and `cpu_draw.c` |

```
V1 pass/fail:   fps __   seam at 640? __
V2 pass/fail:   fps __   with Filter = None: fps __
V3 pass/fail:   fps __   with Area: fps __
V4 pass/fail:   which setting:
V5 pass/fail:   T__ R__ resyncs__ Gaps__
V6 pass/fail:
```

## Fixes after v0.2.0

These faults were found and fixed with a simulated Game Boy Player in Dolphin.

| # | Test | How | Pass | Risk it covers |
|---|---|---|---|---|
| F1 | **Colour profile Off at start-up** | Colour profile = Off, Exit, start again, open the menu | Normal picture and a readable menu. v0.2.0: black picture, white menu | the profile's default values |
| F2 | **Integer scale in 240p** | 240p, Integer scale = 3x | The whole picture; the setting reads *3x (1x fits)*. v0.2.0: only the middle of it | the zoom limit |
| F3 | **L + R in a GBA game** | A GBA game: hold L + R, then R + Z. With SuperFW, L + R + Start in a game | The game gets them and our menu stays shut; SuperFW's opens, also while our Reset is being let go. X opens ours. With a Game Boy cartridge, L + R still opens ours | which mode the GBA is in |
| F4 | **Speed check** | Speed check = On. A game that slows down, from the flash cart's RAM and then from its flash, at the same spot | The Cartridge number drops when the game does, and differs between the two if the cart is at fault. GameCube stays OK, also after pressing Reset in the menu, holding the console's Reset button, and changing a setting and leaving the menu | telling a slow cartridge from a slow player |
| F5 | **Menu with the CPU picture writer** | Picture writer = CPU, 480p, Speed check = On, menu open for 20 seconds, close it | GameCube OK | the CPU draws picture and menu within one refresh. **Unknown on hardware** |
| F6 | **BT.709** | Display preset = Component to HDTV, or Colour space = BT.709 | White and grey have no green tint; colours as on other devices, and much as with Picture writer = CPU. Pure red, green and magenta are a little off without it | the new colour stages; the first one starts from a preset PREV register |
| F7 | **Even scrolling** | High-Fidelity, Interpolation = Off, display lock off. A game that scrolls steadily, 20 seconds. Exit and start again, five times | Steady but for a small jerk every few seconds at most. *Skip* in the menu's counters goes up by 2 a minute or less at 59.73 Hz. Then the same with Picture writer = CPU and Interpolation = On. v0.2.0: at some starts, several jerks a second | `GBP_FRAME_SETTLE_US` (3 ms) must be more than the real jitter. **Unknown on hardware**: see F8 |
| F8 | **Jitter** | Speed check = On, a game running for a minute, then open the menu and photograph the *Jitter* line. In 240p and 480p, with each Picture writer | The first two numbers add up to well under the third | the settle time above, which is a guess until this is known |
| F9 | **N64 pad** | Only an N64 pad connected from the start, any port. Every button; C left; then a GameCube pad plugged into another port while running; then pull the N64 pad out while holding a direction | All buttons arrive (Z is Select), C left opens the menu, and the GameCube pad works without a restart. v0.2.0: neither did. Pulled out, the N64 pad's direction stops | starting pads through `GBAInit()`. Dolphin has no N64 pads |
| F10 | **GBA as controller** | A GBA on the link cable, no cartridge in it, switched on while a game runs; then off and on again | Its screen says *Open GameBoy Player* and its port. All ten buttons arrive, L and R the right way round; in a Game Boy game L + R opens the menu | the link program beside the Game Boy Player |
| F11 | **Speed check in a Game Boy game** | Speed check = On, a Game Boy game that blanks its screen between places, such as going through a door. Look at both lines just after it | Either nothing happens, or *Cartridge: measuring* shows for a second. Note which. The GameCube line never says lost | whether the pictures stop while a Game Boy game has its screen off. **Unknown on hardware** |
| F12 | **Reset button** | Reset hold = Off. Tap the console's Reset button as briefly as you can, ten times, a few seconds apart. Then hold it for five seconds, with this program and with SameBoy GC's Game Boy Player mode. Then Power off in the menu, close the menu, tap Reset | Every tap starts the game again. Held: a still picture without sound until you let go, in both programs. After Power off, Reset starts it | short presses; the GBA staying off while Reset is held |

```
F1 pass/fail:
F2 pass/fail:
F3 pass/fail:   GBA game __  SuperFW __  Game Boy __
F4 game and spot:            RAM ____/60  flash ____/60   GameCube line:
F5 pass/fail:   GameCube line:
F6 pass/fail:
F7 pass/fail:   Skip after a minute: __ __ __ __ __   with the CPU writer and Interpolation = On: __ __ __ __ __
F8 jitter:      240p GX ____ + ____   240p CPU ____ + ____   480p GX ____ + ____   480p CPU ____ + ____
F9 pass/fail:   N64 pad __  late GameCube pad __  pulled out while held __
F10 pass/fail:
F11 pass/fail:  what the lines said after a blank screen:
F12 pass/fail:  taps that started the game again __/10   still while held: this program __  SameBoy GC __   after Power off __
```

## Display lock

*Lock to Game Boy Player* (Settings → Video) has only run in Dolphin with a simulated
Game Boy Player. Set Refresh rate to the Game Boy's 59.73 Hz first; the setting isn't
offered otherwise. While it is on, the in-game menu (X) has one more status line, such as
`Lock +4us lead 6.5ms 79`: the error, how long pictures are ready before they are
shown, and the lines added or removed so far.

**If the picture is lost,** switch the console off, and on a computer delete the
`clock_lock` line from `apps/open-gameboy-player/settings.ini`.

| # | Test | How | Pass | Risk it covers |
|---|---|---|---|---|
| L1 | **Does the display accept it** | 480p, turn the lock on during a game, 5 minutes | No blackout, resync message, roll or jump, beyond one small shift when it is switched on | the length of a field changes by one line. **The main risk** |
| L2 | **Does it hold** | Read the Lock line at the start, after 5 and after 30 minutes | Error stays within ±200 us; the lead doesn't wander | the real clock difference and jitter |
| L3 | **Smoothness** | A steadily scrolling scene, 2 minutes with it off, then on | Off: an occasional hitch. On: none | one picture for each refresh |
| L4 | **Lag** | Phone at 240 fps filming button and screen, 10 presses each, off and on | On is lower on average and more even | the point of the setting |
| L5 | **Other modes** | L1 again in 480i and 240p, where the display takes them | As L1 | half-line timing in interlaced modes |
| L6 | **Interruptions** | Menu 10 times, power off and on, swap cartridges, exit | Locks again within a second; the menu stays live with the GBA off | losing and regaining the clock |

```
Display / scaler / cable:
L1 pass/fail:   what the display did:
L2 pass/fail:   start ____us  5 min ____us  30 min ____us   lead ____ms
L3 pass/fail:   hitches off __  on __
L4 pass/fail:   average off ____ms  on ____ms
L5 pass/fail:   480i __  240p __
L6 pass/fail:   which step:
```

## If something fails

- **T1 finds nothing with a GBP attached:** check that no ARAM expansion
  reports itself (the probe refuses to run with one). Note the probe result
  shown under "No Game Boy Player found".
- **T3/T4, no picture or 0 irq/s:** the re-arm and acknowledge protocol, or
  libogc2's IRQ masking. As a fallback, libgbp still runs a pass every 2 ms
  without interrupts; irq/s then shows the pass rate. Audio cannot keep up
  that way, but the picture should appear.
- **T7 colours wrong:** rebuild with `GBP_CFLAGS=-DGBP_PIXEL_SWAP_RB=1`.
- **T6 resyncs keep climbing:** try `GBP_CFLAGS=-DGBP_FRAME_START_MASK=0x80800000u`.
- **T13, no logo:** the game didn't see a Game Boy Player: check that no direction was
  held. **Logo but never "rumble ready":** either the logo wasn't recognised or the link
  gave no answers. A photo of the logo screen and of the menu helps.
- **T9 buzz or wrong pitch:** compare the 256 and 512 windows, and log a few
  raw audio blocks for the decoder.

## Dolphin

Recent Dolphin builds emulate a Game Boy Player through mGBA. It is useful
before T1 as a smoke test, but its audio byte layout and interrupt model
differ from the hardware: do not tune the audio decoder or the acknowledge
logic against it. Sound needs Dolphin's low-level DSP emulation
(`-C Dolphin.Core.DSPHLE=False`): the default doesn't know libansnd's DSP
program, and plays silence. Use a separate Dolphin user directory, with a GBA BIOS
file in `<userdir>/GBA/gba_bios.bin` (a stand-in that just jumps to the
cartridge at 0x08000000 is enough for homebrew; never a copied BIOS), then:

```sh
dolphin-emu -u <userdir> -C Dolphin.Core.HSPDevice=2 \
  -C Dolphin.GBA.GBPlayerRom=<homebrew.gba> -e open-gameboy-player.dol
```

(`HSPDevice=1` is the ARAM expansion, which the probe must refuse.) On
Dolphin 2609 this showed the picture, 59.72 fps, 65536 Hz audio, about 4100
interrupts a second (fewer than hardware's 6500: Dolphin's model), CONTROL
`03` before power-on (hardware: `90`/`92`), and the GBA's R on the
GameCube's R. For day-to-day work, the simulated Game Boy Player
(`GBP_CFLAGS=-DGBP_SIMULATE=1` or `2`) runs the real service loop against a
register-level model.
