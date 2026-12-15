#!/bin/sh
# Warehouser Companion for Windows, with MSYS2 mingw64 (C:\msys64\mingw64: gcc, raylib):
#   sh build_pc.sh          -> build_pc/WarehousePlanet.exe (+ glfw3.dll)
set -e
cd "$(dirname "$0")"
MW=/c/msys64/mingw64/bin
export PATH="$MW:$PATH"
mkdir -p build_pc
CF="-O2 -ffast-math -I../app -I../app/dsp -I../fm1-base/include -DPLAT_HOST=1"
for u in ../app/dsp/engine.c ../app/dsp/nodes.c ../app/dsp/bus.c ../app/dsp/smp.c src/core.c src/wpcode.c src/modcard.c src/cards_img.c; do
  o=build_pc/$(basename "$u" .c).o
  if [ ! -f "$o" ] || [ "$u" -nt "$o" ] || [ -n "$FULL" ]; then gcc -std=gnu11 $CF -Isrc -c "$u" -o "$o"; fi
done
g++ -std=gnu++17 -O2 -I../app -I../app/dsp -I../fm1-base/include -Isrc -DPLAT_HOST=1 -Wall -Wno-unused-function -Wno-missing-field-initializers \
  src/main.cpp src/link_win.cpp src/plat_win.cpp build_pc/*.o -o build_pc/WarehousePlanet.exe \
  -static-libgcc -static-libstdc++ -Wl,-Bstatic -lraylib -lwinpthread -Wl,-Bdynamic -l:libglfw3.dll.a -lopengl32 -lgdi32 -lwinmm -lcomdlg32 -mwindows
cp -u $MW/glfw3.dll build_pc/ 2>/dev/null || true
echo built build_pc/WarehousePlanet.exe
