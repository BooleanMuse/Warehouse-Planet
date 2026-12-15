# Warehouse Planet Companion

One C++/raylib app for Windows and Android. It plays the Warehouse Planet firmware's own sounds: the same DSP and dice,
compiled in. It keeps the FM-1's files over USB-MIDI SysEx, using fm1-base's companion protocol (docs/COMPANION.md).

| Page | What it does |
|---|---|
| FM-1 | Connect (USB, or THE SIMULATOR on the PC), files table, BACK UP ALL / RESTORE |
| TRACKS | 4 sounds: role (BEAT, GLITCH, LEAD, DRONE, ACID, RAVE, KEYS, VOX, BREAKS), DICE, MUTATE, UNDO, LEVEL, PAN, GET / SEND, PLAY here, LIVE. STYLE (EXPER, TECHNO, RAVE, HAPPY, JUNGLE, ORGANIC, AMBIENT) leans the next DICE that way and sets its tempo |
| PATCH | The sound's circuit as Pure Data boxes with real cables (up to 24). Drag from an outlet (or an `r note`) to an inlet; tap a cable to cut it. Side tabs: NODE (83 objects, Pd vanilla's own in pink; HOLD THIS BOX keeps it through the FM-1's dice and mutations, a padlock shows; biquad~'s KIND, fexpr~'s FORMULA), CHAIN, MOD, KNOBS (bend points), LIFE (pattern). OPEN .PD imports a Pure Data patch (below) |
| RECIPES | What the dice favour per role: 20 sources (HOOVER, REESE, STAB, PIANO, VOX, BREAK included), 9 FX, 7 chances. A recipe that is on wins over STYLE. Sent as `recipes.wrcp`; the FM-1's PRESET dice use them |
| BANKS | The FM-1's 4 × 8 kept sounds |
| SONGS | The 8-song bank, plus a library on this computer or phone |
| SAMPLES | WAV import (trim, rate, kind, root, loop) into the FM-1's 8-bit user slots. MAKE IT A BREAK: your own drum break, the quiet cut off, the best rate that keeps it whole, kind BREAK (shown in 16 slices); the dice's BREAK node then chops it |
| MASCOTS | The four characters (up to 64×64, from `Art Base`): pixel editor, 16 colours, PNG in/out. Colour 3 is the fill that changes tone with the sound |

The app opens on the WAREHOUSE PLANET title (2.5 s, a click skips it), as the FM-1 does. Its look is the FM-1's 90s desktop:
deep blue, grey striped title bars, bevelled gadgets, a copper bar, and the FM-1's own letters (`app/gen/wb_font.h`, drawn by
`app/tools/make_wbfont.py`: an original 5×7 design smeared one pixel right, so verticals are two pixels thick).

### Pure Data patches

OPEN .PD (PATCH page), or drop a `.pd` on the window, turns the top canvas into the track's PATCH (OSC A, 24 nodes at most):
`osc~ phasor~ noise~ +~ -~ *~ /~ min~ max~ clip~ pow~ exp~ log~ sqrt~ cos~ dbtorms~ abs~ wrap~ samphold~ mtof~ ftom~ lop~ hip~ bp~
vcf~ bob~ slop~ biquad~ rpole~ rzero~ rzero_rev~ cpole~ delwrite~/delread~/delread4~/vd~ line~ vline~ threshold~ env~ bonk~
sigmund~ fiddle~ fexpr~ lrshift~ tabread4~ dac~ outlet~`, the control objects `metro random drunk delay spigot select moses`
(run at signal rate on the FM-1: a bang is a rise), and the else-style `saw~ pulse~ dust~ adsr~ decay~ slew~ crush~ fold~`.
Creation numbers become the knobs, `[sig~ N]` and single-number messages set the inlet they go into, `[r note] [r gate]
[r vel] [r press] [r k1..k4]` and `[inlet~]` are the voice. `[phasor~]→[cos~]` becomes one sine. `biquad~`'s five
coefficients are not read (it comes in as a low pass: pick its KIND). Everything else (messages, subpatches, arrays) is
left out and named in the status line. The rest of the chain is opened (no OSC B, shaper, filter, FX) and the bends are
rolled anew.

## Build

- Windows (MSYS2 mingw64 with raylib): `sh build_pc.sh` → `build_pc/WarehousePlanet.exe` (plus `glfw3.dll`).
  Data is kept in `build_pc/warehouser_data`.
- Android (SDK, NDK r27c, JDK 17; raylib 5.5 source from Pinguus Pocket): `bash android/build_android.sh [install]`.
  - Output: `android/WarehousePlanet.apk`.
  - Connect the FM-1 with a USB OTG cable.
  - Data is kept in `Android/data/com.viron.warehouser/files`.
- Self-test against the simulator (PC; needs `app/build/host/warehouse-planet_host` built in WSL):
  `build_pc/WarehousePlanet.exe --test OUTDIR`. It writes screenshots and `test.log` to OUTDIR.
