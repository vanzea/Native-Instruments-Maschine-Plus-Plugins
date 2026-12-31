#!/usr/bin/env python3
"""Builds the Knijp manual (reportlab). The tables per type come from controls.json, which
tools/list_controls prints from the engine itself.
Copyright (C) 2026 Jeroen van Zutphen. Licence: GPL-3.0."""
import json
from reportlab.lib.pagesizes import A4
from reportlab.lib.units import mm
from reportlab.lib import colors
from reportlab.lib.styles import ParagraphStyle
from reportlab.lib.enums import TA_LEFT
from reportlab.platypus import BaseDocTemplate, PageTemplate, Frame, Paragraph, Spacer, Table, TableStyle, PageBreak, KeepTogether, CondPageBreak
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont

F = '/usr/share/fonts/truetype/dejavu/'
pdfmetrics.registerFont(TTFont('Body', F + 'DejaVuSans.ttf'))
pdfmetrics.registerFont(TTFont('Body-Bold', F + 'DejaVuSans-Bold.ttf'))
pdfmetrics.registerFont(TTFont('Body-Italic', F + 'DejaVuSans-Oblique.ttf'))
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


def params(title, rows):
    return [CondPageBreak(38 * mm), P(title, 'h2'), table(['Knob', 'Start', 'What it does'], rows, [0.16, 0.13, 0.71])]
def link(url, text): return '<a href="%s" color="#b4541a">%s</a>' % (url, text)
def x(s): return s.replace('&', '&amp;').replace('<', '&lt;').replace('>', '&gt;')
T = json.load(open('controls.json'))
story = [Spacer(1, 6 * mm), P('Knijp', 'title'), P('A compressor with fourteen types &nbsp;\u00b7&nbsp; version 1.0.0 &nbsp;\u00b7&nbsp; VST3 effect for the Native Instruments Maschine+ &nbsp;\u00b7&nbsp; 31 December 2026', 'sub'),
    P('By <b>Jeroen van Zutphen</b> &nbsp;\u00b7&nbsp; ' + link('https://www.jeroenvanzutphen.nl', 'www.jeroenvanzutphen.nl') + '<br/>Audio engine: <b>FCompressor</b> by Sean Funk &nbsp;\u00b7&nbsp; ' + link('https://github.com/Snipet/FCompressor', 'github.com/Snipet/FCompressor')),
    P('Knijp (Dutch for \u201csqueeze\u201d) makes loud parts softer, so a sound becomes more even, denser or punchier. It contains fourteen classic kinds of compressor and limiter, from a clean digital one to FET, optical, tube and diode-bridge circuits, all with the same knobs. There are %d presets.' % sum(len(t['p']) for t in T)),
    P('Install on the Maschine+', 'h2')]
story += bullets(['Copy the folder <b>Knijp.vst3</b> to <b>Native Instruments/VST</b> on the SD card.', 'On the unit: <b>Settings > ADVANCED</b>, switch <b>Custom VSTs</b> on and press <b>RESCAN</b>.',
    'Knijp is an effect: load it in a slot <b>after</b> the instrument of a sound, or on a group or the master. TYPE Effect, FORMAT VST3, VENDOR MrJeroen.'])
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
story += [P('Status: tested on a computer, not yet on the Maschine+ itself.', 'note'), PageBreak(), P('The knobs', 'h1'), P('The values under Start belong to the type Clean', 'tag')]
story += params('Page 1: compressor', [
    ['Preset', 'Init', 'Sets the type and all its controls, not Output, Ext Key, SC Listen, Delta or the setup knobs. To get a preset back after changing it, choose another one and return.'],
    ['Type', 'CLEAN', 'The kind of compressor. See the next chapter.'], ['Threshold', '-18.0 dB', 'The level above which it starts to work. On some types this is the INPUT or PEAK RED. dial.'],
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
story += [PageBreak(), P('The fourteen types', 'h1'), P('Which knobs each type has, with the start value of the type in bold', 'tag')]
for t in T:
    rows = [[x(c['knob']) + (' (%s)' % x(c['label']) if c['label'] and c['label'] != 'SC TILT' else ''), '<b>%s</b>' % x(c['def']), x(c['text']) + (' *' if c['var'] and c['kind'] == 'live' else '')] for c in t['c'] if c['kind'] == 'live']
    fixed = ', '.join('%s %s' % (x(c['knob']), x((c['text'][1:-1] if c['text'].startswith('(') else c['text']).lstrip('= '))) for c in t['c'] if c['kind'] == 'fixed')
    story += [CondPageBreak(75 * mm), P(t['type'].title().replace('Fet', 'FET').replace('1B', '1B'), 'h2'), P(about[t['type']]), table(['Knob', 'Start', 'Range or positions'], rows, [0.27, 0.23, 0.50])]
    story += [Spacer(1, 2 * mm)] + ([P('Fixed by the circuit: %s.' % fixed, 'note')] if fixed else [])
story += [P('* Depends on another knob: Drive on Voice, and release or attack on Mode or Ratio.', 'note')]
story += [PageBreak(), P('The presets', 'h1'), P('In the order of the Preset knob', 'tag'), table(['Preset', 'Type', 'For', 'Description'], [[x(p[0]), t['type'].title().replace('Fet', 'FET'), p[1], x(p[2])] for t in T for p in t['p']], [0.21, 0.15, 0.12, 0.52])]
story += [P('Names and descriptions are FCompressor\u2019s own.', 'note'), PageBreak(), P('Differences from FCompressor', 'h1')] + bullets([
    '<b>The processor.</b> FCompressor needs instructions (AVX2 and FMA) that the Maschine+ doesn\u2019t have. Knijp rounds one kind of calculation in two steps instead of one. In 216 tests, all presets and 140 random settings, the difference stayed at least 96 dB below the peak level of the sound.',
    '<b>The window.</b> There is none: no curves, preset browser, undo or A/B. The knobs follow the range of the type instead.',
    '<b>Processor load.</b> On the computer used for testing: 0.3 to 1.7 % of one core, depending on type and Quality. The Maschine+ is several times slower. Try Eco if a project gets full.'])
story += [P('Licence and credits', 'h2'), P('Knijp is free software under the GNU General Public License, version 3, like FCompressor. You may use, change and share it, also commercially, but when you share it you must share the source code too, under the same licence. There is no warranty. The source is in the folder "source".'),
    P('FCompressor is by Sean Funk. Knijp is not made or endorsed by him. The names of the types describe kinds of circuits; they are not affiliated with any manufacturer. Built with the Steinberg VST3 SDK (MIT). VST is a trademark of Steinberg Media Technologies GmbH; Maschine is a trademark of Native Instruments.')]
def furniture(c, doc):
    c.saveState(); c.setFont('Body', 7.6); c.setFillColor(DIM)
    c.drawString(18 * mm, 11 * mm, 'Knijp \u00b7 manual'); c.drawRightString(A4[0] - 18 * mm, 11 * mm, 'Page %d' % doc.page)
    c.setStrokeColor(LINE); c.setLineWidth(0.4); c.line(18 * mm, 15 * mm, A4[0] - 18 * mm, 15 * mm); c.restoreState()
doc = BaseDocTemplate('Knijp-manual.pdf', pagesize=A4, leftMargin=18 * mm, rightMargin=18 * mm, topMargin=17 * mm, bottomMargin=20 * mm, title='Knijp - manual', author='Jeroen van Zutphen', subject='Compressor for the Maschine+')
doc.addPageTemplates([PageTemplate(id='p', frames=[Frame(doc.leftMargin, doc.bottomMargin, doc.width, doc.height, id='f', leftPadding=0, rightPadding=0, topPadding=0, bottomPadding=0)], onPage=furniture)])
doc.build(story)
