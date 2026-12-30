#!/usr/bin/env python3
# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""Draw frames and numbered labels on screenshots of the docs, in English and Japanese.

    annotate_screenshots.py [--font FONT]

Reads docs/images/<name>.<ext> and writes <name>-notes.en.<ext> and <name>-notes.ja.<ext> next to
it; the source is not changed. Needs Pillow and a font with Japanese glyphs (by default the
Hiragino Sans W6 of macOS). The positions are pixels of the source image: check them, and the
result by eye, after a screenshot is taken again.
"""
import argparse
import pathlib
import unicodedata

from PIL import Image, ImageDraw, ImageFont, ImageSequence

IMAGES = pathlib.Path(__file__).resolve().parents[1] / 'docs' / 'images'
COLOR = (208, 0, 80)

# file: (size, font size, [(frame, label position, its side at that position, English, Japanese)])
# A note of a GIF ends with the range of its frames that show it.
NOTES = {
    'web-viewer-graph.jpg': ((1920, 1290), 26, [
        ((350, 632, 506, 768), (530, 700), 'left',
         '① SHM to /listener', '① /listener へは SHM'),
        ((345, 800, 524, 932), (545, 866), 'left',
         '② Same /chatter, UDPv4 to /listener_udp', '② 同じ /chatter でも /listener_udp へは UDPv4'),
        ((1284, 436, 1898, 604), (1262, 520), 'right', '③ Verdict', '③ 判定'),
        ((1284, 624, 1898, 882), (1262, 765), 'right', '④ Measured values', '④ 計測値'),
        ((1284, 904, 1898, 1266), (1262, 1085), 'right',
         '⑤ Why SHM was chosen', '⑤ SHM が選ばれた理由'),
    ]),
    'rqt-panel.png': ((1280, 720), 15, [
        ((11, 170, 1254, 193), (1250, 207), 'right',
         '① Same host, but UDPv4', '① 同一ホストなのに UDPv4'),
        ((11, 427, 625, 449), (620, 463), 'right', '② Reason code', '② 理由コード'),
        ((643, 405, 1264, 508), (1260, 496), 'right', '③ Cause', '③ 原因'),
        ((643, 510, 1264, 591), (1260, 579), 'right', '④ Fix', '④ 対処法'),
    ]),
    'comparison-monitor-locators.png': ((1600, 900), 24, [
        ((52, 532, 436, 648), (456, 590), 'left',
         '① Announced locators: both SHM and UDPv4',
         '① 告知されたロケータ：SHM と UDPv4 の両方が並ぶ'),
        ((698, 246, 852, 392), (872, 319), 'left',
         '② Connected, but over which one?',
         '② つながりは分かるが、どちらで運ばれたかは不明'),
    ]),
    'readme-before-after.gif': ((1076, 597), 19, [
        ((328, 221, 446, 248), (590, 234), 'left',
         '① Same host, but UDPv4', '① 同一ホストなのに UDPv4', range(1, 4)),
        ((78, 250, 1036, 305), (1031, 290), 'right', '② Cause', '② 原因', range(1, 4)),
        ((102, 307, 1036, 420), (1031, 405), 'right', '③ Fix', '③ 対処法', range(1, 4)),
        ((328, 221, 695, 248), (710, 234), 'left',
         '④ Now SHM, and the verdict is ok', '④ SHM に切り替わり、判定も ok', range(4, 10)),
    ]),
}


def default_font():
    """Return the Hiragino Sans W6 of macOS; its file name is decomposed on some systems."""
    for path in pathlib.Path('/System/Library/Fonts').glob('*W6.ttc'):
        if unicodedata.normalize('NFC', path.name).startswith('ヒラギノ角ゴシック'):
            return str(path)
    return None


def draw_notes(image, font, notes, language):
    draw = ImageDraw.Draw(image)
    for frame, *_ in notes:
        draw.rounded_rectangle(frame, radius=6, outline=COLOR, width=3)
    pad = font.size * 0.35
    half = font.size * 0.675
    for _, (x, y), side, english, japanese, *_ in notes:
        text = {'en': english, 'ja': japanese}[language]
        width = draw.textlength(text, font=font) + 2 * pad
        left = x if side == 'left' else x - width
        draw.rounded_rectangle((left, y - half, left + width, y + half), radius=5, fill=COLOR)
        draw.text((left + pad, y), text, font=font, fill='white', anchor='lm')


def annotate(source, size, font, notes, language):
    image = Image.open(source)
    if image.size != size:
        raise SystemExit(f'{source.name} is {image.size}, the notes are for {size}')
    output = source.with_name(f'{source.stem}-notes.{language}{source.suffix}')
    if source.suffix == '.gif':
        frames, durations = [], []
        for index, frame in enumerate(ImageSequence.Iterator(image)):
            durations.append(frame.info['duration'])
            frame = frame.convert('RGB')
            draw_notes(frame, font, [note for note in notes if index in note[5]], language)
            frames.append(frame.quantize(256, dither=Image.Dither.NONE))
        if len(frames) != max(note[5].stop for note in notes):
            raise SystemExit(f'{source.name} has {len(frames)} frames, the notes are for others')
        frames[0].save(output, save_all=True, append_images=frames[1:], duration=durations, loop=0)
    else:
        image = image.convert('RGB')
        draw_notes(image, font, notes, language)
        options = {'quality': 90} if source.suffix == '.jpg' else {'optimize': True}
        image.save(output, **options)
    print(output)


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--font', default=default_font(), help='a font with Japanese glyphs')
    args = parser.parse_args()
    if not args.font:
        parser.error('no default font on this system, name one with --font')
    for name, (size, font_size, notes) in NOTES.items():
        font = ImageFont.truetype(args.font, font_size)
        for language in ('en', 'ja'):
            annotate(IMAGES / name, size, font, notes, language)


if __name__ == '__main__':
    main()
