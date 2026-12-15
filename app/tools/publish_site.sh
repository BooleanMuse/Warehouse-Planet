#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# WAREHOUSE PLANET's site, as fm1-base's tools/publish_site.sh makes it, dressed as a 90s rave flyer: our own front
# page (app/site/flyer.html, flyer.css, the hand lettering in font/), the firmware's and the app's screenshots, and app/site/rave.css over the manual, the installer and the
# emulator (emu.css: the FM-1 in rave colours, the logo). Then pushed to the gh-pages branch (the branch holds only the site).
#   app/tools/publish_site.sh VERSION PACKAGE [--no-push]      (PACKAGE: the release's attested .fwsc)
# Needs Emscripten for the emulator (source emsdk_env.sh first).
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
V="${1:?usage: app/tools/publish_site.sh VERSION PACKAGE [--no-push]}"
PKG="$(cd "$(dirname "${2:?no package}")" && pwd)/$(basename "$2")"
PY="${PYTHON:-python3}"
cd "$ROOT"
OUT=app/build/site
./build.sh --web --release "$V"
"$PY" fm1-base/tools/make_site.py app "$PKG" "$V" "$OUT"
NAME="$(basename "$PKG")"
sed -e "s/{{VERSION}}/$V/g" -e "s/{{PKG}}/$NAME/g" -e "s/{{STAMP}}/$(date +%s)/g" app/site/flyer.html > "$OUT/index.html"
mkdir -p "$OUT/img/shots" "$OUT/img/app"
cp manual/shots/m*.png "$OUT/img/shots/"
cp manual/app/t*.png "$OUT/img/app/"
cp app/art/bass_x4.png "$OUT/img/icon.png"
cp app/site/flyer.css "$OUT/"
cp font/Warehouser-Regular.ttf "$OUT/fonts/warehouser.ttf"
# MOD MAKER: the card reader (companion/src's reader and sets, as wasm for a Web Worker)
mkdir -p "$OUT/cards"
cp app/site/cards/index.html app/site/cards/worker.js "$OUT/cards/"
emcc -O2 companion/src/wpcode.c companion/src/modcard.c companion/src/web_cards.c -o "$OUT/cards/wpc.js" \
    -sMODULARIZE -sEXPORT_NAME=WPC -sENVIRONMENT=worker -sALLOW_MEMORY_GROWTH \
    -sEXPORTED_FUNCTIONS=_malloc,_free,_wc_frame,_wc_count,_wc_got,_wc_last,_wc_kind,_wc_name,_wc_file,_wc_file_n,_wc_reset \
    -sEXPORTED_RUNTIME_METHODS=HEAPU8,UTF8ToString
for p in "$OUT/manual/index.html" "$OUT/install/index.html" "$OUT/emu/index.html" "$OUT/cards/index.html"; do
    "$PY" - "$p" app/site/rave.css app/site/emu.css app/site/emu_phone.js <<'PYEOF'
import sys
p, css, emu = sys.argv[1], open(sys.argv[2], encoding="utf-8").read(), open(sys.argv[3], encoding="utf-8").read()
phone = open(sys.argv[4], encoding="utf-8").read()
s = open(p, encoding="utf-8").read()
if p.endswith("emu/index.html"):
    css += emu
    s = s.replace("<h1>WAREHOUSE-PLANET</h1>", '<h1><img src="../img/title.png" alt="WAREHOUSE PLANET"></h1>', 1)
    s = s.replace("</body>", "<script>\n" + phone + "</script>\n</body>", 1)   # the panel rearranged on a phone
s = s.replace("</head>", "<style>\n" + css + "</style>\n</head>", 1)
open(p, "w", encoding="utf-8").write(s)
PYEOF
done
echo "site: $OUT"
[ "${3:-}" = "--no-push" ] && exit 0
REMOTE="$(git remote get-url origin)"
SHA="$(git rev-parse --short HEAD)"
cd "$OUT"
rm -rf .git
git init -q -b gh-pages
git add -A
git -c user.name="$(git -C "$ROOT" config user.name)" -c user.email="$(git -C "$ROOT" config user.email)" \
    commit -q -m "Site for WAREHOUSE PLANET $V (from $SHA)"
git push -q -f "$REMOTE" gh-pages
rm -rf .git
echo "pushed the site for $V to gh-pages"
