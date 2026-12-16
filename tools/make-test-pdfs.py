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
  clean.pdf     2 straight 300 dpi scans (greyscale, Flate) of known text,
                for OCR accuracy and text-layer positions
  skew.pdf      12 noisy, blurred JPEG scans tilted by +-0.5 ... +-7 degrees
  orient.pdf    4 scans turned by 0, 90, 180 and 270 degrees
  bilevel.pdf   1 black-and-white (1 bit, CCITT G4) scan tilted 2 degrees
  picture.pdf   1 straight 300 dpi scan (grey, Flate) of text around a
                photo-like picture, for OCR's picture regions
  smoke.pdf     text.pdf's first page, titled "smoke": tests/data/smoke.pdf
                is a copy, which the AppImage smoke tests open
  truth.txt     what the engine tests expect of them, one fact per line:
                  skew FILE PAGE DEGREES     (StraightenPage() angle, cw +)
                  orient FILE PAGE DEGREES   (cw turn that makes it upright)
                  word FILE PAGE X0 Y0 X1 Y1 TEXT   (points, top left;
                                             untilted for skew.pdf)
                  picture FILE PAGE X0 Y0 X1 Y1     (points, top left)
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
    # By name first: os.walk's order isn't fixed, and a different font
    # wraps the text differently (the tests' line numbers then move).
    for name in names:
        for root in ("/usr/share/fonts", "/boot/system/data/fonts"):
            for dirpath, _, files in sorted(os.walk(root)):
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


PRESERVATION = [
    "We the People of the United States, in Order to form a more perfect "
    "Union, establish Justice, insure domestic Tranquility, provide for the "
    "common defence, promote the general Welfare, and secure the Blessings "
    "of Liberty to ourselves and our Posterity, do ordain and establish this "
    "Constitution for the United States of America.",
]


def known_page(number, dpi, angle=0.0, turn=0, noise=True, blur=0.6):
    """A page of known text. Returns (image, words); words are
    (x0, y0, x1, y1, text) in points on the untilted, unturned page.
    angle and turn follow Pillow (counter-clockwise positive), so the
    StraightenPage()/DetectOrientation() answer is +angle / +turn."""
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
    words = []
    scale = 72.0 / dpi

    def put_line(x, y, line, font):
        for word in line.split(" "):
            if word:
                box = draw.textbbox((x, y), word, font=font)
                draw.text((x, y), word, font=font, fill=0)
                words.append((box[0] * scale, box[1] * scale,
                              box[2] * scale, box[3] * scale, word))
            x += draw.textlength(word + " ", font=font)

    y = margin
    put_line(margin, y, f"{PARAGRAPHS[0]}, page {number}", head)
    y += size * 4
    for paragraph in PARAGRAPHS[1:] + PRESERVATION:
        for line in wrap(draw, paragraph, body, width - 2 * margin):
            put_line(margin, y, line, body)
            y += int(size * 1.5)
        y += size
    if angle:
        page = page.rotate(angle, resample=Image.BICUBIC, fillcolor=255)
    if turn:
        page = page.rotate(turn, expand=True)
    if noise:
        rng = random.Random(number * 7919 + int(angle * 100) + turn)
        pixels = page.load()
        w, h = page.size
        for _ in range(w * h // 400):
            x, yy = rng.randrange(w), rng.randrange(h)
            pixels[x, yy] = rng.choice((0, 90, 180))
    if blur:
        page = page.filter(ImageFilter.GaussianBlur(blur))
    return page, words


def picture_page(dpi):
    """Text above and below a photo-like picture (shaded sky, hills, a
    sun, grain). Returns (image, picture box in points)."""
    page, _ = known_page(50, dpi, noise=False, blur=0.4)
    width = page.size[0]
    pw, ph = int(4.5 * dpi), int(3 * dpi)
    picture = Image.new("L", (pw, ph))
    pixels = picture.load()
    rng = random.Random(50)
    for y in range(ph):
        for x in range(pw):
            v = 150 - 60 * y // ph
            if y > ph * 0.6 + 0.15 * ph * ((x * 7 // pw) % 2):
                v = 60 - 30 * y // ph
            if (x - pw * 0.7) ** 2 + (y - ph * 0.3) ** 2 < (ph * 0.12) ** 2:
                v = 250
            pixels[x, y] = max(0, min(255, v + rng.randrange(-40, 41)))
    x0, y0 = (width - pw) // 2, int(6.2 * dpi)
    # Clear the text where the picture goes, with a margin.
    ImageDraw.Draw(page).rectangle((0, y0 - dpi // 4, width,
                                    y0 + ph + dpi // 4), fill=255)
    page.paste(picture, (x0, y0))
    scale = 72.0 / dpi
    return page, (x0 * scale, y0 * scale, (x0 + pw) * scale,
                  (y0 + ph) * scale)


def save_pdf(path, pages, dpi):
    pages[0].save(path, "PDF", resolution=dpi, save_all=True,
                  append_images=pages[1:])


def flate_grey_pdf(path, pages, dpi):
    """Image-only PDF with 8-bit grey Flate images (Pillow only writes
    JPEG for grey), written by hand."""
    objects = [None, None]
    kids = []
    for page in pages:
        w, h = page.size
        data = zlib.compress(page.tobytes())
        objects.append(b"<< /Type /XObject /Subtype /Image /Width %d "
                       b"/Height %d /ColorSpace /DeviceGray "
                       b"/BitsPerComponent 8 /Filter /FlateDecode "
                       b"/Length %d >>\nstream\n" % (w, h, len(data))
                       + data + b"\nendstream")
        image = len(objects)
        pw, ph = w * 72.0 / dpi, h * 72.0 / dpi
        content = b"q %.2f 0 0 %.2f 0 0 cm /Im0 Do Q" % (pw, ph)
        objects.append(b"<< /Length %d >>\nstream\n" % len(content)
                       + content + b"\nendstream")
        objects.append(b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %.2f "
                       b"%.2f] /Resources << /XObject << /Im0 %d 0 R >> >> "
                       b"/Contents %d 0 R >>" % (pw, ph, image,
                                                 len(objects)))
        kids.append(len(objects))
    objects[0] = b"<< /Type /Catalog /Pages 2 0 R >>"
    objects[1] = b"<< /Type /Pages /Kids [%s] /Count %d >>" % (
        b" ".join(b"%d 0 R" % k for k in kids), len(kids))
    write_objects(path, objects)


def g4_pdf(path, page, dpi):
    """One-page PDF with a 1-bit CCITT G4 image: Pillow (libtiff) encodes
    a one-strip TIFF and we lift the strip out."""
    import io
    w, h = page.size
    tiff = io.BytesIO()
    page.save(tiff, "TIFF", compression="group4", tiffinfo={278: h})
    tiff.seek(0)
    image = Image.open(tiff)
    offsets, counts = image.tag_v2[273], image.tag_v2[279]
    if isinstance(offsets, int):
        offsets, counts = (offsets,), (counts,)
    if len(offsets) != 1:
        raise SystemExit("libtiff wrote %d strips" % len(offsets))
    data = tiff.getvalue()[offsets[0]:offsets[0] + counts[0]]
    # libtiff codes runs of 0 bits as white; Pillow's 1-bit TIFFs are
    # min-is-black (0 = black), so the decoded 1 bits are the black ones.
    black_is_1 = "false" if image.tag_v2.get(262) == 0 else "true"
    pw, ph = w * 72.0 / dpi, h * 72.0 / dpi
    content = b"q %.2f 0 0 %.2f 0 0 cm /Im0 Do Q" % (pw, ph)
    objects = [
        b"<< /Type /Catalog /Pages 2 0 R >>",
        b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %.2f %.2f] "
        b"/Resources << /XObject << /Im0 4 0 R >> >> /Contents 5 0 R >>"
        % (pw, ph),
        b"<< /Type /XObject /Subtype /Image /Width %d /Height %d "
        b"/ColorSpace /DeviceGray /BitsPerComponent 1 "
        b"/Filter /CCITTFaxDecode /DecodeParms << /K -1 /Columns %d "
        b"/Rows %d /BlackIs1 %s >> /Length %d >>\nstream\n"
        % (w, h, w, h, black_is_1.encode(), len(data)) + data
        + b"\nendstream",
        b"<< /Length %d >>\nstream\n" % len(content) + content
        + b"\nendstream",
    ]
    write_objects(path, objects)


def write_objects(path, objects):
    out = bytearray(b"%PDF-1.4\n%\xe2\xe3\xcf\xd3\n")
    offsets = []
    for number, body in enumerate(objects, 1):
        offsets.append(len(out))
        out += b"%d 0 obj\n" % number + body + b"\nendobj\n"
    xref = len(out)
    out += b"xref\n0 %d\n0000000000 65535 f \n" % (len(objects) + 1)
    for offset in offsets:
        out += b"%010d 00000 n \n" % offset
    out += (b"trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n"
            % (len(objects) + 1, xref))
    with open(path, "wb") as f:
        f.write(out)


def known_documents(out):
    truth = []
    clean = []
    for number in (1, 2):
        page, words = known_page(number, 300, noise=False, blur=0.4)
        clean.append(page)
        truth += ["word clean.pdf %d %.2f %.2f %.2f %.2f %s"
                  % ((number - 1,) + w) for w in words]
    flate_grey_pdf(os.path.join(out, "clean.pdf"), clean, 300)

    angles = [0.5, -0.5, 1, -1, 2, -2, 3.5, -3.5, 5, -5, 7, -7]
    skewed = []
    for i, angle in enumerate(angles):
        page, words = known_page(10 + i, 200, angle=angle)
        skewed.append(page.convert("RGB"))
        truth.append("skew skew.pdf %d %g" % (i, angle))
        if angle == 7:
            truth += ["word skew.pdf %d %.2f %.2f %.2f %.2f %s"
                      % ((i,) + w) for w in words]
    save_pdf(os.path.join(out, "skew.pdf"), skewed, 200)

    turned = []
    for i, turn in enumerate((0, 90, 180, 270)):
        turned.append(known_page(30 + i, 200, turn=turn)[0].convert("RGB"))
        truth.append("orient orient.pdf %d %d" % (i, turn))
    save_pdf(os.path.join(out, "orient.pdf"), turned, 200)

    page = known_page(40, 300, angle=2, noise=False, blur=0)[0]
    g4_pdf(os.path.join(out, "bilevel.pdf"),
           page.point(lambda v: 255 if v > 128 else 0).convert("1"), 300)
    truth.append("skew bilevel.pdf 0 2")

    page, box = picture_page(300)
    flate_grey_pdf(os.path.join(out, "picture.pdf"), [page], 300)
    truth.append("picture picture.pdf 0 %.2f %.2f %.2f %.2f" % box)
    with open(os.path.join(out, "truth.txt"), "w") as f:
        f.write("\n".join(truth) + "\n")


def pdf_string(text):
    return "(" + text.replace("\\", "\\\\").replace("(", "\\(") \
        .replace(")", "\\)") + ")"


def text_pdf(path, page_count=3, title="PowerPage test document"):
    objects = []

    def add(body):
        objects.append(body)
        return len(objects)

    catalog = add(None)
    pages = add(None)
    font = add(b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>")
    outlines = add(None)
    page_ids = []
    for number in range(1, page_count + 1):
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
            b"%s >> >>\nstartxref\n%d\n%%%%EOF\n"
            % (len(objects) + 1, catalog, pdf_string(title).encode("latin-1"),
               xref))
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
    text_pdf(os.path.join(out, "smoke.pdf"), 1, "smoke")
    known_documents(out)
    print("wrote", ", ".join(sorted(os.listdir(out))), "in", out)


if __name__ == "__main__":
    main()
