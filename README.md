<!-- Copyright 2026, Ian Dumych, idumych@gmail.com. SPDX-License-Identifier: MIT -->
# PowerPage

![PowerPage: crooked scans in, clean PDFs out. A crooked scanned page with the Auto straighten dialog, an arrow to the same page straightened, and OCR search finding a word](docs/hero.png)

A native PDF editor for **Renku OS / Haiku**, **VitruvianOS** (V\OS, a
BeOS-like OS based on Linux) and **Linux** (through Hokku, a Cosmoe fork),
written against the BeAPI. Its first release is about:

- **text recognition (OCR)**: make scanned PDFs searchable and their text
  selectable (Tesseract);
- **automatic straightening and rotation** of scanned pages: crooked pages
  are levelled and upside-down pages turned the right way up;
- **a familiar UI**: tabs for several documents, page thumbnails and
  bookmarks, continuous scrolling, zoom, find, drag and drop.

PowerPage is **modelled on PDF-XChange Editor** (Tracker Software, Windows).
It is a clean-room design built from PDF-XChange Editor's behaviour, public
screenshots and documentation only; no code, icons or artwork are copied.
PowerPage is not affiliated with or endorsed by Tracker Software Products.

![PowerPage on Renku OS: a scanned page straightened and recognised, with "giraffe" found in its text](docs/screenshots/haiku-ocr-find.png)

## Status

Early development; nothing is released yet.

| Part | State |
|---|---|
| Repository skeleton, packaging, CI | done |
| Engine API (`src/core/Engine.h`) | done; placeholder engine for UI work (`ENGINE=stub`) |
| Engine: MuPDF rendering, saving, page edits | done (host tests on MuPDF 1.20.3, 1.23, 1.25) |
| OCR (Tesseract 4/5) | done; on Renku tested with a test build of Tesseract 5.5.5 (HaikuPorts has only 3.05, which PowerPage can't use) |
| Automatic straightening / rotation | done (deskew via Leptonica on every platform; orientation needs Tesseract) |
| Main window: tabs, thumbnails, bookmarks, page view, zoom, rotate view, find, text selection | done; tested on Linux (Hokku, X11) and on Renku |
| OCR, rotate, auto straighten dialogs; straighten tool with preview | done |
| Drag and drop: PDFs open, images become pages | done; tested on Renku (from Tracker) |
| Undo, printing, comments, forms, password-protected files | not yet |
| Tested on Renku OS | build00115 in QEMU: open, render, thumbnails, drag and drop, auto straighten, rotate, save as and reopen, OCR, find, remembered window |
| Linux (Hokku, X11) | run under Xvfb from a local build: the same checks as on Renku |
| Built for V\OS (.deb) and Linux (AppImage) in CI | set up; CI not green yet, packages not yet tested |

The UI and how it maps to PDF-XChange Editor's are in `docs/ui.md`; the engine
API in `docs/design.md`.

## Building

    make            # ./PowerPage (Haiku/Renku, V\OS, or Linux with Hokku)
    make ENGINE=stub
    make test       # host unit tests of the portable core
    sh tools/haiku-typecheck.sh

On Haiku/Renku the real engine needs `mupdf_devel` (HaikuPorts) and
Tesseract/Leptonica development packages. `python3 tools/make-test-pdfs.py
obj/fixtures` writes self-made test documents (a text PDF and a crooked
"scan").

## Licence

PowerPage's own code is **MIT** (`LICENSE`). The **built application is
distributed under the AGPL-3.0**, because it links MuPDF; see
`LICENSING.md`. The packages ship the AGPL text and MuPDF's licence.
