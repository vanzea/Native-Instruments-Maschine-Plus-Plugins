#!/usr/bin/env python3
"""Builds the manual PDF for the MrJeroen plug-ins (reportlab)."""
from reportlab.lib.pagesizes import A4
from reportlab.lib.units import mm
from reportlab.lib import colors
from reportlab.lib.styles import ParagraphStyle
from reportlab.lib.enums import TA_LEFT
from reportlab.platypus import BaseDocTemplate, PageTemplate, Frame, Paragraph, Spacer, Table, TableStyle, PageBreak, KeepTogether, CondPageBreak
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont

# The Knijp chapter: next to this folder in the package, or in the workspace
import re
import os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, '../knijp/manual'), os.path.join(HERE, '../dist/source/knijp/manual')]
sys.dont_write_bytecode = True
import knijp_chapter

F = '/usr/share/fonts/truetype/dejavu/'
pdfmetrics.registerFont(TTFont('Body', F + 'DejaVuSans.ttf'))
pdfmetrics.registerFont(TTFont('Body-Bold', F + 'DejaVuSans-Bold.ttf'))
pdfmetrics.registerFont(TTFont('Body-Italic', F + 'DejaVuSans-Oblique.ttf'))
pdfmetrics.registerFont(TTFont('Mono', F + 'DejaVuSansMono.ttf'))
pdfmetrics.registerFont(TTFont('Head', F + 'DejaVuSansCondensed-Bold.ttf'))
pdfmetrics.registerFontFamily('Body', normal='Body', bold='Body-Bold', italic='Body-Italic', boldItalic='Body-Bold')

INK = colors.HexColor('#1b1f24'); DIM = colors.HexColor('#5b6570'); LINE = colors.HexColor('#c9cfd6')
ACC = colors.HexColor('#b4541a'); BAND = colors.HexColor('#f3f1ec'); HEADBG = colors.HexColor('#23282e')

st = {
 'title': ParagraphStyle('title', fontName='Head', fontSize=30, leading=34, textColor=INK, spaceAfter=4),
 'sub':   ParagraphStyle('sub', fontName='Body', fontSize=11, leading=15, textColor=DIM, spaceAfter=10),
 'h1':    ParagraphStyle('h1', fontName='Head', fontSize=20, leading=24, textColor=INK, spaceBefore=4, spaceAfter=2),
 'tag':   ParagraphStyle('tag', fontName='Body', fontSize=9.5, leading=13, textColor=ACC, spaceAfter=6),
 'h2':    ParagraphStyle('h2', fontName='Head', fontSize=12.5, leading=16, textColor=INK, spaceBefore=10, spaceAfter=4),
 'p':     ParagraphStyle('p', fontName='Body', fontSize=9.2, leading=13.2, textColor=INK, spaceAfter=5, alignment=TA_LEFT),
 'li':    ParagraphStyle('li', fontName='Body', fontSize=9.2, leading=13.2, textColor=INK, leftIndent=11, bulletIndent=1, spaceAfter=2.5),
 'cell':  ParagraphStyle('cell', fontName='Body', fontSize=8.6, leading=11.6, textColor=INK),
 'cellb': ParagraphStyle('cellb', fontName='Body-Bold', fontSize=8.6, leading=11.6, textColor=INK),
 'cellh': ParagraphStyle('cellh', fontName='Body-Bold', fontSize=8.2, leading=11, textColor=colors.white),
 'note':  ParagraphStyle('note', fontName='Body-Italic', fontSize=8.6, leading=12, textColor=DIM, spaceAfter=5),
}
W = A4[0] - 36 * mm   # usable width

def P(t, s='p'): return Paragraph(t, st[s])
def bullets(items): return [Paragraph(t, st['li'], bulletText='\u2022') for t in items]

def table(head, rows, widths, bold_first=True):
    data = [[Paragraph(h, st['cellh']) for h in head]]
    for r in rows:
        data.append([Paragraph(str(c), st['cellb'] if (i == 0 and bold_first) else st['cell']) for i, c in enumerate(r)])
    t = Table(data, colWidths=[w * W for w in widths], repeatRows=1)
    style = [('BACKGROUND', (0, 0), (-1, 0), HEADBG), ('VALIGN', (0, 0), (-1, -1), 'TOP'),
             ('TOPPADDING', (0, 0), (-1, -1), 3.2), ('BOTTOMPADDING', (0, 0), (-1, -1), 3.6),
             ('LEFTPADDING', (0, 0), (-1, -1), 5), ('RIGHTPADDING', (0, 0), (-1, -1), 5),
             ('LINEBELOW', (0, 1), (-1, -1), 0.4, LINE)]
    for i in range(2, len(data), 2): style.append(('BACKGROUND', (0, i), (-1, i), BAND))
    t.setStyle(TableStyle(style))
    return t

# MIDI controllers: the first CC of each of the ten groups, and the two plug-ins whose last two groups are other pages
CC_FIRST = [12, 20, 40, 48, 56, 70, 78, 86, 102, 110]
CC_LAST = {'Kelder - Dub Drums': (16, 17), 'Dreun - Kick': (12, 13)}
CC_NONE = ('Knijp - Compressor', 'GerommelFX - Rumble')
current = ''                     # the plug-in whose chapter is being written
def cc_of(title):
    """' CC 12-19' for a heading that starts with 'Page 1', or nothing if that page has no controllers."""
    m = re.match(r'Page (\d+)\b', title)
    if not m or current in CC_NONE or not current: return ''
    page = int(m.group(1)); pages = list(range(1, 9)) + list(CC_LAST.get(current, (9, 10)))
    if page not in pages or (current == 'KROES - Synth' and page > 3): return ''
    a = CC_FIRST[pages.index(page)]
    return ' <font size="8.5" color="#8a8378">&nbsp;CC %d\u2013%d</font>' % (a, a + 7)

def params(title, rows):
    """A parameter page: Knob | Default | What it does."""
    return [CondPageBreak(38 * mm), P(title + cc_of(title), 'h2'), table(['Knob', 'Default', 'What it does'], rows, [0.15, 0.13, 0.72])]

def plugin(name, version, kind, tagline):
    global current; current = name
    return [PageBreak(), P(name, 'h1'), P('%s &nbsp;\u00b7&nbsp; version %s &nbsp;\u00b7&nbsp; %s' % (kind, version, tagline), 'tag')]

story = []
# ------------------------------------------------------------------ front page
story += [Spacer(1, 0 * mm), P('MrJeroen plug-ins', 'title'),
          P('Manual for Slagwerk, Lood, Storing, Vettigheid, Kelder, Veldwerk, Huiver, Dreun, Gerommel, Diep, Rondzing, Gloed, Zwaar, KROES, Knijp and GerommelFX &nbsp;\u00b7&nbsp; VST3 plug-ins for the Native Instruments Maschine+ &nbsp;\u00b7&nbsp; 1 January 2027', 'sub')]
story += [P('By <b>Jeroen van Zutphen</b> &nbsp;\u00b7&nbsp; <a href="https://www.jeroenvanzutphen.nl" color="#b4541a">www.jeroenvanzutphen.nl</a>'),
          P('Fourteen instruments and two effects, without a window of their own: everything is done with the knobs under the Maschine+ displays, eight per page. '
            'Four of them generate their own drum patterns and sounds and keep changing them while they play. Kelder plays house and dub techno grooves that you set up yourself. Veldwerk generates ambience that sounds like a field recording. Huiver makes drones from feedback. Gloed plays dub chords, from its own pattern or from your notes. Dreun makes kick drums, Gerommel a techno kick with its rumble, and Diep, Rondzing, Zwaar and KROES are synthesizers; you play these last six with notes. The effects are Knijp, a compressor, and GerommelFX, a rumble for any kick.')]
story += [table(['Plug-in', 'Version', 'What it is', 'Needs notes?'], [
    ['Slagwerk - Drums', '2.3.0', 'Evolving drum generator with classic synthesized drum-machine voices', 'No'],
    ['Lood - Sub Drums', '2.2.0', 'Evolving generator for low, heavy, distorted grooves built around sub bass', 'No'],
    ['Storing - Glitch', '1.1.0', 'Evolving generator for glitch percussion: ticks, crackle, CD skips, cable hum', 'No'],
    ['Vettigheid - Breakbeat', '1.3.0', 'Half-time broken-beat groove generator, a port of the Vettigheid browser page', 'No'],
    ['Kelder - Dub Drums', '1.3.0', 'Drum machine for minimal, dub-flavoured tech house: 808 sounds, Euclidean sequencers, tape echo', 'No'],
    ['Veldwerk - Ambience', '2.1.0', 'Synthetic stereo field recordings: forest, rain, pond, beach, polder, city', 'No'],
    ['Huiver - Drone', '1.1.0', 'Feedback drone synthesizer, a port of the open-source Audrey II', 'No, but it can'],
    ['Dreun - Kick', '1.1.0', 'Kick drum synthesizer, a port of the Open Kick Groove browser page', 'Yes *'],
    ['Gerommel - Rumble', '1.1.0', 'Techno rumble kick: a kick drum and the rolling low end it leaves behind', 'Yes *'],
    ['Diep - 808 Bass', '1.1.0', 'Monophonic bass after the 808 kick: from pure sine to raw, without losing the lows', 'Yes'],
    ['Rondzing - Feedback', '1.1.0', 'Struck, scraped, bowed wood and springs with feedback, a port of the Rondzing browser page', 'Yes'],
    ['Gloed - Dub Chords', '1.3.0', 'Dub chords with their own pattern, into tape echo, plate and wash', 'No, but it can'],
    ['Zwaar - Bass', '1.4.0', 'Monophonic bass synthesizer with one sound: fat, heavy, overdriven', 'Yes'],
    ['KROES - Synth', '1.3.0', 'Synthesizer with 825 factory presets in 12 categories, from kicks to pads and beds', 'Yes'],
    ['Knijp - Compressor', '1.0.2', 'Effect: compressor and limiter with fourteen types, a port of FCompressor', 'Effect'],
    ['GerommelFX - Rumble', '1.0.2', 'Effect: makes a techno rumble from a kick that is already there', 'Effect'],
], [0.16, 0.10, 0.60, 0.14]), Spacer(1, 4), P('* Or let it play a kick on every beat by itself: Groove in Dreun, Kick Seq in Gerommel.', 'note')]

story += [CondPageBreak(40 * mm), P('Install on the Maschine+', 'h2')]
story += bullets([
    'Copy the folders <b>Slagwerk.vst3</b>, <b>Lood.vst3</b>, <b>Storing.vst3</b>, <b>Vettigheid.vst3</b>, <b>Kelder.vst3</b>, <b>Veldwerk.vst3</b>, <b>Huiver.vst3</b>, <b>Dreun.vst3</b>, <b>Gerommel.vst3</b>, <b>Diep.vst3</b>, <b>Rondzing.vst3</b>, <b>Gloed.vst3</b>, <b>Zwaar.vst3</b>, <b>KROES.vst3</b>, <b>Knijp.vst3</b> and <b>GerommelFX.vst3</b> to <b>Native Instruments/VST</b> on the SD card. Copy each whole folder, and replace older copies.',
    'On the unit: <b>Settings &gt; ADVANCED</b>, switch <b>Custom VSTs</b> on and press <b>RESCAN</b>.',
    'Load an instrument in the <b>first slot of a sound</b>: TYPE Instrument, FORMAT VST3, VENDOR MrJeroen. If the vendor is not listed after a rescan, restart the unit once.',
    'Knijp and GerommelFX are effects: load them in a slot <b>after</b> the instrument, or on a group or the master, with TYPE Effect.',
    'The four generators, Kelder and Gloed need no notes: press <b>Play</b> and they follow Maschine\u2019s tempo and transport. Veldwerk and Huiver run on their own as soon as they are loaded. Dreun, Gerommel, Diep, Rondzing, Zwaar and KROES are played from the pads, keyboard mode or a pattern.',
])
story += [CondPageBreak(40 * mm), P('Things that are the same everywhere', 'h2')]
story += bullets([
    '<b>Names.</b> Maschine lists each plug-in under its full name, such as Dreun - Kick. This manual mostly uses the first word, and so do the folder names on the card. The part after the hyphen was added on 1 January 2027; nothing in the sound changed.',
    '<b>Knob pages.</b> Maschine shows eight knobs per page. The tables in this manual follow those pages. A knob labelled "-" is unused.',
    '<b>Values.</b> Most knobs run from 0 to 100 %. "Default" in the tables is the value after loading.',
    '<b>Clock</b> (generators). <b>Host</b> follows Maschine\u2019s transport. <b>Free</b> runs on its own at Maschine\u2019s tempo, also while the transport is stopped.',
    '<b>Seed</b> (generators). Each seed is a different starting pattern; the same seed always starts the same way.',
    '<b>Bars are counted by the plug-in.</b> Maschine loops short patterns, so the generators count their own bars. Phrases, fills and evolution continue even when Maschine loops one bar.',
    '<b>Playing drums by hand.</b> MIDI notes from 36 upward trigger a generator\u2019s voices one by one, in the order of its levels page.',
    '<b>No kick.</b> The generators assume the kick drum comes from another sound, such as Dreun or Gerommel. Slagwerk has one, with its level at 0 by default.',
    '<b>Saved projects.</b> Settings are saved with the Maschine project. After some updates a plug-in opens with default knobs once; this is noted per plug-in.',
])
story += [P('Status: every plug-in passes Steinberg\u2019s VST3 validator and a test host on a computer. All sixteen have been verified on the Maschine+ itself, before the MIDI controllers were added (Kelder in version 1.1). Of the controllers, only the wheel has been tried there, with Rondzing.', 'note')]

# ------------------------------------------------------------------ MIDI controllers
story += [CondPageBreak(110 * mm), P('Knobs by MIDI', 'h2')]
story += [P('The knobs of the fourteen instruments can be moved by MIDI controllers (CC), on any channel that reaches the sound. The place of a knob decides its number, so the list is the same for every instrument. The headings in this manual give the numbers per page.')]
story += [table(['Page'] + ['Knob %d' % k for k in range(1, 9)], [[str(i + 1) if i < 8 else '%d *' % (i + 1)] + [str(a + k) for k in range(8)] for i, a in enumerate(CC_FIRST)], [.12] + [.11] * 8), Spacer(1, 4)]
story += [P('* Kelder and Dreun have more pages. There CC 102 to 109 is page 16 of Kelder (echo) and page 12 of Dreun (EQ), and 110 to 117 is page 17 of Kelder (filter and bus) and page 13 of Dreun (filter and drive). Their other pages from 9 on have no CC.', 'note')]
story += bullets([
    '<b>A controller runs over the whole range of its knob.</b> 0 is fully left, 127 fully right. Knobs with a list, such as Groove or Preset, step through it.',
    '<b>Values jump.</b> A knob takes over the position of the controller as soon as that moves.',
    '<b>Keyboard controls.</b> In Rondzing and KROES the modulation wheel (CC 1), the sustain pedal (CC 64) and pitch bend work too, and in KROES also aftertouch.',
    '<b>Without CC:</b> unused knobs, page 4 of KROES, and the effects Knijp and GerommelFX.',
    '<b>Check your controller.</b> If it already sends some of these numbers to a sound with one of these plug-ins, it now moves knobs there.',
])

# ------------------------------------------------------------------ shared macros
story += [PageBreak(), P('The shared macros', 'h1'), P('Page 1 of Slagwerk, Lood and Storing', 'tag')]
story += [P('These three generators share one pattern engine and the same first knob page. The macros do not edit steps; they set how likely a hit is for every voice and step, and how the pattern rewrites itself.')]
story += [table(['Knob', 'What it does'], [
    ['Density', 'How many hits. For the evenly spaced top voices it sets the number of hits per bar directly.'],
    ['Complex', 'Syncopation, ghost notes and extra voices. Higher values also let top voices loop over 3, 5, 6, 7, 10 or 12 steps against the 16-step bar, and add accent cycles. Below 30 only regular hit counts (1, 2, 4, 8, 16) are used. In Lood it also sets how far the bass leaves the root note.'],
    ['Evolve', 'How fast the pattern rewrites itself. 0 = frozen. 35 = about every other 4-bar phrase changes. 70 and up = every phrase changes. Above 75 changes also happen in the middle of a phrase.'],
    ['Chaos', 'Randomness per hit that is not remembered: dropped notes, soft ghost notes, looser timing, velocity variation, and (with Complex) ratchets. The number of deviations per bar is capped, so most bars play as written.'],
    ['Fill', 'Fills at the end of every 4 bars, longer every 8. Above 15 a new phrase is marked (open hat, boom or cable plug, depending on the plug-in).'],
    ['Swing', 'Delays every second 16th note, by up to a third of a step.'],
    ['Balance', 'Tilts the pattern between two halves of the kit. Slagwerk: low drums to top percussion. Lood: drums to bass. Storing: small clicks to big events.'],
    ['Style', 'The basic pattern family. Slagwerk: Four, Broken, Half, Minimal. Lood: Half, Broken, Lurch, Sparse. Storing: Grid, Broken, Sparse, Swarm.'],
], [0.15, 0.85])]
story += [P('How the patterns are made', 'h2')]
story += [P('One bar is the motif (A). A second bar (B) is A with a few changes in its second half. A phrase plays A, A\u2019, A, B, where A\u2019 borrows the last beat of B. '
            'Nothing else changes inside a phrase. Evolution happens at the phrase boundaries, one small operation at a time: a hit moves, a voice gains or loses a hit, a rhythm rotates, a voice shifts a 16th early or late for a phrase and comes back.')]
story += bullets([
    '<b>Even spacing.</b> Top voices are Euclidean rhythms: their hits are spread as evenly as the count allows.',
    '<b>Medium syncopation.</b> Changes to the main voices are kept only if they move the bar\u2019s syncopation toward a target that rises with Complex.',
    '<b>Interlock.</b> Each top voice is placed where the style wants it and away from steps other top voices use.',
    '<b>Slow tides.</b> Every voice swells and recedes over many bars at its own rate, more so with Evolve.',
    '<b>Moving a knob adapts the pattern.</b> Density, Complex and Balance change the running pattern gradually. Seed and Style build a new one.',
])

# ------------------------------------------------------------------ Slagwerk
story += plugin('Slagwerk - Drums', '2.3.0', 'Drum generator', 'classic synthesized drum-machine voices')
story += [P('Six voices in the tradition of the analogue drum machines, each built from oscillators, noise, filters and envelopes. There is no snare and no pitched percussion: the clap carries the backbeat, and fills are clicks building into a clap roll.')]
story += [table(['Voice', 'Sound', 'MIDI note'], [
    ['Kick', 'Pitch-swept sine with a short click. Level 0 by default.', '36'],
    ['Hat', 'Closed hi-hat: a bank of six square waves through a high-pass, short.', '37'],
    ['OpenHat', 'The same source with a long decay. A closed hat cuts it off.', '38'],
    ['Clap', 'Band-passed noise shaped as several hands, with a tail.', '39'],
    ['Click', 'A very short sine tick in four slightly different tunings.', '40'],
    ['Shaker', 'Band-passed noise with a soft attack.', '41'],
], [0.15, 0.71, 0.14])]
story += params('Page 1: macros', [
    ['Density', '50 %', 'See "The shared macros".'], ['Complex', '40 %', 'See "The shared macros".'], ['Evolve', '35 %', 'See "The shared macros".'],
    ['Chaos', '15 %', 'See "The shared macros".'], ['Fill', '40 %', 'Fills are clicks building into a clap roll. A new phrase starts with an open hat.'],
    ['Swing', '0 %', 'See "The shared macros".'], ['Balance', '50 %', 'Low drums (kick, clap) to top percussion (hats, click, shaker).'],
    ['Style', 'Four', '<b>Four</b>: four-on-the-floor, clap on 2 and 4, off-beat hats. <b>Broken</b>: broken kick, straight 8th hats. <b>Half</b>: half-time, clap on beat 3. <b>Minimal</b>: sparse, led by the click.'],
])
story += params('Page 2: character', [
    ['Accent', '60 %', 'Dynamic contrast: how far loud and soft hits are apart.'],
    ['Tone', '50 %', 'Brightness and tuning of all voices together.'],
    ['Decay', '50 %', 'Length of all voices together.'],
    ['Drive', '20 %', 'Saturation on the whole kit. The peak level stays the same.'],
    ['Volume', '70 %', 'Output level.'],
    ['Seed', '1', '1 to 64, a different starting pattern each.'],
    ['Clock', 'Host', 'Host or Free.'],
    ['-', '', 'Unused.'],
])
story += params('Page 3: levels', [
    ['Kick', '0 %', 'Level of the kick. Turn it up if you want Slagwerk\u2019s own kick.'],
    ['Hat', '60 %', 'Level of the closed hat.'], ['OpenHat', '55 %', 'Level of the open hat.'], ['Clap', '60 %', 'Level of the clap.'],
    ['Click', '50 %', 'Level of the click.'], ['Shaker', '45 %', 'Level of the shaker.'],
])
story += [P('A project saved with Slagwerk before 2.2.0 opens with default knobs, because voices were removed.', 'note')]

# ------------------------------------------------------------------ Lood
story += plugin('Lood - Sub Drums', '2.2.0', 'Groove generator', 'low, heavy, distorted, built around sub bass')
story += [P('Eight voices for slow, heavy music; it works best between about 65 and 95 BPM. It has no kick. The Sine tone is kept completely clean; everything else goes through the distortion. '
            'While the Sine tone sounds it pushes Sub and Growl down, so the basses do not fight.')]
story += [table(['Voice', 'Sound', 'MIDI note'], [
    ['Sine', 'A clean sine sub-tone that holds exactly one beat. Its pitch is set with SineHz. It never restarts inside its beat.', '36'],
    ['Snare', 'Gritty snare with sample-and-hold crunch.', '37'],
    ['Sub', 'Sine bass that plays a groove in the key of Root, with glide.', '38'],
    ['Growl', 'Two detuned saws and a sub square through a filter and a hard waveshaper.', '39'],
    ['Hat', 'Dark, sparse hat.', '40'],
    ['Clank', 'Metallic FM hit.', '41'],
    ['Boom', 'Pitched-down impact, mostly at the start of a phrase.', '42'],
    ['Swell', 'Noise that rises into the backbeat, then is cut.', '43'],
], [0.15, 0.71, 0.14])]
story += params('Page 1: macros', [
    ['Density', '50 %', 'See "The shared macros". Sparse patterns get longer bass notes.'], ['Complex', '50 %', 'Also sets how far the bass leaves the root note.'],
    ['Evolve', '35 %', 'See "The shared macros".'], ['Chaos', '15 %', 'The two sub voices keep tight timing.'],
    ['Fill', '40 %', 'Fills are snare or clank hits. A new phrase starts with a boom.'], ['Swing', '0 %', 'See "The shared macros".'],
    ['Balance', '70 %', 'Drums to bass. Lower values give fewer bass notes, not thinner ones.'],
    ['Style', 'Half', '<b>Half</b>: snare on beat 3. <b>Broken</b>: snare on 2 and 4. <b>Lurch</b>: snare on beat 4, lopsided. <b>Sparse</b>: few events, sine tone only every other bar.'],
])
story += params('Page 2: character', [
    ['Drive', '55 %', 'Distortion on every voice except the Sine tone, and on the mix.'],
    ['Tone', '35 %', 'Dark to bright.'],
    ['Decay', '55 %', 'Length of the voices.'],
    ['Space', '35 %', 'Dark reverb on snare, clank, hat and swell.'],
    ['Glide', '30 %', 'Portamento of Sub and Growl, from 3 ms to about 220 ms.'],
    ['Root', 'D', 'Key of the Sub and Growl groove, C to B.'],
    ['SineHz', '41.2 Hz', 'Pitch of the Sine tone, 25 to 110 Hz. 41.2 Hz is a low E.'],
    ['Clock', 'Host', 'Host or Free.'],
])
story += params('Page 3: levels', [
    ['Sine', '90 %', 'Level of the clean sine tone.'], ['Snare', '60 %', 'Level of the snare.'], ['Sub', '100 %', 'Level of the sub bass.'], ['Growl', '50 %', 'Level of the growl.'],
    ['Hat', '25 %', 'Level of the hat.'], ['Clank', '35 %', 'Level of the clank.'], ['Boom', '80 %', 'Level of the boom.'], ['Swell', '30 %', 'Level of the swell.'],
])
story += params('Page 4: output', [
    ['Volume', '70 %', 'Output level.'],
    ['Accent', '60 %', 'Dynamic contrast.'],
    ['Seed', '1', '1 to 64.'],
    ['Bass', '100 %', '100 % is the full weight. Turning it down thins out everything below about 110 Hz, Sine tone included, without changing the pattern: about -7 dB below 60 Hz at 50 %, -17 dB at 0 %. The overall level drops too; compensate with Volume.'],
])

# ------------------------------------------------------------------ Storing
story += plugin('Storing - Glitch', '1.1.0', 'Glitch generator', 'ticks, crackle, CD skips, cable hum')
story += [P('Eight glitch voices with hard edges instead of smooth envelopes. No kick, no snare, nothing tuned. Every hit picks one of four variants of its sound; Chaos swaps variants more often. '
            'Two voices are not strictly unpitched: Plug has a 50 Hz hum, and Skip buzzes at its repeat rate, as a real CD skip does.')]
story += [table(['Voice', 'Sound', 'MIDI note'], [
    ['Tick', 'A pulse of one to a few samples.', '36'],
    ['Crackle', 'A short burst of random pops.', '37'],
    ['Hiss', 'A hard-edged block of static.', '38'],
    ['Bits', 'A random bit stream at a low, drifting clock rate.', '39'],
    ['Skip', 'A skipping CD: repeats a fragment of 1/150 to 1/25 second taken from what Storing itself just played, and sometimes jumps within it. It cannot skip audio from other Maschine sounds.', '40'],
    ['Plug', 'A cable going in: contact pops, mains hum that makes and breaks, steady hum, then a cut.', '41'],
    ['Data', 'Noise whose band jumps every few milliseconds, with gaps.', '42'],
    ['Zip', 'A train of clicks that speeds up or slows down.', '43'],
], [0.15, 0.71, 0.14])]
story += params('Page 1: macros', [
    ['Density', '50 %', 'See "The shared macros".'], ['Complex', '50 %', 'See "The shared macros".'], ['Evolve', '35 %', 'See "The shared macros".'],
    ['Chaos', '20 %', 'Also swaps the sound variant of a hit.'], ['Fill', '40 %', 'Fills are ticks building into bursts of Bits. Above 15 a new phrase starts with a Plug.'],
    ['Swing', '0 %', 'See "The shared macros".'], ['Balance', '50 %', 'Small clicks (Tick, Crackle, Zip) to big events (Bits, Skip, Plug, Data).'],
    ['Style', 'Grid', '<b>Grid</b>: regular ticks, Bits where a snare would be. <b>Broken</b>: off the beat. <b>Sparse</b>: few events. <b>Swarm</b>: dense micro-events.'],
])
story += params('Page 2: character', [
    ['Accent', '60 %', 'Dynamic contrast.'],
    ['Tone', '50 %', 'Dull to bright.'],
    ['Decay', '50 %', 'Length of every event.'],
    ['Crush', '0 %', 'Sample-rate and bit reduction on the whole output. 0 = off.'],
    ['Width', '60 %', 'Random stereo position per hit. 0 = mono.'],
    ['Volume', '70 %', 'Output level.'],
    ['Seed', '1', '1 to 64.'],
    ['Clock', 'Host', 'Host or Free.'],
])
story += params('Page 3: levels', [
    ['Tick', '70 %', 'Level of Tick.'], ['Crackle', '60 %', 'Level of Crackle.'], ['Hiss', '50 %', 'Level of Hiss.'], ['Bits', '55 %', 'Level of Bits.'],
    ['Skip', '70 %', 'Level of Skip.'], ['Plug', '60 %', 'Level of Plug.'], ['Data', '50 %', 'Level of Data.'], ['Zip', '60 %', 'Level of Zip.'],
])

# ------------------------------------------------------------------ Vettigheid
story += plugin('Vettigheid - Breakbeat', '1.3.0', 'Groove generator', 'half-time broken beat, ported from the Vettigheid browser page')
story += [P('A port of the browser page "Vettigheid generator". It builds a 4-bar loop (call, answer, call, answer with fill) from seven rules that were derived from an analysed loop at 122 BPM. '
            'The pattern code is the page\u2019s, ported line by line: a seed gives the same groove here as on the page. The seven drums are rebuilt from the page\u2019s synthesis settings. '
            'Output is mono, as on the page. It does not use the shared macros.')]
story += bullets([
    '<b>Anchors.</b> Clap on beat 3 and a long sub note on the one, in every bar. They never move.',
    '<b>Sub.</b> Rests around the clap, then pushes into the next bar on steps 11 to 16. The answer bar is a softer, varied copy of the call.',
    '<b>Tom.</b> Shadows the sub in the push zone. Every 4th bar it plays a roll right after the downbeat.',
    '<b>Tops.</b> Ticks and rims fill steps 5 to 8, where the low end rests, and avoid steps the low drums use.',
])
story += [table(['Voice', 'Sound', 'MIDI note'], [
    ['Sub', 'Tuned low drum: a sine dropping onto its pitch, through a drive. A new note cuts the previous one.', '36'],
    ['Tom', 'Short tom at one of four pitches.', '37'],
    ['Clap', 'Three noise bursts and a tail.', '38'],
    ['Tick', 'Short band-passed click.', '39'],
    ['Rim', 'Brighter, harder tick.', '40'],
    ['OpenHat', 'High-passed noise. One hat in the call may flam late.', '41'],
    ['Shaker', 'Quiet ghost on every 16th except the clap.', '42'],
], [0.15, 0.71, 0.14])]
story += params('Page 1: groove', [
    ['Density', '70 %', 'How many low hits and top ticks get drawn.'],
    ['Sync', '50 %', 'Tilts the sub from even 16ths to odd ones.'],
    ['Interlock', '85 %', 'How strictly the tops avoid steps the low drums use.'],
    ['Vary', '35 %', 'How far the answer bar drifts from the call.'],
    ['Fill', '60 %', 'Tom roll after the downbeat of bar 4.'],
    ['Evolve', '35 %', 'How much changes at each 4-bar phrase. 0 = the loop never changes, as on the page. 35 = the call and answer change about every other phrase. 60 and up = every phrase.'],
    ['Return', 'Off', 'Off, or every 8, 16, 32 or 64 bars the groove snaps back to the seed\u2019s original, so it wanders off and comes home.'],
    ['Root', 'C2 65Hz', 'The note the sub drum is tuned to: 25 notes from C1 (33 Hz) to C3 (131 Hz). Each entry shows its frequency, because Maschine numbers octaves one lower and calls 65 Hz "C1". The answer bar\u2019s soft low note stays four semitones below the root.'],
])
story += params('Page 2: sub and setup', [
    ['Volume', '70 %', 'Output level.'],
    ['Seed', '1', '1 to 128, standing for the page\u2019s seeds 2015 to 2142.'],
    ['Build', 'Off', 'On: open hat and shaker enter only after 8 bars.'],
    ['Clock', 'Host', 'Host or Free.'],
    ['SubLen', '50 %', 'Length of the sub notes. 50 % = as on the page: the note on the one is held for about 4 steps. 0 % = no hold, a short thump. 100 % = held for up to 8 steps. Above 50 % the other sub hits are held too, up to one step.'],
    ['SubRel', '50 %', 'Release of the sub\u2019s envelope, for all sub notes. 0 % = a quarter of the page\u2019s fall time, 50 % = as on the page (about 0.2 s), 100 % = four times as long.'],
    ['-', '', 'Unused.'], ['-', '', 'Unused.'],
])
story += params('Page 3: levels', [
    ['Sub', '100 %', 'Level of the sub drum.'], ['Tom', '100 %', 'Level of the tom.'], ['Clap', '100 %', 'Level of the clap.'], ['Tick', '100 %', 'Level of the tick.'],
    ['Rim', '100 %', 'Level of the rim.'], ['OpenHat', '100 %', 'Level of the open hat.'], ['Shaker', '100 %', 'Level of the shaker.'],
])
story += [P('How it evolves', 'h2')]
story += [P('At each new phrase a few small operations re-apply one of the page\u2019s own rules: a sub hit moves to another step drawn from the same weight table (answer, tom and tops follow), a tick moves, '
            'the answer bar is derived afresh from the call, the tom shadows the sub afresh, or the open hats are redrawn. The fill and the tom\u2019s notes are redrawn now and then.')]
story += [P('Turning Density, Sync, Interlock, Vary, Fill or Seed rebuilds the groove from the seed at the next bar line, as moving a slider does on the page. That discards the evolution so far. '
            'A project saved with Vettigheid 1.0 or 1.1 opens with default knobs.', 'note')]

# ------------------------------------------------------------------ Kelder
story += plugin('Kelder - Dub Drums', '1.3.0', 'Drum machine', 'minimal, dub-flavoured tech house')
story += [P('Eight drum sounds in the style of the TR-808, each with its own Euclidean sequencer, going into a tape echo and a dark chamber. It follows Maschine\u2019s tempo and transport. 118 to 126 BPM suits it best.')]
story += bullets([
    '<b>Start with Groove.</b> It sets nearly all knobs at once. The KickMode switch, Volume, Seed and Clock stay as they are, so a muted kick stays muted while you try grooves.',
    '<b>Without the kick:</b> KickMode = <b>Mute</b> silences it. <b>Ghost</b> silences it too, but the other sounds keep ducking as if it were there: for a kick from another sound, or a break that keeps pumping.',
    '<b>A sequencer has three knobs.</b> Hits: how many notes. Steps: the length of its loop in 16ths. Rotate: moves it later. The hits are spread as evenly as possible. Four hits in 16 steps is four on the floor; rotated by 2 it is the off-beat hat.',
    '<b>Loops that don\u2019t fit the bar</b>, such as 3 hits in 7 steps, keep shifting against the kick. Reset brings them back to the start every few bars.',
    '<b>On pages 4 to 14 a column is always the same sound:</b> kick, closed hat, open hat, shaker, rim, clap, conga, tik.',
    '<b>Or pick a pattern</b> on page 8. Even means the three knobs above. Any other setting is a fixed bar that they can\u2019t make; Hits, Steps and Rotate then do nothing for that sound. The list is at the end of this chapter.',
    '<b>For a groove that breathes</b> use page 18: extra kicks before the bar line, and phrases of two or four bars.',
    '<b>New in 1.2:</b> pages 8 and 18, and six grooves. Older projects open and sound the same, but automation of Groove has to be set again, because the list is longer.',
    '<b>By hand:</b> notes 36 to 43 play the eight sounds in that order, also the kick when it is muted.',
])
story += params('Page 1: groove', [
    ['Groove', 'Dub house', 'Dub house, Basement, Hypnotic, Rolling, Tresillo, Bossa deep, Samba hats, Seven five, Twelve, Stripped, Loft, Rim in dub, Minimal tik, Broken, Rumble, Raw cellar. New: Deep pulse, Slow burn, Undergrowth (sparse, for dub), Warehouse, Back room, Nine (fuller, for house). All but Broken have four on the floor.'],
    ['KickMode', 'On', '<b>On</b>, <b>Mute</b> or <b>Ghost</b>, see above.'],
    ['Density', '50 %', 'Under 50 % the least important notes disappear first; over 50 % soft ghost notes appear. The kick isn\u2019t affected.'],
    ['Vary', '25 %', 'Small changes per four bars: a shifted rhythm, a note more or less, ghost notes, or a sound that rests. Then it returns. 0 = always the same.'],
    ['Fill', '35 %', 'Extra notes at the end of every 4 bars, more every 8. Some rims, claps and tiks go fully into the echo. Above 50 % the kick drops out just before the new eight bars.'],
    ['Swing', '56 %', '50 % is straight, 54 to 58 % is usual for this music, 66 % is a triplet feel.'],
    ['Accent', '60 %', 'Difference between loud and soft notes. Hats lean on the off-beat, percussion on the 16ths around the beat.'],
    ['Volume', '-4.0 dB', 'Output level. A limiter keeps peaks under -0.5 dB.']])
story += params('Page 2: kick, body', [
    ['Punch', '+14 st', 'How far the kick starts above its pitch.'], ['Dive', '7 ms', 'How long it stays there before it falls.'], ['Sigh', '+0.4 st', 'A slower fall of the pitch while it rings, for long 808 kicks.'],
    ['Attack', '0 ms', 'Fades the start in: softer, more like a pulse.'], ['Click', '18 %', 'The tick at the start.'], ['ClickTone', '1800 Hz', 'Its colour: a dull thud or a sharp tick.'],
    ['Knock', '0 %', 'A short, woody tone above the kick, so that it is heard on small speakers.'], ['KickVel', '70 %', 'How much softer notes are softer.']])
story += [P('The kick also has a column on pages 4 to 14. The most useful ones: Tune, Decay, Tone and Shape.', 'note')]
story += params('Page 3: kick, dirt and rumble', [
    ['KickDrive', '12 %', 'Overtones, without losing the low end.'], ['DriveType', 'Warm', 'Warm, Hard, Fold, Octave or Crush.'], ['DriveTone', '1800 Hz', 'Cuts the overtones above this.'],
    ['Squash', '70 %', 'How much KickDrive also makes the kick fuller and longer.'], ['Bias', '+25', 'Lopsided distortion: other overtones.'],
    ['Rumble', '0 %', 'The low, rolling echo of the kick between the beats, as in dub techno. It makes room for each new kick.'], ['RumbTime', '700 ms', 'How long it rolls on.'], ['RumbTone', '110 Hz', 'How dark it is.']])
story += params('Pages 4 to 14: the eight sounds <font size="8.5" color="#8a8378">&nbsp;pages 4 to 8: CC 48\u201393</font>', [
    ['4: Level', '', 'Kick 70, closed hat 70, open hat 60, shaker 55, rim 70 %. Clap, conga and tik start at 0: turn them up to add them.'],
    ['5: Hits', '', 'Notes per loop, 0 to 16. Kick 4, closed hat 4, open hat 1, shaker 12, rim 2, clap 2, conga 5, tik 3.'],
    ['6: Steps', '', 'Length of the loop, 1 to 16 sixteenths. All start at 16.'],
    ['7: Rot', '', 'Starting point, 0 to 15 steps later. Rim and clap 4 puts them on beats 2 and 4; closed hat 2 on the off-beats.'],
    ['8: Pat', 'Even', 'Even, or one of twelve fixed patterns of one bar, different for each sound.'],
    ['9: Tune', '0 st', 'An octave down or up.'],
    ['10: Decay', '', 'Length: kick 0.1 to 4 s, hats from 20 ms, tik from 4 ms.'],
    ['11: Tone', '0', 'Left darker, right brighter. For the rim: more of its low or its high tone. For the conga: rounder or harder.'],
    ['12: Shape', '0', 'Different for each sound, see below.'],
    ['13: Pan', '', 'Left or right. Width on page 16 decides how much of it you hear.'],
    ['14: Echo', '', 'How much goes into the echo and the chamber. Rim 50 %, tik 40, clap and conga 35, open hat 20, closed hat 10, shaker 5, kick 0.']])
story += params('Page 12: shape, per sound', [
    ['KickShape', '0', 'Right: stays at full strength for longer, then falls. Left: shorter and tighter.'],
    ['CH Metal', '0', 'Right: more ringing metal. Left: more hiss.'], ['OH Metal', '0', 'The same for the open hat.'],
    ['Shk Swell', '0', 'Right: the shaker swells slowly. Left: it ticks.'], ['Rim Bite', '0', 'Right: harder and dirtier. Left: soft, almost a woodblock.'],
    ['ClapSpread', '0', 'Right: the hands come further apart. Left: one tight clap.'], ['Cga Bend', '0', 'Right: the pitch drops further. Left: a steady tone.'],
    ['Tik Grain', '0', 'Right: only noise. Left: a clean blip.']])
story += params('Page 15: feel', [
    ['Duck', '35 %', 'The kick pushes the other sounds and the echo aside.'], ['DuckTime', '160 ms', 'How long they take to come back.'],
    ['Drift', '30 %', 'Small differences in timing and loudness.'], ['ToneDrift', '0 %', 'Small differences in pitch, for all sounds but the kick.'],
    ['VelDecay', '0 %', 'Loud notes ring longer, soft ones shorter. Not for the kick.'], ['ClapLate', '4 ms', 'How far the clap drags behind the beat.'],
    ['Tops', '0.0 dB', 'Level of everything but the kick.'], ['Dust', '10 %', 'Hiss and crackle, only while the music plays.']])
story += params('Page 16: dub', [
    ['EchoTime', '3/16', 'In time with the tempo, from 1/16 to 1/2 and 1/8 triplet. Turning it bends the pitch, as with tape.'], ['Feedback', '52 %', 'How long the echo repeats. Around 100 % and above it doesn\u2019t stop by itself.'],
    ['EchoTone', '2200 Hz', 'How dark the repeats are.'], ['EchoLevel', '50 %', 'Level of the echo.'], ['Wobble', '25 %', 'Unsteady tape speed.'],
    ['Chamber', '30 %', 'Level of the reverb.'], ['Size', '50 %', 'Its size and length.'], ['Width', '60 %', 'How far the sounds are spread over left and right, see Pan.']])
story += params('Page 17: bus and clock', [
    ['Filter', 'Off', 'Left: low-pass, right: high-pass. For everything but the kick.'], ['Reso', '15 %', 'Resonance of that filter.'], ['Crunch', '0 %', 'The coarse sound of an early sampler. Not for the kick.'], ['Glue', '30 %', 'Soft saturation of everything together.'],
    ['Choke', 'On', 'The closed hat cuts off the open one.'], ['Reset', 'Never', 'Loops that don\u2019t fit the bar start again every 1, 2, 4 or 8 bars.'], ['Seed', '1', 'Another choice of variations, fills and ghost notes, 1 to 64.'], ['Clock', 'Host', '<b>Free</b>: plays at Maschine\u2019s tempo, also while it is stopped.']])
story += params('Page 18: extra kicks and phrases', [
    ['KickExtra', '0 %', 'How often a soft extra kick is added: at most one per bar, most often in the last of every four bars. At 100 % that bar always has one.'],
    ['ExtraVel', '60 %', 'How strong it is.'],
    ['ExtraStep', 'Auto', 'On which 16th: 15, 16, 12, 3, 7, 10 or 4. <b>Auto</b> lets Seed choose, mostly 15 or 16.'],
    ['Phrase', 'Off', '<b>2 bars</b> or <b>4 bars</b>: the first bar is the groove as you set it, the later ones differ a little. The same differences return each time. Of four bars, the last changes most and the third hardly.'],
    ['Turn', '50 %', 'How much they differ: a note more or less per sound, mostly around the bar line. Kick and the claps on beats 2 and 4 stay. Seed chooses another set.']])
story += [P('The fixed patterns', 'h2'), P('x is a note, . a rest; one bar of sixteen 16ths.')]
story += [table(['', 'Kick', 'Closed hat', 'Open hat', 'Shaker'], [
    ['1', '+15<br/><font name="Mono" size="7.6">x...x...x...x.x.</font>', 'Pickup<br/><font name="Mono" size="7.6">..x...x...x..xx.</font>', '3 15<br/><font name="Mono" size="7.6">..x...........x.</font>', 'Gaps<br/><font name="Mono" size="7.6">xxx.xx.xxxx.xx.x</font>'],
    ['2', '+16<br/><font name="Mono" size="7.6">x...x...x...x..x</font>', 'Lift<br/><font name="Mono" size="7.6">..x.x.x...x.x.x.</font>', '3 7<br/><font name="Mono" size="7.6">..x...x.........</font>', 'Waves<br/><font name="Mono" size="7.6">x.xxx.xxxxx.xxx.</font>'],
    ['3', '+12 15<br/><font name="Mono" size="7.6">x...x...x..xx.x.</font>', 'Pairs<br/><font name="Mono" size="7.6">..xx..xx..xx..xx</font>', '11 15<br/><font name="Mono" size="7.6">..........x...x.</font>', 'Half<br/><font name="Mono" size="7.6">........x.xxx.xx</font>'],
    ['4', '+3<br/><font name="Mono" size="7.6">x.x.x...x...x...</font>', 'Hop<br/><font name="Mono" size="7.6">x.x...x.x.x...x.</font>', '7 11<br/><font name="Mono" size="7.6">......x...x.....</font>', 'Breath<br/><font name="Mono" size="7.6">xxxxxx..xxxxxx..</font>'],
    ['5', '+12<br/><font name="Mono" size="7.6">x...x...x..xx...</font>', 'Push<br/><font name="Mono" size="7.6">xx..xx..xx..xx..</font>', '3 7 15<br/><font name="Mono" size="7.6">..x...x.......x.</font>', 'Late<br/><font name="Mono" size="7.6">...x...x...x..xx</font>'],
    ['6', '+7<br/><font name="Mono" size="7.6">x...x.x.x...x...</font>', 'Off run<br/><font name="Mono" size="7.6">..x.x.x.x.x.x.x.</font>', '3 7 11<br/><font name="Mono" size="7.6">..x...x...x.....</font>', 'Skip<br/><font name="Mono" size="7.6">x.xx.x..x.xx.xxx</font>'],
    ['7', '+10<br/><font name="Mono" size="7.6">x...x...xx..x...</font>', 'Beats 15<br/><font name="Mono" size="7.6">x...x...x...x.x.</font>', '3 11 15<br/><font name="Mono" size="7.6">..x.......x...x.</font>', 'Ends<br/><font name="Mono" size="7.6">......xx......xx</font>'],
    ['8', '+4<br/><font name="Mono" size="7.6">x..xx...x...x...</font>', 'Step<br/><font name="Mono" size="7.6">x...x.x.x...x.x.</font>', '7 11 15<br/><font name="Mono" size="7.6">......x...x...x.</font>', 'Fours<br/><font name="Mono" size="7.6">xxxx....xxxx....</font>'],
    ['9', '+11<br/><font name="Mono" size="7.6">x...x...x.x.x...</font>', 'Back<br/><font name="Mono" size="7.6">....x.x.....x.x.</font>', 'All +14<br/><font name="Mono" size="7.6">..x...x...x..xx.</font>', 'Answer<br/><font name="Mono" size="7.6">....xxxx....xxxx</font>'],
    ['10', '+8<br/><font name="Mono" size="7.6">x...x..xx...x...</font>', 'Tail<br/><font name="Mono" size="7.6">x.x.x.x.x.x.xxx.</font>', 'Lift<br/><font name="Mono" size="7.6">..x.x.x...x.x.x.</font>', 'Lean<br/><font name="Mono" size="7.6">.xxx..xx.xxx..xx</font>'],
    ['11', '+7 15<br/><font name="Mono" size="7.6">x...x.x.x...x.x.</font>', 'Gallop<br/><font name="Mono" size="7.6">x.xxx.x.x.xxx.x.</font>', 'All +5<br/><font name="Mono" size="7.6">..x.x.x...x...x.</font>', 'Few<br/><font name="Mono" size="7.6">..x..x....x..x..</font>'],
    ['12', 'Broken<br/><font name="Mono" size="7.6">x.....x.x...x...</font>', 'Nine<br/><font name="Mono" size="7.6">xxx.xxx.xxx..xx.</font>', 'All +1<br/><font name="Mono" size="7.6">x.x...x...x...x.</font>', 'Roll<br/><font name="Mono" size="7.6">x.x.x.xxx.x.xxxx</font>'],
], [.06, .235, .235, .235, .235])]
story += [Spacer(1, 8)]
story += [table(['', 'Rim', 'Clap', 'Conga', 'Tik'], [
    ['1', '5 13 16<br/><font name="Mono" size="7.6">....x.......x..x</font>', '5 13 15<br/><font name="Mono" size="7.6">....x.......x.x.</font>', 'Talk<br/><font name="Mono" size="7.6">..x..xx....x..x.</font>', 'Dots<br/><font name="Mono" size="7.6">.x....x......x..</font>'],
    ['2', '4 11<br/><font name="Mono" size="7.6">...x......x.....</font>', '5 11 13<br/><font name="Mono" size="7.6">....x.....x.x...</font>', 'Turn<br/><font name="Mono" size="7.6">...x......x..x..</font>', 'Morse<br/><font name="Mono" size="7.6">.x.x......x..x..</font>'],
    ['3', '4 7 11<br/><font name="Mono" size="7.6">...x..x...x.....</font>', '5 12 13<br/><font name="Mono" size="7.6">....x......xx...</font>', 'Low<br/><font name="Mono" size="7.6">......xx......x.</font>', 'Ends<br/><font name="Mono" size="7.6">.............x.x</font>'],
    ['4', '12 15<br/><font name="Mono" size="7.6">...........x..x.</font>', '5 8 13<br/><font name="Mono" size="7.6">....x..x....x...</font>', 'Son<br/><font name="Mono" size="7.6">x..x..x...x.x...</font>', 'Limp<br/><font name="Mono" size="7.6">...x.x.....x.x..</font>'],
    ['5', '8 15<br/><font name="Mono" size="7.6">.......x......x.</font>', '5 8 10 13<br/><font name="Mono" size="7.6">....x..x.x..x...</font>', 'Rumba<br/><font name="Mono" size="7.6">x..x...x..x.x...</font>', 'Web<br/><font name="Mono" size="7.6">.x..x..x...x.x.x</font>'],
    ['6', '7 10<br/><font name="Mono" size="7.6">......x..x......</font>', '5 13 16<br/><font name="Mono" size="7.6">....x.......x..x</font>', 'Pairs<br/><font name="Mono" size="7.6">...x..xx...x..xx</font>', 'Sparse<br/><font name="Mono" size="7.6">.......x.....x..</font>'],
    ['7', '4 12 15<br/><font name="Mono" size="7.6">...x.......x..x.</font>', '5 16<br/><font name="Mono" size="7.6">....x..........x</font>', 'Late<br/><font name="Mono" size="7.6">..........x..xx.</font>', 'Chain<br/><font name="Mono" size="7.6">.xx..xx..xx..xx.</font>'],
    ['8', '5 12<br/><font name="Mono" size="7.6">....x......x....</font>', '5 13 14<br/><font name="Mono" size="7.6">....x.......xx..</font>', 'Push<br/><font name="Mono" size="7.6">...x...x...x..x.</font>', 'Late<br/><font name="Mono" size="7.6">...x...x.......x</font>'],
    ['9', '4 6 15<br/><font name="Mono" size="7.6">...x.x........x.</font>', '4 5 13<br/><font name="Mono" size="7.6">...xx.......x...</font>', 'Call<br/><font name="Mono" size="7.6">..xx......x.....</font>', 'Tumble<br/><font name="Mono" size="7.6">.....x.x.x......</font>'],
    ['10', '8 11<br/><font name="Mono" size="7.6">.......x..x.....</font>', '5 10<br/><font name="Mono" size="7.6">....x....x......</font>', 'Reply<br/><font name="Mono" size="7.6">.......x..xx....</font>', 'Clock<br/><font name="Mono" size="7.6">.x...x...x...x.x</font>'],
    ['11', '5 8 13<br/><font name="Mono" size="7.6">....x..x....x...</font>', '13 16<br/><font name="Mono" size="7.6">............x..x</font>', 'Walk<br/><font name="Mono" size="7.6">..x...xx..x...x.</font>', 'Two<br/><font name="Mono" size="7.6">...........x.x..</font>'],
    ['12', '3 6 11 14<br/><font name="Mono" size="7.6">..x..x....x..x..</font>', '8 13<br/><font name="Mono" size="7.6">.......x....x...</font>', 'One<br/><font name="Mono" size="7.6">..............xx</font>', 'Rain<br/><font name="Mono" size="7.6">.x.xx.x..x.xx..x</font>'],
], [.06, .235, .235, .235, .235])]
story += [Spacer(1, 6)]
story += [P('The patterns follow published dub techno and tech house grids and G. Toussaint\u2019s article on Euclidean rhythms; the hats use the TR-808\u2019s oscillator and filter frequencies as published by Werner, Abel and Smith. The kick is the one from Diep. '
            'The fixed patterns of kick, closed and open hat, four of the clap, and the places where phrases change come from the WaivOps drum loop collections by Patchbanks (CC BY 4.0), as measured for Jeroen\u2019s Endless Set; changed: a small selection, rounded. The others were made for Kelder. '
            'Version 1.1 has been verified on the Maschine+ itself; the later ones not yet.', 'note')]

# ------------------------------------------------------------------ Veldwerk
story += plugin('Veldwerk - Ambience', '2.1.0', 'Ambience generator', 'synthetic stereo field recordings, no samples')
story += [P('Veldwerk makes stereo ambience that sounds like a field recording. Nothing is sampled: every source is computed. A scene is a set of sources placed around a virtual pair of microphones, '
            'driven by slow random weather and behaviour. It needs no notes and no transport: it runs as soon as it is loaded. It started from two browser pages, '
            '"Synthetic field recorder" and "Fieldwork".')]
story += [P('<b>New in 2.0: every sound is rebuilt.</b> Up to 1.3 most sounds were coloured noise with a moving level. Now each one is built from how the real thing is made, and tuned against recordings of the real thing. '
            'Knobs, pads and saved projects are unchanged; the same settings now sound different. The processor load is about half that of 1.3.')]
story += [table(['Scene', 'What is in it'], [
    ['Forest', 'Forest edge in the early morning: an animal rustling in the leaf litter, a field cricket and a far chorus, a stream, light wind in the leaves, a long reverb.'],
    ['Rain', 'Garden in steady rain: drops on leaves, soil, tiles and puddles, a gutter and a garden chair that get hit, dripping, cars on a wet road 15 to 45 m away, thunder in heavy rain.'],
    ['Pond', 'Meadow pond at night: field crickets chirping and wood crickets purring, close by and far off, rustling, a small stream, quiet air. Rain here falls mostly on water.'],
    ['Beach', 'Shingle beach: waves that break along the shore and drag the stones back, surf farther along the coast, wind in the marram grass.'],
    ['Polder', 'Open polder: wind over grass and through the reeds, a cricket, water in the ditch, a road far off, little reverb.'],
    ['City', 'City courtyard: a street 6 to 25 m away and a second one, the traffic of the town far off, dripping, hard walls with short echoes.'],
], [0.15, 0.85])]
story += [CondPageBreak(60 * mm), P('How the sounds are made', 'h2'), table(['Sound', 'How it is built'], [
    ['Rain', 'Single drops. Each one sounds like what it lands on (a leaf, soil, stone, or water with the bubble it leaves), and that mix differs per scene. The nearest drops are heard one by one; farther off they merge; '
             'beyond that the rain is a soft wash. It comes in sheets. Things in the scene get hit, and gutters drip and trickle.'],
    ['Stream', 'The steady rush of water over stones, with the colour measured on a real river, plus a few hundred small bubbles a second from four little cascades. A bubble\u2019s pitch follows from its size; small ones die out faster; '
               'the pitch rises as the bubble nears the surface. Now and then a low glug.'],
    ['Surf', 'A wave swells, breaks (a soft thump and a roar that brightens), runs up the beach as fizzing foam and drags the shingle back, pebbles knocking. It breaks along the shore from one side to the other. Bigger waves come in sets.'],
    ['Wind', 'Gusts cross the field from one side to the other. Five patches of vegetation each get louder and brighter as the gust reaches them; leaves flutter and tick, reeds clatter (Pond, Polder). Underneath is a low rush.'],
    ['Crickets', 'Field crickets sing chirps of three or four pulses, each louder than the one before; wood crickets purr in long trills. Within a pulse the pitch falls a little, as in real song. Some sing close by, others as a far chorus.'],
    ['Rustling', 'An animal in the leaf litter: a scurry, or a few hops with pauses. Every move is a swish of leaves with single leaves crackling in it; crisp where the litter is dry, dull where it is damp.'],
    ['Thunder', 'Claps and peals from different directions that get duller and softer as they arrive from farther away, 12 to 22 seconds long; close (a sharp start), middling or far (only a dull roll). Its level is rough, never smooth.'],
    ['Vehicles', 'The road noise of the tyres, with a few singing tones of the tread; the low tone of the engine, higher while it approaches and lower once it has passed; spray when it rains. Cars, lorries and scooters.'],
    ['Town hum', 'Not a noise bed any more: the same vehicles on a road far off, one after the other, over a faint steady roar.'],
    ['Aircraft', 'Jets high up (a broad roar with the low drone of the engines in it, and the slowly sweeping colour of the reflection from the ground) and small propeller planes lower down.'],
], [0.15, 0.85])]
story += params('Page 1: what is in the air', [
    ['Scene', 'Forest', 'One of the six scenes. Changing it fades out, builds the new scene and fades back in.'],
    ['Busy', '50 %', 'How often events happen: rustles, drips, cars, aircraft, thunder, waves, and the pauses between cricket songs. 50 % = as designed; in a test over all scenes, 0 gave about a third as many events and 100 % about two and a half times as many.'],
    ['Wind', '50 %', 'Wind in the vegetation and the low rush under it, in gusts that cross from one side to the other. Stronger wind is brighter as well as louder.'],
    ['Rain', '50 %', 'Rain: from a few single drops to a downpour. Heavier rain has bigger drops, more dripping, a trickling gutter, and above about 50 % thunder now and then.'],
    ['Water', '50 %', 'The scene\u2019s water: the stream, the dripping, or the surf and its waves.'],
    ['Wildlife', '50 %', 'Crickets and rustling. They fall silent in rain and strong wind; one animal moving sets off another.'],
    ['Human', '50 %', 'Traffic far off, vehicles passing close by, and aircraft.'],
    ['Reverb', '50 %', 'The space: a reverb with the scene\u2019s own decay time, and early reflections.'],
])
story += [P('<b>Wind to Reverb are relative to the scene.</b> At 50 % each one gives the scene\u2019s own amount; 0 turns it off; 100 % turns it fully up. So the Forest has no rain at 50 %, '
            'but turning Rain up adds it.', 'note')]
story += params('Page 2: place and recorder', [
    ['Width', '50 %', 'Stereo width. 50 % = the natural image of the microphone pair, 0 = mono, 100 % = twice as wide.'],
    ['Mic', '17 cm', 'Spacing of the two microphones, 2 cm to 2 m on a logarithmic scale. Close together gives a focused, almost coincident image; far apart a wide, spacious one with more time difference between the ears.'],
    ['Distance', '1.0x', 'How far away everything is, from 0.1 to 10 times as far, on a logarithmic scale. Farther is quieter, duller and more reverberant. It also moves the stream, the surf, the road and the aircraft.'],
    ['Drift', '30 %', 'How far wind, rain, water and activity wander around the knob settings, over minutes. 0 = they stay where the knobs are.'],
    ['Hiss', '35 %', 'The recorder\u2019s flaws: preamp hiss, and wind buffeting the capsules in strong gusts. At 0 there is neither.'],
    ['Tone', '50 %', 'Tilt around 1 kHz, up to 4.5 dB each way: dark to bright. 50 % = neutral.'],
    ['Gain', '55 %', 'Input gain of the recorder. A compressor keeps the peaks in check.'],
    ['Seed', '1', '1 to 128: a different placement of every source. Changing it fades over to the new placement.'],
])
story += params('Page 3', [
    ['Run', 'Always', '<b>Always</b>: plays whenever the plug-in runs. <b>Transport</b>: only while Maschine plays, fading in and out.'],
])
story += [P('Every event gets its own random position, spread over the whole stereo field; each cricket close by keeps a spot in its own part of the field. Still left out, as in 1.1 to 1.3: the dog, the church bells, frogs, '
            'and random handling thumps (pad 43 still plays one).', 'note')]
story += [P('Pads', 'h2'), table(['MIDI note', 'Event'], [
    ['36', 'Thunder'], ['37', 'A vehicle passing'], ['38', 'An aircraft overhead'], ['39', 'A drip close by'],
    ['40', 'A gust of wind'], ['41', 'A wave breaking'], ['42', 'Rustling close by'], ['43', 'Handling noise on the recorder'],
], [0.18, 0.82])]
story += [P('These fire on top of the scene and work in every scene. Velocity sets how loud the event is.', 'note')]
story += [CondPageBreak(70 * mm), P('How version 2.0 was tuned, and what that proves', 'h2'),
          P('Nobody listened to it: the sounds were judged by measurement. Two sets of real recordings served as the reference (ESC-50, and the ambience recordings of the open-source Moodist project), with a pretrained '
            'sound recognition model as the judge (CED, trained on AudioSet, 527 labels): does it hear rain, a stream, the ocean, or just pink noise? Spectra and level behaviour were matched as well. '
            'The table gives the probability the model assigns to the right label, from 0 to 1, with the same settings for both versions (four seeds of 40 seconds each). The last column is the same model on the real recordings.')]
story += [table(['Sound', 'Label', '1.3', '2.0', 'Real recordings'], [
    ['Rain at 50 %', 'Rain on surface', '0.06', '0.73', '0.54 \u2013 0.78'],
    ['Rain at 50 %', 'Rain', '0.07', '0.66', '0.55 \u2013 0.70'],
    ['Stream', 'Stream', '0.04', '0.52', '0.65'],
    ['Surf', 'Waves, surf', '0.25', '0.73', '0.32 \u2013 0.59'],
    ['Surf', 'Ocean', '0.31', '0.76', '0.37 \u2013 0.63'],
    ['Crickets (Pond, Polder, Forest)', 'Cricket', '0.29', '0.50', '0.39 \u2013 0.85'],
    ['Thunder in light rain', 'Thunder', '0.15', '0.47', '0.58 \u2013 0.62'],
    ['Cars passing, City', 'Vehicle', '0.14', '0.38', '0.52 \u2013 0.65'],
    ['Town hum', 'Vehicle', '0.08', '0.33', '0.65 (a motorway)'],
    ['Aircraft', 'Vehicle', '0.07', '0.34', '0.66 \u2013 0.68'],
    ['Aircraft', 'Aircraft', '0.05', '0.09', '0.52 \u2013 0.62'],
    ['Wind in the Forest', 'Wind', '0.13', '0.09', '0.08 \u2013 0.12'],
], [0.30, 0.20, 0.10, 0.10, 0.30])]
story += bullets([
    '<b>Rain, stream, surf and thunder</b> now land where real recordings land.',
    '<b>Cars and the town hum</b> improved but are not there yet; <b>aircraft</b> are still weak.',
    '<b>Crickets</b> were already the best sound. Averaged over three scenes they improved; in the Pond alone 1.3 scored higher (0.73 against 0.58).',
    '<b>Wind</b> shows no gain on this measure. Real wind recordings score just as low. It was rebuilt to match the spectrum of real wind in trees, and so that gusts travel across the field.',
    '<b>Rustling</b> could not be measured this way: the events are too short for the model.',
])
story += [P('The model is a stand-in for ears, not a replacement. A high score means that a sound has the features this model learned for that label, not that it sounds right to you. '
            'The reference recordings and the model were used only to measure: nothing of them is in the plug-in. '
            'Other checks on 2.0: the Steinberg validator passes all 47 tests; 105 minutes of audio with knobs turned at random, scenes switched, pads hit and block sizes varied, at sample rates from 22 to 192 kHz, gave no bad sample. '
            'It has been verified on the Maschine+ itself.', 'note')]

# ------------------------------------------------------------------ Huiver
story += plugin('Huiver - Drone', '1.1.0', 'Drone synthesizer', 'a port of Audrey II, the open-source "droning horroscape generator"')
story += [P('Huiver is a string that is never plucked. It gets noise far too soft to hear, and its sound goes through an overdrive, two filters and a reverb and then back into the string. When Feedback is high enough, '
            'this loop starts to sing by itself. Which tone it finds depends on every knob in the loop, so turning one makes the drone slide, jump or break up. The sound engine is that of the '
            '<a href="https://github.com/Synthux-Academy/Audrey-II" color="#b4541a">Audrey II</a> hardware by Synthux Academy (concept and firmware by Nick Donaldson).')]
story += bullets([
    '<b>It drones as soon as it is loaded.</b> Turn Feedback down to stop it, set Notes to Gate, or set Run to Transport.',
    '<b>The note is a direction, not a promise.</b> The loop settles on a whole multiple of the string\u2019s pitch: in tests anywhere from the note itself to more than ten times as high. A lower LowPass and a higher note bring it closer to the note itself. Expect harmonics of the note, not melodies.',
    '<b>Rich or pure.</b> Settings with a longer Body and more reverb often give thick, moving drones. Short, dry settings tend toward a pure whistle.',
    '<b>From the original:</b> pages 1 and 2 up to EchoHalf. <b>Added:</b> notes, Glide, Strike, Release, Drift and Run. Audrey II\u2019s audio input is left out, because this is an instrument plug-in without an audio input.',
])
story += params('Page 1: the loop', [
    ['Pitch', 'A1 56 Hz', 'Pitch of the string, 21 to 523 Hz. Turning it takes over from the last note played.'],
    ['Feedback', '+3.4 dB', 'Gain of the loop, -60 to +12 dB. The drone starts somewhere below 0 dB; more makes it build faster and rougher.'],
    ['Body', '8.8 ms', 'Delay in the loop, 1 to 100 ms. Decides which harmonics fit; long values give dense, slowly shifting clusters. Moves gradually.'],
    ['LowPass', '2033 Hz', 'Low-pass inside the loop. Turn down for a deep, dark drone.'],
    ['HighPass', '72 Hz', 'High-pass inside the loop. Turn up to push the drone to higher harmonics.'],
    ['RevMix', '42 %', 'Reverb inside the loop: it does not only add space, it changes what the loop sings.'],
    ['RevDecay', '53 %', 'Length of the reverb. At 100 % it never dies out.'],
    ['Volume', '70 %', 'Output level, before the final limiter.'],
])
story += params('Page 2: echo and notes', [
    ['EchoSend', '47 %', 'How much goes into the echo.'],
    ['EchoTime', '4.24 s', '0.05 to 5 seconds. Changing it bends the pitch, like tape. It does not follow the tempo.'],
    ['EchoFdbk', '63 %', 'Repeats. Above 100 % the echo grows by itself into saturation.'],
    ['EchoHalf', 'Off', 'The switch of the original: halves the position of EchoTime at once, for a swoop. The time gets about a quarter.'],
    ['Notes', 'Pitch', '<b>Off</b>: ignores notes. <b>Pitch</b>: a note changes the pitch and the drone goes on. <b>Gate</b>: it only sounds while a key is held.'],
    ['Glide', '0.20 s', 'How long the pitch takes to move, 10 ms to 5 s. 0.2 s is the original\u2019s value.'],
    ['Strike', '30 %', 'A burst of noise into the string at each note, so it answers at once. 0 = the loop has to build up from nothing.'],
    ['Release', '1.00 s', 'Gate mode: how fast the loop and its reverb die after the last key. The echo rings on.'],
])
story += params('Page 3: by itself', [
    ['Drift', '20 %', 'Body, LowPass, HighPass and Feedback wander slowly around their knobs. 0 = they stay put, as on the original.'],
    ['DriftSpd', '40 %', 'How fast: a new direction every 80 seconds at 0 %, about every 1.4 seconds at 100 %.'],
    ['Run', 'Always', '<b>Transport</b>: only while Maschine plays. After Stop it fades out over about 1.5 seconds and starts fresh the next time.'],
])
sp = [['Cathedral', '88 Hz', '+10.6', '79 ms', '2141', '42', '74 / 87', '38 %, 1.60 s, 56 %'],
      ['Cellar', '39 Hz', '+9.8', '36 ms', '386', '23', '61 / 61', '2 %, 4.24 s, 32 %'],
      ['Restless', '62 Hz', '-0.2', '25 ms', '1568', '37', '98 / 50', '70 %, 0.09 s, 30 %'],
      ['Swarm', '53 Hz', '+11.3', '87 ms', '5176', '86', '92 / 59', '18 %, 0.25 s, 22 %'],
      ['Whistle', '83 Hz', '-2.4', '13 ms', '886', '45', '40 / 60', '40 %, 0.66 s, 60 %']]
story += [CondPageBreak(60 * mm), P('Starting points', 'h2'), P('Found by trying 400 random settings and measuring the result. The preview clip plays the default and then these five. The other knobs are at their defaults. Hertz and decibels need not be exact.'),
          table(['Name', 'Pitch', 'Feedb. dB', 'Body', 'LowPass Hz', 'HighPass Hz', 'RevMix / Decay %', 'Echo: send, time, feedback'], sp, [0.13, 0.09, 0.11, 0.09, 0.11, 0.12, 0.14, 0.21])]
story += [P('Audrey II is published under the MIT licence; the reverb falls under the LGPL 2.1. Credits and texts are in the folder "licences". Huiver is not made or endorsed by Synthux Academy.', 'note')]

# ------------------------------------------------------------------ Dreun
story += plugin('Dreun - Kick', '1.1.0', 'Kick drum synthesizer', 'ported from the Open Kick Groove browser page')
story += [P('Dreun makes one kick drum at a time, from two sine oscillators, two noise sources and a drum shell, followed by EQ and drive. It is a port of the browser page "Open Kick Groove": '
            'the same settings give the same kick, so you can design a kick on the page and copy the numbers. Knobs have the page\u2019s ranges and units.')]
story += bullets([
    '<b>Playing.</b> Any note plays the kick. It always plays to its end (four seconds at most); a new hit fades out the previous one. Or set <b>Groove</b> to "4 on floor" for a kick on every beat while Maschine plays.',
    '<b>Knobs act on the next hit</b>, as on the page. Volume, Limiter, Choke and Groove act at once.',
    '<b>Presets</b> overwrite all sound knobs, but not Volume, Vel Var, Groove and Limiter. To get a preset back after changing it, choose another one and return.',
    '<b>Left out:</b> Match, Evolve, Contour mode and Residual. They need a sample to be loaded, which a plug-in without a window cannot do. Use the page to match a sample, with Contour mode and Play residual off, and copy the knob values; the result is then as close as the knobs alone can get.',
    '<b>Output</b> is mono, as on the page.',
])
story += params('Page 1: main', [
    ['Preset', 'Default', 'The page\u2019s seven presets: Default, Deep 909-ish, Tech house, Hardgroove, Knock shell, Long sub, Min. click.'],
    ['Pitch', '60 Hz', 'The pitch the body settles on, 0 to 150 Hz.'],
    ['Decay', '350 ms', 'Length of the body.'],
    ['Sweep', '28 st', 'How far above Pitch the kick starts, in semitones. Negative values start below it.'],
    ['Sweep Time', '45 ms', 'How long the pitch takes to drop.'],
    ['Click', '50 %', 'Level of the click (Noise 1 on the page).'],
    ['Drive', '0 %', 'Saturation.'],
    ['Volume', '-6 dB', 'Output level.'],
])
story += params('Page 2: playing', [
    ['Vel&gt;Level', '0 %', 'How much softer notes are quieter. At 0 velocity does nothing.'],
    ['Vel&gt;Noise', '0 %', 'How much softer notes have less click and tail.'],
    ['Vel&gt;Decay', '0 %', 'How much softer notes are shorter.'],
    ['Vel&gt;Sweep', '0 %', 'How much softer notes have a smaller pitch drop.'],
    ['Vel Var', '0', 'Random variation: every hit is up to this many velocity steps softer. Only heard when one of the four knobs before it is up.'],
    ['Choke', '3 ms', 'How quickly a new hit fades out the previous one.'],
    ['Groove', 'Off', '<b>4 on floor</b>: a kick on every beat while Maschine plays.'],
    ['Limiter', 'On', 'Keeps peaks under -1 dB.'],
])
story += params('Page 3: body (Oscillator 1)', [
    ['Body Level', '100 %', 'Level of the main sine.'], ['Attack', '0 ms', 'Fade-in.'], ['Hold', '0 ms', 'Stays at full level this long before the decay starts.'],
    ['Delay', '0 ms', 'The body starts this much later than the click.'],
    ['Curve', '0 %', 'Shape of the decay: exponential to straight.'],
    ['Break', '100 %', 'Below 100 the level first drops quickly to this fraction, then decays: a short punch on a softer body.'],
    ['Break Time', '50 ms', 'How quick that first drop is.'], ['Phase', '0 deg', 'Where in its wave the sine starts. Changes the attack.'],
])
story += params('Page 4: pitch', [
    ['Shape', '65 %', 'Curve of the sweep: low drops fast at first, high stays up longer and then falls.'],
    ['Knee', '0 %', 'Rounds the point where the sweep reaches the settled pitch.'], ['Sweep Hold', '0 ms', 'Waits at the top before dropping.'],
    ['Drift', '0 st', 'A slow further fall below Pitch (negative: a rise).'], ['Drift Time', '225 ms', 'How slow the drift is.'],
    ['Bounce', '0 %', 'A wobble of the pitch at 16 Hz that dies out, like a loose drum skin.'],
    ['Transpose', '0 st', 'Shifts both oscillators.'], ['Key Track', 'Off', 'On: the note sets the pitch; note 60 (Maschine\u2019s C3) plays Pitch itself.'],
])
story += params('Page 5: Oscillator 2', [
    ['O2 Level', '0 %', 'Level of a second sine.'], ['O2 Mode', 'Ratio', '<b>Ratio</b>: pitch follows Oscillator 1. <b>Fixed Hz</b>: uses O2 Hz.'],
    ['O2 Ratio', '2.00 x', 'Pitch relative to Oscillator 1.'], ['O2 Hz', '60 Hz', 'Pitch in Fixed Hz mode.'],
    ['O2 Decay', '200 ms', 'Its length.'], ['O2 Curve', '0 %', 'Its decay shape.'], ['O2 Sweep', '100 %', 'How much of the pitch sweep it follows.'], ['-', '', 'Unused.'],
])
story += params('Page 6: texture', [
    ['Saw', '0 %', 'Bends the sine toward a saw.'], ['Fold', '0 %', 'Wave folding: metallic overtones.'], ['Square', '0 %', 'Toward a square.'], ['Triangle', '0 %', 'Toward a triangle.'],
    ['Self FM', '0 %', 'The sine modulates itself; negative values lean the other way.'], ['Sync', '0 %', 'Adds a hard-synced copy at a higher pitch.'],
    ['Bits', '16 bits', 'Bit reduction of the whole kick. 16 = off.'], ['Tex Mix', '100 %', 'Mix of the shaped and the plain sine, and of the bit reduction.'],
])
story += params('Page 7: knock', [
    ['Knock', '0 %', 'A short burst of frequency modulation at the start: a woody knock.'], ['Knock Dec', '20 ms', 'Its length.'], ['Knock Ratio', '3.50 x', 'Its speed relative to Pitch.'],
    ['Knock Sweep', '100 %', 'How much it follows the pitch sweep.'], ['Knock&gt;O2', 'Off', 'Also applies it to Oscillator 2.'], ['Texture&gt;O2', 'Off', 'Also applies page 6 to Oscillator 2.'], ['-', '', 'Unused (two slots).'],
])
story += params('Page 8: click (Noise 1)', [
    ['Click Tone', '0 %', 'Darker to brighter.'], ['Click Dec', '8 ms', 'Its length.'], ['Click Filt', 'Off', 'Off, LPF, BPF or HPF.'],
    ['Click Freq', '800 Hz', 'Filter frequency. As in the page\u2019s engine, the filter really works at about half the number shown.'],
    ['Click Slope', '12 dB/oct', 'Steepness of LPF and HPF, 12 to 48.'], ['Click Q', '0.70', 'Sharpness of BPF.'], ['-', '', 'Unused (two slots).'],
])
story += params('Page 9: tail (Noise 2)', [
    ['Tail Level', '0 %', 'Level of a longer noise under the kick.'], ['Tail Tone', '0 %', 'Darker to brighter.'], ['Tail Decay', '350 ms', 'Its length.'],
    ['Tail Filt', 'Off', 'Off, LPF, BPF or HPF.'], ['Tail Freq', '800 Hz', 'Filter frequency (see Click Freq).'], ['Tail Q', '0.70', 'Sharpness of BPF.'], ['-', '', 'Unused (two slots).'],
])
story += params('Page 10: shell', [
    ['Shell', '0 %', 'Level of three resonators that the kick sets ringing, like the shell of a drum.'], ['Shell Pitch', '141 Hz', 'Pitch of the first one.'],
    ['Shell Damp', '50 %', 'How quickly its high tones die out.'], ['Shell Dec', '35 %', 'How long it rings.'], ['Shell Tone', '0 %', 'Darker to brighter.'],
    ['Predelay', '0 ms', 'The shell answers this much later.'], ['Shell Env', '0 %', 'Its pitch starts higher and falls.'],
    ['Shell Mode', 'Lower', '<b>Lower</b>: Ratio 2 and 3 put resonators below Shell Pitch. <b>Higher</b>: above it, as overtones of a drum skin.'],
])
story += params('Page 11: shell resonators', [
    ['Shell 1, 2, 3', 'On', 'Three switches, one per resonator.'], ['Ratio 2', '1.59 x', 'Second resonator relative to the first.'], ['Ratio 3', '2.14 x', 'Third resonator relative to the first.'], ['-', '', 'Unused (three slots).'],
])
story += params('Page 12: EQ', [
    ['HPF', '0 Hz', 'High-pass. Off below 21 Hz.'], ['EQ1 Freq', '100 Hz', 'First bell: frequency.'], ['EQ1 Gain', '0 dB', 'Boost or cut, up to 18 dB.'], ['EQ1 Q', '0.70', 'Narrowness.'],
    ['EQ2 Freq', '1000 Hz', 'Second bell: frequency.'], ['EQ2 Gain', '0 dB', 'Boost or cut.'], ['EQ2 Q', '0.70', 'Narrowness.'], ['LPF', '20000 Hz', 'Low-pass. Fully open = off.'],
])
story += params('Page 13: filter and drive', [
    ['HPF Slope', '12 dB', '6, 12, 18 or 24 dB per octave.'], ['LPF Slope', '12 dB', 'The same for the low-pass.'],
    ['LPF Env', '0 oct', 'Starts the low-pass this many octaves higher (or lower) and lets it fall back.'], ['LPF Env Dec', '100 ms', 'How fast it falls back.'],
    ['Chain', 'EQ&gt;Drive', 'EQ before or after the drive.'], ['Drive Shape', '0 %', 'Soft saturation to hard clipping.'], ['Drive Mix', '100 %', 'Mix of driven and clean.'],
    ['Level', '70 %', 'Level of the kick; part of the preset, unlike Volume.'],
])

# ------------------------------------------------------------------ Gerommel
story += plugin('Gerommel - Rumble', '1.1.0', 'Rumble kick', 'techno kick with a rolling low end')
story += [P('A kick drum plus the rumble that rolls on between the beats. The kick is repeated on fixed parts of the beat, blurred, driven, filtered, and pushed aside whenever the kick returns. It sounds exactly like the Gerommel browser page: the plug-in uses the same engine.')]
story += bullets([
    '<b>Play it with notes</b>, on the beat, or set <b>Kick Seq</b> to 4 on floor. Every note is a kick; how long you hold it makes no difference.',
    '<b>Preset</b> sets nearly all knobs. Volume, Freeze, Duck By, Kick Seq and Key Track stay as they are.',
    '<b>The rhythm of the rumble</b> is in the first four knobs of page 2. Offbeat and Downbeat alone give a pumping bass; all four give rolling 16ths.',
    '<b>Kicks that aren\u2019t on every beat:</b> set <b>Duck By</b> to Kick, so that the rumble makes room only where there is a kick.',
    '<b>Use headphones or real speakers.</b> Most of this is below 200 Hz.',
])
story += params('Page 1: main', [
    ['Preset', 'Offbeat', 'Offbeat, Rolling 16ths, Warehouse, Deep sub, Laid back, Crunch, Acid throat, Endless cloud.'],
    ['Kick', '80 %', 'Level of the kick you hear. The rumble always gets the full kick, so at 0 only the rumble is left.'], ['Rumble', '80 %', 'Level of the rumble.'],
    ['Cutoff', '220 Hz', 'Low-pass filter of the rumble: how dark it is.'], ['Space', '0 %', 'Reverb: smears the repeats into one cloud.'], ['Drive', '20 %', 'Distortion of the rumble.'],
    ['Freeze', 'Off', 'Holds the rumble as it is and lets it hang, for breaks. It also ducks less.'], ['Volume', '-3.0 dB', 'Output level, with a soft limit.']])
story += params('Page 2: repeats and ducking', [
    ['16th 2', '0 %', 'The repeat a quarter of a beat after the kick.'], ['Offbeat', '85 %', 'Half a beat after it.'], ['16th 4', '0 %', 'Three quarters of a beat after it.'], ['Downbeat', '85 %', 'A full beat later: the tail of the kick before.'],
    ['Timing', '+0 ms', 'Shifts all repeats, from 20 ms early to 30 ms late.'], ['Duck', '100 %', 'How far the rumble drops at the kick.'], ['Duck Time', '24 %', 'When it is back, in % of a beat.'],
    ['Duck By', 'Beat', '<b>Beat</b>: it drops on every beat. <b>Kick</b>: only when a kick plays. While Maschine is stopped it always follows the kick.']])
story += params('Page 3: tone of the rumble', [
    ['Resonance', '18 %', 'Peak at the cutoff.'], ['Type', 'Tape', 'Kind of drive: Pure, Tape or Crunch.'], ['Decay', '600 ms', 'Length of the reverb, up to 6 s. Only heard with Space or Freeze.'], ['Damping', '1.5 kHz', 'How dark the reverb becomes.'],
    ['Soften', '500 Hz', 'Takes the click out of the repeats. Higher keeps more of it.'], ['Low Cut', '25 Hz', 'Removes everything below.'], ['Width', '100 %', 'Stereo width of the rumble.'], ['Mono Below', '90 Hz', 'Below this the rumble stays in the middle.']])
story += params('Page 4: the kick', [
    ['Pitch', '48 Hz', 'Where the kick ends up.'], ['Sweep', '+34 st', 'How far above that it starts.'], ['Sweep Time', '26 ms', 'How fast it drops.'], ['Kick Decay', '340 ms', 'Its length.'],
    ['Punch', '35 %', 'The click at the start.'], ['Kick Drive', '25 %', 'Distortion of the kick.'], ['Kick Seq', 'Off', '<b>4 on floor</b>: a kick on every beat while Maschine plays. Notes keep working.'], ['Key Track', 'Off', 'On: the note sets the pitch. Note 60 (C3 in Maschine) plays the pitch of the Pitch knob.']])
story += [P('The idea comes from xRumbleVersio by Nicolas Boureau, a firmware for the Noise Engineering Versio. The engine is newly written and contains none of its code. Verified on the Maschine+ itself.', 'note')]

# ------------------------------------------------------------------ Diep
story += plugin('Diep - 808 Bass', '1.1.0', 'Bass synthesizer', 'the 808 kick as a playable bass')
story += [P('The kick of the TR-808 is one resonator that is hit by a very short pulse and then rings as a nearly pure sine. Diep is a playable version of that idea. Let it ring as long as a key is held and it is a sine bass; '
            'add Punch and Click and it is a kick; anything in between is possible. It plays one note at a time.')]
story += bullets([
    '<b>Distortion that keeps the lows.</b> Diep works out how much bass tone the distortion makes, takes exactly that out and puts the clean tone back. With Lock on, the bass tone changed by at most 0.03 dB in tests with every type and drive setting (Squash at 0).',
    '<b>Sliding.</b> Play a note while the previous one is still held: the pitch glides there without a new hit. In a pattern, let the notes overlap.',
    '<b>Presets</b> overwrite all knobs except Volume. To get a preset back after changing it, choose another one and return.',
    '<b>Same sound as the browser page.</b> Both use the same code; copy the values from the page. "Dive time" on the page is DiveTime here.',
    '<b>Output</b> is mono, with a limiter at -0.5 dB that only catches peaks.',
])
story += params('Page 1: the note', [
    ['Preset', 'Pure sine', 'Pure sine, Classic kick, Long 808, Kick bass, Warm growl, Raw fuzz, Folded steel, Split octave, Broken cone, Dive bomb.'],
    ['Gate', 'Hold', '<b>Hold</b>: sounds while the key is held. <b>One-shot</b>: always rings out like a drum; Sustain and Release do nothing.'],
    ['Glide', '60 ms', 'Time of a slide.'],
    ['Attack', '0 ms', 'At 0 the pulse hits the resonator. Higher values fade the note in.'],
    ['Decay', '1.50 s', 'Time to fall by 60 dB, 0.05 to 10 s. Only heard with Sustain below 100 % or in One-shot.'],
    ['Sustain', '100 %', 'Level while the key is held.'],
    ['Release', '0.08 s', 'Fade after the key.'],
    ['Volume', '-6 dB', 'Output level.'],
])
story += params('Page 2: the kick', [
    ['Punch', '0 st', 'How far above the note the pitch starts. The 808 jumps more than an octave: try 16.'],
    ['DiveTime', '6 ms', 'How long it stays up. About 6 ms is the 808; 100 ms or more is a dive.'],
    ['Sigh', '0 st', 'A last, slow fall of the pitch.'],
    ['Click', '0 %', 'The pulse itself, heard as a tick.'],
    ['ClickTone', '1500 Hz', 'Brightness of the click.'],
    ['Retrig', 'Clean', '<b>Clean</b>: every hit the same. <b>Analog</b>: a hit adds to what still rings, so hits differ a little.'],
    ['Vel&gt;Level', '50 %', 'How much softer notes are quieter.'],
    ['Vel&gt;Punch', '30 %', 'How much softer notes have less punch and click.'],
])
story += params('Page 3: the dirt', [
    ['Drive', '0 %', 'Gain into the distortion. At 0 the other knobs here do nothing.'],
    ['Type', 'Warm', '<b>Warm</b>, <b>Hard</b> (clipping), <b>Fold</b> (metallic), <b>Octave</b> (rectifier, an octave up), <b>Crush</b> (coarse steps).'],
    ['Dirt', '60 %', 'Level of the overtones the distortion adds.'],
    ['Squash', '0 %', 'Keeps the bass tone up while the note decays, as an ordinary distortion does. It only ever makes it louder.'],
    ['Bias', '0 %', 'Makes the distortion lopsided: fuller or thinner, spluttery at the ends.'],
    ['Edge', '6000 Hz', 'Low-pass on the overtones only.'],
    ['Bite', '0 %', 'Resonance at Edge.'],
    ['Lock', 'On', 'Off: an ordinary distortion that may eat the bass tone. Fold and Octave show the difference best.'],
])
story += params('Page 4', [['Tune', '0 st', 'Transpose, two octaves up or down.']])

# ------------------------------------------------------------------ Rondzing
story += plugin('Rondzing - Feedback', '1.1.0', 'Physical-modelling synthesizer', 'ported from the Rondzing feedback synth browser page')
story += [P('Rondzing hits, scrapes, bows or blasts a wooden bar or a steel spring. The sound then goes through a spring tank that feeds back into itself, a contact microphone with saturation, and a reverb chamber. '
            'It makes drums, basses, creaks and drones. The same settings sound the same as on the page, so you can design a sound there and copy the values.')]
story += bullets([
    '<b>Playing.</b> Up to eight notes at once, or one with Voices on Mono. With Organic up, every hit is a little different.',
    '<b>A scrape goes on after its note</b>, as on the page. Stop it with Kill, by pressing Stop on Maschine, or for good with Linger off.',
    '<b>High Feedback keeps the tank ringing</b> by itself, for example in the preset Runaway tank. Kill silences it.',
    '<b>Presets</b> overwrite pages 1 to 3, Output included, because the presets are balanced with it. Page 4 stays as it is. To get a preset back after changing it, choose another one and return.',
    '<b>Left out:</b> the play surface. Rub and Grip replace dragging over it.',
])
story += params('Page 1: exciter', [
    ['Preset', 'Floor knock', 'Floor knock, Hollow log, Stairwell drop, Dropped slinky, Dry hinge, Night shift, Runaway tank, Fuse bass.'],
    ['Exciter', 'Strike', '<b>Strike</b>: a hit. <b>Scrape</b>: irregular teeth. <b>Bow</b>: swells in while the note is held. <b>Burst</b>: crackling noise.'],
    ['Force', '90 %', 'How hard. Also makes the exciter livelier.'],
    ['Decay', '40 ms', 'Length of the exciter, 4 ms to 2 s. The body itself rings on: see Ring.'],
    ['Tone', '24 %', 'Dark to bright; for Scrape also slow to fast.'],
    ['Node', '46 %', 'Where the body is touched. Changes which overtones sound.'],
    ['Body', 'Wood', '<b>Wood</b>: a bar. <b>Spring</b>: more metallic, high tones ring longer.'],
    ['Output', '+1.0 dB', 'Level, -24 to +12 dB. Peaks are rounded off.'],
])
story += params('Page 2: resonator and voices', [
    ['Pitch', '-9.0 st', 'Transpose, two octaves up or down.'],
    ['Stiffness', '10 %', 'Stretches the overtones: more bell-like.'],
    ['Ring', '450 ms', 'How long the body rings, 40 ms to 6 s.'],
    ['Pitch Drop', '14.0 st', 'Every note starts this much higher and falls quickly, like a drum.'],
    ['Organic', '12 %', 'Random differences per hit in pitch, touch point, tone and level.'],
    ['Filter', 'Off', 'Left of the middle a low-pass (LP), right of it a high-pass (HP).'],
    ['Voices', 'Mono', '<b>Poly</b>: up to eight notes. <b>Mono</b>: one.'],
    ['Key Track', 'Track', '<b>Fixed</b>: every note has the same pitch, for drums.'],
])
story += params('Page 3: tank, drive and space', [
    ['Tank Mix', '8 %', 'Level of the spring tank.'],
    ['Tension', '35 %', 'Tight springs answer faster and brighter.'],
    ['Feedback', '12 %', 'How much the tank feeds itself. High values keep ringing.'],
    ['Contact', '28 %', 'The thin, honky colour of a contact microphone.'],
    ['Grit', '42 %', 'Saturation. It comes after the tank, so it also thickens the echoes.'],
    ['Chamber', '10 %', 'Level of the reverb.'], ['Size', '35 %', 'Size and length of the reverb.'],
    ['Kill', '-', 'Turn to <b>Kill</b> to silence everything at once, echoes included. Turn it back before you use it again.'],
])
story += params('Page 4: playing', [
    ['Rub', '0 %', 'Rubs the body while notes are held; higher is faster.'],
    ['Grip', '50 %', 'Pressure of the rub: light and hissy to firm and squeaky.'],
    ['Wheel', '0 %', 'The page\u2019s modulation wheel: more force, tension and feedback at once.'],
    ['Bend', '0.00 st', 'Pitch bend, two semitones either way.'],
    ['Sustain', 'Off', 'On: notes are held as with a pedal.'],
    ['Linger', 'On', 'Off: a scrape stops after its note instead of going on.'],
])
story += [P('A keyboard\u2019s wheel, pitch bend and pedal are linked to Wheel, Bend and Sustain, and the wheel works on the Maschine+. '
            'The page describes itself as an independent rebuild of the sound engine of ACOPLE Lite by Lihuel Sosa, not affiliated with it.', 'note')]

# ------------------------------------------------------------------ Gloed
story += plugin('Gloed - Dub Chords', '1.3.0', 'Dub chord synthesizer', 'stabs, echo and glow')
story += [P('One key plays a whole chord, which goes through drive, a moving filter, a tape echo, a plate and a slow wash. By itself it plays a pattern of stabs in Maschine\u2019s tempo. The name is Dutch for glow.')]
story += bullets([
    '<b>Start with Patch.</b> It sets nearly all knobs. Pattern, Root, Volume, Seed and Clock stay as they are.',
    '<b>Its own pattern or yours:</b> with Pattern on it plays the Root note in the chosen Rhythm. Set it to Off to play from pads or a Maschine pattern. Notes also work while the pattern runs.',
    '<b>Your own chord:</b> set <b>Learn</b> to Learn, play two to four notes, set it back to Off, and set <b>Chord</b> to Learned. The lowest note counts as the root. The chord is saved with the project.',
    '<b>Long echoes:</b> Feedback above about 100 % keeps going by itself, but doesn\u2019t run away. <b>Clear</b> silences everything at once; set it back before using it again.',
])
story += params('Page 1: main', [
    ['Patch', 'Low stab', 'Low stab, Long weather, Tight fifths, Breathing room, Plain, Under water, Tin roof, Ghost ship, Night bus, Glow. <b>Dark ones</b>, in the line of Low stab: Deep stab, Basement, Embers, Night shift, Black tide, Iron door, Last train, Undertow, Smoke, Dead calm.'],
    ['Pattern', 'On', 'The built-in pattern, on or off.'], ['Root', 'F1', 'The note the pattern plays, E0 to E3.'], ['Cutoff', '340 Hz', 'The filter: the knob to move while playing.'], ['Resonance', '40 %', 'Peak at the cutoff.'],
    ['Decay', '220 ms', 'Length of the stab.'], ['Feedback', '74 %', 'How long the echo repeats.'], ['Volume', '-4.0 dB', 'Output level. A limiter keeps peaks under -0.5 dB.']])
story += params('Page 2: pattern', [
    ['Rhythm', '4 and 11', '<b>Generated</b> makes one from the knobs below. The others are fixed, and Hits can only thin them out: 4 and 11, One, Off-beats, One late, Tresillo, Sixteenths, Two four, Answer, Rolling, 3 and 11, 3 11 15, 7 and 15, 3-3-2, Bubble, Between, Early turn, Every 3, Every 5. See the table at the end.'],
    ['Length', '1 bar', '1, 2, 3, 4, 6 or 8 bars. It also plays in full when Maschine loops one bar.'], ['Hits', 'Auto', 'Stabs in the <b>whole pattern</b>, 1 to 32, for every rhythm: with Length at 8 bars, 1 gives one stab in 8 bars. They are spread over the bars. <b>Auto</b>: the rhythm as it is, or three per bar for Generated.'], ['Syncopate', '60 %', 'For Generated: moves stabs from the beat to the steps between.'],
    ['Variation', '0 %', 'With more than one bar: how much the later bars differ from the first.'], ['Evolve', '0 %', 'Each time the pattern has come round, some stabs move.'],
    ['Gate', '0.7 steps', 'How long the key is held, in 16ths.'], ['Seed', '1', 'Another pattern, 1 to 99.']])
story += [P('Gloed does the job of the Radiance browser page, but it is a new instrument and doesn\u2019t sound identical. The page\u2019s sound comes from the plug-ins Radiance and Enforcement by Vartio, whose terms don\u2019t allow copying; none of their code is used. The generated patterns are the same as on the page, and the first five patches start from its settings.', 'note')]
story += params('Page 3: chord and envelope', [
    ['Chord', 'Minor 9', 'Single, Minor, Minor 7, Minor 9, Sus4 add9, Fifth, Minor 11, Major 7, Sus2, Learned.'], ['Inversion', '0', 'Moves the lowest notes up an octave, 0 to 3.'],
    ['Blend', '20 %', 'From sawtooth to square.'], ['Detune', '11 ct', 'Width and beating between the oscillators.'], ['Sub', '30 %', 'A sine an octave below every note.'],
    ['Attack', '2.0 ms', 'How fast the sound starts.'], ['Sustain', '8 %', 'Level while a key is held.'], ['Release', '180 ms', 'How long it rings after the key.']])
story += params('Page 4: filter and movement', [
    ['FilterType', 'Low-pass', 'Low-pass, Band-pass or High-pass.'], ['Drive', '+6.0 dB', 'Saturation before the filter.'], ['EnvAmount', '2.3 oct', 'How far each stab opens the filter.'], ['EnvDecay', '140 ms', 'How fast it closes again.'],
    ['LFO Rate', '0.06 Hz', 'Speed of the slow filter movement. It follows the position in the song, so a song always sounds the same.'], ['LFO Depth', '1.1 oct', 'Its size.'], ['LFO Shape', 'Sine', 'Sine, or Drift: random.'], ['Swing', '50 %', '50 % is straight, 66 % a triplet feel.']])
story += params('Page 5: tape echo', [
    ['EchoTime', '3/16', 'From 1/16 to 1/1, or Free. Turning it bends the pitch, as with tape.'], ['FreeTime', '375 ms', 'The time when EchoTime is Free.'], ['Send', '62 %', 'How much goes into the echo.'], ['EchoTone', '1.9 kHz', 'Each repeat gets darker.'],
    ['EchoLow', '150 Hz', 'Each repeat gets thinner.'], ['EchoDrive', '25 %', 'Tape saturation in the repeats.'], ['Wow', '32 %', 'Unsteady tape speed.'], ['Cross', '0 %', 'Repeats jump from left to right.']])
story += params('Page 6: space and pump', [
    ['Plate', '42 %', 'Level of the reverb behind the echo.'], ['Size', '72 %', 'Its length.'], ['Damp', '50 %', 'How dark it is.'], ['Wash', '14 %', 'A second, longer and darker reverb over everything.'], ['WashDecay', '60 %', 'Its length.'],
    ['WetLow', '130 Hz', 'Keeps the lows out of echo and plate.'], ['Pump', '0 %', 'Drops on every beat, as if a kick pushed it aside.'], ['PumpShape', '2.0 x', 'Higher comes back faster.']])
story += params('Page 7: dirt and tools', [
    ['Hiss', '30 %', 'Noise, only while the music plays.'], ['Crackle', '25 %', 'Vinyl ticks, only while the music plays.'], ['Level', '-2.0 dB', 'Makes the patches equally loud. Use Volume for your mix.'], ['Dry', '100 %', 'The chord itself. At 0 only echo and space are left.'],
    ['Width', '100 %', 'Stereo width; 0 is mono.'], ['Learn', 'Off', 'See above.'], ['Clear', '-', 'See above.'], ['Clock', 'Host', '<b>Free</b>: plays at Maschine\u2019s tempo, also while it is stopped.']])
rows = [['4 and 11', '4, (7), 11', 'Browser page'], ['One', '3', 'Browser page'], ['Off-beats', '3, 7, 11, 15', 'Between the kicks; the reggae skank'], ['One late', '1, (8)', 'Browser page'], ['Tresillo', '1, 4, 7', 'The 3-3-2 figure, once'],
    ['Sixteenths', '3, (6), 7, 11, (14), 15', 'Browser page'], ['Two four', '5, 13', 'With the clap'], ['Answer', '4, (14), 15', 'Own'], ['Rolling', '3, (4), 7, (10), 11, 15, (16)', 'Own'],
    ['3 and 11', '3, 11', 'Step Atlas: dub techno, groove A'], ['3 11 15', '3, 11, 15', 'Step Atlas: dub techno, variation B'], ['7 and 15', '7, 15', 'The \u201cand\u201d of 2 and 4 (Lessons in Live)'], ['3-3-2', '1, 4, 7, 9, 12, 15', 'Tech house (Soda Music)'],
    ['Bubble', '(3), 5, (7), (11), 13, (15)', 'Reggae organ: chop on 2 and 4, soft upbeats (Berklee)'], ['Between', '4, (8), 10, (14)', 'Own: nothing on the beat, only 16ths next to it'], ['Early turn', '3, 11; every second bar 3, 10', 'Own: one stab a 16th early. Needs 2 bars or more'],
    ['Every 3', '1, 4, 7, 10, 13, 16, and on', 'Own: crosses the bar line. Length 3 or 6 fits best'], ['Every 5', '1, 6, 11, 16, and on', 'Own: the same with 5 steps']]
story += [CondPageBreak(60 * mm), P('The rhythms', 'h2'), P('Steps are 16ths, 1 to 16; the kicks of a four-on-the-floor beat are on 1, 5, 9 and 13. Soft stabs are in brackets. Own means: made for Gloed, not taken from a source or a record.'), table(['Rhythm', 'Steps', 'Where it comes from'], rows, [0.17, 0.33, 0.50]), Spacer(1, 2 * mm)]
story += [P('Verified on the Maschine+ itself. Older projects sound the same, but automation of Patch, Hits or Rhythm has to be set again.', 'note')]

# ------------------------------------------------------------------ Zwaar
story += plugin('Zwaar - Bass', '1.4.0', 'Bass synthesizer', 'one sound: fat, heavy, overdriven')
story += [P('Zwaar is not a generator: play it with notes, like any other instrument. It is monophonic. The last key pressed sounds, overlapping notes glide into each other, and letting go of a key returns to the one still held. '
            'It plays best in the lowest two octaves. Velocity matters: play hard for more grit, soft for a rounder note.')]
story += [P('How the sound is made', 'h2')]
story += bullets([
    '<b>Distorted part.</b> Three detuned saws and a sine one octave up, tuned 18 cents sharp so it beats slowly against the rest. They pass a resonant low-pass, an asymmetric overdrive, a wave folder and a third, gentle saturation. This part is cut below 70 Hz and is stereo.',
    '<b>Clean sub.</b> Underneath sits a steady, nearly clean sine at the note\u2019s pitch, in mono. It keeps the bottom solid while the edges are rough.',
    '<b>Movement.</b> The pitch of the whole sound drifts a few cents, and the level going into the distortion drifts and follows velocity, so the harmonics keep moving.',
])
story += params('Page 1: the sound', [
    ['Weight', '80 %', 'Level of the clean sub sine at the note\u2019s pitch.'],
    ['Dirt', '60 %', 'Overdrive and folding amount.'],
    ['Growl', '45 %', 'Cutoff of the filter in front of the distortion, 70 Hz to 4.5 kHz. Higher notes open it a little more.'],
    ['Bite', '50 %', 'How far each new note opens that filter.'],
    ['Detune', '45 %', 'Spread of the three saws, 4 to 44 cents each way.'],
    ['Motion', '35 %', 'Slow drift of pitch, saturation, detune and filter. 0 = static. At 100 % the pitch wanders up to about 14 cents either way.'],
    ['Glide', '35 %', 'Slide time between overlapping notes, 2 ms to 0.5 s.'],
    ['Volume', '70 %', 'Output level.'],
])
story += params('Page 2: shaping', [
    ['Attack', '30 %', 'Amplitude attack, 1 ms to 0.5 s. Default about 45 ms.'],
    ['Release', '45 %', 'Amplitude release, 5 ms to 2 s. Default about 0.4 s.'],
    ['Decay', '45 %', 'How fast the filter closes again after a note starts, 30 ms to 1.2 s.'],
    ['Reso', '35 %', 'Resonance of the filter in front of the distortion.'],
    ['Tone', '50 %', 'Low-pass after the distortion, 700 Hz to 9 kHz: dull to fizzy. Affects the distorted part only.'],
    ['Width', '30 %', 'Stereo spread of the distorted part. 0 = mono. The sub is always mono.'],
    ['Crush', '0 %', 'Sample-rate reduction of the distorted part. 0 = off.'],
    ['Octave', '0', 'Transposes by -2, -1, 0 or +1 octaves.'],
])
story += params('Page 3: extras', [
    ['Upper', '50 %', 'Level of the sharp octave sine.'],
    ['Noise', '15 %', 'Noise ground into the distorted part. It follows the level of the sound.'],
    ['Space', '20 %', 'A small dark room on the distorted part. The sub stays dry.'],
    ['LowPass', '100 %', 'Final 24 dB per octave low-pass on the whole sound, sub included. 100 % = open (off). 80 % = 5.9 kHz, 60 % = 1.7 kHz, 40 % = 485 Hz, 25 % = 190 Hz.'],
    ['SubOct', '0 %', 'A second clean sine one octave below the note. 0 = off. It fades out when it would fall below about 20 to 28 Hz: it works for notes from roughly 55 Hz upward and is silent for notes below about 40 Hz.'],
])
story += [P('Tips', 'h2')]
story += bullets([
    '<b>More sub bass.</b> Weight to 100. SubOct up, for notes of 55 Hz and higher. Play an octave lower or set Octave to -1. LowPass down to remove what sits on top.',
    '<b>Level.</b> With LowPass engaged, peaks rise by up to 0.7 dB. At Volume 100 % that can go slightly over full scale; back Volume off a little.',
    '<b>Ducking against the kick</b> is not built in, because Zwaar cannot hear the kick. Use a side-chained compressor in Maschine after Zwaar, or a slower Attack.',
])

# ------------------------------------------------------------------ KROES
story += plugin('KROES - Synth', '1.3.0', 'Synthesizer', '825 factory presets, played with notes')
story += [P('The KROES synth as a VST3 instrument, with all 825 factory presets built in. Play it with notes on any MIDI channel, with velocity; mod wheel, pitch bend, sustain and aftertouch work too. '
            'It was built and tested separately from the other plug-ins in this set; its own README, test results and source are included in the package.')]
story += params('Page 1: sound', [
    ['Category', 'Bass', 'One of 12: Kick, Drums, Percussion, Kit, Bass, Lead, Keys, Pad, Strings, Choir, Bed, Effects.'],
    ['Preset', 'first', 'A preset in that category, shown by name. 101 positions; in smaller categories the last positions repeat the last preset.'],
    ['Macro 1-4', '0 %', 'The preset\u2019s own macros, shown with their names (for example "Tone 40%"), or "-" if the preset has none there. 0 = the preset as made.'],
    ['Wheel', '0 %', 'The mod wheel (MIDI CC1). It adds to the macro the preset gives the wheel.'],
    ['Volume', '0 dB', 'From off to +12 dB.'],
])
story += [P('<b>Pages 2 and 3 are relative.</b> In the middle a knob shows "preset" ("0 st" for Tune) and leaves the preset as made; left gives less, right gives more. '
            'A knob does nothing in a direction where the preset is already at the end. Changing the preset keeps every knob where it is: to hear a preset as made, put pages 2 and 3 back in the middle and the macros at 0.', 'note')]
story += params('Page 2: shape', [
    ['Tune', '0 st', '\u00b124 semitones. The Noise Plethora "program" sounds don\u2019t follow it.'],
    ['Attack', 'preset', 'From 1/16 of the preset\u2019s attack to 16 times longer, plus up to 1.5 s of fade-in.'],
    ['Decay', 'preset', 'Every decay in the sound, 1/8 to 8 times. A one-shot\u2019s length moves with it.'],
    ['Release', 'preset', 'Release of the amp and modulation envelopes, 1/8 to 8 times.'],
    ['Cutoff', 'preset', '\u00b15 octaves. A sound without a filter gets a clean low-pass when you turn left.'],
    ['Resonance', 'preset', 'From none to almost self-oscillating.'],
    ['Drive', 'preset', 'The voice\u2019s drive, if the preset has one, and the master drive.'],
    ['Glide', 'preset', 'Portamento up to 1 s, on mono and drone sounds, between overlapping notes.'],
])
story += params('Page 3: effects', [
    ['Echo', 'preset', 'Send to the echo.'],
    ['Echo time', 'preset', '"preset", or a note value from 1/16 to 1/2 (dotted and triplet too), synced to the host tempo.'],
    ['Feedback', 'preset', 'Echo feedback. Fully right it slowly runs away, dub style.'],
    ['Space', 'preset', 'Send to the first reverb.'],
    ['Spring', 'preset', 'Send to the spring reverb.'],
    ['Character', 'preset', 'How much of the sound goes through the Dark Tech drive chain.'],
    ['Width', 'preset', 'Stereo width. Most presets are already fully wide, so this mostly narrows.'],
    ['Velocity', 'preset', 'How much the level follows velocity.'],
])
story += params('Page 4: MIDI (not automatable)', [
    ['Pitch bend', '+0', 'The bend range is set per preset.'],
    ['Sustain', 'off', 'MIDI CC64.'],
    ['Pressure', '0 %', 'Channel aftertouch, routed wherever the preset sends it (usually the filter).'],
    ['-', '', 'Unused (five slots).'],
])
story += [P('Good to know', 'h2')]
story += bullets([
    '<b>Changing preset while playing.</b> Notes still sounding ring on with their own sound but pass through the new preset\u2019s effects and level, so a tail can jump in level. New notes wait until the new preset is ready, which is usually one audio block.',
    '<b>First use of print-based presets</b> (chord pads, metal and haze beds, granular pads) takes longer, up to about a quarter of a second; after that they are cached.',
    '<b>Latency</b> is 6 ms, from the master limiter\u2019s look-ahead, and is reported to the host.',
    '<b>CPU.</b> On average about 2-3 % of one desktop core; the heaviest chord pads much more. On the Maschine+ expect roughly 4-5 times as much.',
    '<b>Saved state</b> keeps every knob plus the preset\u2019s file name.',
])

# ------------------------------------------------------------------ Knijp
story += plugin('Knijp - Compressor', '1.0.2', 'Effect: compressor and limiter', 'fourteen types, ported from FCompressor by Sean Funk')
story += knijp_chapter.chapter(P, bullets, table, params)      # its text is in the folder of Knijp, which has its own licence

# ------------------------------------------------------------------ about the maker
# Facts come from www.jeroenvanzutphen.nl (home, about, studio, projects and ai pages, read on 27 December 2026).
def site(path, text): return '<a href="https://www.jeroenvanzutphen.nl/%s" color="#b4541a">%s</a>' % (path, text)# ------------------------------------------------------------------ GerommelFX
story += plugin('GerommelFX - Rumble', '1.0.2', 'Effect', 'rumble from a kick that is already there')
story += [P('The rumble of Gerommel without its kick drum. Load it after an instrument, such as Dreun, a kick sample, or a whole drum groove, and it makes the rumble from the kick it hears.')]
story += bullets([
    '<b>On a kick by itself</b> it works straight away. The kick comes out as loud as it went in; very loud peaks are softly limited.',
    '<b>On a whole drum groove</b> turn <b>Listen</b> to about 100 Hz. The rumble then comes from the kick and not from hats and claps. You still hear the groove unfiltered.',
    '<b>Kicks that aren\u2019t on every beat:</b> set <b>Duck By</b> to Kick. With a groove, Listen matters even more then.',
    '<b>Only the rumble:</b> set Kick to 0, for instance to record it as a separate sound.',
])
story += [P('Pages 1 to 3 are the same as in Gerommel, with the same presets; see that chapter. Two things differ on page 1: <b>Kick</b> is the level of the sound that comes in, and <b>Volume</b> starts at +1.9 dB. Presets leave Volume, Freeze, Duck By and page 4 alone.')]
story += params('Page 4: input', [
    ['Gain', '+0.0 dB', 'How loud the input goes into the rumble. More gives more distortion. What you hear of the kick itself doesn\u2019t change.'],
    ['Listen', 'Everything', 'Low-pass in front of the rumble, from 60 Hz. About 100 Hz picks the kick out of a drum groove.'],
    ['Bypass', 'Off', 'On: the input, untouched.']])
story += [P('In a computer test on fifteen Kelder grooves with Duck By at Kick and Listen at 100 Hz, it found every kick; with Listen fully open it found them in only one. Verified on the Maschine+ itself.', 'note')]


story += [PageBreak(), P('About the maker', 'h1'), P('Jeroen van Zutphen \u00b7 ' + site('', 'www.jeroenvanzutphen.nl'), 'tag')]
story += [P('MrJeroen is the name Jeroen van Zutphen uses for these plug-ins. Jeroen is an architect, jazz pianist, composer and studio owner, and calls himself a harmony freak. '
            'He makes music in his own studio, the ' + site('studio/', 'Anomalous Audio Attic') + ', where beats, jazz harmony and noise are all welcome.'),
          P('He also builds his own equipment. His ' + site('projects/projects.html', 'projects page') + ' shows overdrives, filters, delays, mixers and a DSP box based on the Bela board.')]
story += [P('On the website', 'h2'),
          P('www.jeroenvanzutphen.nl collects the things that keep him busy: music, the studio, hardware and software. The ' + site('ai/', 'experiments page') + ' is the place to go next if you like these plug-ins. '
            'Most of what is there runs in a web browser, with nothing to install:')]
story += bullets([
    '<b>Music that makes itself.</b> ' + site('ai/dj/index.html', 'The Endless Set') + ' composes and mixes electronic sets without end. Other pages generate dub techno, ambient, funk, broken beats and more.',
    '<b>Relatives of these plug-ins.</b> ' + site('ai/kick/index.html', 'Open Kick Groove') + ' is the page Dreun is based on, and ' + site('ai/veldwerk/', 'Veldwerk') + ' simulates field recordings in the browser.',
    '<b>Tools for hardware.</b> Among them are the ' + site('ai/303/index.html', 'TD-3 Acid Injector') + ' for the Behringer TD-3 and the ' + site('ai/system8/index.html', 'SYSTEM-8 Bank Manager') + ' for the Roland SYSTEM-8.',
    '<b>Live visuals.</b> The ' + site('ai/max/', 'Scene Player') + ' shows animated scenes that react to your music and can follow MIDI clock, so it can run next to the Maschine+.',
    '<b>Games and other visuals</b>, for when the music is running.',
])
story += [P('The plug-ins in this manual can be downloaded from the same page, under Other tools. His music is on ' '<a href="https://soundcloud.com/vanzea" color="#b4541a">soundcloud.com/vanzea</a>.')]
story += [P('Source code and licence', 'h2'),
          P('The plug-ins and their source code are on <a href="https://github.com/vanzea/Native-Instruments-Maschine-Plus-Plugins" color="#b4541a">GitHub</a>, under the MIT licence: '
            'you may use, change and share them, also commercially, as long as the copyright notice stays with them. They come without warranty. '
            'Knijp is the exception: the plug-in and its chapter in this manual fall under the GPL 3, so whoever shares it must share its source too. Parts made by others keep their own licence; Huiver\u2019s reverb falls under the LGPL 2.1. The texts are in the folder "licences".'),
          P('Built with the Steinberg VST3 SDK (MIT). VST is a trademark of Steinberg Media Technologies GmbH; Maschine is a trademark of Native Instruments. Neither company made or endorses these plug-ins.', 'note')]

# ------------------------------------------------------------------ page furniture
def furniture(c, doc):
    c.saveState()
    c.setFont('Body', 7.6); c.setFillColor(DIM)
    c.drawString(18 * mm, 11 * mm, 'MrJeroen plug-ins \u00b7 manual')
    c.drawRightString(A4[0] - 18 * mm, 11 * mm, 'Page %d' % doc.page)
    c.setStrokeColor(LINE); c.setLineWidth(0.4); c.line(18 * mm, 15 * mm, A4[0] - 18 * mm, 15 * mm)
    c.restoreState()

doc = BaseDocTemplate('MrJeroen-plugins-manual.pdf', pagesize=A4, leftMargin=18 * mm, rightMargin=18 * mm, topMargin=17 * mm, bottomMargin=20 * mm,
                      title='MrJeroen plug-ins - manual', author='Jeroen van Zutphen', subject='Slagwerk, Lood, Storing, Vettigheid, Kelder, Veldwerk, Huiver, Dreun, Gerommel, Diep, Rondzing, Gloed, Zwaar, KROES, Knijp and GerommelFX for the Maschine+')
doc.addPageTemplates([PageTemplate(id='p', frames=[Frame(doc.leftMargin, doc.bottomMargin, doc.width, doc.height, id='f', leftPadding=0, rightPadding=0, topPadding=0, bottomPadding=0)], onPage=furniture)])
doc.build(story)
print('built')
