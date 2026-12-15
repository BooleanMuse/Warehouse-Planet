# Licensing

Warehouse Planet is two kinds of work, under two terms.

## The code: MPL-2.0

Everything that is source code or text is under the Mozilla Public License 2.0 ([LICENSE](LICENSE)), unless a file
says otherwise:

- `app/` (the firmware), except the art listed below
- `companion/` (the Windows and Android app)
- `manual/build_manual.py`, `manual/make_pdf.sh`, the manual's text, and the screenshots the host simulator makes
- `build.sh`, `tests/`, `patches/`, `.github/`

`fm1-base/` is its own repository (a git submodule), under its own licences (fm1-base/LICENSE, fm1-base/LICENSING.md).

## The art: all rights reserved

The characters (BASS, BIMBAM, DILLY, DJZAZ), the WAREHOUSE PLANET and MOD MAKER titles, and the card backs are
Copyright (C) 2026 Skarmuse, all rights reserved. They ship inside the firmware so it can show them, and you may
build and install that firmware as it is, but you may not reuse, change or redistribute the art itself apart from it.
This covers:

- `Art Base/` (all of it)
- `font/` (the Warehouser hand-lettering font)
- `app/art/` (the characters as PNG and WSP, `rave_font.png`)
- the art arrays in `app/gen/art_builtin.h` (written from the files above by `app/tools/make_art.py`)
- the companion's card art, `companion/src/gen/card_art.h` (the card backs, MOD MAKER title, heads and font, written by
  `companion/tools/make_card_art.py`), which the companion app ships to print MOD MAKER cards
- the title on the cover of the PDF manuals (`manual/art/` holds code-made creatures: MPL-2.0)

A firmware made from this code with your own characters in their place is yours to share under MPL-2.0.

The creatures and graffiti tags the firmware draws for each sound are made by code (`app/creature.h`) and are MPL-2.0
like the rest of the code. The factory sounds are synthesized by `app/tools/make_kit.py`: no recordings.

`companion/src/third_party/stb_image.h` is stb_image by Sean Barrett, public domain (or MIT), as its header says.
