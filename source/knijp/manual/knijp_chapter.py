"""The Knijp chapter of the MrJeroen manual. The ranges per type and the presets come from controls.json, which
tools/list_controls prints from the engine itself. Used by source/manual/make_manual.py.
Copyright (C) 2026 Jeroen van Zutphen. Licence: GPL-3.0."""
import json, os
from reportlab.lib.units import mm
from reportlab.platypus import Spacer, PageBreak, CondPageBreak


def chapter(P, bullets, table, params):
    """P, bullets, table and params are the layout helpers of the main manual."""
    def link(url, text): return '<a href="%s" color="#b4541a">%s</a>' % (url, text)
    def x(s): return s.replace('&', '&amp;').replace('<', '&lt;').replace('>', '&gt;')
    T = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'controls.json'), encoding='utf8'))
    story = [P('Knijp (Dutch for \u201csqueeze\u201d) makes loud parts softer, so a sound becomes more even, denser or punchier. It contains fourteen classic kinds of compressor and limiter, from a clean digital one to FET, optical, tube and diode-bridge circuits, all with the same knobs. There are %d presets.' % sum(len(t['p']) for t in T))]
    story += [P('Quick start', 'h2')] + bullets([
        'Choose a <b>Preset</b>, or choose a <b>Type</b> and set the knobs yourself.',
        'Turn <b>Threshold</b> until <b>Reduction</b> (last knob of page 4) shows about 3 to 6 dB on the loud parts. On types with an INPUT or PEAK RED. dial, right means more compression; on the others, lower is more.',
        'Bring the level back with <b>Makeup</b>, and use <b>Mix</b> to blend in the original sound.',
        'For <b>Brickwall</b>, first set <b>Look Max</b> on page 4 to 5 ms. While it is Off the limiter can\u2019t look ahead.'])
    story += [P('How the knobs work', 'h2')] + bullets([
        '<b>A knob covers the range of the chosen type.</b> Attack runs from 20 to 800 \u00b5s on FET 76, and has six fixed positions on Bus G.',
        '<b>Changing the type keeps your settings.</b> The knobs move to the nearest values the new type has. Go back, and the old values return, unless you turned those knobs in the meantime.',
        '<b>Not every type has every knob.</b> A value in brackets, such as (PEAK), is fixed by the circuit; "-" means the type doesn\u2019t have it. Turning such a knob does nothing.',
        '<b>Some dials keep the numbers of the original hardware</b>, such as INPUT 0 to 48.'])
    story += [CondPageBreak(60 * mm), P('The knobs', 'h2'), P('The values under Default belong to the type Clean.')]
    story += params('Page 1: compressor', [
        ['Preset', 'Init', 'Sets the type and all its controls, not Output, Ext Key, SC Listen, Delta or the setup knobs. To get a preset back after changing it, choose another one and return.'],
        ['Type', 'CLEAN', 'The kind of compressor. Each one is described after the knobs.'], ['Threshold', '-18.0 dB', 'The level above which it starts to work. On some types this is the INPUT or PEAK RED. dial.'],
        ['Ratio', '4.0:1', 'How strongly. At 4:1, a sound 4 dB over the threshold comes out 1 dB over it.'], ['Attack', '10 ms', 'How fast it reacts. Slower lets the hit of a drum through.'],
        ['Release', '200 ms', 'How fast it lets go.'], ['Makeup', '0.0 dB', 'Makes up for the lost level. On Brickwall this is the ceiling.'],
        ['Mix', '100 %', 'Compressed against original sound. On Clean it goes on to 200 %, which exaggerates the effect.']])
    story += params('Page 2: shape and colour', [
        ['Knee', '6.0 dB', 'How gradually it starts around the threshold.'], ['Range', 'OFF', 'The most it may reduce the level. OFF: no limit.'],
        ['Mode', 'MANUAL', 'A switch that differs per type, such as automatic release.'], ['Hold', '0 ms', 'Waits this long before it lets go.'],
        ['Voice', 'OFF', 'The sound colour of the circuit.'], ['Drive', '-', 'Pushes that colour harder. On Clean it appears once Voice is on.'],
        ['AutoGain', 'OFF', 'Sets the makeup level by itself.'], ['Output', '+0.0 dB', 'Final level, after Mix. Works on every type.']])
    story += params('Page 3: what it listens to', [
        ['Detector', 'PEAK', 'Reacts to peaks, to the average level (RMS), or both.'], ['SC HighPass', 'OFF', 'Ignores low frequencies, so a kick or bass doesn\u2019t make everything duck. You don\u2019t hear the filter itself.'],
        ['SC Tilt', '0.0 dB/oct', 'Makes it more sensitive to high or to low sounds.'], ['Ext Key', 'Off', 'On: another sound, on the side chain input, controls the compression. For ducking a bass under a kick.'],
        ['SC Listen', 'Off', 'On: hear what the detector hears. Switch it off again afterwards.'], ['Link', '100 %', 'How much left and right are treated alike.'],
        ['Stereo', 'STEREO', 'Compress left/right, or middle and sides.'], ['Delta', 'Off', 'On: hear only what is taken away.']])
    story += params('Page 4: second limiter and setup', [
        ['Lim Thresh', '-', 'Only on Diode 609 and Diode 54: the level of their built-in limiter.'], ['Lim Attack', '-', 'Its attack.'], ['Lim Release', '-', 'Its release.'],
        ['Lookahead', '(0 ms)', 'Lets it react before the sound arrives. Only on Clean and Brickwall, and only up to Look Max.'],
        ['Look Max', 'Off', 'Room for Lookahead: Off, 5 or 20 ms. The sound is delayed by this much on every type, so keep it Off if you don\u2019t need it.'],
        ['Quality', 'Std', '<b>Eco</b>: lightest, no delay. <b>Std</b>: less aliasing, 0.1 ms. <b>HQ</b>: least aliasing, 1.3 ms (at 48 kHz).'],
        ['Bypass', 'Off', 'On: the unchanged sound, with the same delay.'], ['Reduction', '0.0 dB', 'A meter, not a knob: how many dB are being taken off.']])
    story += [P('Changing Look Max or Quality while playing can give a short click.', 'note')]
    about = {
     'CLEAN': 'A transparent digital compressor with the widest ranges. Voice adds a tube, diode or bright colour if you want one.',
     'BUS G': 'A VCA bus compressor with a few fixed positions. The usual choice for holding a drum group or a mix together.',
     'FET 76': 'A very fast FET limiter. INPUT drives the sound into a fixed threshold. Good for vocals, bass and snares; ALL BUTTONS for crushed drums. Mode switches the compression off and leaves the colour.',
     'OPTO 2A': 'A tube leveller with a light cell, slow and smooth. Attack and release follow the music. PEAK RED. sets the amount, GAIN the level. For vocals and bass.',
     'MU 67': 'A tube limiter whose ratio rises with level. TIME chooses attack and release together. For groups and masters.',
     'DIODE 609': 'A diode-bridge compressor with a second limiter behind it. Thick and forward, for drums and mixes.',
     'BUS 25': 'A punchy VCA bus compressor. SC Tilt is its THRUST switch: less reaction to bass. Voice chooses the new or the old way of detecting. With Mode on VARIABLE, Release turns freely.',
     'BRICKWALL': 'A limiter that stops peaks at a ceiling. Threshold sets how loud, Makeup is the ceiling. Set Look Max to 5 ms first.',
     'OCTO': 'A fast VCA compressor with two kinds of distortion, from 1:1 up to NUKE. INPUT for the amount, OUTPUT for the level.',
     'CONSOLE E': 'The compressor of a mixing desk channel, clean and quick. Makeup is automatic; the knob is a correction on it.',
     'OPTO 3A': 'The transistor sister of Opto 2A: quicker. SC Tilt is HF SENS: more sensitive to high sounds.',
     'DIODE 54': 'An older diode-bridge compressor with limiter and a fast attack. Heavy and dark, for drums and bass.',
     'MU MASTERING': 'A slow tube compressor and limiter for a whole mix. INPUT drives it.',
     'OPTO TUBE 1B': 'A tube compressor with a light cell, but with attack and release you can set. Mode chooses manual, fixed, or a mix of both.'}
    story += [PageBreak(), P('Knijp: the fourteen types', 'h1'), P('Which knobs each type has, with the start value of the type in bold', 'tag')]
    for t in T:
        rows = [[x(c['knob']) + (' (%s)' % x(c['label']) if c['label'] and c['label'] != 'SC TILT' else ''), '<b>%s</b>' % x(c['def']), x(c['text']) + (' *' if c['var'] and c['kind'] == 'live' else '')] for c in t['c'] if c['kind'] == 'live']
        fixed = ', '.join('%s %s' % (x(c['knob']), x((c['text'][1:-1] if c['text'].startswith('(') else c['text']).lstrip('= '))) for c in t['c'] if c['kind'] == 'fixed')
        story += [CondPageBreak(75 * mm), P(t['type'].title().replace('Fet', 'FET').replace('1B', '1B'), 'h2'), P(about[t['type']]), table(['Knob', 'Start', 'Range or positions'], rows, [0.27, 0.23, 0.50])]
        story += [Spacer(1, 2 * mm)] + ([P('Fixed by the circuit: %s.' % fixed, 'note')] if fixed else [])
    story += [P('* Depends on another knob: Drive on Voice, and release or attack on Mode or Ratio.', 'note')]
    story += [PageBreak(), P('Knijp: the presets', 'h1'), P('In the order of the Preset knob', 'tag'), table(['Preset', 'Type', 'For', 'Description'], [[x(p[0]), t['type'].title().replace('Fet', 'FET'), p[1], x(p[2])] for t in T for p in t['p']], [0.21, 0.15, 0.12, 0.52])]
    story += [P('Names and descriptions are FCompressor\u2019s own.', 'note'), CondPageBreak(60 * mm), P('Differences from FCompressor', 'h2')] + bullets([
        '<b>The processor.</b> FCompressor needs instructions (AVX2 and FMA) that the Maschine+ doesn\u2019t have. Knijp rounds one kind of calculation in two steps instead of one. In 216 tests, all presets and 140 random settings, the difference stayed at least 96 dB below the peak level of the sound.',
        '<b>The window.</b> There is none: no curves, preset browser, undo or A/B. The knobs follow the range of the type instead.',
        '<b>Processor load.</b> On the computer used for testing: 0.3 to 1.7 % of one core, depending on type and Quality. The Maschine+ is several times slower. Try Eco if a project gets full.'])
    story += [P('Licence of Knijp', 'h2'), P('Knijp is a version of <b>FCompressor</b> by Sean Funk (' + link('https://github.com/Snipet/FCompressor', 'github.com/Snipet/FCompressor') + '). Like FCompressor it falls under the GNU General Public License, version 3, and so does this chapter. You may use, change and share it, also commercially, but when you share it you must share the source code too, under the same licence. There is no warranty. The source is in the folder "source/knijp".'),
        P('Knijp is not made or endorsed by Sean Funk. The names of the types describe kinds of circuits; they are not affiliated with any manufacturer.')]
    return story
