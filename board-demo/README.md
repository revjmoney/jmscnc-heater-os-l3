# ORPHAN/L3+ board demo: OLED demo show + piezo lofi

The code behind the [demo show video](../README.md#oled-demo-show-real-video-real-piezo-sound).
Both programs run on the Antminer L3+ control board itself (TI AM3352, one Cortex-A8 at 850 MHz,
a BeagleBone-style design) as plain static Linux binaries. No kernel module, no device tree overlay.

## `oled/`: status screen and 42-effect demo show

A 0.96" **SSD1306 128x64 OLED** (I2C address 0x3C) wired to the hashboard I2C bus (`/dev/i2c-0`,
the I2C2 controller, idle in CPU-mining mode).

- **Status screen** while mining: hashrate, shares, both fan RPMs, CPU use, clock, uptime, a pixel
  miner swinging a pickaxe, fireworks on every accepted share.
- **Demo show** when mining is paused (or `/tmp/oled.demo` exists; put an effect name in it to loop
  one effect). 44 parts: intro, 42 effects, credits.
- **Fast I2C** (`i2cfast.h`): frames go straight through the I2C2 controller registers via
  `/dev/mem` at about 1.5 MHz (set by `/config/oled.khz`) instead of the kernel's 100 kHz driver,
  so a full 1 KB frame takes well under a frame time. The show logs its real frame rate per effect
  to `/tmp/oled-demo.log` (typically 70 to 130 fps).
- **Rendering** (`demo_core.h`): effects draw into an 8-bit grey buffer `G` or straight into the
  1-bit buffer `C`; grey is turned into pixels with an 8x8 ordered Bayer dither (stable when
  animated) or Floyd-Steinberg for slow images. Fixed-point sine table, small 3D helpers, a 6x8
  font. `demo_show.h` is the playlist, name tags, transitions and timing; text effects size their
  own length so every word scrolls past.
- Effects: starfield, plasma, flat-shaded solids, fire, tunnel, donut, metaballs, rotozoom, bouncer,
  sine scroller, glenz, Mandelbrot, twister, voxel terrain, Life, **Acidwarp** (a 1-bit port of all
  40 of its image functions and rolling palettes), vector balls, moire, rain, dot morph, ripples,
  outrun, Julia, raycaster, shadebobs, fountain, Lorenz, kaleidoscope, dot tunnel, scope, IFS morph,
  spirograph, maze, tree, ants, cellular automaton rules, snowfall, flow field, bobs, fireworks,
  **ROTATOCAM** (4-axis stock turning in a chuck, [rotatocam.com](https://rotatocam.com)) and
  **JMSCNC** (the logo pocket-milled out of stock, [jmscnc.com](https://jmscnc.com)).

```
arm-linux-gnueabihf-gcc -static -O2 -mcpu=cortex-a8 -mfpu=neon -mfloat-abi=hard -o oled oled.c -lm -lpthread
```

On a PC (`gcc -O2 -o oled-x86 oled.c -lm -lpthread`) you can preview without the hardware:
`oled -render show.raw 30` writes every frame (1024 bytes each, SSD1306 page order) and prints the
effect index to stderr. `oled -list` names the effects.

## `lofi/`: 1-bit music on the piezo, played by DMA

The board's only sound device is a **1/4 inch piezo buzzer** on GPIO0_20 behind a transistor. No
sound chip, no PWM on that pin (the pad mux can't be changed from user space). So `lofi` makes the
**EDMA controller** play it:

- **DMTimer7** (24 MHz clock) overflows at the sample rate (62,500 Hz for the show) and raises
  EDMA event 51.
- That event runs one PaRAM transfer: two 32-bit words from a ring buffer in the 64 KB **on-chip
  SRAM (OCMC)** into GPIO0 `CLEARDATAOUT` and `SETDATAOUT`, so each sample is one pin state.
- The transfer chains to a second channel that writes the timer's `IRQSTATUS` and `IRQ_EOI`, which
  re-arms the event line for the next sample.
- The CPU only refills the ring every few milliseconds (SCHED_FIFO), so the OLED keeps its frame rate.
- On exit (or Ctrl-C) everything is stopped: DMA events off, timer stopped and its clock gated, pin low.

```
lofi -tone 440 2              square wave test
lofi -play song.bits 62500    packed 1-bit stream, MSB first
```

Build with the same ARM gcc line (`-o lofi lofi.c`). Runs as root (it maps registers through `/dev/mem`).

- `lofi1bit.py` writes the music: an original lofi beat (80 BPM, swing, two chord progressions,
  bass, bells, kick, snare and hats) built straight out of 1-bit **pulse-width voices**, the way old
  home-computer beeper engines did it. `python lofi1bit.py SECONDS 62500 out.bits preview.wav`
- `sdm.c` turns any 16-bit PCM into a 1-bit stream with a 2nd-order sigma-delta modulator. It works,
  but on this piezo the native 1-bit voices sound better.

Yes, it sounds like a sick robot playing a kazoo and a Stylophone. It's a 1/4 inch beeper.

## Licenses

- `oled/` is **GPL-3.0** (see `oled/COPYING`) because `demo_acid.h` reproduces the image functions
  and palette engine of **Acidwarp** (Noah Spurrier 1992-93; Linux port Steven Wills; SDL port Boris
  Gjenero, [dreamlayers/acidwarp](https://github.com/dreamlayers/acidwarp)), which is distributed
  under the GPL with no version named.
- `lofi/` is MIT like the rest of this repository (see `../LICENSE`).

Copyright 2026 JMSCNC / Rev. J. Money.
