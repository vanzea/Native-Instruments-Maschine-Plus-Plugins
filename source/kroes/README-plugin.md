# KROES for Linux (VST3, no editor)

The KROES synth as a VST3 instrument for Linux x86-64, without a UI. It has all 825 factory presets, and its 27 knobs come in pages of eight, the way the Maschine+ shows them. It's built like the Slagwerk plug-ins: vendor MrJeroen, glibc 2.17 or newer, and no libraries beyond the system's own (libc, libm, libpthread, libdl).

## Install

**Maschine+**: copy the whole `KROES.vst3` folder into `Native Instruments/VST` on the SD card. On the unit, go to Settings > ADVANCED, turn Custom VSTs on and press RESCAN. KROES then shows up as an instrument from MrJeroen.

**Linux desktop** (Bitwig, Reaper, Ardour and others): copy `KROES.vst3` to `~/.vst3/`, or to `/usr/lib/vst3/` for all users.

## The knobs

| Page | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
|---|---|---|---|---|---|---|---|---|
| 1 Sound | Category | Preset | Macro 1 | Macro 2 | Macro 3 | Macro 4 | Wheel | Volume |
| 2 Shape | Tune | Attack | Decay | Release | Cutoff | Resonance | Drive | Glide |
| 3 Effects | Echo | Echo time | Feedback | Space | Spring | Character | Width | Velocity |
| 4 MIDI | Pitch bend | Sustain | Pressure | - | - | - | - | - |

**Page 1**
- **Category** picks one of 12: Kick, Drums, Percussion, Kit, Bass, Lead, Keys, Pad, Strings, Choir, Bed, Effects.
- **Preset** picks a preset in that category, shown by name. The knob has 101 positions because the largest categories have 101 presets. In smaller categories, the last positions repeat the last preset.
- **Macro 1-4** are the preset's own macros, shown with their names (for example "Tone 40%"). They show "-" if the preset has no macro there. At 0 you hear the preset as made; at 100% the macro is fully in.
- **Wheel** is the mod wheel (MIDI CC1). It adds to the macro the preset gives the wheel.
- **Volume** runs from off to +12 dB. The default is 0 dB.

**Pages 2 and 3 are relative.** In the middle a knob shows "preset" ("0 st" for Tune) and leaves the preset as made. Turning left gives less, turning right gives more. Echo time is the exception: it's a list that starts at "preset".
- **Tune**: ±24 semitones. The Noise Plethora "program" sounds don't follow it, because their pitch comes from their X/Y settings.
- **Attack**: down to 1/16 of the preset's attack, or up to 16 times longer, plus up to 1.5 s of fade-in.
- **Decay**: every decay in the sound, from 1/8 to 8 times. A one-shot's length moves with it.
- **Release**: the release of the amp and modulation envelopes, from 1/8 to 8 times.
- **Cutoff**: ±5 octaves. A sound without a filter gets a clean low-pass when you turn left.
- **Resonance**: from none to almost self-oscillating.
- **Drive**: the voice's drive, if the preset has one, and the master's drive.
- **Glide**: portamento of up to 1 s. It only works on mono and drone sounds, between overlapping notes.
- **Echo, Space, Spring**: the sends to the echo and the two reverbs.
- **Echo time**: "preset", or a note value from 1/16 to 1/2 (with dotted and triplet values), synced to the host's tempo.
- **Feedback**: the echo's feedback. Fully right, it slowly runs away, dub style.
- **Character**: how much of the sound goes through the Dark Tech drive chain.
- **Width**: stereo width. Most presets are already fully wide, so this knob mostly narrows.
- **Velocity**: how much the level follows velocity.

A knob has no effect in a direction where the preset is already at the end. For example, turning Echo left on a preset without echo does nothing. When a knob reaches a parameter that a macro also drives, it moves the macro's range along with it, the same way the KROES panel does.

**Changing the preset keeps every knob where it is.** If Cutoff is at "-2.0 oct", the next preset is two octaves darker too. To hear a preset as made, put pages 2 and 3 back in the middle and the macros at 0.

**Page 4** is driven by MIDI and can't be automated:
- **Pitch bend**: the bend range is set per preset.
- **Sustain**: CC64.
- **Pressure**: channel aftertouch, which goes wherever the preset routes it (usually the filter).

## How it behaves

- **Notes**: notes on all MIDI channels, with velocity. CC1, pitch bend, CC64 and aftertouch arrive through the VST3 MIDI mapping. The tempo comes from the host.
- **Changing preset while playing**:
  - Notes that are still sounding ring on with their own sound. They now pass through the new preset's effects and output level, so a ringing tail can jump in level. For example, from "GDT-1 chord pad" to "GDT-1 dub stab m7", a held note drops about 20 dB. The KROES Mac plug-in does the same.
  - New notes wait until the new preset is ready, so the first note after a change already plays the new sound. That takes one audio block for most presets.
  - The first time you use a preset built on prints (chord pads, metal and haze beds, granular pads), it takes longer: here up to about 30 ms for chord prints and 235 ms for "Metal dense bed". After that it's cached.
  - A note never waits more than a quarter of a second. On the Maschine+'s slower CPU, the first note after the very first use of the heaviest presets may still play the previous sound.
- **Output safety**: below -1 dBFS the output is untouched. Above that, a soft knee keeps it from ever passing 0 dBFS. No factory preset reaches it as made: the loudest peaks at -1.8 dBFS. Extreme knob settings can reach it, especially on quiet presets that have a big output trim.
- **Latency**: 6 ms, reported to the host. It comes from the master limiter's look-ahead, the same as in KROES.
- **Saved state**: every knob plus the preset's file name. The file name wins over the knob positions, so a project keeps its sound even if a later library orders the presets differently.

## What was tested (on a 2.3 GHz Xeon, in a cloud workspace)

- **Steinberg's VST3 validator**: 47 tests passed, 0 failed.
- **A test host** that loads the plug-in the way a DAW does (`host/kroes_host.cpp`):
  - **All 825 presets** were played through the plug-in and compared with the KROES engine played directly. All are bit-identical, none are silent, and none go over 0 dBFS.
  - **Macros**: on every 4th preset, 842 macro settings match the engine exactly. 805 of them change the sound audibly; the rest act on things the test phrase doesn't reach, such as Glide without legato or Length on long sounds. Two factory presets have a Drive macro that does nothing ("Copy generations worn", "Bit burst"). That's in the library, not the port.
  - **Pages 2 and 3**: every knob at both ends, on one preset per category, matches the engine with the same change and stays under 0 dBFS. Glide was checked on a legato line.
  - **Extremes**: every preset with all knobs at 0, all at 1, and twice at random. That's 3,300 renders: none went over 0 dBFS or produced anything that isn't a number.
  - **Block sizes** from 1 to 4096 frames: identical, or within -144 dB.
  - **Sample rates** of 44.1, 48 and 96 kHz: identical to the engine.
  - **Saving and restoring** in a new instance plays identically.
  - **Four instances** in parallel threads play identically to one alone.
  - **Load, play, unload** 25 times, then a clean exit.
  - **Real time**, paced like a live host: preset changes during held notes, notes in the same block as a preset change, and knobs turned while a chord plays.
- **CPU** with a 4-note chord on every preset: 2.9% of one core on average and 2.5% median. The heaviest is "Major 9 chord pad" at 16%, because Chord mode plays 5 voices per key. `test-results.txt` has every number.

## Caveats

- **Not tried on the Maschine+ yet**, or in a real DAW. It has only been through the validator and the test host. So far, only an early Slagwerk build is known to load on the unit.
- **CPU on the Maschine+ is a guess.** Its Atom is roughly 4 to 5 times slower per core than the machine these numbers come from. That puts an average preset at roughly 10-15% of a core, and the heaviest chord pads at 60-80%.
- **I couldn't listen to it here.** The output is bit-identical to the KROES engine, which was compared with the original sounds earlier.

## Building it yourself

Requires `python3` and `pip install ziglang`. zig is the cross compiler: it builds for glibc 2.17 and links its C++ library in statically. The VST3 SDK goes in `./vst3sdk`:

```
git clone --depth 1 --branch v3.8.1_build_84 https://github.com/steinbergmedia/vst3sdk.git
cd vst3sdk && git submodule update --init --depth 1 base pluginterfaces public.sdk cmake && cd ..
./build.sh                 # out/KROES.vst3
host/build_host.sh         # out/kroes_host, the test host
out/kroes_host info out/KROES.vst3 resources/library.json
out/kroes_host presets out/KROES.vst3 resources/library.json
```

The other test commands are listed at the top of `host/kroes_host.cpp`: macros, tweaks, safety, state, live, blocks, rates, threads, cpu, unload and render (to a WAV file).

Files:
- `src/kroes_vst3.cpp`: the plug-in.
- `src/kroes_layout.h`: the knobs and what they do.
- `engine/`: the KROES engine, unchanged.
- `resources/library.json`: the factory presets, built into the plug-in.
