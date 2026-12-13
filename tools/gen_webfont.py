#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mike Podolak
"""IDM-5, the instrument's pixel type (tools/gen_type.py), as a web font: each glyph's lit pixels merged into
outlines, spaced by its own width plus a pixel (the screen spaces them 6 apart; at headline size the narrow letters
would leave holes). Writes the site's fonts/idm5.woff2 and fonts/idm5.woff.

  tools/gen_webfont.py site/fonts        (needs fontTools and skia-pathops)
"""
import os
import sys

import pathops
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen

sys.path.insert(0, os.path.dirname(__file__))
from gen_type import G  # noqa: E402

PX = 100                 # a pixel, in font units
UPM = 1000


def width(rows):
    """(the first lit column, the last) of a glyph; (0, -1) for a blank one"""
    cols = [x for row in rows.split("|") for x, c in enumerate(row) if c == "#"]
    return (min(cols), max(cols)) if cols else (0, -1)


def glyph(rows):
    x0 = width(rows)[0]
    path = pathops.Path()
    for y, row in enumerate(rows.split("|")):
        for x, c in enumerate(row):
            if c == "#":
                top = (7 - y) * PX       # baseline under the bottom row
                sq = pathops.Path()
                x -= x0
                sq.moveTo(x * PX, top - PX)
                sq.lineTo(x * PX, top)
                sq.lineTo(x * PX + PX, top)
                sq.lineTo(x * PX + PX, top - PX)
                sq.close()
                path = pathops.op(path, sq, pathops.PathOp.UNION)
    pen = TTGlyphPen(None)
    path.draw(pen)
    return pen.glyph()


def main(out):
    names = {c: ("space" if c == " " else "uni%04X" % ord(c)) for c in G}
    order = [".notdef"] + [names[c] for c in sorted(G)]
    fb = FontBuilder(UPM, isTTF=True)
    fb.setupGlyphOrder(order)
    fb.setupCharacterMap({ord(c): names[c] for c in G})
    glyphs = {".notdef": TTGlyphPen(None).glyph()}
    for c, rows in G.items():
        glyphs[names[c]] = glyph(rows)
    fb.setupGlyf(glyphs)
    adv = {".notdef": 6 * PX}
    for c, rows in G.items():
        a, b = width(rows)
        adv[names[c]] = (3 if c == " " else b - a + 2) * PX
    fb.setupHorizontalMetrics({n: (adv[n], 0) for n in order})
    fb.setupHorizontalHeader(ascent=800, descent=-200)
    fb.setupNameTable({"familyName": "IDM5", "styleName": "Regular",
                       "copyright": "Copyright (c) 2026 Mike Podolak (MIT)", "uniqueFontIdentifier": "IDM5-Regular"})
    fb.setupOS2(sTypoAscender=800, sTypoDescender=-200, usWinAscent=800, usWinDescent=200, sxHeight=500, sCapHeight=700)
    fb.setupPost()
    for flavor in ("woff2", "woff"):
        fb.font.flavor = flavor
        fb.font.save(os.path.join(out, "idm5." + flavor))


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "site/fonts")
