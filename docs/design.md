<!-- Copyright 2026, Ian Dumych, idumych@gmail.com. SPDX-License-Identifier: MIT -->
# PowerPage design

PowerPage is a native BeAPI note-taking and PDF-annotation app for Haiku/Renku
OS, VitruvianOS (V\OS, a BeOS-like OS based on Linux) and Linux (through
Hokku, the Cosmoe fork), modelled on Xournal++ (clean room: user guide, file
format, screenshots and black-box runs only; it began as a PDF editor modelled
on PDF-XChange Editor). The first release is about three things: **the UI, text
recognition (OCR), and automatic straightening/rotation of scanned pages.**

## Layout of the tree

| Path | What | BeAPI? |
|---|---|---|
| `src/core/Engine.h` | the engine API: documents, rendering, OCR, deskew | no |
| `src/core/*.cpp` | engine-independent helpers (status messages, page ranges) | no |
| `src/core/engine/` | the real engine: MuPDF, Tesseract, Leptonica | no |
| `src/core/stub/` | a placeholder engine with no libraries (UI work, CI before the engine) | no |
| `src/app/` | BApplication, windows, views | yes |
| `src/vos/` | V\OS-only headers (BAboutWindow, which its SDK lacks) | yes |
| `tests/` | host unit tests of `src/core` (`make test`) | no |
| `data/` | `PowerPage.rdef` (signature, file types, HVIF icon), `icon.svg` preview | |
| `tools/` | icon generator, test-document generator, Haiku type check, V\OS SDK | |
| `packaging/`, `.github/` | hpkg, deb, AppImage, CI (beos-app-platforms templates) | |

`make` picks the engine: `ENGINE=mupdf` when `src/core/engine/*.cpp` exist,
`ENGINE=stub` otherwise (or when asked). The app only includes `Engine.h`;
no MuPDF, Tesseract or Leptonica header or call appears in `src/app`.

## Platforms

One source tree; the Makefile detects the platform (Haiku, V\OS, Cosmoe).
Platform differences sit behind `APP_VOS` / `APP_COSMOE` and in small helper
files, never scattered:

- **File names:** `entry_ref::name` is a full path on Cosmoe; the app takes
  leaf names from `BPath::Leaf()` / `BEntry::GetName()` only.
- **About window:** `<AboutWindow.h>` is public on Hokku and current Haiku,
  private on R1/beta6 (`__has_include` fallback), missing from the V\OS SDK
  (`src/vos/AboutWindow.h`, V\OS's own header).
- **Settings:** `B_USER_SETTINGS_DIRECTORY/PowerPage` everywhere (`~/config/settings`
  on Haiku and V\OS, `~/.config/cosmoe` on Cosmoe).
- **Libraries:** MuPDF from HaikuPorts (1.20.3) on Haiku; Tesseract 5.5.5
  and Leptonica 1.87 linked statically into the `.hpkg`
  (`tools/build-ocr-static.sh`, Renku's gcc 13), with English and the
  orientation model in `data/PowerPage/tessdata`, found through `find_path()`;
  Debian trixie packages for the `.deb`; Ubuntu 24.04 packages bundled into
  the AppImage.

## Engine API (`src/core/Engine.h`)

The header is the contract; this is a summary. Everything is in namespace
`pp`, and nothing uses BeAPI types.

**Conventions.** Pages are 0-based. Lengths are PDF points. Page coordinates
have their origin at the top left of the page *as displayed* (its `/Rotate`
applied), y down; text boxes, search hits, `PageSize()` and `RenderPage()`
share that space, so `box * scale` is a pixel rectangle in a render. Angles
are degrees, clockwise positive. Pixels are `uint32_t 0xAARRGGBB` (B_RGBA32's
memory order on little-endian), rows top to bottom, no padding.

**Errors.** Calls return `pp::Status`: `Ok()`, a `StatusCode` and a message
for the user (`kStatusNeedsPassword`, `kStatusCancelled`,
`kStatusOcrUnavailable`, `kStatusLanguageMissing`, ...).

**Threads and progress.** A `Document` can be used from several threads; each
call takes the document's lock, and long operations take it per page so
rendering continues meanwhile. `Revision()` / `PageRevision(page)` change when
the document or a page changes, which is what the app's render cache keys on.
Long operations take a `ProgressFunc(done, total, stage) -> bool`; returning
false cancels (`kStatusCancelled`, pages already done stay done). Renders take
a `cancel` flag in `RenderOptions`.

**Document.**

- `Document::Open(path, &doc, password)`, `Document::CreateFromImages(paths, &doc)`
- `Path()`, `Title()`, `IsModified()`, `Save(options)`, `SaveAs(path, options)`
  (`SaveOptions`: incremental, garbage collect)
- `PageCount()`, `PageSize(page, &size)`, `PageRotation(page)`,
  `SetPageRotation(page, degrees)`, `RotatePages(pages, delta)`
- `MovePage(from, to)`, `DeletePages(pages)`, `InsertImagePage(index, image)`
- `RenderPage(page, scale, &bitmap, options)` (scale = pixels per point;
  `RenderOptions`: extra view rotation, clip rectangle for tiles,
  annotations, cancel flag), `RenderThumbnail(page, maxSize, &bitmap)`
- `GetOutline(&items)` (bookmarks tree), `GetPageText(page, &text)` (lines of
  words with boxes, `fromOcr` marking PowerPage's OCR layer),
  `PageHasText(page)`, `Search(query, options, &hits, firstPage, progress)`

**OCR.**

- `OcrAvailable()`, `DefaultTessdataDir()`, `AvailableOcrLanguages(dir, &codes)`,
  `OcrLanguageName(code)`
- `OcrPage(doc, page, options, progress, &result)`,
  `OcrDocument(doc, pages, options, progress, &results)`
- `OcrOptions`: languages, dpi (300), skip pages that already have text,
  straighten first, output (`kOcrSearchableImage` = image plus invisible text,
  or `kOcrTextOnly`), tessdata folder

**Orientation and straightening.**

- `DetectOrientation(doc, page, &r)`: clockwise 0/90/180/270 to make it
  upright, with a confidence
- `DetectSkew(doc, page, &r)`: the angle to give `StraightenPage()`, with a
  confidence
- `StraightenPage(doc, page, degrees)`: rotates the content about the page
  centre, same page size, white corners
- `AutoStraighten(doc, pages, options, progress, &results)`: orientation (as
  `/Rotate`) and skew per page; `AutoStraightenOptions` set the minimum and
  maximum skew, the confidence threshold and whether born-digital pages are
  left alone

`EngineDescription()` names the engine and versions ("stub" for the
placeholder) for the About window.

## UI

Laid out as **Xournal++ 1.3**'s window: its menus, two toolbar rows, sidebar
and status bar, with Haiku's conventions, plus PowerPage's document tabs.
`MainWindow` keeps the tool settings and the menus; each tab is a
`DocumentView` (a journal, its sidebar and the `JournalView` canvas). Details,
measurements and every difference from Xournal++ are in `docs/ui.md`.
