<!-- Copyright 2026, Ian Dumych, idumych@gmail.com. SPDX-License-Identifier: MIT -->
# PowerPage UI

PowerPage's window follows PDF-XChange Editor's layout, which was measured
from the public screenshots in its V10 user manual (classic interface). The
conventions are Haiku's (HIG). The reference screenshots are not part of this
repository.

## Classic toolbar, not the ribbon

PDF-XChange Editor has two layouts: a ribbon, and a "classic" menu bar with
toolbars. PowerPage uses the classic one. Haiku apps have a menu bar, and the
HIG rules out tabs for switching modes, which is what ribbon tabs are. One
toolbar row is enough for PowerPage's first release.

## Layout (top to bottom)

| Part | PDF-XChange Editor | PowerPage |
|---|---|---|
| Menu bar | File Edit View Document Comments Form Tools … Window Help | File Edit View Document Tools Help (HIG order; no Comments/Form yet) |
| Toolbar | large labelled buttons, then a row of small ones | one row of flat 22 px buttons with tooltips; OCR and Straighten carry labels |
| Document tabs | "name ×" tabs, "+" tab, close-all at the far right | "name ×" tabs and "+", hidden while no document is open; middle click closes |
| Find | a find bar with options, previous/next and close | a find bar above the pages: Find, Previous, Next, Match case, "n of m", Close |
| Left pane | vertical icon strip choosing Bookmarks/Thumbnails/Comments…; ~245 px | a tab view: Pages (thumbnails), Bookmarks, Text (recognised text of the page); collapsible |
| Pages | continuous scrolling on grey | continuous scrolling on a darker panel colour, pages with a shadow |
| Bottom bar | first/previous, "1/1390" field, next/last, back/forward, layouts, zoom box, zoom slider | first/previous, page field "/ n", next/last, messages, the document's text state, zoom out, zoom menu, zoom in |

## Dialogs

- **OCR pages** (PDF-XChange: Pages All/Current/Custom and Subset; Languages;
  Accuracy; detect skew and rotation; Output type "Searchable image").
  PowerPage: Page range (All pages / Current page / Pages: "1-3, 7"),
  Languages (a list of the installed Tesseract languages, several can be
  chosen), Accuracy (Fast 200 dpi, Normal 300 dpi, Best 400 dpi), "Straighten
  and rotate pages first", "Skip pages that already have text", Output type
  (Searchable image, Text only). Cancel / Recognise. The Odd/Even subset is left
  out for now.
- **Rotate pages**: Direction (Clockwise 90°, Counterclockwise 90°, 180°) and
  the page range.
- **Auto straighten pages / Auto rotate pages** (PDF-XChange: "Deskew Page
  Content", page range only): the page range, "Level crooked pages (deskew)",
  "Turn pages the right way up", "Only scanned pages". The two menu items open
  the same dialog with different boxes ticked.
- **Straighten page…** (no PDF-XChange equivalent): a bar above the page with
  a slider from -15° to 15°, started at the detected skew, and a live preview
  with level guide lines; or draw a line along a text line with the
  Straighten tool. Cancel / Straighten.
- Long jobs (OCR, straightening, adding many images) show a progress window
  with Cancel; the pages already done keep their changes.

## Changes made for Haiku's HIG

- Sentence case everywhere ("Rotate pages…", not "Rotate Pages...").
- `…` only on items that open a window that asks for input.
- Shortcuts use the command key: New from images ⌘N, Open ⌘O, Save ⌘S,
  Save as ⌘⇧S, Close ⌘W, Quit ⌘Q, Copy ⌘C, Select all ⌘A, Find ⌘F, Find
  again ⌘G, Find previous ⌘⇧G, Zoom in ⌘+, Zoom out ⌘-, Actual size ⌘0,
  Fit page ⌘1, Fit width ⌘2, Rotate view ⌘] / ⌘[, Go to page ⌘J, Rotate
  pages ⌘⇧R and OCR pages ⌘⇧C (both as in PDF-XChange, with ⌘).
  ⌘+wheel zooms.
- About PowerPage is at the bottom of File, above Quit; Help has the website.
- Alerts use action labels ("Don't save", "Cancel", "Save"; "Delete").
- The window's frame and the side pane, zoom and OCR choices are kept in
  `B_USER_SETTINGS_DIRECTORY/PowerPage/settings`.

## Not yet

Undo, printing, comments and forms, page labels, facing-page layouts, the
Odd/Even subset in page ranges, password-protected documents, and
drag-and-drop of thumbnails between documents.
