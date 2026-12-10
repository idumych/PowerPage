#!/usr/bin/env python3
# Copyright 2026, Ian Dumych, idumych@gmail.com.
# SPDX-License-Identifier: MIT
"""make-test-pdfs.py OUTDIR - self-made test documents for PowerPage.

Writes, with nothing but Python and Pillow (all text is our own):
  text.pdf      3 born-digital pages with real text (Helvetica) and an
                outline, written by hand as PDF objects
  scan.pdf      4 "scanned" pages: text rendered to an image at 200 dpi,
                tilted (+3.5, -2, 0 degrees) and one page upside down, with
                a little noise; no text layer - the OCR/deskew fixture
  page.png      one scanned-looking page as an image, for drops and
                "Create PDF from images"
"""
import os
import random
import sys
import zlib

from PIL import Image, ImageDraw, ImageFilter, ImageFont

PARAGRAPHS = [
    "PowerPage test document",
    "This page was made by PowerPage's own test tools. It is plain text "
    "set in a common typeface so that text recognition has something "
    "easy to read.",
    "The quick brown fox jumps over the lazy dog. Pack my box with five "
    "dozen liquor jugs. How vexingly quick daft zebras jump.",
    "Scanned pages are often a little crooked, and sometimes upside down. "
    "PowerPage straightens them and turns them the right way up before it "
    "recognises their text.",
    "Numbers: 0123456789. Dates: 10 December 2026. Words to search for: "
    "giraffe, harbour, lantern.",
]


def wrap(draw, text, font, width):
    words = text.split()
    lines = []
    line = ""
    for word in words:
        trial = (line + " " + word).strip()
        if draw.textlength(trial, font=font) > width and line:
            lines.append(line)
            line = word
        else:
            line = trial
    if line:
        lines.append(line)
    return lines


def find_font(bold=False):
    names = ["DejaVuSans-Bold.ttf" if bold else "DejaVuSans.ttf",
             "NotoSans-Bold.ttf" if bold else "NotoSans-Regular.ttf",
             "LiberationSans-Bold.ttf" if bold else
             "LiberationSans-Regular.ttf"]
    for root in ("/usr/share/fonts", "/boot/system/data/fonts"):
        for dirpath, _, files in os.walk(root):
            for name in names:
                if name in files:
                    return os.path.join(dirpath, name)
    return None


def scan_page(number, angle, upside_down, dpi=200):
    width, height = int(8.27 * dpi), int(11.69 * dpi)
    page = Image.new("L", (width, height), 255)
    draw = ImageDraw.Draw(page)
    regular = find_font()
    bold = find_font(True)
    size = dpi * 12 // 72
    body = ImageFont.truetype(regular, size) if regular else \
        ImageFont.load_default()
    head = ImageFont.truetype(bold, size * 2) if bold else body
    margin = dpi
    y = margin
    draw.text((margin, y), f"{PARAGRAPHS[0]}, page {number}", font=head,
              fill=0)
    y += size * 4
    for paragraph in PARAGRAPHS[1:]:
        for line in wrap(draw, paragraph, body, width - 2 * margin):
            draw.text((margin, y), line, font=body, fill=0)
            y += int(size * 1.5)
        y += size
    if angle:
        page = page.rotate(angle, resample=Image.BICUBIC, fillcolor=255)
    if upside_down:
        page = page.rotate(180)
    rng = random.Random(number)
    pixels = page.load()
    for _ in range(width * height // 400):
        x, yy = rng.randrange(width), rng.randrange(height)
        pixels[x, yy] = rng.choice((0, 90, 180))
    return page.filter(ImageFilter.GaussianBlur(0.6)).convert("RGB")


def pdf_string(text):
    return "(" + text.replace("\\", "\\\\").replace("(", "\\(") \
        .replace(")", "\\)") + ")"


def text_pdf(path):
    objects = []

    def add(body):
        objects.append(body)
        return len(objects)

    catalog = add(None)
    pages = add(None)
    font = add(b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>")
    outlines = add(None)
    page_ids = []
    for number in range(1, 4):
        lines = [f"{PARAGRAPHS[0]}, page {number}", ""]
        for paragraph in PARAGRAPHS[1:]:
            words = paragraph.split()
            line = ""
            for word in words:
                if len(line) + len(word) > 80:
                    lines.append(line)
                    line = word
                else:
                    line = (line + " " + word).strip()
            lines.append(line)
            lines.append("")
        stream = "BT /F1 18 Tf 72 770 Td " + pdf_string(lines[0]) + " Tj " \
            "/F1 11 Tf 0 -30 Td 14 TL " + " ".join(
                pdf_string(l) + " '" for l in lines[2:]) + " ET"
        data = zlib.compress(stream.encode("latin-1"))
        content = add(b"<< /Length %d /Filter /FlateDecode >>\nstream\n"
                      % len(data) + data + b"\nendstream")
        page_ids.append(add(
            ("<< /Type /Page /Parent %d 0 R /MediaBox [0 0 595 842] "
             "/Resources << /Font << /F1 %d 0 R >> >> /Contents %d 0 R >>"
             % (pages, font, content)).encode()))
    items = []
    for i, page in enumerate(page_ids):
        items.append(add(None))
    for i, (item, page) in enumerate(zip(items, page_ids)):
        body = "<< /Title (Page %d) /Parent %d 0 R /Dest [%d 0 R /Fit]" % (
            i + 1, outlines, page)
        if i > 0:
            body += " /Prev %d 0 R" % items[i - 1]
        if i + 1 < len(items):
            body += " /Next %d 0 R" % items[i + 1]
        objects[item - 1] = (body + " >>").encode()
    objects[outlines - 1] = ("<< /Type /Outlines /First %d 0 R /Last %d 0 R "
                             "/Count %d >>" % (items[0], items[-1],
                                               len(items))).encode()
    objects[catalog - 1] = ("<< /Type /Catalog /Pages %d 0 R /Outlines %d 0 R "
                            "/PageMode /UseOutlines >>"
                            % (pages, outlines)).encode()
    objects[pages - 1] = ("<< /Type /Pages /Kids [%s] /Count %d >>" % (
        " ".join("%d 0 R" % p for p in page_ids), len(page_ids))).encode()

    out = bytearray(b"%PDF-1.4\n%\xe2\xe3\xcf\xd3\n")
    offsets = []
    for number, body in enumerate(objects, 1):
        offsets.append(len(out))
        out += b"%d 0 obj\n" % number + body + b"\nendobj\n"
    xref = len(out)
    out += b"xref\n0 %d\n0000000000 65535 f \n" % (len(objects) + 1)
    for offset in offsets:
        out += b"%010d 00000 n \n" % offset
    out += (b"trailer\n<< /Size %d /Root %d 0 R /Info << /Title "
            b"(PowerPage test document) >> >>\nstartxref\n%d\n%%%%EOF\n"
            % (len(objects) + 1, catalog, xref))
    with open(path, "wb") as f:
        f.write(out)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "obj/fixtures"
    os.makedirs(out, exist_ok=True)
    text_pdf(os.path.join(out, "text.pdf"))
    pages = [scan_page(1, 3.5, False), scan_page(2, -2.0, False),
             scan_page(3, 0, True), scan_page(4, 0, False)]
    pages[0].save(os.path.join(out, "scan.pdf"), "PDF", resolution=200,
                  save_all=True, append_images=pages[1:])
    scan_page(5, 1.5, False).save(os.path.join(out, "page.png"), dpi=(200, 200))
    print("wrote", ", ".join(sorted(os.listdir(out))), "in", out)


if __name__ == "__main__":
    main()
