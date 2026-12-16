# SuperCollider ideas (phase 11)

SuperCollider's server cannot run on the FM-1: it has no memory or processor time to spare, and SuperCollider's
code is GPL. What we took is a few of its ideas, written from scratch as the FM-1's own boxes, dice and patterns.
None of SuperCollider's source was read or copied; the names (Gendy1, Ringz, Pbind ...) appear only so a
SuperCollider user knows what to expect, and in the companion's importer, which reads SuperCollider code.

## The six boxes (app/dsp/nodes.c)

| Box | Inlets | What it is | Cost |
|---|---|---|---|
| `gendy~` | FREQ, AMP, TIME | Dynamic stochastic synthesis (Xenakis): a 6-breakpoint wave; each cycle every point's height and duration take a mirrored random step. AMP and TIME are the step sizes. | 5 |
| `maps~` | CLOCK, A, B | Chaotic maps stepped at the clock: LATOOCARFIAN, STANDARD, GINGERBREAD, CUSP, CRACKLE (the node's kind, `rsv`). A and B are each map's parameters across their musical range; a map that escapes is put back. | 4 |
| `ringz~` | IN, FREQ, DECAY | A two-pole resonator whose ring is DECAY seconds to -60 dB, with a gain that stays even across the range and a cubic soft clip. | 6 |
| `blip~` | FREQ, HARMS | Band-limited pulses: a Dirichlet sum of up to 64 harmonics, never above Nyquist. | 10 |
| `formant~` | FREQ, FORMNT, WIDTH | A sine grain at the formant under a raised cosine, started every period of the fundamental. | 8 |
| `lfnoise~` | FREQ, DEPTH | Random values at FREQ: STEPS, LINES or CURVES (smoothstep); the kind is `rsv`. | 3 |

Costs are NODE_COST units (about host cycles per sample / 2.5), measured with the `nodecosts` query.

## In the dice (app/gen.h)

- **Mixed in.** `b_chaos` may build `maps~` or `gendy~` (one roll in six); a recipe's `sc` weight (the byte that
  was `rsv0[0]`) competes with its sources for `b_sc`, the SC builder; with no recipe, a non-BEAT roll takes
  `b_sc` one time in twenty. EXPERIMENTAL's recipe weighs it 5, MUTABLE's 4.
- **Its own group.** STOCHASTIC (`R_STOCH`, the nineteenth role) leans on `b_sc` (weight 15, CHAOS 2, MODAL 1;
  AMBIENT and ORGANIC add MODAL). About 85 % of its sounds carry SC boxes (`stochsweep`).
- `b_sc` has eight circuits: a breathing gendy tone, a slow gendy ringing a `ringz~`, dust or a map striking
  `ringz~`, a gate struck `ringz~` with a falling pitch, `blip~` with harmonics moved by `lfnoise~`, `formant~`
  with its formant on `lfnoise~` curves, a map at audio rate, a sine drifting on `lfnoise~` into a fold.
- **Old sounds stay the same.** The new choices look at the dice (`g_peek`) without drawing them, so when they
  say no, a seed rolls exactly what it rolled before (the boot's sounds, a song re-rolled from its seeds).

## Patterns (Pbind's way)

STOCHASTIC always, and MELODY / EXPERIMENTAL / MUTABLE (25 %) and LEAD / DUNGEON (15 %) sometimes, get a
pattern life (`pat_life`): durations from a weighted list, rests, accents, slides, and notes from one of
XRAND, SHUF, BROWN, WRAND or SERIES. `LF_PAT` in `life_t.flags` marks it, bits 2..4 hold the operator and bits
5..7 how much it moves. The stored life is the pattern's first pass; each time the pattern comes round,
`pat_pass` redraws the played copy from it with its own xorshift (seeded by the sound's seed and the pass, so
it is the same every time you play the song, and it never touches the dice's `g_rng` from the audio path).
The firmware's `run_step` and the companion's player both call it.

## Recipes

`recipes.wrcp` is "WRC8" now: nineteen roles. An eighteen-role "WRC7" file (the FM-1's flash, the companion's
saved one, a MOD MAKER card) is grown by `rcp_upgrade` with STOCHASTIC's recipe off.

## SuperCollider code in the companion (companion/src/sc_import.h)

PATCH's OPEN .PD/.SCD opens `.scd` / `.sc` files and PASTE SC reads the clipboard. A small reader of sclang
(not SuperCollider's parser): functions with `|args|` or `arg`, `var`, binary operators left to right as
sclang reads them, `Class.ar/kr/ir(...)` with keyword arguments, `mul`/`add`, `.range`, `.exprange`,
`.unipolar`, `.tanh` and the other unary methods, `[a, b]` (the first channel), `!` and `.dup`.

- `freq` is the note, `amp` the velocity, `gate` the gate; `\name.kr(x)` NamedControls too.
- A frequency inlet fed by a signal gets a `mtof~`-style PITCH box centred where `.range` or `add` puts it.
- `EnvGen` is the voice's own envelope (`Env.perc` makes it AM_PERC); `Pan2` and `Out` pass their signal on.
- UGens taken: SinOsc FSinOsc Saw LFSaw VarSaw LFTri LFPar LFCub Pulse LFPulse WhiteNoise PinkNoise BrownNoise
  GrayNoise ClipNoise Dust Dust2 Impulse LFNoise0/1/2 LFDNoise* Gendy* LatoocarfianN/L/C StandardN/L GbmanN/L
  CuspN/L Crackle HenonN/L/C LorenzL Logistic Blip Formant Ringz LPF OnePole LPZ1/2 HPF RHPF LeakDC RLPF BPF
  Resonz BBandPass MoogFF MoogLadder DFM1 CombN/L/C DelayN/L/C AllpassN/L/C FreqShift PitchShift Pluck Decay
  Decay2 Lag Lag2 Lag3 LagUD Latch MouseX MouseY (K1, K2) Mix.
- Anything else (Klank, buffers, demand UGens, multichannel arrays past the first) is left out and named in
  the status line.
