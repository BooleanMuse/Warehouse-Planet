#!/bin/sh
# the two manuals: HTML from build_manual.py (WSL python3), then printed by Edge (Windows)
cd "$(dirname "$0")" || exit 1
MSYS_NO_PATHCONV=1 wsl -d kali-linux -- python3 /mnt/m/Warehouser/manual/build_manual.py || exit 1
EDGE="/c/Program Files (x86)/Microsoft/Edge/Application/msedge.exe"
for l in es en; do
  "$EDGE" --headless=new --disable-gpu --no-pdf-header-footer --print-to-pdf="M:\\Warehouser\\manual\\WarehousePlanet_Manual_$l.pdf" "file:///M:/Warehouser/manual/manual_$l.html" 2>/dev/null
done
ls -la WarehousePlanet_Manual_*.pdf
