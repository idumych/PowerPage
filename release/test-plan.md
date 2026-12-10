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
document" on the page; save it to `dist/<V>/evidence/{p}-open.txt`.

### ocr
Steps: open `scan.pdf`; choose "OCR pages…" in the Document menu; leave
"Straighten and rotate pages first" on; click "Recognise"; wait for the
progress window to close; type "giraffe" in the find bar and press Enter.
PASS when: the status bar / find bar reports hits; OCR text written to
`{p}-ocr.txt` contains "giraffe".

### straighten
Steps: open `scan.pdf`; choose "Auto straighten pages" in the Document menu.
PASS when: the app's report (`{p}-straighten.txt`) says the pages were
straightened, and page 3 shows upright in a screenshot.
