#!/usr/bin/env python3
# Copyright 2026, Ian Dumych, idumych@gmail.com.
# SPDX-License-Identifier: MIT
"""make-toolbar-icons.py OUT.rdef [PREVIEW.svg] - PowerPage's toolbar icons.

Our own simple designs, drawn on the 64x64 HVIF grid with
tools/make-hvif-icon.py's encoder, written as named 'VICN' resources
("tb:open", ...) that src/app/Icons.cpp loads with BIconUtils. The toolbar
follows Xournal++'s layout, but none of its icons is copied or traced: each
one here is drawn from plain shapes (a page, a pencil, a ring...).

    python3 tools/make-toolbar-icons.py data/toolbar-icons.rdef [obj/icons.svg]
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
PINK = ((255, 196, 206, 255), (226, 120, 140, 255))
WOOD = ((255, 226, 170, 255), (222, 170, 100, 255))
MARKER = ((255, 250, 120, 255), (236, 210, 30, 255))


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
    """The polygon pushed out by amount along its edges' normals (mitred,
    the mitre limited), for the ink outline drawn under a shape."""
    n = len(points)
    area = sum(points[i][0] * points[(i + 1) % n][1]
               - points[(i + 1) % n][0] * points[i][1] for i in range(n))
    sign = -1 if area > 0 else 1   # y points down
    out = []
    for i in range(n):
        x0, y0 = points[i - 1]
        x1, y1 = points[i]
        x2, y2 = points[(i + 1) % n]
        normals = []
        for ax, ay, bx, by in ((x0, y0, x1, y1), (x1, y1, x2, y2)):
            dx, dy = bx - ax, by - ay
            d = math.hypot(dx, dy) or 1
            normals.append((dy / d * -sign, -dx / d * -sign))
        nx = normals[0][0] + normals[1][0]
        ny = normals[0][1] + normals[1][1]
        d = math.hypot(nx, ny)
        if d < 1e-6:
            nx, ny = normals[1]
            d = 1
        nx, ny = nx / d, ny / d
        cos_half = max(0.35, nx * normals[1][0] + ny * normals[1][1])
        out.append((x1 + nx * amount / cos_half, y1 + ny * amount / cos_half))
    return out


def along(x0, y0, x1, y1, profile):
    """A shape along the line from (x0, y0) to (x1, y1): profile is a list
    of (t, half width) from t = 0 at the start to 1 at the end, down one
    side and back up the other."""
    dx, dy = x1 - x0, y1 - y0
    length = math.hypot(dx, dy)
    ux, uy = dx / length, dy / length
    nx, ny = -uy, ux
    side = [(x0 + dx * t + nx * w, y0 + dy * t + ny * w) for t, w in profile]
    back = [(x0 + dx * t - nx * w, y0 + dy * t - ny * w)
            for t, w in reversed(profile)]
    return side + back


def rotate(points, cx, cy, degrees):
    a = math.radians(degrees)
    c, s = math.cos(a), math.sin(a)
    return [(cx + (x - cx) * c - (y - cy) * s, cy + (x - cx) * s + (y - cy) * c)
            for x, y in points]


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


def plus(icon, cx, cy, size=10, fill=GREEN):
    a, b = size, size * 0.38
    icon.add(fill, [(cx - b, cy - a), (cx + b, cy - a), (cx + b, cy - b),
                    (cx + a, cy - b), (cx + a, cy + b), (cx + b, cy + b),
                    (cx + b, cy + a), (cx - b, cy + a), (cx - b, cy + b),
                    (cx - a, cy + b), (cx - a, cy - b), (cx - b, cy - b)],
             width=1.5)


def cross(icon, cx, cy, size=10):
    """A red X: the plus turned by 45 degrees."""
    a, b = size, size * 0.38
    plus_points = [(cx - b, cy - a), (cx + b, cy - a), (cx + b, cy - b),
                   (cx + a, cy - b), (cx + a, cy + b), (cx + b, cy + b),
                   (cx + b, cy + a), (cx - b, cy + a), (cx - b, cy + b),
                   (cx - a, cy + b), (cx - a, cy - b), (cx - b, cy - b)]
    icon.add(RED, rotate(plus_points, cx, cy, 45), width=1.5)


def pencil(icon, x0, y0, x1, y1, body=YELLOW, half=6):
    """A pencil from its tip (x0, y0) to its end (x1, y1)."""
    icon.add(body, along(x0, y0, x1, y1, [(0.22, half), (0.9, half),
                                          (1.0, half)]), width=2)
    icon.add(WOOD, along(x0, y0, x1, y1, [(0.0, 0.01), (0.22, half)]),
             width=2)
    icon.ink(along(x0, y0, x1, y1, [(0.0, 0.01), (0.08, half * 0.36)]))
    icon.add(PINK, along(x0, y0, x1, y1, [(0.86, half), (1.0, half)]),
             outline=False)


def layers(icon, top=10, count=3, step=9):
    for k in range(count - 1, -1, -1):
        y = top + k * step
        fill = (BLUE, GREEN, RED)[k % 3]
        icon.add(fill, [(32, y), (56, y + 10), (32, y + 20), (8, y + 10)],
                 width=1.5)


def icons():
    result = {}

    # Files

    i = Icon()  # new: a blank page with a green plus
    page(i, 12, 4, 46, 52, 9)
    plus(i, 46, 48, 11)
    result["new"] = i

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

    i = Icon()  # export as PDF: a page with a red band and an arrow out
    page(i, 8, 4, 42, 58, 9)
    i.add(RED, rect(8, 40, 42, 52), outline=False)
    lines(i, 13, 15, 36, 3)
    i.add(GREEN, [(34, 24), (48, 24), (48, 16), (62, 30), (48, 44), (48, 36),
                  (34, 36)], width=1.5)
    result["export-pdf"] = i

    i = Icon()  # print: a printer with a page coming out
    page(i, 16, 4, 48, 30, 7)
    i.add(GREY, rrect(4, 24, 60, 50, 5))
    i.add(PAPER, rect(16, 40, 48, 60))
    lines(i, 21, 46, 43, 2, step=6)
    i.add(GREEN, circle(52, 31, 2.5), outline=False)
    result["print"] = i

    # Edit

    i = Icon()  # cut: scissors
    for cx in (20, 44):
        i.add(RED, circle(cx, 46, 10), width=1.5)
        i.add(PAPER, circle(cx, 46, 5.5), outline=False)
    i.add(GREY, along(23, 38, 44, 4, [(0, 3.5), (0.85, 3), (1, 0.5)]))
    i.add(GREY, along(41, 38, 20, 4, [(0, 3.5), (0.85, 3), (1, 0.5)]))
    result["cut"] = i

    i = Icon()  # copy: two pages
    page(i, 6, 4, 38, 44, 8)
    page(i, 24, 18, 56, 60, 8)
    lines(i, 29, 30, 50, 3)
    result["copy"] = i
    result["page-copy"] = i

    i = Icon()  # paste: a clipboard with a page
    i.add(WOOD, rrect(8, 8, 48, 60, 4))
    i.add(GREY, rrect(18, 4, 38, 14, 3))
    page(i, 26, 22, 58, 62, 8)
    lines(i, 31, 34, 52, 3)
    result["paste"] = i

    for name, back in (("undo", True), ("redo", False)):
        i = Icon()  # a curved arrow, left (undo) or right (redo)
        fill = YELLOW if back else GREEN
        if back:
            i.add(fill, arc(34, 40, 12, 22, 180, 360))
            i.add(fill, arrow_head(4, 28, 200, 18), width=1.5)
        else:
            i.add(fill, arc(30, 40, 12, 22, 180, 360))
            i.add(fill, arrow_head(60, 28, -20, 18), width=1.5)
        result[name] = i

    # Navigation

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
    nav("page-up", [[(14, 42), (50, 42), (32, 20)]], None)
    nav("page-down", [[(14, 22), (50, 22), (32, 44)]], None)

    i = Icon()  # go to page: a page with an arrow pointing at it
    page(i, 22, 6, 56, 58, 9)
    lines(i, 28, 18, 50, 4)
    i.add(BLUE, [(4, 27), (20, 27), (20, 19), (34, 32), (20, 45), (20, 37),
                 (4, 37)], width=1.5)
    result["goto-page"] = i

    # Pages

    i = Icon()  # insert page
    page(i, 10, 4, 44, 56, 9)
    lines(i, 15, 16, 38, 3)
    plus(i, 46, 48, 11)
    result["insert-page"] = i

    i = Icon()  # delete page
    page(i, 10, 4, 44, 56, 9)
    lines(i, 15, 16, 38, 3)
    cross(i, 46, 48, 12)
    result["delete-page"] = i
    result["page-delete"] = i

    i = Icon()  # fullscreen: arrows out to the four corners of a frame
    i.add(GREY, rect(14, 18, 50, 46))
    i.add(PAPER, rect(18, 22, 46, 42), outline=False)
    for x, y, d in ((6, 6, 225), (58, 6, 315), (6, 58, 135), (58, 58, 45)):
        i.add(BLUE, arrow_head(x, y, d, 14), width=1.5)
    result["fullscreen"] = i

    # PowerPage: recognition and straightening

    i = Icon()  # OCR: a page with text and a blue scanner beam
    page(i, 12, 4, 52, 60, 10)
    lines(i, 18, 14, 46, 2)
    lines(i, 18, 42, 46, 2)
    i.add(BLUE, rect(4, 29, 60, 35), width=1.5)
    result["ocr"] = i

    i = Icon()  # auto straighten: a tilted page with a level line
    i.add(PAPER, [(18, 4), (50, 10), (42, 60), (10, 54)])
    i.add(RED, rect(4, 30, 60, 34.5), width=1.5)
    result["straighten"] = i

    i = Icon()  # the straighten tool: a spirit level
    i.add(GREEN, rrect(4, 22, 60, 42, 4))
    i.add(((230, 255, 200, 255), (180, 230, 120, 255)), rrect(22, 27, 42, 37,
                                                             4))
    i.ink(rect(31, 26, 33, 38))
    i.add(PAPER, circle(36, 31, 2.5), outline=False)
    result["straighten-tool"] = i

    # Tools

    i = Icon()  # pen: a pencil
    pencil(i, 8, 56, 52, 12)
    result["pen"] = i

    i = Icon()  # eraser: a pink and grey block, tilted
    body = rotate(rrect(14, 22, 54, 42, 3), 34, 32, -35)
    i.add(PINK, body)
    i.add(GREY, rotate(rect(14, 22, 28, 42), 34, 32, -35), outline=False)
    i.ink(rect(6, 56, 40, 58.5))
    result["eraser"] = i

    i = Icon()  # highlighter: a fat marker with a chisel tip over a band
    i.add((255, 240, 60, 140), rect(4, 46, 60, 58), outline=False)
    i.add(GREY, along(12, 48, 52, 8, [(0.3, 8), (1.0, 8)]), width=2)
    i.add(MARKER, along(12, 48, 52, 8, [(0.0, 2), (0.08, 3), (0.3, 7)]),
          width=2)
    result["highlighter"] = i

    i = Icon()  # drawing types: a square, a circle and a triangle
    i.add(BLUE, rect(6, 30, 30, 54), width=1.5)
    i.add(RED, circle(42, 22, 13), width=1.5)
    i.add(YELLOW, [(30, 58), (46, 32), (62, 58)], width=1.5)
    result["shapes"] = i

    i = Icon()  # draw line: a ruler, diagonal, with ticks
    ruler = along(6, 50, 58, 14, [(0, 9), (1, 9)])
    i.add(WOOD, ruler)
    for k in range(1, 8):
        t = k / 8.0
        x, y = 6 + 52 * t, 50 - 36 * t
        length = 6 if k % 2 == 0 else 3.5
        i.ink(rotate(rect(x - 0.8, y - 9, x + 0.8, y - 9 + length), x, y,
                     -34.7))
    result["ruler"] = i

    i = Icon()  # image: a framed picture of hills and the sun
    i.add(GREY, rect(4, 10, 60, 54))
    i.add(((160, 210, 255, 255), (220, 240, 255, 255)), rect(9, 15, 55, 49),
          outline=False)
    i.add(GREEN, [(9, 49), (9, 38), (24, 26), (36, 38), (44, 32), (55, 42),
                  (55, 49)], outline=False)
    i.add(YELLOW, circle(44, 22, 5), outline=False)
    result["image"] = i

    i = Icon()  # text: a capital T
    i.add(((90, 96, 110, 255), (36, 40, 50, 255)),
          [(8, 6), (56, 6), (56, 18), (38, 18), (38, 58), (26, 58),
           (26, 18), (8, 18)], width=1.0)
    result["text"] = i

    i = Icon()  # fill: a square half filled
    i.add(PAPER, rect(8, 8, 56, 56), width=2.5)
    i.add(BLUE, [(8, 56), (8, 30), (56, 30), (56, 56)], outline=False)
    result["fill"] = i

    i = Icon()  # select: a dashed marquee with a pointer
    for k in range(5):
        x = 6 + k * 10
        i.ink(rect(x, 8, x + 6, 11))
        i.ink(rect(x, 47, x + 6, 50))
    for k in range(4):
        y = 8 + k * 10
        i.ink(rect(6, y, 9, y + 6))
        i.ink(rect(51, y, 54, y + 6))
    i.add(PAPER, [(32, 26), (32, 58), (39, 51), (44, 62), (49, 60), (44, 49),
                  (54, 49)], width=2)
    result["select"] = i

    i = Icon()  # vertical space: two bars and an arrow up and down
    i.add(GREY, rect(4, 6, 60, 14))
    i.add(GREY, rect(4, 50, 60, 58))
    i.add(RED, [(32, 18), (44, 28), (36, 28), (36, 36), (44, 36), (32, 46),
                (20, 36), (28, 36), (28, 28), (20, 28)], width=1.5)
    result["vertical-space"] = i

    i = Icon()  # hand: a simple open hand
    palm = [(16, 30), (16, 18), (21, 18), (21, 30), (22, 12), (27, 12),
            (27, 30), (28, 10), (33, 10), (33, 30), (34, 13), (39, 13),
            (39, 34), (44, 26), (49, 28), (40, 50), (34, 58), (22, 58),
            (16, 48)]
    i.add(((255, 236, 210, 255), (236, 196, 156, 255)), palm)
    result["hand"] = i

    i = Icon()  # default tool: a pencil and a star
    pencil(i, 8, 56, 44, 20, half=5)
    star = []
    for k in range(10):
        r = 12 if k % 2 == 0 else 5
        a = math.radians(-90 + 36 * k)
        star.append((48 + r * math.cos(a), 16 + r * math.sin(a)))
    i.add(YELLOW, star, width=1.5)
    result["default-tool"] = i

    i = Icon()  # fill opacity: a chequered square under a translucent one
    i.add(PAPER, rect(6, 6, 46, 46))
    for row in range(4):
        for col in range(4):
            if (row + col) % 2 == 0:
                i.add(GREY, rect(6 + col * 10, 6 + row * 10, 16 + col * 10,
                                 16 + row * 10), outline=False)
    i.add((40, 110, 220, 150), rect(20, 20, 58, 58), width=2)
    result["fill-opacity"] = i

    # Zoom

    for name, plus_sign in (("zoom-in", True), ("zoom-out", False)):
        i = Icon()
        magnifier(i, 26, 26, 17)
        i.ink(rect(16, 24, 36, 28.5))
        if plus_sign:
            i.ink(rect(23.8, 16, 28.2, 36))
        result[name] = i

    i = Icon()  # zoom to fit: page with a left-right arrow across it
    i.add(PAPER, [(14, 6), (50, 6), (50, 58), (14, 58)])
    i.add(BLUE, [(4, 32), (16, 21), (16, 28), (48, 28), (48, 21), (60, 32),
                 (48, 43), (48, 36), (16, 36), (16, 43)])
    result["zoom-fit"] = i

    # Layers

    i = Icon()
    layers(i)
    plus(i, 50, 50, 10)
    result["layer-new"] = i

    i = Icon()
    layers(i)
    cross(i, 50, 50, 11)
    result["layer-delete"] = i

    i = Icon()
    layers(i)
    pencil(i, 30, 58, 60, 28, half=4.5)
    result["layer-rename"] = i

    i = Icon()  # merge down: two layers and an arrow into the lower one
    layers(i, top=18, count=2, step=14)
    i.add(YELLOW, [(28, 2), (36, 2), (36, 12), (44, 12), (32, 24), (20, 12),
                   (28, 12)], width=1.5)
    result["layer-merge"] = i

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
        columns = 8
        for k, (name, icon) in enumerate(sorted(items.items())):
            svg = hvif.svg(icon.styles, icon.shapes)
            body = svg[svg.index(">") + 1:svg.rindex("</svg>")]
            body = body.replace('id="g', f'id="i{k}g').replace(
                'url(#g', f'url(#i{k}g')
            parts.append(f'<g transform="translate({(k % columns) * 70},'
                         f'{(k // columns) * 70})">{body}</g>')
        rows = (len(items) + columns - 1) // columns
        with open(sys.argv[2], "w") as preview:
            preview.write('<svg xmlns="http://www.w3.org/2000/svg" '
                          f'width="{columns * 70}" height="{rows * 70}" '
                          f'viewBox="0 0 {columns * 70} {rows * 70}">'
                          + "".join(parts) + "</svg>")
    print(f"{len(items)} icons")


if __name__ == "__main__":
    main()
