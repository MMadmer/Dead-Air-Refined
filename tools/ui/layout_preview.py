# Draws a layout as far as rectangles, looks and words go, to see what overlaps and what does not fit before the game is
# built. Not the game's picture: the materials are flat, an item or a video is an empty frame.
#
#   python tools\ui\layout_preview.py ui_name.xml [out folder]      name.png (4:3) and name_16.png in a folder of every
#                                                                    language, and words that do not fit
#   python tools\ui\layout_preview.py --nodes path\to\layout.xml     the paths of its nodes, for keeps= of layout.write
import glob
import os
import re
import sys
import xml.etree.ElementTree as ET

import layout

CONFIGS = os.path.dirname(layout.ROOT)
EM = {'letterica16': ('letterica_bold', 18.4), 'letterica18': ('letterica', 24.2), 'letterica25': ('letterica', 21.5), 'graffiti19': ('graffiti', 29.9),
      'graffiti22': ('graffiti', 31.1), 'graffiti32': ('graffiti', 45), 'graffiti50': ('graffiti', 77.9)}


def theme():
    colours, styles = {}, {}
    for name in ('ui_theme.xml',):
        root = ET.parse(os.path.join(layout.ROOT, name)).getroot()
        for c in root.iter('color'):
            if c.get('name') and c.get('value'):
                colours.setdefault(c.get('name'), c.get('value'))
        for s in root.iter('style'):
            styles.setdefault(s.get('name'), dict(s.attrib))
    return colours, styles


def colour(value, colours, default=(0, 0, 0, 0)):
    for _ in range(6):
        if not value or not value.startswith('$'):
            break
        name, _, alpha = value[1:].partition('#')
        value = colours.get(name, '')
        if alpha and value.startswith('#'):
            value = value[:7] + alpha
    m = re.fullmatch(r'#([0-9A-Fa-f]{6})([0-9A-Fa-f]{2})?', value or '')
    return tuple(int(m[1][i:i + 2], 16) for i in (0, 2, 4)) + (int(m[2] or 'FF', 16),) if m else default


def strings(language):
    known = {}
    for path in glob.glob(os.path.join(CONFIGS, 'text', language, '*.xml')):
        text = open(path, 'rb').read().decode('cp1251', 'replace')
        for m in re.finditer(r'<string id="([^"]+)">\s*<text>(.*?)</text>', text, re.S):
            known[m[1]] = m[2]
    return known


def draw(path, language, out):
    from PIL import Image, ImageDraw, ImageFont
    fonts = os.path.join(CONFIGS, '..', 'fonts')
    wide = path.endswith('_16.xml')
    kx = 1 / 0.75 if wide else 1
    size = (1920 if wide else 1440, 1080)
    im = Image.new('RGBA', size, (70, 78, 82, 255))
    colours, styles = theme()
    words = strings(language)

    def style_of(name, seen=()):
        s = dict(styles.get(name, {}))
        return {**style_of(s['base'], seen + (name,)), **s} if s.get('base') and s['base'] not in seen else s

    def walk(node, ox, oy):
        for child in node:
            if not isinstance(child.tag, str):
                continue
            if child.get('width') is None or child.get('x') is None:
                if child.tag not in ('text', 'shape', 'glyph'):
                    walk(child, ox, oy)
                continue
            try:
                x, y, w, h = (float(child.get(k, 0) or 0) for k in ('x', 'y', 'width', 'height'))
            except ValueError:
                continue
            x, y, w, h = ox + x * kx / layout.U, oy + y / layout.U, w * kx / layout.U, h / layout.U
            shape = child.find('shape')
            name = child.get('shape') or (shape.get('style') if shape is not None else None)
            over = Image.new('RGBA', size, (0, 0, 0, 0))
            pen = ImageDraw.Draw(over)
            if name:
                s = {**style_of(name), **({k: v for k, v in shape.attrib.items() if k != 'style'} if shape is not None else {})}
                if not s:
                    print('%s: no look %s (%s)' % (os.path.basename(path), name, child.tag))
                line = colour(s.get('line'), colours)
                pen.rectangle([x, y, x + max(w, 1) - 1, y + max(h, 1) - 1], fill=colour(s.get('fill'), colours), outline=line if line[3] else None)
            elif child.tag not in ('auto_static',) and len(child) == 0:
                pen.rectangle([x, y, x + max(w, 1) - 1, y + max(h, 1) - 1], outline=(200, 160, 60, 90))
            im.alpha_composite(over)
            text = child.find('text')
            if text is not None and (text.text or '').strip():
                face, em = EM.get(text.get('font', 'letterica16'), EM['letterica16'])
                em = float(text.get('font_size', em * layout.U)) / layout.U
                font = ImageFont.truetype(os.path.join(fonts, face + '.ttf'), round(em))
                said = re.sub(r'%c\[[^\]]*\]', '', words.get(text.text.strip(), text.text.strip())).replace('\\n', '\n')
                pen = ImageDraw.Draw(im)
                tw = max(pen.textlength(l, font=font) for l in said.split('\n'))
                if text.get('complex_mode') != '1' and tw > w + 1:
                    print('%s: %s is %d px, its place is %d: %s' % (os.path.basename(path), child.tag, tw, w, said[:60]))
                if text.get('complex_mode') == '1':
                    lines, now = [], ''
                    for word in said.replace('\n', ' \n ').split(' '):
                        if word == '\n' or pen.textlength((now + ' ' + word).strip(), font=font) > w:
                            lines.append(now)
                            now = '' if word == '\n' else word
                        else:
                            now = (now + ' ' + word).strip()
                    said = '\n'.join(lines + [now])
                said = said.split('\n')
                step = float(text.get('line_height', 0)) / layout.U or sum(font.getmetrics())
                high = step * len(said)
                ty = {'c': y + (h - high) / 2, 'b': y + h - high}.get(text.get('vert_align', 't'), y)
                for i, line in enumerate(said):
                    lw = pen.textlength(line, font=font)
                    tx = {'c': x + (w - lw) / 2, 'r': x + w - lw}.get(text.get('align', 'l'), x)
                    pen.text((tx, ty + step * (i + 0.5)), line, font=font, anchor='lm', fill=colour(text.get('color'), colours, (225, 222, 214, 255)))
            walk(child, x, y)

    walk(ET.parse(path).getroot(), 0, 0)
    os.makedirs(out, exist_ok=True)
    im.convert('RGB').save(os.path.join(out, os.path.basename(path).replace('.xml', '.png')))


if __name__ == '__main__':
    if sys.argv[1] == '--nodes':
        raw = open(sys.argv[2], 'rb').read().decode('cp1251', 'replace')
        raw = re.sub(r'<\?xml.*?\?>|<!--.*?-->|#include.*', '', raw, flags=re.S if False else 0)
        print('\n'.join(dict.fromkeys(layout.paths(ET.fromstring(raw)))))
    else:
        out = sys.argv[2] if len(sys.argv) > 2 else '.'
        for name in (sys.argv[1], sys.argv[1].replace('.xml', '_16.xml')):
            if os.path.exists(os.path.join(layout.ROOT, name)):
                for description in sorted(glob.glob(os.path.join(CONFIGS, 'text', '*', 'language.ltx'))):
                    language = os.path.basename(os.path.dirname(description))
                    draw(os.path.join(layout.ROOT, name), language, os.path.join(out, language))
