<!-- Copyright 2026, Ian Dumych, idumych@gmail.com. SPDX-License-Identifier: MIT -->
# PowerPage

![PowerPage: crooked scans in, clean PDFs out. A crooked scanned page with the Auto straighten dialog, an arrow to the same page straightened, and OCR search finding a word](docs/hero.png)

**Handwritten notes and PDF annotation for Renku OS /
[Haiku](https://www.haiku-os.org), VitruvianOS (V\OS, a BeOS-like OS based on
Linux) and Linux (through [Hokku](https://github.com/idumych/hokku), a Cosmoe
fork), written against the BeAPI.**

Write and draw on blank paper or on the pages of a PDF with a pen, a
highlighter, shapes and text, in layers, and save the result as a Xournal++
journal (`.xopp`) or export it as a PDF. PowerPage also does what it was first
written for: it straightens crooked scans, turns upside-down pages the right
way up and recognises their text (OCR), so scanned pages become searchable.

> **Nothing is released yet.** PowerPage is being reworked from a PDF editor
> into a note-taking app; see [Status](#status) for what works where.

## Where it comes from

PowerPage is **modelled on [Xournal++](https://xournalpp.github.io)**: its
window, menus, toolbars, tools, sidebar and file format follow Xournal++ 1.3's.
It is a clean-room design, written from scratch from Xournal++'s user guide, its
documented file format, public screenshots and running Xournal++ as a black
box; no Xournal++ code was read or copied, and its icons and artwork are
PowerPage's own. PowerPage is **not affiliated with or endorsed by the Xournal++
project**. It follows the Haiku Human Interface Guidelines, so wording,
shortcuts and dialogs are Haiku's; `docs/ui.md` lists every difference.

PowerPage's own code is MIT, but the built application links MuPDF and is
therefore distributed under the **AGPL-3.0** (see [Licence](#licence)).

## Features

**Notes**
- Pen, highlighter, eraser (standard, whiteout, delete strokes), text and
  images; Xournal++'s eleven colours and a custom one, five thicknesses, line
  styles and filled shapes.
- Drawing types: shape recogniser, rectangle, ellipse, arrow, double arrow and
  straight line.
- Selection by rectangle, region or object; cut, copy, paste; vertical space;
  undo and redo of every change.
- Paper: plain, ruled, ruled with a margin, staves, graph, dotted, isometric,
  any size and colour.
- Layers on every page: add, delete, rename, merge down, hide.

**PDFs and scans**
- Open a PDF to annotate it; export the journal as a PDF that keeps the
  original's text searchable ("<name>_annotated.pdf"; the original is never
  overwritten).
- Rotate pages, straighten crooked scans automatically or by hand, and turn
  upside-down pages the right way up.
- Recognise text (OCR, Tesseract) so scanned pages can be searched and their
  text selected and copied; find text in the PDF.
- Images become pages (scans) or pictures on a page.

**Files and window**
- Opens and saves Xournal++ journals (`.xopp`, and old `.xoj`); prints.
- Several journals in tabs; page thumbnails, the PDF's outline and the layers
  in a sidebar; zoom slider; fullscreen; drag and drop from Tracker or the
  desktop.

## Screenshots

Taken on Renku OS in a VM, before the rework into a note-taking app: the
straightening and text recognition shown are unchanged, the window around them
now looks like Xournal++'s.

| | |
|---|---|
| ![Auto straighten dialog over a crooked scan](docs/screenshots/haiku-auto-straighten.png) | ![The scan straightened](docs/screenshots/haiku-straightened.png) |
| **Auto straighten** | **The page straightened** |
| ![A recognised page with "giraffe" found in its text](docs/screenshots/haiku-ocr-find.png) | |
| **Text recognised and found** | |

## Status

Early development; nothing is released yet. The Xournal++-style rework is
built but **not yet tested on any platform**.

| Part | State |
|---|---|
| Engine: MuPDF rendering, saving, page edits | done (host tests on MuPDF 1.20.3, 1.23, 1.25) |
| OCR (Tesseract 4/5) | done; on Renku tested with a test build of Tesseract 5.5.5 (HaikuPorts has only 3.05, which PowerPage can't use) |
| Automatic straightening / rotation | done (deskew via Leptonica on every platform; orientation needs Tesseract) |
| Journal model and `.xopp` / `.xoj` files | written; not yet tested on any platform |
| Canvas: pen, highlighter, eraser, shapes, text, images, selection, undo | written; not yet tested on any platform |
| Window: Xournal++'s menus, two toolbar rows, tool options, colours | written; not yet tested on any platform |
| Sidebar: pages (move, duplicate, delete), outline, layers | written; not yet tested on any platform |
| Status bar: page, layer, zoom slider | written; not yet tested on any platform |
| Journal menu: pages, paper format, colour and background, layers | written; not yet tested on any platform |
| Files: new, open, annotate PDF, save as `.xopp`, export as PDF, print, recent, drag and drop | written; not yet tested on any platform |
| Rotation, straightening and OCR on a journal's PDF | written; not yet tested on any platform (the same engine calls were tested on Renku before the rework) |
| Document tabs, find | done before the rework; not yet tested again |
| Built for V\OS (.deb) and Linux (AppImage) in CI | set up; CI not green yet, packages not yet tested |

**Known limits.** A journal whose background PDF has moved can't be pointed at
its new place from the app yet: put the PDF back, or next to the journal.
Images dropped on a page are centred on the current page. Rotating,
straightening and recognising pages clear the undo history. Password-protected
PDFs don't open.

### What's different from Xournal++

- **Tabs:** several journals in one window (Xournal++ opens one per window).
- **Scans:** PowerPage's rotation, straightening and text recognition, in the
  Journal and Tools menus and on the toolbar.
- **Haiku's conventions:** sentence case, the command key for shortcuts, ⌘J
  for Go to page (⌘G is Find again), no F-key or Delete-key menu shortcuts,
  About in the File menu.
- **Left out:** LaTeX, audio, plugins, setsquare, compass, the
  coordinate-system and spline drawing types, presentation mode, pair pages,
  layouts, multi-layer selection, customisable toolbars, PNG and SVG export,
  and a Settings window.

The full list, with the reasons, is in `docs/ui.md`.

## Platforms

| Platform | State |
|---|---|
| Renku OS / Haiku R1/beta6 (x86_64) | the PDF editor before the rework tested in QEMU; the rework not yet |
| Linux (Hokku, X11) | the PDF editor before the rework tested under Xvfb; the rework not yet |
| VitruvianOS 0.6 | a .deb set up in CI (not green yet); not yet tested |

## Using it

Start PowerPage from the Deskbar (Applications) or with `PowerPage [file…]`;
files can be journals, PDFs or images. It opens with a blank journal, as
Xournal++ does. Shortcuts follow Xournal++'s with the command key (Alt on Haiku,
Ctrl on Linux): ⌘⇧P pen, ⌘⇧E eraser, ⌘⇧H highlighter, ⌘⇧T text, ⌘⇧R select
rectangle, ⌘1–5 and ⌘7 drawing types, ⌘D new page after; `docs/ui.md` has every
menu and shortcut.

Settings (tools, colours, the window, the sidebar) are kept in
`~/config/settings/PowerPage` on Haiku and V\OS, `~/.config/cosmoe/PowerPage`
on Linux.

## Building

    make            # ./PowerPage (Haiku/Renku, V\OS, or Linux with Hokku)
    make ENGINE=stub
    make test       # host unit tests of the portable core
    sh tools/haiku-typecheck.sh

On Haiku/Renku the real engine needs `mupdf_devel` (HaikuPorts) and
Tesseract/Leptonica development packages. `python3 tools/make-test-pdfs.py
obj/fixtures` writes self-made test documents (a text PDF and a crooked
"scan"). `python3 tools/make-toolbar-icons.py data/toolbar-icons.rdef` redraws
the toolbar icons.

## How it's built

See `docs/design.md` and `docs/ui.md`.

- `src/core/` is portable C++ with no BeAPI: the PDF, OCR and straightening
  engine (`Engine.h`) and the journal model (`journal/Journal.h`), with host
  tests.
- `src/app/canvas/` is the editing canvas (`JournalView`); `src/app/` the
  window, menus, toolbars, sidebar and dialogs around it.
- Rendering, OCR, straightening, searching, exporting and printing run on
  their own threads, never on a window's.

## Licence

PowerPage's own code is **MIT** (`LICENSE`). The **built application is
distributed under the AGPL-3.0**, because it links MuPDF; see
`LICENSING.md`. The packages ship the AGPL text and MuPDF's licence.

Copyright 2026, Ian Dumych.
