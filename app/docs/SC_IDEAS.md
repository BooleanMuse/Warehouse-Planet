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

## In the dice (app/gen.h): Pd groups and SC groups

Tried on the FM-1, 0.2.0 made the usual groups sound too strange, so 0.2.1 splits them:

- **Pd groups** (BEAT, GLITCH, LEAD, DRONE, ACID, RAVE, KEYS, VOX, BREAKS, MELODY, DUNGEON, 80S, 90S,
  INSTRUMENTS): Pure Data only, no SC box and no pattern (`pdsweep`: 0 of 400). Their sources roll exactly as
  in 0.1.1, since the SC choices only peek at the dice (`g_peek`).
- **SC groups** (`role_sc_own`): EXPERIMENTAL, MUTABLE, GRANULAR, STOCHASTIC, NATURE.
  - STOCHASTIC leans on `b_sc` (weight 15, CHAOS 2, MODAL 1); about 85 % of its sounds carry SC boxes.
  - EXPERIMENTAL and MUTABLE weigh `b_sc` 5 and 4 with their sources; `b_chaos` may build `maps~` / `gendy~`.
  - NATURE and GRANULAR mix it in freely: half the rolls get `sc_color` on the way out (a struck `ringz~`, a
    band pass wandering on `lfnoise~`, a `maps~` tremolo, `gendy~` roughness, or a `b_sc` voice beside it),
    built after the OUT and read a block late (`colorsweep`: about half).
- **SC let into a Pd group**: `recipe_t.scon` (HOME again on MIX, released with no key between; the app's
  RECIPES "SC IN THIS GROUP"). Kept in recipes.wrcp (the FM-1 writes it itself: `rcp_save`). Then the recipe's
  `sc` weight counts (5 if it says none), or one roll in three with no recipe. Patterns stay out.
- `b_sc` has eight circuits: a breathing gendy tone, a slow gendy ringing a `ringz~`, dust or a map striking
  `ringz~`, a gate struck `ringz~` with a falling pitch, `blip~` with harmonics moved by `lfnoise~`, `formant~`
  with its formant on `lfnoise~` curves, a map at audio rate, a sine drifting on `lfnoise~` into a fold.

## FX in two kinds too (0.2.2)

The FX circuits split the same way (app/fxgen.h):

- **The usual kind** (`FX_NORMAL`): SLAP, COMB, CRUSH, RING, CHORUS, PHASER, WAH, DIRT, SHIFT. The Pd groups and
  the MASTER (a mild one) roll only these; a second effect drawn of SC's kind becomes one of these.
- **SC's kind** (`FX_SC`, `fx_is_sc`): REVERSE, SHATTER, GLITCH, MELT, FREAK and three new families of SC's boxes:
  RINGZ (two `ringz~` the signal strikes, a fifth or an octave apart), DRIFT (a `vcf~` wandering on `lfnoise~`
  curves) and CHAOS (a `maps~` tremolo). SC's groups roll these four times in five.
- `fx_roll(..., sc)` takes the kind (app.c `fx_sc_ok`: the track's group is SC's own, or `recipe_t.scfx`).
  A track turned to a Pd group with an SC circuit gets a usual one (`fx_fit`), and so does a project loaded with
  one. Songs keep theirs (`g_fxsc` stays 1 when they are made again, and the second effect's draw is the same).
- HOME again on MIX steps a Pd group through PD ONLY -> SC FX -> SC SOUNDS -> SC SOUNDS+FX (`scon` / `scfx`);
  the app's RECIPES has SC SOUNDS and SC FX. `fxsplit`: 0 of 400 usual circuits hold a tape or SC box.

## The circuits off by default (0.2.3)

On the FM-1 (v0.2.2, MELODY/RAVE/ACID/MELODY) the CPU sat at 90-99 % with thousands of dropouts. Measured on the host,
v0.1.1's song cost 494 Mcyc and v0.2.2's 733: tracks+mix 240 -> 431, almost all of it the FX circuits running on
all five channels. So since 0.2.3:

- each track plays its sound's own light FX again (engine.c `track_fx`, 0.1's code; patch slot FX), in the
  circuit's tape (`fx_tape`, the same 6144 samples; CODEC's frames too), so no RAM is added;
- a circuit plays only once FX again on its row turns it on (`chfx_t.on`, `FXC_MARK` in `rsv`: projects and songs
  saved before come up off); two at most; none turned on with the CPU peak at 70 % or more;
- app.c `load_watch`: past 90 % for a second, the dearest circuit is turned off ("OFF: CPU FULL").

Host, the video's set: v0.1.1 444 Mcyc, 0.2.3 431; the default song 566 vs 548 (four runs each, noisy).

## CPU (0.2.1)

The FX circuits cost more than the voices while playing. The tape reader has a no-wrap fast path, `melt~`'s
flutter is a sine per block drawn straight between, and the MASTER's circuit rests after 2 s of silence in and
out (the tracks' already did). Host, 10 s of PLAY: 767 -> 687 Mcyc; stopped: 47 -> 28. NODE_COST is left as it
was (a little over now), so the dice roll the same FX.

## Patterns (Pbind's way)

STOCHASTIC always, and EXPERIMENTAL / MUTABLE (25 %) sometimes, get a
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
