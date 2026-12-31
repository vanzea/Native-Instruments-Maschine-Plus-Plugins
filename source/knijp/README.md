# Knijp: a compressor for the Native Instruments Maschine+

A VST3 effect with fourteen kinds of compressor and limiter: clean digital, VCA bus, FET, optical, tube, diode bridge and a brickwall limiter. It has 76 presets and runs on the Maschine+ itself. There is no window; everything is done with the knobs under the displays, eight per page.

Knijp (Dutch for "squeeze") is [FCompressor](https://github.com/Snipet/FCompressor) by **Sean Funk**, adapted for the Maschine+ by **Jeroen van Zutphen** ([www.jeroenvanzutphen.nl](https://www.jeroenvanzutphen.nl)).

**[Read the manual (PDF)](../../MrJeroen-plugins-manual.pdf)**: Knijp has its own chapter.

## Install

1. Copy the folder `Knijp.vst3` to `Native Instruments/VST` on the Maschine+ SD card.
2. **Settings > ADVANCED**: switch **Custom VSTs** on and press **RESCAN**.
3. Load it as an effect, after the instrument: FORMAT VST3, VENDOR MrJeroen.

## What was changed

- The audio engine works on processors without AVX2 and FMA, such as the Atom in the Maschine+. In 216 tests the difference from the original stayed at least 96 dB below the peak level.
- A new VST3 shell without a window replaces the original plug-in. Each knob covers the range of the chosen compressor type.
- `fcompressor/CHANGES-FOR-KNIJP.txt` lists every changed file.

## Status

Version 1.0.1. Steinberg's VST3 validator: 47 of 47 tests passed. The plug-in's own host test passes too (`host-test.txt`). Not yet run on the Maschine+ itself. Linux x86-64 only.

## Build

```bash
cd source/knijp
git clone --recursive --branch v3.8.1_build_84 https://github.com/steinbergmedia/vst3sdk.git
pip install ziglang
./build.sh
```

## Licence

[GPL-3.0](LICENSE), like FCompressor. If you share Knijp or a changed version, share the source under the same licence. Built with the Steinberg VST3 SDK (MIT, see `licences/` in the main folder). Not made or endorsed by Sean Funk, Steinberg or Native Instruments. VST is a trademark of Steinberg Media Technologies GmbH.
