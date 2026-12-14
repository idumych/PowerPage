<!-- Copyright 2026, Ian Dumych, idumych@gmail.com. SPDX-License-Identifier: MIT -->
# PowerPage UI

PowerPage's window is laid out as **Xournal++ 1.3**'s. It is a clean-room
design: the menus, toolbars and measurements come from Xournal++'s user guide,
its file format, public screenshots and running Xournal++ 1.3.8 as a black box;
no Xournal++ code was read, and every icon is PowerPage's own
(`tools/make-toolbar-icons.py`). The conventions are Haiku's (HIG). PowerPage
is not affiliated with or endorsed by the Xournal++ project. The reference
screenshots are not part of this repository.

## Layout (top to bottom)

| Part | Xournal++ 1.3 | PowerPage |
|---|---|---|
| Menu bar | File Edit View Navigation Journal Tools Plugin Help | File Edit View Navigation Journal Tools Help |
| Toolbar, row 1 | Save New Open, Export PDF Print, Cut Copy Paste, Undo Redo, First Previous Go to Next Last, Insert page ▾ Delete page, Fullscreen, audio, font ("Sans 12") | the same without audio, plus Recognise text (OCR) and Auto straighten before the font |
| Toolbar, row 2 | Pen ▾ Eraser ▾ Highlighter Shapes ▾ Ruler ▾ Image Text TeX Fill ▾, rotation and grid snapping, Select ▾ Vertical space Hand Setsquare Compass, Default tool, thickness ×3, fill opacity, 11 colours and a custom one | the same without TeX, snapping, setsquare and compass; the ruler has no drop-down; PowerPage's Straighten tool after Hand |
| Buttons | 32×32, 24×24 icons, 1 px apart, drop-down arrows beside tool buttons, 12 px colour dots at a 25 px pitch | the same, measured from the font size (24 px icons at 12 pt) |
| Document tabs | none (one document per window) | PowerPage's "name ×" tabs and "+", hidden while no journal is open |
| Find | a search bar | the find bar above the pages: Find, Previous, Next, Match case, "n of m", Close |
| Sidebar | ~150 px: Pages, Layers, Layer previews (and Outline with a PDF); up, down, copy, delete under the pages | 150 px: Pages, Outline, Layers tabs; up, down, duplicate, delete under the pages; add, delete, rename, merge down under the layers |
| Status bar | Page [n −+] of m, Layer [Layer 1 ▾], pair/presentation buttons, zoom to fit, zoom −, slider %, zoom + | Page [n] of m, Layer [▾], a message, zoom to fit, zoom −, slider %, zoom + |

## Menus

Shortcuts use the command key (Alt on Haiku, Ctrl on Linux), so Xournal++'s
Ctrl+letter is ⌘+letter.

- **File:** New ⌘N, Open… ⌘O, Open recent ▸, Annotate PDF…, Close ⌘W, Save
  ⌘S, Save as… ⌘⇧S, Export as PDF… ⌘E, Print… ⌘P, About PowerPage…, Quit ⌘Q.
- **Edit:** Undo ⌘Z and Redo ⌘⇧Z (named after the step: "Undo pen stroke"),
  Cut ⌘X, Copy ⌘C, Paste ⌘V, Delete, Select all ⌘A, Find… ⌘F, Find again ⌘G,
  Find previous.
- **View:** Fullscreen, Show toolbars, Show sidebar, Zoom in ⌘+, Zoom out ⌘−,
  Normal size ⌘0, Zoom to fit, Whole page.
- **Navigation:** First page, Previous page, Go to page ⌘J, Next page, Last
  page; Previous layer, Next layer, Top layer; Next annotated page, Previous
  annotated page.
- **Journal:** New page before, New page after ⌘D, New page at end, Duplicate
  page, Append new PDF pages, Insert images as pages…, Delete page; Add layer
  above the current one, Add layer below the current one, Delete layer, Merge
  layer down ⌘M, Rename layer… ⌘R; Paper format…, Paper colour…, Paper
  background ▸ (Plain, Ruled, Ruled with vertical line, … on the right, Staves,
  Graph, Dotted, Isometric dotted, Isometric graph, Graph with border, Graph
  with border (bold every 5th line), Apply to all pages); then PowerPage's
  Rotate pages…, Rotate page clockwise, Rotate page counterclockwise, Auto
  straighten…, Auto rotate pages…, Straighten page, Recognise text (OCR)….
- **Tools:** Pen ⌘⇧P, Eraser ⌘⇧E, Highlighter ⌘⇧H, Text ⌘⇧T, Image ⌘⇧I,
  Select text ⌘⇧W, Default tool ⌘⇧D, Drawing type ▸ (Shape recogniser ⌘1, Draw
  rectangle ⌘2, Draw ellipse ⌘3, Draw arrow ⌘4, Draw double arrow ⌘5, Draw
  line ⌘7); Select rectangle ⌘⇧R, Select region ⌘⇧G, Select object ⌘⇧O,
  Vertical space ⌘⇧V, Hand ⌘⇧A, Straighten; Pen options ▸ (five thicknesses,
  four line styles, Fill, Fill opacity…), Eraser options ▸ (five thicknesses;
  Standard, Whiteout, Delete strokes), Highlighter options ▸ (five
  thicknesses, Fill, Fill opacity…), Text font… ⌘⇧F.
- **Help:** PowerPage website.

## Tools

Each drawing tool keeps its own colour, thickness and options, as in
Xournal++: the pen, the highlighter (drawn translucent) and the text tool have
a colour each; the pen, highlighter and eraser a thickness each. The palette
and the three thickness buttons change the current tool's. Thicknesses in
points: pen 0.42, 0.85, 1.41, 2.26, 5.67; highlighter and eraser 2.83, 5.67,
8.50, 12.75, 19.84. Default tool: the pen, black, medium, solid, no drawing
type. Everything is remembered in the settings file (below).

## Files

- **New** opens a blank journal; one opens at start unless files were given,
  as in Xournal++.
- **Open** takes journals (`.xopp`, and old `.xoj`), PDFs (a PDF opens as a
  journal to annotate, as **Annotate PDF** does) and images (a new journal of
  their pages, as a PDF, so that they can be straightened and recognised).
- **Save** and **Save as** write `.xopp`; a journal opened from a PDF has no
  file yet, so Save asks for one, suggesting "<name>.xopp" next to the PDF.
- **Export as PDF** suggests "<name>_annotated.pdf" and never overwrites the
  PDF being annotated. It runs off the window thread, on a copy of the pages.
- **Print** draws each page with `DrawJournalPage()`, the PDF rendered at
  150 dpi, through `BPrintJob` on a thread of its own.
- **Drag and drop:** journals and PDFs open in tabs; images dropped on the
  pages become image elements on the current page, dropped on the sidebar or
  the bars they become pages after the current one, and with no journal open
  a new journal.
- **Unsaved changes:** Cancel / Don't save / Save when a tab closes or the app
  quits.
- **File types:** `.xopp` is `application/x-xopp` and `.xoj`
  `application/x-xojpp`, the names Xournal++'s freedesktop MIME package gives
  them (shared-mime-info itself has neither). Haiku has no type for them, so
  PowerPage installs both at start when they're missing (extension, short
  description, PowerPage as the preferred app); `data/PowerPage.rdef` lists
  them as supported types and the AppImage's desktop entry as `MimeType`.

## Where PowerPage differs from Xournal++, and why

**Haiku's HIG**
- Sentence case everywhere ("Save as…", "Paper background"), and "…" only on
  items that open a window asking for input. "Recent Documents" is "Open
  recent"; "Select Linear Text" is "Select text".
- About PowerPage… is at the bottom of File, above Quit, as before; Help has
  the website only.
- Reserved shortcuts keep their Haiku meaning: Go to page is ⌘J (⌘G is Find
  again); Add layer above has no shortcut (⌘L is reserved); Find previous has
  none (⌘⇧G is Select region, as in Xournal++).
- No menu shortcuts that need F-keys, Delete, Home, End or Page up/down
  (Haiku menu shortcuts are ⌘ + a character): Fullscreen F11, Show toolbars
  F9, Show sidebar F12, Delete, Delete page ⌘⇧Del, Delete layer ⌘⇧L and the
  Navigation keys have none. The canvas takes those keys itself.
- Delete page doesn't ask: it can be undone.

**Left out (out of scope for this rework)**
- LaTeX, audio recording, plugins (no Plugin menu), setsquare, compass, the
  coordinate-system and spline drawing types, presentation mode, pair pages,
  layouts and columns, multi-layer selection, customisable toolbars (no
  Toolbars submenu), and PNG/SVG export (no "Export as…"; ⌘E is Export as
  PDF).
- Show menubar (F10): without F-key menu shortcuts there would be no way to
  bring it back.

**Not possible yet through the canvas contract (`JournalView.h`)**
- Edit > Arrange selection, Move selection layer up/down, Rotation snapping and
  Grid snapping, and their toolbar buttons.
- Choosing a colour while a selection is active doesn't recolour it: a colour
  is for drawing, so the eraser, hand and selection tools switch to the pen.
- Images dropped on the pages are centred on the current page, not placed
  where they were dropped (no point-to-page mapping).
- A journal whose background PDF has moved can't be pointed at it from the
  app: an alert says where the journal looked; put the PDF back, or next to
  the journal, and open it again (Xournal++ asks for the file).

**Simpler for now**
- No Settings window (Xournal++'s Preferences): the menus hold every setting
  PowerPage has.
- No Configure page template; no "With PDF background" or "Image" under Paper
  background. Paper format and Paper colour apply to a paper page only (a PDF
  or image page has the size and colour of what it shows); Apply to all pages
  copies the current paper to every page with a paper background.
- One fill opacity for the pen and the highlighter.
- The thickness steps other than the pen's are PowerPage's own.
- The ruler button has no drop-down; the select drop-down also holds Select
  text.
- The status bar's page field has no − / + buttons (Haiku's `BSpinner` is
  private) and there are no pair-page or presentation buttons.
- The sidebar has no Layer previews tab, and its tabs are labelled, not icons.
- Find searches the background PDF's text, its recognised text included.

**PowerPage's own**
- Document tabs: several journals in one window.
- Rotate pages…, Auto straighten…, Auto rotate pages…, Straighten page and
  the Straighten tool, Recognise text (OCR)… and Insert images as pages… in
  the Journal and Tools menus, with OCR and Auto straighten buttons on the
  toolbar. They work on the pages of the background PDF; the journal follows
  (page sizes, and the strokes on a rotated page turn with it). Because the
  undo history holds journal pages, not the PDF, these commands clear it.
- View > Whole page, next to Zoom to fit (which fits the width), for scans.
- A message area in the status bar for the jobs' reports.

## Dialogs

- **Paper format**: a format (A3, A4, A5, US Letter, US Legal, each portrait
  or landscape) or a width and height in millimetres. Cancel / Apply.
- **Paper colour**, **Custom colour**: Haiku's colour control and a sample.
  Cancel / OK.
- **Rename layer**: the name. Cancel / Rename.
- **Text font**: a font family and a size in points. Cancel / OK.
- **Fill opacity**: a slider from clear to opaque. Cancel / OK.
- **Rotate pages**, **Auto straighten / Auto rotate pages**, **Recognise text
  (OCR)**: PowerPage's, with a page range (All pages / Current page / Pages:
  "1-3, 7"); OCR chooses languages, accuracy, "Straighten and rotate pages
  first" and "Skip pages that already have text". Only pages that show the
  background PDF are changed.
- **Straighten page**: a bar above the page with a slider from −15° to 15°,
  started at the detected skew, and a live preview; or drag along a line of
  text with the Straighten tool. Cancel / Straighten.
- Long jobs (OCR, straightening, adding many images, exporting) run off the
  window thread, with a progress window and Cancel where they can stop.

## Settings

`B_USER_SETTINGS_DIRECTORY/PowerPage/settings` keeps the window frame, whether
the toolbars and sidebar show, the sidebar's width and tab, the zoom, the tool
settings (current tool, each tool's colour, thickness and options, the custom
colour, the font) and the OCR choices.
