<!-- Copyright 2026, Ian Dumych, idumych@gmail.com. SPDX-License-Identifier: MIT -->
# Licensing

**PowerPage's own source code is under the MIT licence** (`LICENSE`). Every
file written for PowerPage carries `SPDX-License-Identifier: MIT`.

**The built application is distributed under the GNU Affero General Public
License, version 3 (AGPL-3.0)**, because it links
[MuPDF](https://mupdf.com/) (Artifex Software), which is AGPL-3.0 (or
commercially licensed by Artifex). The MIT licence on our files doesn't change
that: anyone who distributes a PowerPage binary, or lets users interact with
it over a network, must offer them the complete corresponding source under the
AGPL. The text is in `licenses/AGPL-3.0`, and every package ships it (the
`.hpkg` in `/boot/system/data/licenses`, the `.deb` in
`/usr/share/doc/powerpage`, the AppImage in `usr/share/doc`).

Other libraries the built app uses, each under its own licence:

| Library | Licence | Used for |
|---|---|---|
| MuPDF | AGPL-3.0 | opening, rendering and writing PDF documents |
| Tesseract | Apache-2.0 | text recognition (OCR) |
| Leptonica | BSD-2-Clause-like (Leptonica licence) | image analysis for OCR and deskewing |
| Tesseract language data (tessdata) | Apache-2.0 | OCR languages |
| Hokku / Cosmoe (Linux AppImage only) | MIT | the BeAPI on Linux |

The Renku/Haiku `.hpkg` links Tesseract and Leptonica statically and carries
the English and orientation models (tessdata_fast 4.1.0); their licence texts
are in `/boot/system/documentation/packages/powerpage`. The `.deb` uses
Debian's packages of all four; the AppImage bundles Ubuntu's Tesseract and
Leptonica libraries and the two models.

`src/core/stub/` (the placeholder engine) links none of them.

## Clean room

PowerPage is modelled on **PDF-XChange Editor** by Tracker Software Products,
a proprietary Windows application. It is a clean-room design: it is built
from PDF-XChange Editor's observable behaviour, public screenshots and public
documentation only. No PDF-XChange code, icons, artwork or text are copied;
PowerPage's icons and artwork are drawn for it. PowerPage is not affiliated
with or endorsed by Tracker Software Products. "PDF-XChange" is their
trademark.
