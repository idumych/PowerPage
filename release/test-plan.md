<!-- Copyright 2026, Ian Dumych, idumych@gmail.com. SPDX-License-Identifier: MIT -->
# Test plan: PowerPage

## Fixtures

Self-made documents, written on the host by
`python3 tools/make-test-pdfs.py dist/<V>/fixtures`: `text.pdf` (3 pages of
real text and an outline), `scan.pdf` (4 scanned pages without text: tilted
+3.5 and -2 degrees, one upside down, one straight), `page.png`. Copy them into
the guest (`scp`), or next to the AppImage under Xvfb.

## Fresh state

Delete the settings folder before launch: `~/config/settings/PowerPage` on
Haiku/Renku and V\OS, `~/.config/cosmoe/PowerPage` on Linux.

## Feature checks

### open-render
Steps: start `PowerPage text.pdf`; wait for the page to draw.
PASS when: OCR of the window shows "text.pdf" in the tab and "PowerPage test
document" on the page, the sidebar shows the Pages tab with three thumbnails
and the status bar "Page 1 of 3"; save the OCR text to
`dist/<V>/evidence/{p}-open.txt`.

### ocr
Steps: open `scan.pdf`; choose "Recognise text (OCR)…" in the Journal menu;
leave "Straighten and rotate pages first" on; click "Recognise"; wait for the
progress window to close; press ⌘F, type "giraffe" and press Enter.
PASS when: the find bar reports hits; OCR text written to `{p}-ocr.txt`
contains "giraffe".

### straighten
Steps: open `scan.pdf`; choose "Auto straighten…" in the Journal menu and
click "Straighten".
PASS when: the status bar's report (`{p}-straighten.txt`) says the pages were
straightened, and page 3 shows upright in a screenshot.

### draw-save
Steps: start PowerPage with no file (a blank journal opens); with the pen
(⌘⇧P), drag a line across the page; click the red swatch and drag another;
choose "Save as…" in the File menu and save as `notes.xopp`; close the tab and
open `notes.xopp` again.
PASS when: both lines show again, the second one red, and the tab reads
"notes.xopp"; `gzip -dc notes.xopp > {p}-save.txt` contains `<stroke `
(and `color="#ff0000ff"`).

### export-pdf
Steps: open `text.pdf`; draw a line on page 1 with the highlighter (⌘⇧H);
choose "Export as PDF…" in the File menu; the panel suggests
`text_annotated.pdf`; save it next to `text.pdf`.
PASS when: `text.pdf` is unchanged (same checksum as before), and
`head -c 8 text_annotated.pdf > {p}-export.txt` starts with `%PDF-`; opening
`text_annotated.pdf` in PowerPage shows the highlight on page 1, and finding
"PowerPage" in it gets hits (its text survived the export).
