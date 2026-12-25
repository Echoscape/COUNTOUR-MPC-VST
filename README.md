# CONTOUR — ECHOSCAPE

**A multi-band curve shaper for the Akai MPC.** Draw a curve and it moves volume, time, filter, pan, width, drive, crush, liquid, noise, reverb, pitch or dynamics in time with the beat. Contour also reads ShaperBox 3 preset files straight from the MPC drive.

![Contour on the MPC, EDIT page](docs/images/edit.png)

<img src="docs/images/tile.png" width="270" alt="Contour tile for the MPC browser">

By **ECHOSCAPE** · [www.thumpermusic.us](https://www.thumpermusic.us)

---

## What it does

- **12 modules:** Volume, Time (stutter, tape stop, half-time, repeats), Filter, Pan, Width, Drive, Crush, Liquid (flanger, chorus, phaser), Noise, Reverb, Pitch and Dynamics.
- **Up to 3 bands per module:** LOW / MID / HIGH, each with its own curves.
- **Draw on the touch screen:** a 16 × 9 grid with STEP, LINE or SMOOTH nodes. There are also ready-made waves (sine, saw, square, pump, gate, ramps, random steps) plus invert and reverse.
- **Timing:** lengths from 1/32T to 16 bars, speed and smoothing. LOOP, RETRIG or ONE-SHOT triggers (retriggered by audio hits), or FREE-running in Hz.
- **Envelope follower:** PUSH or FOLLOW, with amount, threshold, attack and release.
- **24 original factory presets:** including Pump 1/4, Trance Gate 1/16, Chip Arp Gate, Wobble Filter 1/8, Tape Stop 1 Bar, Stutter 1/8, Half-Time Flow, Orbit Pan, Liquid Flange, Lo-fi Dust, Reverb Swell, Pitch Dive and Hyperpop Glitch.
- **Your ShaperBox 3 presets:** put folders of `.fst` / `.fxp` files in `ShaperBox Presets/` at the root of the MPC drive. Each folder becomes a bank. Curves and timing are read exactly. The sound engine is original, so the tone is an approximation (see [`mpc/README-MPC.md`](mpc/README-MPC.md)).
- **Save your own** presets (`.ctm`) to `Contour Presets/User/`.

## Install on the MPC

Contour is built with the [MPC Plugin Builder SDK](https://github.com/Echoscape/mpc-plugin-builder-sdk):

```sh
cp -r mpc <sdk>/plugins/contour
cd <sdk>
python3 tools/build.py plugins/contour
```

Copy the built `ECHOSCAPE - VST - Contour` folder into `VST2 Plugins/` on the MPC drive and load Contour as an insert effect.

## Store images

| File | Size | For |
|---|---|---|
| [`thumbnails/plugin-manager-1280x628.png`](thumbnails/plugin-manager-1280x628.png) | 1280 × 628 | Plugin Manager catalog screenshot |
| [`thumbnails/mpc-tile-270x110.png`](thumbnails/mpc-tile-270x110.png) | 270 × 110 | MPC browser tile |

The screenshot is drawn from the plugin's real skin (`mpc/skins/TUI.json`). Every value in it comes from the plugin itself (Chip Arp Gate preset, playing a test loop).

## Notes

- **No presets of other products are included.** Contour has its own zlib decoder and preset reader ([`mpc/src/core/SbxImport.h`](mpc/src/core/SbxImport.h)), so it can read presets you own.
- **Not affiliated.** ShaperBox is a product of Cableguys, and Contour is not affiliated with Cableguys.
- **Licence:** MIT (see [LICENSE](LICENSE)). The plugin is built on the MIT-licensed MPC Plugin Builder SDK, © inMusic Brands, Inc. MPC is a trademark of inMusic Brands, Inc.

## Support ECHOSCAPE

If you enjoy this, you can support ECHOSCAPE and find more music and plugins here:

- **Website:** [www.thumpermusic.us](https://www.thumpermusic.us)
- **Bandcamp:** [thumper1.bandcamp.com](https://thumper1.bandcamp.com/)
- **Ko-fi:** [ko-fi.com/jamiestarrmusic](https://ko-fi.com/jamiestarrmusic)

## Downloads (version 1.0.0)

- [`ECHOSCAPE-Contour-v1.0.0-MPC-Gen1.zip`](dist/ECHOSCAPE-Contour-v1.0.0-MPC-Gen1.zip): MPC Live, Live II, One, One+, X, X SE, Key 61/37, Force (32-bit)
- [`ECHOSCAPE-Contour-v1.0.0-MPC-Gen2.zip`](dist/ECHOSCAPE-Contour-v1.0.0-MPC-Gen2.zip): MPC Live III, MPC XL and later (64-bit)
- [`ECHOSCAPE-Contour-v1.0.0-Windows-CLAP.zip`](dist/ECHOSCAPE-Contour-v1.0.0-Windows-CLAP.zip): Windows 64-bit CLAP
- [`ECHOSCAPE-Contour-v1.0.0-Windows-VST3.zip`](dist/ECHOSCAPE-Contour-v1.0.0-Windows-VST3.zip): Windows 64-bit VST3

Install: copy the plugin folder from the MPC zip into a `VST2 Plugins` folder at the top of your MPC drive (see INSTALL.txt in each zip).
