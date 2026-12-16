<!-- Copyright 2026, Ian Dumych, idumych@gmail.com. SPDX-License-Identifier: MIT -->
# PowerPage

![PowerPage: handwritten notes, searchable scans. Screenshots of notes with recognised shapes on ruled paper, a Xournal++ journal on graph paper, and an upside-down scanned page with an OCR arrow to the same page turned upright with its recognised words selected](docs/hero.png)

**Handwritten notes and PDF annotation for Renku OS /
[Haiku](https://www.haiku-os.org), VitruvianOS (V\OS, a BeOS-like OS based on
Linux) and Linux (through [Hokku](https://github.com/idumych/hokku), a Cosmoe
fork), written against the BeAPI.**

Write and draw on blank paper or on the pages of a PDF with a pen, a
highlighter, shapes and text, in layers, and save the result as a Xournal++
journal (`.xopp`) or export it as a PDF. PowerPage also does what it was first
written for: it straightens crooked scans, turns upside-down pages the right
way up and recognises their text (OCR), so scanned pages become searchable.

> **[Download PowerPage 0.1.0](https://github.com/idumych/PowerPage/releases/tag/v0.1.0)**
> for Haiku R1/beta6 and Renku OS (x86_64), VitruvianOS 0.7 (amd64, arm64) and
> Linux (x86_64, aarch64):
>
> - Haiku, Renku: `pkgman install ./powerpage-0.1.0-1-x86_64.hpkg`
> - VitruvianOS: `sudo apt install ./powerpage_0.1.0-1_amd64.deb` (`_arm64.deb` on ARM)
> - Linux (glibc 2.39+): `chmod +x PowerPage-0.1.0-x86_64.AppImage` and run it (`-aarch64` on ARM)
>
> A first release: see [Status](#status) for what was tested where. There is
> no Renku OS arm64 package yet.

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
  text selected and copied; find text in the PDF. The OCR dialog picks pages
  (all, current, a list, odd or even), picks the resolution itself, detects
  skew and rotation with or without fixing the page, can leave out existing
  text, comments and form fields, and writes either invisible text over the
  scan, real visible text in place of the scanned words, or a clean new page
  of text and pictures, optionally into a new document.
- Images become pages (scans) or pictures on a page.

**Files and window**
- Opens and saves Xournal++ journals (`.xopp`, and old `.xoj`); prints.
- Several journals in tabs; page thumbnails, the PDF's outline and the layers
  in a sidebar; zoom slider; fullscreen; drag and drop from Tracker or the
  desktop.

## Screenshots

Taken on Renku OS (nightly build00119) in a VM, on VitruvianOS 0.7.0 in a VM,
and on Linux (X11, and sway for Wayland).

### Notes and PDFs

| | |
|---|---|
| ![Notes on ruled paper: a heading typed with the text tool, and a rectangle and an ellipse tidied by the shape recogniser](docs/screenshots/renku-notes.png) | ![A PDF annotated with a pen stroke and a highlighter mark](docs/screenshots/renku-annotate-pdf.png) |
| **Notes on ruled paper, shapes recognised** | **Annotating a PDF** |
| ![The Journal menu with the Paper background submenu: plain, ruled, staves, graph, dotted, isometric and more](docs/screenshots/renku-paper-menu.png) | ![A journal saved by Xournal++ 1.3.8 open in PowerPage: graph paper with a border, pen, highlighter and text](docs/screenshots/renku-xournalpp-file.png) |
| **Paper backgrounds** | **A journal saved by Xournal++** |
| ![Linux under sway: a PDF open, with its page in the sidebar](docs/screenshots/linux-wayland-pdf.png) | ![A page rotated clockwise, with the ink on it turned too](docs/screenshots/renku-rotate-page.png) |
| **A PDF on Linux (Wayland)** | **Rotating a page turns its ink too** |

### Scans and text recognition

| | |
|---|---|
| ![Page 3 of a scan, upside down](docs/screenshots/linux-upside-down.png) | ![The same page turned the right way up by Auto straighten, the status bar reporting 2 pages levelled and 1 turned of 4](docs/screenshots/linux-turned-upright.png) |
| **An upside-down scanned page…** | **…turned the right way up by Auto straighten** |
| ![Straighten page: a bar above the page with a slider from -15 to 15 degrees, started at the detected skew of 3.5 degrees, guide lines and a live preview of the levelled page](docs/screenshots/linux-straighten-page.png) | ![VitruvianOS: a crooked scan levelled by Auto straighten, the status bar reporting 2 pages levelled and 1 turned of 4](docs/screenshots/vos-straighten.png) |
| **Straighten page by hand, with a live preview** | **Auto straighten on VitruvianOS** |
| ![The Recognise text (OCR) dialog over a crooked scan: pages all, current or custom with an odd/even subset, language, automatic accuracy, detect skew and rotation, ignore existing text, comments and form fields, output type Editable text and images, fix skew and rotation, create a new document](docs/screenshots/renku-ocr-dialog.png) | ![The OCR dialog's Type menu open, each output type with a line on what it does: Searchable image, Editable text and images, Fine page content](docs/screenshots/renku-ocr-types.png) |
| **Recognising a crooked scan** | **Three kinds of output** |
| ![The OCR dialog's Accuracy menu: Automatic, Fast (200 dpi), Normal (300 dpi), Best (400 dpi)](docs/screenshots/linux-ocr-accuracy.png) | ![The Recognising text window over the scan: Recognising page 4 of 4, a progress bar and Cancel](docs/screenshots/linux-ocr-progress.png) |
| **Accuracy: automatic or 200–400 dpi** | **Recognising in the background, with Cancel** |
| ![The crooked scan recognised as editable text in a new tab: the page straightened, the scanned words replaced by real text on their lines, the paper's speckles left as they were](docs/screenshots/renku-ocr-editable.png) | ![The same scan as fine page content: the recognised text set anew on clean white](docs/screenshots/renku-ocr-fine.png) |
| **Editable text and images** | **Fine page content** |
| ![The scan straightened and recognised, with "giraffe" found in its text](docs/screenshots/renku-ocr-find.png) | ![A page rotated clockwise, with the ink on it turned too](docs/screenshots/renku-rotate-page.png) |
| **Straightened, recognised, found** | **Rotating a page turns its ink too** |
| ![Page 3 after OCR, upright, with a line of recognised words selected by Select text](docs/screenshots/linux-ocr-select-text.png) | |
| **Recognised words can be selected and copied** | |

## Status

0.1.0 is the first release of the Xournal++-style rework. The Linux x86_64
AppImage went through the full release test: opening a PDF, OCR and Find,
Auto straighten, drawing and saving a journal, and PDF export. The other
packages were built but not run for this release (see Platforms). Most of the
rest was checked by hand on Renku OS during development, as listed below;
what isn't listed is written but not yet tried by hand.

| Part | State |
|---|---|
| Engine: MuPDF rendering, saving, page edits | done (host tests on MuPDF 1.20.3, 1.23, 1.25) |
| Journal model, `.xopp` / `.xoj` files, PDF export | host tests (62 with MuPDF, also under AddressSanitizer); on Renku: saved, closed and reopened a journal; opened a file saved by Xournal++ 1.3.8; exported a PDF whose text is still searchable (checked with `pdftotext`) |
| Pen, highlighter, text, shape recogniser | works on Renku |
| Eraser, selection, cut/copy/paste, vertical space, image tool, other drawing types, undo | written; not yet tried on any platform |
| Paper backgrounds | ruled with margin works on Renku; the other styles are host-tested against measurements of Xournal++'s exports |
| Layers, page operations (new, duplicate, move, delete) | written; not yet tried on any platform |
| Rotation, straightening and OCR on a journal | work on Renku: Auto straighten levelled 2 of 4 scanned pages, OCR recognised 4 pages (374 words), Find found a word in the recognised text, Rotate page turned the ink with the page |
| Enhanced OCR dialog: page range with odd/even, automatic resolution, detect skew and rotation with or without fixing the page, ignore existing text, comments and form fields; output as searchable image, editable text and images, or fine page content; into a new document | works on Renku: each output type on a crooked scan, the crooked page left crooked and still searchable, even pages recognised into a new tab; 17 new host tests. Editable text and Fine page content checked again on Renku on a 4-page crooked scan: the visible text sits on Tesseract's baselines and every line is sized to its capitals, so lines no longer come out condensed. Visible text is Helvetica, so bold becomes regular, and each word is stretched to its scanned width, so word spacing is a little uneven |
| Window: menus, toolbars, tabs, sidebar, status bar | works on Renku |
| Packages | `.hpkg` built in a Haiku R1/beta6 VM, `.deb` and AppImage in CI; the x86_64 AppImage release-tested, the aarch64 one started in CI, the others not run for 0.1.0 |

**Known limits.** OCR needs Tesseract's language files: the packages ship
them, but a build run from its folder greys out OCR unless
`TESSDATA_PREFIX` points at a `tessdata` folder. A journal whose background PDF has moved can't be pointed at
its new place from the app yet: put the PDF back, or next to the journal.
Saving a journal whose PDF was rotated, straightened or recognised writes
that PDF next to the journal as `<journal>.bg.pdf`; the original stays as it
was. Images dropped on a page are centred on the current page. Rotating,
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
| Haiku R1/beta6 (x86_64) | the 0.1.0 `.hpkg`; built on R1/beta6, not yet run there |
| Renku OS (x86_64, nightly build00119) | the same `.hpkg`; built, run and checked by hand in QEMU (see Status) |
| Renku OS (arm64) | no package yet: Renku's arm64 repository has no MuPDF or Tesseract, so they have to be cross-built and linked in first |
| VitruvianOS 0.7 (amd64, arm64) | the 0.1.0 `.deb`s; a build of the same app code opened and straightened a scan on 0.7.0 amd64 in QEMU; arm64 not yet run |
| Linux (Hokku; x86_64, aarch64) | the 0.1.0 AppImages: x86_64 release-tested under X11 (Xvfb); both started under X11 and Wayland in CI. Stylus pressure needs Hokku to pass it on (it doesn't yet) |

## Using it

Start PowerPage from the Deskbar (Applications) or with `powerpage [file…]`;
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
