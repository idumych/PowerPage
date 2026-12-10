#!/usr/bin/env python3
# Copyright 2026, Ian Dumych, idumych@gmail.com.
# SPDX-License-Identifier: MIT
"""make-toolbar-icons.py OUT.rdef [PREVIEW.svg] - PowerPage's toolbar icons.

Our own simple designs (not PDF-XChange's artwork), drawn on the 64x64 HVIF
grid with tools/make-hvif-icon.py's encoder, written as named 'VICN'
resources ("tb:open", ...) that src/app/Icons.cpp loads with BIconUtils.
"""
import importlib.util
import math
import os
import sys

here = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location(
    "hvif", os.path.join(here, "make-hvif-icon.py"))
hvif = importlib.util.module_from_spec(spec)
spec.loader.exec_module(hvif)
solid, vgrad, rect, rrect = (hvif.solid, hvif.vertical_gradient, hvif.rect,
                             hvif.rounded_rect)

INK = (36, 40, 50)
PAPER = ((255, 255, 255, 255), (220, 226, 234, 255))
BLUE = ((110, 176, 246, 255), (36, 104, 210, 255))
YELLOW = ((255, 214, 110, 255), (230, 160, 40, 255))
GREEN = ((120, 210, 120, 255), (40, 150, 70, 255))
RED = ((250, 120, 90, 255), (200, 50, 30, 255))
GREY = ((200, 204, 212, 255), (140, 146, 158, 255))


def circle(cx, cy, r, steps=28):
    return [(cx + r * math.cos(2 * math.pi * i / steps),
             cy + r * math.sin(2 * math.pi * i / steps)) for i in range(steps)]


def arc(cx, cy, inner, outer, start, end, steps=20):
    """A ring segment from start to end degrees (clockwise, 0 = right)."""
    pts = []
    for i in range(steps + 1):
        a = math.radians(start + (end - start) * i / steps)
        pts.append((cx + outer * math.cos(a), cy + outer * math.sin(a)))
    for i in range(steps, -1, -1):
        a = math.radians(start + (end - start) * i / steps)
        pts.append((cx + inner * math.cos(a), cy + inner * math.sin(a)))
    return pts


def grow(points, amount):
    """Pushes a polygon's points away from its centroid (for outlines)."""
    cx = sum(p[0] for p in points) / len(points)
    cy = sum(p[1] for p in points) / len(points)
    out = []
    for x, y in points:
        dx, dy = x - cx, y - cy
        d = math.hypot(dx, dy) or 1
        out.append((x + dx / d * amount, y + dy / d * amount))
    return out


class Icon:
    def __init__(self):
        self.styles = []
        self.shapes = []

    def style(self, s):
        if s not in self.styles:
            self.styles.append(s)
        return self.styles.index(s)

    def add(self, fill, points, outline=True, width=2.0):
        """A filled polygon with an ink outline drawn under it."""
        if outline:
            self.shapes.append((self.style(solid(*INK)), grow(points, width)))
        if isinstance(fill, tuple) and len(fill) == 2:
            y0 = min(p[1] for p in points)
            y1 = max(p[1] for p in points)
            style = vgrad(fill[0], fill[1], y0, y1)
        else:
            style = solid(*fill)
        self.shapes.append((self.style(style), points))
        return self

    def ink(self, points):
        self.shapes.append((self.style(solid(*INK)), points))
        return self


def page(icon, l=14, t=6, r=50, b=58, fold=10):
    pts = [(l, t), (r - fold, t), (r, t + fold), (r, b), (l, b)]
    icon.add(PAPER, pts)
    icon.add(GREY, [(r - fold, t), (r, t + fold), (r - fold, t + fold)],
             outline=False)


def lines(icon, l, t, r, count, step=7):
    for i in range(count):
        icon.ink(rect(l, t + i * step, r - (8 if i % 3 == 2 else 0),
                      t + i * step + 2.5))


def magnifier(icon, cx, cy, r, fill=BLUE):
    icon.ink(circle(cx, cy, r + 2.5))
    icon.add(((230, 244, 255, 255), (170, 210, 250, 255)), circle(cx, cy, r),
             outline=False)
    handle = [(cx + r * 0.6, cy + r * 0.85), (cx + r * 0.85, cy + r * 0.6),
              (cx + r * 2.0, cy + r * 1.75), (cx + r * 1.75, cy + r * 2.0)]
    icon.add(fill, handle, width=2.5)


def arrow_head(x, y, direction, size):
    """A triangle pointing in direction (degrees) with its tip at x, y."""
    a = math.radians(direction)
    back = (x - size * math.cos(a), y - size * math.sin(a))
    n = (-math.sin(a) * size * 0.75, math.cos(a) * size * 0.75)
    return [(x, y), (back[0] + n[0], back[1] + n[1]),
            (back[0] - n[0], back[1] - n[1])]


def icons():
    result = {}

    i = Icon()  # open: a folder with a page
    i.add(YELLOW, [(4, 16), (22, 16), (27, 21), (58, 21), (58, 54), (4, 54)])
    page(i, 14, 10, 46, 40, 8)
    i.add(((255, 228, 140, 255), (240, 176, 50, 255)),
          [(4, 54), (12, 28), (62, 28), (54, 54)])
    result["open"] = i

    i = Icon()  # save: a page with a blue arrow into a tray
    page(i, 12, 4, 44, 40, 8)
    i.add(BLUE, [(24, 18), (32, 18), (32, 32), (40, 32), (28, 46), (16, 32),
                 (24, 32)])
    i.add(GREY, [(6, 44), (14, 44), (14, 52), (50, 52), (50, 44), (58, 44),
                 (58, 60), (6, 60)])
    result["save"] = i

    for name, plus in (("zoom-in", True), ("zoom-out", False)):
        i = Icon()
        magnifier(i, 26, 26, 17)
        i.ink(rect(16, 24, 36, 28.5))
        if plus:
            i.ink(rect(23.8, 16, 28.2, 36))
        result[name] = i

    i = Icon()  # fit page: page with arrows to its four corners
    i.add(PAPER, [(14, 6), (50, 6), (50, 58), (14, 58)])
    for x, y, d in ((18, 10, 225), (46, 10, 315), (18, 54, 135),
                    (46, 54, 45)):
        i.add(BLUE, arrow_head(x, y, d, 11), width=1.5)
    result["fit-page"] = i

    i = Icon()  # fit width: page with a left-right arrow across it
    i.add(PAPER, [(14, 6), (50, 6), (50, 58), (14, 58)])
    i.add(BLUE, [(4, 32), (16, 21), (16, 28), (48, 28), (48, 21), (60, 32),
                 (48, 43), (48, 36), (16, 36), (16, 43)])
    result["fit-width"] = i

    for name, cw in (("rotate-cw", True), ("rotate-ccw", False)):
        i = Icon()
        if cw:
            i.add(GREEN, arc(32, 34, 14, 22, 160, 400))
            i.add(GREEN, arrow_head(54, 34 + 4, 90, 14), width=1.5)
        else:
            i.add(GREEN, arc(32, 34, 14, 22, 140, 380))
            i.add(GREEN, arrow_head(10, 34 + 4, 90, 14), width=1.5)
        result[name] = i

    i = Icon()  # hand: a simple open hand
    palm = [(16, 30), (16, 18), (21, 18), (21, 30), (22, 12), (27, 12),
            (27, 30), (28, 10), (33, 10), (33, 30), (34, 13), (39, 13),
            (39, 34), (44, 26), (49, 28), (40, 50), (34, 58), (22, 58),
            (16, 48)]
    i.add(((255, 236, 210, 255), (236, 196, 156, 255)), palm)
    result["hand"] = i

    i = Icon()  # select text: an I-beam over grey lines
    for k in range(4):
        i.add(GREY, rect(8, 14 + k * 11, 56 - (14 if k == 3 else 0),
                         19 + k * 11), outline=False)
    i.ink([(22, 6), (42, 6), (42, 10), (34, 10), (34, 54), (42, 54),
           (42, 58), (22, 58), (22, 54), (30, 54), (30, 10), (22, 10)])
    result["select-text"] = i

    i = Icon()  # straighten: a tilted page with a level line
    tilt = [(18, 4), (50, 10), (42, 60), (10, 54)]
    i.add(PAPER, tilt)
    i.add(RED, rect(4, 30, 60, 34.5), width=1.5)
    result["straighten"] = i

    i = Icon()  # OCR: a page with text and a blue scanner beam
    page(i, 12, 4, 52, 60, 10)
    lines(i, 18, 14, 46, 2)
    lines(i, 18, 42, 46, 2)
    i.add(BLUE, rect(4, 29, 60, 35), width=1.5)
    result["ocr"] = i

    i = Icon()  # find: magnifier over a page
    page(i, 8, 4, 44, 56, 9)
    lines(i, 14, 14, 38, 3)
    magnifier(i, 40, 38, 11, YELLOW)
    result["find"] = i

    i = Icon()  # side pane: a window with a left column
    i.add(PAPER, [(6, 10), (58, 10), (58, 54), (6, 54)])
    i.add(BLUE, rect(6, 10, 22, 54), outline=False)
    i.ink(rect(22, 10, 24.5, 54))
    result["side-pane"] = i

    def nav(name, triangles, bar):
        i = Icon()
        for tri in triangles:
            i.add(BLUE, tri, width=1.5)
        if bar is not None:
            i.add(BLUE, rect(bar, 16, bar + 5, 48), width=1.5)
        result[name] = i

    nav("first-page", [[(44, 16), (44, 48), (22, 32)]], 14)
    nav("previous-page", [[(42, 16), (42, 48), (20, 32)]], None)
    nav("next-page", [[(22, 16), (22, 48), (44, 32)]], None)
    nav("last-page", [[(20, 16), (20, 48), (42, 32)]], 45)
    return result


def main():
    out = sys.argv[1]
    items = icons()
    with open(out, "w") as rdef:
        rdef.write("// Copyright 2026, Ian Dumych, idumych@gmail.com.\n"
                   "// SPDX-License-Identifier: MIT\n"
                   "// Generated by tools/make-toolbar-icons.py; don't edit.\n")
        for number, (name, icon) in enumerate(sorted(items.items()), 1000):
            data = hvif.encode(icon.styles, icon.shapes).hex().upper()
            rdef.write(f'\nresource({number}, "tb:{name}") #\'VICN\' array {{\n')
            for k in range(0, len(data), 64):
                rdef.write(f'\t$"{data[k:k + 64]}"\n')
            rdef.write("};\n")
    if len(sys.argv) > 2:
        # a preview sheet: each icon's SVG body side by side
        parts = []
        for k, (name, icon) in enumerate(sorted(items.items())):
            svg = hvif.svg(icon.styles, icon.shapes)
            body = svg[svg.index(">") + 1:svg.rindex("</svg>")]
            body = body.replace('id="g', f'id="i{k}g').replace(
                'url(#g', f'url(#i{k}g')
            parts.append(f'<g transform="translate({(k % 6) * 70},'
                         f'{(k // 6) * 70})">{body}</g>')
        with open(sys.argv[2], "w") as preview:
            preview.write('<svg xmlns="http://www.w3.org/2000/svg" '
                          'width="420" height="280" viewBox="0 0 420 280">'
                          + "".join(parts) + "</svg>")
    print(f"{len(items)} icons")


if __name__ == "__main__":
    main()
