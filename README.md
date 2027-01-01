# MrJeroen plug-ins for the Native Instruments Maschine+

Fourteen VST3 instruments and two effects that run on the Maschine+ itself: generators that keep rewriting their own drum patterns, a dub techno drum machine, dub chords, synthesizers, kick drums, a drone machine, synthetic field recordings, a compressor and a rumble effect. They have no window. Everything is done with the knobs under the displays, eight per page.

By **Jeroen van Zutphen** - [www.jeroenvanzutphen.nl](https://www.jeroenvanzutphen.nl)

**[Read the manual (PDF)](MrJeroen-plugins-manual.pdf)**: every knob of every plug-in, including the ranges per type and all presets of the compressor.

| Plug-in | Version | What it is | Needs notes? |
|---|---|---|---|
| **Slagwerk - Drums** | 2.3.0 | Evolving drum generator with classic synthesized drum-machine voices | No |
| **Lood - Sub Drums** | 2.2.0 | Evolving generator for low, heavy, distorted grooves built around sub bass | No |
| **Storing - Glitch** | 1.1.0 | Evolving generator for glitch percussion: ticks, crackle, CD skips, cable hum | No |
| **Vettigheid - Breakbeat** | 1.3.0 | Half-time broken-beat groove generator | No |
| **Kelder - Dub Drums** | 1.3.0 | Drum machine for minimal, dub-flavoured tech house: 808 sounds, Euclidean sequencers, tape echo, kick mute | No |
| **Veldwerk - Ambience** | 2.1.0 | Synthetic stereo field recordings: forest, rain, pond, beach, polder, city | No |
| **Huiver - Drone** | 1.1.0 | Feedback drone synthesizer, a port of the open-source Audrey II | No, but it can |
| **Dreun - Kick** | 1.1.0 | Kick drum synthesizer | Yes, or use its Groove knob |
| **Gerommel - Rumble** | 1.1.0 | Techno rumble kick: a kick drum and the rolling low end it leaves behind | Yes, or use its Kick Seq knob |
| **Diep - 808 Bass** | 1.1.0 | Monophonic bass after the 808 kick: from pure sine to raw, without losing the lows | Yes |
| **Rondzing - Feedback** | 1.1.0 | Struck, scraped and bowed wood and springs with feedback | Yes |
| **Gloed - Dub Chords** | 1.3.0 | Dub chords with their own pattern, into tape echo, plate and wash | No, but it can |
| **Zwaar - Bass** | 1.4.0 | Monophonic bass synthesizer with one sound: fat, heavy, overdriven | Yes |
| **KROES - Synth** | 1.3.0 | Synthesizer with 825 factory presets in 12 categories | Yes |
| **Knijp - Compressor** | 1.0.2 | Effect: compressor and limiter with fourteen types, a port of FCompressor (GPL-3.0) | Effect |
| **GerommelFX - Rumble** | 1.0.2 | Effect: makes a techno rumble from a kick that is already there | Effect |

## Install

1. On this page choose **Code > Download ZIP** and unpack it.
2. Copy the `.vst3` folders you want from `plugins` to `Native Instruments/VST` on the Maschine+ SD card. Copy each whole folder and replace older copies.
3. On the Maschine+: **Settings > ADVANCED**, switch **Custom VSTs** on and press **RESCAN**.
4. Load an instrument in the **first slot** of a sound: TYPE Instrument, FORMAT VST3, VENDOR MrJeroen. If the vendor is not listed, restart the unit once.
5. Knijp and GerommelFX are effects: load them in a slot after the instrument, or on a group or the master.

## Knobs by MIDI

The knobs of the fourteen instruments can be moved by MIDI controllers, on any channel. The place of a knob decides its number, the same for every instrument:

| Page | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 |
|---|---|---|---|---|---|---|---|---|---|---|
| CC | 12-19 | 20-27 | 40-47 | 48-55 | 56-63 | 70-77 | 78-85 | 86-93 | 102-109 | 110-117 |

In Kelder the last two groups are pages 16 and 17, in Dreun pages 12 and 13. Rondzing and KROES also follow the modulation wheel, sustain pedal and pitch bend. The effects have no controllers.

## Status

Every plug-in passes Steinberg's VST3 validator and a test host on a computer. All sixteen have been verified on the Maschine+ itself before the MIDI controllers were added (Kelder in version 1.1). Of the controllers, only the wheel has been tried there, with Rondzing. They are Linux x86-64 builds and do not load on macOS or Windows.

## What is in here

| Path | Contents |
|---|---|
| `plugins/` | The sixteen plug-ins, ready to copy |
| `MrJeroen-plugins-manual.pdf` | The manual |
| `TECHNICAL-NOTES.txt` | How each plug-in works, what was measured, known limits |
| `source/` | Commented source code, tests, and the browser pages some plug-ins are based on |
| `LICENSE` | The MIT licence, for everything except Knijp |
| `licences/` | Licences of third-party code |

## Build from source

You need Python, git and a Linux machine. KROES has its own build script and README in `source/kroes`, and Knijp in `source/knijp`.

```bash
cd source
git clone --recursive --branch v3.8.1_build_84 https://github.com/steinbergmedia/vst3sdk.git
pip install ziglang
./build.sh Slagwerk src/plugin.cpp
./build.sh Diep src/diep_plugin.cpp      # the others: src/<name>_plugin.cpp
```

The result is in `source/out`.

## Licence

[MIT](LICENSE), copyright 2026 Jeroen van Zutphen. You may use, change and share the plug-ins and their source, also commercially, as long as the copyright notice stays with them. There is no warranty.

This covers the author's own work. Third-party parts keep their own licence (texts in `licences/`). One of them is not MIT: Huiver's reverb, `source/src/huiver_reverb.h`, is LGPL 2.1. If you pass on Huiver, keep the source and the licence texts with it.

**Knijp is not under the MIT licence.** `plugins/Knijp.vst3`, `source/knijp/` and the Knijp chapter of the manual fall under the [GPL-3.0](licences/GPL-3.0-Knijp.txt), like the FCompressor they are based on. If you share Knijp or a changed version, share its source under the same licence. The other plug-ins contain none of its code.

## Contributors

- **Jeroen van Zutphen** ([vanzea](https://github.com/vanzea)): concept, design and direction, the KROES synthesizer, and testing on the Maschine+
- **Claude** (Anthropic): programming, computer tests and manual, working to Jeroen's instructions

## Credits

- **Huiver** is a port of [Audrey II](https://github.com/Synthux-Academy/Audrey-II) by Synthux Academy (concept and firmware: Nick Donaldson; MIT). It uses DaisySP by Electrosmith (MIT, with a reverb under LGPL 2.1). See `licences/HUIVER-CREDITS.txt`.
- **Kelder**: its fixed patterns for kick and hats, four of those for the clap, and the places where phrases change come from the WaivOps drum loop collections by Patchbanks ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)). Changed: a small selection, rounded.
- **Knijp** is [FCompressor](https://github.com/Snipet/FCompressor) by Sean Funk (GPL-3.0), adapted for the Maschine+. `source/knijp/fcompressor/CHANGES-FOR-KNIJP.txt` lists the changed files. It is not made or endorsed by him.
- **Gerommel** and **GerommelFX** take their idea from [xRumbleVersio](https://github.com/nikoleterrible/xRumbleVersio) by Nicolas Boureau, a firmware for the Noise Engineering Versio. The engine is newly written and contains none of its code.
- **Gloed** does the same job as the plug-ins Radiance and Enforcement by Vartio. It is newly written, contains none of their code, and is not affiliated with them.
- **Rondzing** is based on a browser page that describes itself as an independent rebuild of the sound engine of ACOPLE Lite by Lihuel Sosa. **Dreun** is based on a browser page that describes itself as rebuilt from a teardown of the plug-in Open Kick. Neither is affiliated with those products.
- Built with the Steinberg VST3 SDK (MIT). VST is a trademark of Steinberg Media Technologies GmbH.
- Maschine is a trademark of Native Instruments. This project is not made or endorsed by Native Instruments.
