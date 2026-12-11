# CONTOUR for the MPC (standalone) by ECHOSCAPE

Contour is a multi-band curve-shaping effect. You draw a curve and it moves a sound parameter in time with the beat.

## What it does

* **12 modules:** Volume, Time, Filter, Pan, Width, Drive, Crush, Liquid, Noise, Reverb, Pitch and Dynamics.
  * Time does stutter, tape stop, half-time and repeats.
  * Liquid is a flanger, chorus or phaser.
* **Up to 3 bands per module:** each module can split the sound into LOW / MID / HIGH bands, and each band gets its own curves.
* **Processing order:** modules run in the order the preset sets.
* **ShaperBox 3 presets:** Contour reads ShaperBox 3 preset files (`.fst` or `.fxp`) directly from the MPC drive. No conversion step is needed.

## Install

1. Run `python tools/build.py plugins/contour` from the SDK folder.
2. Copy `ECHOSCAPE - VST - Contour` into `VST2 Plugins` on the MPC drive.
3. Load Contour as an insert effect.

## Presets

* **Factory:** 24 original ECHOSCAPE presets. They include:
  * Pump 1/4, Trance Gate 1/16, Chip Arp Gate, Wobble Filter
  * Tape Stop, Stutter 1/8, Half-Time Flow
  * Ping Pan, Orbit Pan, Width Breathe, Liquid Flange, Phase Ripple
  * Drive Pulse, Lo-fi Dust, Reverb Swell, Pitch Dive, Split Bass Pump, Hyperpop Glitch
* **ShaperBox presets:** put the folders of `.fst` files in **`ShaperBox Presets/`** at the root of the drive. Each folder becomes a **Bank**.
  * Contour also scans `ShaperBox 3 Presets/` and `Contour Presets/` the same way.
* **Saving:** **SAVE PRESET** writes a Contour preset (`.ctm`) to `Contour Presets/User/`.
* **Projects:** a project saves the whole edited state.
* **Choosing a preset:** use **Bank** and **Preset**, on Q-Links 2 and 1 or on F6 PRESET.

### How close ShaperBox presets sound

Contour reads all of a preset's curves and timing exactly:

* every curve point
* lengths from 1/32T to 16 bars
* speed and smoothing
* band splits and mixes
* module order
* loop, retrigger and one-shot trigger modes
* envelope-follower settings

The sound engine is original ECHOSCAPE code, so a preset's rhythm and movement match, but the tone is an approximation:

* **Noise and reverb:** ShaperBox's noise samples and reverb impulse responses are not included. Contour replaces them with built-in noise types (Vinyl, Tape Hiss, Bubbles, Outdoors, Cymbal …) and reverb types (Hall, Epic, Special, Spring, Room) chosen by each preset's category.
* **Filter types and drive styles:** these are mapped to Contour's own types and styles.
* **Not supported:**
  * ShaperBox **2** presets. They show "not supported" next to the preset name.
  * ShaperBox's Shift module.
* **MIDI triggers:** the MPC does not send MIDI to effects. Presets that wait for MIDI notes are triggered by audio hits instead.

## Editing (F1 EDIT)

* **Module rail (left):** tap a module name to edit it. **ON** switches the module on or off, and the thin bar shows its curve moving.
* **Band and section:** choose **LOW / MID / HIGH** and the section **1–4**. The section name shows on the right, for example Cutoff / Resonance, Send / Return or Bits / Rate.
* **The curve:** shows the selected curve with a playhead.
  * **Draw:** tap the 16 × 9 grid to set 16 nodes.
  * **NODES** sets how the nodes connect: **STEP**, **LINE** or **SMOOTH**.
  * Drawing replaces the curve's detail with the 16 nodes. To keep a preset's detailed curve, don't tap the grid.
* **WAVE:** drops in a shape, then the knob returns to "-". The shapes are:
  * Sine, Triangle, Saw Up/Down, Square, Pump, Gate 1/16
  * Ramp Up/Down, Random Steps
  * Flat Top/Middle/Bottom
  * **Invert** and **Reverse**, which change the curve you already have.
* **LENGTH**, **SPEED** and **SMOOTH:** set the curve's length, speed and smoothing.
* **BAND MIX:** sets the selected band's mix.
* **LOW SPLIT** and **HIGH SPLIT:** set the selected module's crossover points. Fully left / right turns that band off.
* **Trigger:** **LOOP / RETRIG / ONE-SHOT** set how the curve restarts. RETRIG and ONE-SHOT restart on audio hits. **FREE** runs the curve in Hz instead of tempo sync.
* **Envelope follower:** the input level moves the curve.
  * **PUSH** adds the input level to the curve.
  * **FOLLOW** makes the curve follow the input level.
  * Knobs: amount, threshold, attack, release.

## Other pages

| Key | Pages |
|---|---|
| F2 | MODS A / B (every module's On and Mix) |
| F3 | SHAPE, NODES (16 node knobs), ENV |
| F4 | FILTER (27 types), DRIVE (12 styles), CRUSH, LIQUID, MORE (pan mode / Haas, volume and width gain, time range, pitch grain) |
| F5 | NOISE (16 types), REVERB |
| F6 | PRESET |

* **Module settings:** the settings on these pages (filter type, drive style and so on) apply to the band chosen in Edit Band.
* **Safety limiter:** a limiter on the output keeps stacked presets from clipping.

## Credits

All code, sounds and artwork are original ECHOSCAPE work.

ShaperBox is a product of Cableguys. Contour is not affiliated with Cableguys. It only reads the preset files you already own.
