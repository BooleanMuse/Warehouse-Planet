# FX circuits (phase 10)

Every channel's effect is a Pd-style circuit the dice build, the same kind of graph as a sound's PATCH:
up to 24 boxes, cables, knobs. Five of them: one on each track (an insert, before the level and pan) and
one on the MASTER (after the SPACE bus, before the drive). The old fixed FX of the sound's chain (ECHO, COMB,
DECIM, STUT, RING, CODEC, CHORUS, PHASER) are gone from the chain; they live on as families the dice build
circuits from.

## What a circuit hears

- `inlet~` (SRC_IN): the channel's own audio, sample by sample. A box reads it like any other source.
- `r note`: the beat, in Hz (tempo / 60): a clock box on it runs on the tempo.
- `r gate`: 1 in the first half of each beat, 0 in the second.
- `r k1 .. r k4`: the four knobs of the FX page (the circuit's macros), plus what the track's sound
  sends to its FX knobs (its modulations and bends, as before).
- `r lfo1`, `r lfo2`: the track's sound's LFOs (the master: none).
- `r env1`: the channel's level, followed. `r rand`: a new number every block.

The circuit's `outlet~` boxes are what comes out (wet and dry are mixed inside the circuit: the dice always end
it in a `mix~` of `inlet~` and the effect, on knob 4).

## Tape boxes (new, original: Freakshow-style chaos)

A circuit has one tape (6144 samples). The delay-line boxes (`delread~`, `vd~`, `pitchshift~`, `pluck~`...) take
2048 each, as in a voice; the tape boxes share what is left, recorded at half rate (22 kHz): 0.28 s with no delay
line, 0.19 s with one, 0.09 s with two.

- `reverse~` in, length, chance: chunks of what just went by, played backwards at random, their length jittered.
- `shatter~` in, range, rate: a pitch shifter that jumps to a new interval at random (octaves and fifths more
  often), gliding between them; at the top of the range it falls into robot drops.
- `glitch~` in, chance, size: rolls (a slice repeated faster and faster), freezes and tape stops.
- `melt~` in, wow, loss: a melting tape: drunk wow and flutter, dropouts, a filter that sags, bits lost.

## The dice (app/fxgen.h)

A circuit is built from one of 14 families: the old fixed FX (SLAP, COMB, CRUSH, RING, CHORUS, PHASER), WAH,
DIRT, SHIFT, the four tape boxes alone (REVERSE, SHATTER, GLITCH, MELT) and FREAK (two or three tape boxes in a
row). Now and then a second family follows the first. STYLE leans the pick; the MASTER gets the milder ones. Knobs 1
and 2 are wired to what matters in the family (their names show over the bars), knob 4 is the mix.
MUTATE moves numbers, swaps a box for a kin with the same inlets and moves a parameter cable to another knob or a
motion; inlet~, the mix and the outlet stay. A circuit costs at most FX_BUDGET (120 of NODE_COST's units: the
tape boxes are 11, 21, 14 and 30); a roll with a second effect that is too dear is made again without it. The
balancer counts each heard circuit's cost on core 0's side.

The UI: FX page, SELECT to INSERT (the chosen track's circuit) or MASTER FX. PRESET rolls (back: the one before),
ALGO mutates (back: as it was; three steps of history a channel), K1..K4 its knobs, ENV opens it on the PATCH page
(any box, inlet~ among the sources; the tape boxes and inlet~ are only offered in FX circuits). ROLL ALL rolls the
five circuits too. Test: app/tests/fxcircuits.txt (fxsweep: 1500 circuits rolled and mutated, each run on noise:
none insane, NaN or too loud).

## Memory

The track FX's old buffers (4 x 6144 int16) are freed; five tapes (5 x 6144 int16) and five graph states
(5 x nstate_t) take their place, about 35 KB more from the free SRAM (the firmware build leaves about 1 KB above
the 8 KB kept spare).

## Saved

The five circuits are part of the project (PROJ_MAGIC "WRH8"; an older project keeps its settings and starts
with circuits rolled for it). A song in the song bank keeps the project up to the circuits (the layout before
them, so older songs still load) and then each circuit as its dice made it: family, seed, on and knobs (60 bytes:
a song had 76 spare). Mutations and hand edits are the project's. A sound's file (sound_t, 368 bytes) does not change: its FX slot is no longer heard
as a fixed effect; its FX knobs (with their modulations and bends) push the channel circuit's knobs.
