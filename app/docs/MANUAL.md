# WAREHOUSE PLANET

WAREHOUSE PLANET turns the M-VAVE FM-1 into a toy for inventing sounds. It has no presets: every time you switch it
on, each of its four tracks gets a brand-new circuit, built by the machine in the manner of Pure Data. You roll the
dice, mutate, breed, bend and edit those circuits until you find sounds nobody has heard. Every sound is a creature:
instead of a name the screen shows a small being that dances with the sound, and a graffiti tag that is its signature.

This page is the short manual. The full one, with every page and every object, is a PDF in
[English](https://github.com/BooleanMuse/warehouse-planet/raw/main/manual/WarehousePlanet_Manual_en.pdf) and
[Spanish](https://github.com/BooleanMuse/warehouse-planet/raw/main/manual/WarehousePlanet_Manual_es.pdf).

![The MIX page: four tracks, each with its group, its creature and its level](img/m03-mix.png "MIX")

---

## Contents

1. Install
2. The panel
3. Tracks and their groups
4. Exploring a sound
5. Editing the circuit
6. Saving
7. The companion app

---

## 1. Install

Open the [installer](../install/) in Chrome or Edge with the FM-1 connected by USB and press Install. The browser
asks once to allow MIDI, so allow it, and don't unplug the cable while it writes. To go back to M-VAVE's firmware,
use the installer's last section. If you like to keep a copy of everything first, back up the whole flash with
M-Flasher before installing.

At power-on you see the intro: touch any key or turn any knob to start. Settings save themselves after 3 seconds;
sounds don't: they are gone at power-off unless you keep them in the BANK or in a song.

![The intro at power-on](img/m00-intro.png "The intro")

---

## 2. The panel

The buttons open pages, the big knobs (SELECT, ALGO, PRESET) pick and change, and K1–K4 set what the screen shows.

| Control | What it does |
|---|---|
| EDIT | CIRCUIT: the track's sound as a Pd patch |
| HOME | MIX: the four tracks, their group, level, pan, life and vary |
| ENV | PATCH: edit the circuit box by box; again: hold / free the box |
| ARP | EVOLVE: four children of the sound; again: keep the one heard and breed on |
| FX | SPACE: echo, cloud and the track's own effect |
| GLO | GLOBAL: PAULA, MASTER, HARMONY, SYNC, STYLE and VIDEO |
| SAVE | BANK (32 sounds); on the bank: keep it here |
| SEQ | SONG; again: SONGS (the song bank); again: DJ |
| PLAY | The four tracks play by themselves; again: stop |
| REC | Stopped: RESAMPLE. Playing: record what you play |
| LFO | The sound's two LFOs, its grains, RESAMPLE and MOTION |
| SEL | The next track |
| PRESET | Right: dice (a new sound). Left: the sound before |
| ALGO | Right: mutate (faster, more change). Left: undo |
| Keys | Play the chosen track; pressure bends the sound |
| HOME + white keys 1–4 | Put track 1–4 to sleep / wake it |

---

## 3. Tracks and their groups

Each track belongs to a group that guides the dice. On MIX turn ALGO to change the chosen track's group.

BEAT, GLITCH, LEAD, DRONE, ACID, RAVE, KEYS, VOX, BREAKS, EXPERIMENTAL (every key plays its own variant of the
circuit), MELODY, NATURE, GRANULAR, MUTABLE (it listens to and breeds with its neighbours), DUNGEON, 80S, 90S and
INSTRUMENTS (guitars, bass, sax, flute, clarinet, trumpet, violin, cello, piano, marimba, harp, organ).

---

## 4. Exploring a sound

Press EDIT. PRESET rolls the dice, ALGO mutates, K1–K4 bend hidden points of the circuit. Press ARP for four
children of the sound, from CLOSE to WILD, and keep breeding the one you like.

---

## 5. Editing the circuit

![PATCH: a chosen box and its panel](img/m06-patch.png "PATCH")

Press ENV. A sound has up to 24 boxes from 88 objects (Pure Data vanilla's names where they exist). SELECT picks a
box, ALGO changes its object, PRESET its variant, K1–K3 its inlets and K4 the cable into the last inlet you turned.
Every box you edit is held: held boxes survive the dice, the mutations and the EXPERIMENTAL variants, so you build part
of a sound by hand and let the machine invent the rest around it.

---

## 6. Saving

SAVE opens the BANK; SAVE again keeps the sound. SEQ opens SONG: generative songs, kept in an 8-song bank.

---

## 7. The companion app

The companion app for Windows and Android (in the source, `companion/`) plays the same sounds, shows the circuit as
real Pure Data boxes, imports `.pd` patches, and keeps the FM-1's sounds, recipes, songs, samples and characters as
files over USB.
