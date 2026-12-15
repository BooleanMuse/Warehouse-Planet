# WAREHOUSE PLANET

![WAREHOUSE PLANET](app/site/img/title.png)

A firmware for the M-VAVE FM-1 that turns it into a toy for inventing sounds. No presets: every sound is a
machine-made, Pure Data-style circuit of up to 24 boxes (88 objects) that you roll, mutate, evolve and edit by hand.
Each sound is shown as a creature and a graffiti tag instead of a name. 18 sound groups (glitch, acid, rave,
drones, nature, dungeon, 80s, 90s, real instruments, EXPERIMENTAL where every key plays its own variant...), four
tracks, generative songs and melodies, samples, granular, live recording, an 8-song bank, MIDI and video sync and
10-channel USB audio stems.

- **Install:** https://booleanmuse.github.io/Warehouse-Planet/install/ (Chrome or Edge, the FM-1 on USB), or from
  the FM-1 Firmware Hub. Back up your FM-1's flash with M-Flasher first if you want a copy of everything.
- **Manual:** [English PDF](manual/WarehousePlanet_Manual_en.pdf) · [PDF en español](manual/WarehousePlanet_Manual_es.pdf)
- **Try it in the browser:** https://booleanmuse.github.io/Warehouse-Planet/emu/

| Folder | What |
|---|---|
| `app/` | The firmware (C, on fm1-base): `app.c` the pages, `gen.h` the dice, `dsp/` the engine and the 88 objects, `tests/` the host-simulator tests |
| `companion/` | The companion app for Windows and Android (C++/raylib): the same sounds and dice, Pd patches, recipes, songs, samples, characters |
| `manual/` | The ES/EN manual: `build_manual.py` → HTML → PDF |
| `fm1-base/` | [fm1-base](https://github.com/charlesvestal/fm1-base) as a submodule; `patches/` are our small changes to it, applied by `build.sh` |
| `Art Base/` | The original art (all rights reserved, see LICENSING.md) |

## Build

    git clone --recursive https://github.com/BooleanMuse/Warehouse-Planet
    ./build.sh                     # app/build/warehouse-planet.fwsc (JieLi toolchain + AC79 SDK: see fm1-base's README)
    ./build.sh --host              # the host simulator
    sh tests/run_tests.sh          # every test in app/tests, then the companion files test
    ./build.sh --web               # the browser emulator (Emscripten)

The companion app: `companion/build_pc.sh` (MSYS2 mingw64 with raylib) and `companion/android/build_android.sh`
(Android SDK + NDK, raylib source). See `companion/README.md`.

## Release

A pushed tag `vX.Y` builds, tests, signs and publishes the release on GitHub (`.github/workflows/release.yml`, the
shared FM-1 builder), with `warehouse-planet-X.Y.fwsc`, the app, the `.rfm1` and `firmware.json`. Then the site:

    gh release download vX.Y --pattern '*.fwsc' --dir app/build
    fm1-base/tools/publish_site.sh app X.Y app/build/warehouse-planet-X.Y.fwsc

## Licence

The code is MPL-2.0 ([LICENSE](LICENSE)); the characters and title art are Skarmuse's, all rights reserved. See
[LICENSING.md](LICENSING.md). M-VAVE and FM-1 are trademarks of their owners; this project is not affiliated with
M-VAVE.
