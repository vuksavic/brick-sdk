"""Makes a TrueType font of square pixels from a bitmap font (BDF or PCF): pixels.py FONT PIXELS NAME OUT.ttf
Drawn at PIXELS, or a whole multiple of it, every pixel lands on whole screen pixels."""
import re
import sys

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
from PIL import Image, ImageDraw, ImageFont

UNIT = 64  # font units per pixel


def glyph(font, char, width, height, ascent):
    im = Image.new("1", (width, height))
    ImageDraw.Draw(im).text((0, 0), char, 1, font=font)
    pen = TTGlyphPen(None)
    for y in range(height):
        row = "".join("#" if im.getpixel((x, y)) else "." for x in range(width))
        for run in re.finditer("#+", row):
            left, right = run.start() * UNIT, run.end() * UNIT
            top = (ascent - y) * UNIT
            pen.moveTo((left, top - UNIT))
            for point in ((left, top), (right, top), (right, top - UNIT)):
                pen.lineTo(point)
            pen.closePath()
    return pen.glyph()


def main(source, pixels, name, out):
    font = ImageFont.truetype(source, int(pixels))
    ascent, descent = font.getmetrics()
    width = int(font.getlength("M"))
    if source.endswith(".bdf"):
        codes = [int(c) for c in re.findall(r"^ENCODING (\d+)$", open(source, encoding="latin-1").read(), re.M)]
    else:  # the PCF files here are Latin-1
        codes = [*range(0x20, 0x7F), *range(0xA0, 0x100)]
    codes = sorted(c for c in set(codes) if 0x20 <= c < 0xD800)
    glyphs = {".notdef": TTGlyphPen(None).glyph()}
    cmap = {}
    for code in codes:
        glyphs[f"u{code:04X}"] = glyph(font, chr(code), width, ascent + descent, ascent)
        cmap[code] = f"u{code:04X}"
    build = FontBuilder((ascent + descent) * UNIT, isTTF=True)
    build.setupGlyphOrder(list(glyphs))
    build.setupCharacterMap(cmap)
    build.setupGlyf(glyphs)
    build.setupHorizontalMetrics({g: (width * UNIT, build.font["glyf"][g].xMin if glyphs[g].numberOfContours else 0) for g in glyphs})
    build.setupHorizontalHeader(ascent=ascent * UNIT, descent=-descent * UNIT)
    build.setupNameTable({"familyName": name, "styleName": "Regular"})
    build.setupOS2(sTypoAscender=ascent * UNIT, sTypoDescender=-descent * UNIT, usWinAscent=ascent * UNIT, usWinDescent=descent * UNIT)
    build.setupPost(isFixedPitch=1)
    build.save(out)


main(*sys.argv[1:])
