#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""WAREHOUSER's factory sample kit, made from nothing: every sound here is synthesized by this script (no recordings,
nobody's samples). Signed 8-bit, PAULA style, at 22050 / 16000 / 11025 Hz.

    python3 app/tools/make_kit.py            -> app/gen/kit.h  (+ app/build/kit/*.wav to listen)

kit.h: KIT_DATA (int8), KIT[] {name, offset, length, rate, loop start (-1 none), root note, kind}.
Kinds: 0 HIT (a one-shot), 1 TONE (pitched, loops), 2 TEXTURE (loops, unpitched), 3 LOOP (a bar: for the slicer).
"""
import os, sys, wave
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
APP = os.path.dirname(HERE)
rng = np.random.default_rng(0x5EED)

def t_of(sec, sr):
    return np.arange(int(sec * sr)) / sr

def env_exp(n, sr, tau):
    return np.exp(-np.arange(n) / (tau * sr))

def norm(x, peak=0.97):
    m = np.max(np.abs(x)) or 1.0
    return x / m * peak

def lp(x, a):  # one-pole low pass, a in 0..1
    y = np.empty_like(x); z = 0.0
    for i, v in enumerate(x):
        z += (v - z) * a; y[i] = z
    return y

def hp(x, a):
    return x - lp(x, a)

def noise(n):
    return rng.uniform(-1, 1, n)

def formant(src, sr, freqs, bws, gains):
    """a parallel bank of two-pole resonators: vowels from a buzz"""
    out = np.zeros_like(src)
    for f, bw, g in zip(freqs, bws, gains):
        r = np.exp(-np.pi * bw / sr); th = 2 * np.pi * f / sr
        a1, a2 = -2 * r * np.cos(th), r * r
        y1 = y2 = 0.0; y = np.empty_like(src)
        for i, v in enumerate(src):
            v2 = v - a1 * y1 - a2 * y2
            y2, y1 = y1, v2; y[i] = v2
        out += y * g * (1 - r)
    return out

def buzz(sec, sr, f0, vib=0.0, jitter=0.0):
    t = t_of(sec, sr)
    f = f0 * (1 + vib * np.sin(2 * np.pi * 5.1 * t)) * (1 + jitter * lp(noise(len(t)), 0.002) * 8)
    ph = np.cumsum(f / sr)
    return 2 * (ph % 1.0) - 1

VOWELS = {"A": ([800, 1150, 2900], [80, 90, 120], [1, .5, .25]), "O": ([450, 800, 2830], [70, 80, 100], [1, .4, .15]),
          "E": ([400, 2000, 2550], [60, 100, 120], [1, .35, .3]), "U": ([325, 700, 2530], [50, 60, 170], [1, .2, .1]),
          "I": ([300, 2300, 3000], [50, 90, 100], [1, .3, .25])}

kit = []   # (name, data float, rate, loop start or -1, root, kind)
def add(name, x, sr, loop=-1, root=60, kind=0):
    kit.append((name, norm(np.asarray(x, dtype=np.float64)), sr, loop, root, kind))

# ------------------------------------------------------------------ hits ---
SR = 22050
def kick(f0, f1, dec, click):
    t = t_of(dec * 4, SR)
    f = f1 + (f0 - f1) * np.exp(-t / 0.035)
    x = np.sin(2 * np.pi * np.cumsum(f) / SR) * env_exp(len(t), SR, dec)
    x[:60] += click * noise(60) * np.linspace(1, 0, 60)
    return np.tanh(x * 1.6)
add("KICK", kick(160, 48, 0.08, 0.5), SR)
add("BOOM", kick(90, 34, 0.15, 0.2), SR)
add("THUD", lp(kick(220, 70, 0.05, 1.0), 0.3), SR)

def snare(tone, ntau, ttau, bright):
    n = int(0.35 * SR); t = t_of(0.35, SR)
    body = np.sin(2 * np.pi * tone * t) * env_exp(n, SR, ttau) + 0.5 * np.sin(2 * np.pi * tone * 1.6 * t) * env_exp(n, SR, ttau * .7)
    nz = hp(noise(n), bright) * env_exp(n, SR, ntau)
    return body * 0.7 + nz
add("SNARE", snare(190, 0.07, 0.03, 0.2), SR)
add("SNAP", snare(330, 0.03, 0.012, 0.5), SR)

def clap():
    n = int(0.3 * SR); x = np.zeros(n); nz = hp(noise(n), 0.3)
    for k, d in enumerate([0, 0.011, 0.023, 0.034]):
        s = int(d * SR); e = env_exp(n - s, SR, 0.008 if k < 3 else 0.09)
        x[s:] += nz[s:] * e
    return lp(x, 0.6)
add("CLAP", clap(), SR)

def hat(dec, bright):
    n = int(dec * 6 * SR); t = t_of(dec * 6, SR)
    sq = sum(np.sign(np.sin(2 * np.pi * f * t)) for f in [317, 449, 571, 683, 811, 997])
    return hp(sq * 0.2 + noise(n), bright) * env_exp(n, SR, dec)
add("HAT", hat(0.025, 0.7), SR)
add("OPENHAT", hat(0.09, 0.6), SR)

def fm_hit(fc, ratio, index, dec, n_sec=0.8):
    t = t_of(n_sec, SR); e = env_exp(len(t), SR, dec)
    return np.sin(2 * np.pi * fc * t + index * e * np.sin(2 * np.pi * fc * ratio * t)) * e
add("RIM", fm_hit(820, 1.41, 3, 0.012, 0.15), SR)
add("WOOD", fm_hit(560, 2.1, 1.2, 0.03, 0.25), SR)
add("METAL", fm_hit(430, 3.73, 6, 0.18, 0.7), SR, root=57)
add("GLASS", sum(np.sin(2 * np.pi * f * t_of(1.0, SR)) * env_exp(SR, SR, d) for f, d in
                 [(1800, .3), (2710, .2), (4130, .15), (5900, .1)]), SR, root=81)
add("TOM", kick(260, 120, 0.15, 0.3), SR, root=55)

def zap():
    t = t_of(0.18, SR); f = 3000 * np.exp(-t / 0.02) + 80
    return np.sign(np.sin(2 * np.pi * np.cumsum(f) / SR)) * env_exp(len(t), SR, 0.05)
add("ZAP", zap(), SR)
add("CLICK", np.concatenate([[1, -1, .6, -.3], np.zeros(200)]) + 0.02 * noise(204) * env_exp(204, SR, 0.002), SR)
def crunch():
    n = int(0.25 * SR); x = noise(n) * env_exp(n, SR, 0.06)
    x = np.round(x * 3) / 3
    hold = np.repeat(x[::7], 7)[:n]
    return hold
add("CRUNCH", crunch(), SR)
def blip():
    t = t_of(0.12, SR)
    return np.sign(np.sin(2 * np.pi * np.where(t < 0.03, 1320, 1980) * t)) * env_exp(len(t), SR, 0.04)
add("BLIP", blip(), SR, root=84)
def bytes_burst():
    n = int(0.4 * SR); tt = np.arange(n) // 3
    b = ((tt * (tt >> 5 | tt >> 8)) & 0xFF) / 128.0 - 1
    return b * env_exp(n, SR, 0.15)
add("BYTES", bytes_burst(), SR)

# ----------------------------------------------------------------- tones ---
TS = 16000
TL = 0.6   # seconds of a looped tone
def looped(x, sr, loop_sec):
    """a loop that closes: the end crossfaded into the loop's start"""
    n = len(x); ls = int(loop_sec * sr); fade = min(800, (n - ls) // 2)
    x = x.copy()
    x[n - fade:] = x[n - fade:] * np.linspace(1, 0, fade) + x[ls - fade:ls] * np.linspace(0, 1, fade)
    return x, ls - 0  # loop from ls back..: the player loops [ls, n)

for v in "AOI":
    src = buzz(TL, TS, 261.63, vib=0.004, jitter=0.002)
    x = formant(src, TS, *VOWELS[v]) * np.minimum(1, t_of(TL, TS) / 0.05)
    x, ls = looped(x, TS, 0.2)
    add("VOX " + v, x, TS, loop=ls, root=60, kind=1)

def pad():
    t = t_of(0.9, TS); x = np.zeros(len(t))
    for d in [-0.11, -0.04, 0.03, 0.09, 0.14]:
        ph = np.cumsum(261.63 * (1 + d / 100) * np.ones(len(t)) / TS)
        x += 2 * (ph % 1) - 1
    x = lp(x, 0.12) * np.minimum(1, t / 0.15)
    return looped(x, TS, 0.3)
x, ls = pad(); add("PAD", x, TS, loop=ls, root=60, kind=1)

def string():  # plucked: a delay with a soft loop filter
    n = int(0.8 * TS); p = int(TS / 261.63); buf = noise(p); y = np.zeros(n)
    for i in range(n):
        y[i] = buf[i % p]; buf[i % p] = 0.5 * (buf[i % p] + buf[(i + 1) % p]) * 0.996
    return y
add("PLUCK", string(), TS, root=60, kind=1)

def bell():
    t = t_of(1.0, TS)
    return sum(a * np.sin(2 * np.pi * 261.63 * r * t) * env_exp(len(t), TS, d) for r, a, d in
               [(1, 1, .45), (2.76, .5, .3), (5.4, .3, .2), (8.93, .2, .12), (13.3, .1, .08)])
add("BELL", bell(), TS, root=60, kind=1)

def organ():
    t = t_of(0.5, TS)
    x = sum(a * np.sin(2 * np.pi * 261.63 * h * t) for h, a in [(1, 1), (2, .5), (3, .35), (4, .2), (6, .12)])
    return looped(x * np.minimum(1, t / 0.01), TS, 0.3)
x, ls = organ(); add("ORGAN", x, TS, loop=ls, root=60, kind=1)

def sub():
    t = t_of(0.4, TS)
    x = np.tanh(2.5 * np.sin(2 * np.pi * 65.41 * t))
    return looped(x * np.minimum(1, t / 0.01), TS, 0.2)
x, ls = sub(); add("SUB", x, TS, loop=ls, root=36, kind=1)

def glass_pad():
    t = t_of(0.8, TS); x = np.zeros(len(t))
    for h in [1, 2, 3, 5, 8]:
        x += np.sin(2 * np.pi * 261.63 * h * t + 2 * np.sin(2 * np.pi * 0.7 * h * t)) / h
    return looped(x * np.minimum(1, t / 0.2), TS, 0.3)
x, ls = glass_pad(); add("SHIMMER", x, TS, loop=ls, root=60, kind=1)

# ------------------------------------------------------------- textures ---
XS = 8000
def rain():
    n = int(1.0 * XS); x = lp(noise(n), 0.35) * 0.3
    for _ in range(150):
        p = rng.integers(0, n - 200); a = rng.uniform(.2, 1)
        x[p:p + 200] += a * hp(noise(200), .5) * env_exp(200, XS, 0.002)
    return x
add("RAIN", rain(), XS, loop=0, kind=2)
def vinyl():
    n = int(1.0 * XS); x = lp(noise(n), 0.1) * 0.08
    for _ in range(60):
        p = rng.integers(0, n - 30); x[p:p + 30] += rng.uniform(-1, 1) * env_exp(30, XS, 0.0008)
    return x
add("VINYL", vinyl(), XS, loop=0, kind=2)
def wind():
    n = int(1.0 * XS); t = t_of(1.0, XS)
    gust = 0.4 + 0.3 * np.sin(2 * np.pi * 1.0 * t)   # 0.5 Hz: a loop of 2 s closes
    return formant(noise(n), XS, [500, 1300], [200, 400], [1, .5]) * gust
add("WIND", wind(), XS, loop=0, kind=2)
def chirps():
    n = int(1.2 * XS); x = np.zeros(n)
    for _ in range(10):
        p = rng.integers(0, n - 2000); L = rng.integers(600, 1800); tt = np.arange(L) / XS
        f = rng.uniform(1800, 3800) + rng.uniform(-1, 1) * 1500 * tt / tt[-1]
        x[p:p + L] += np.sin(2 * np.pi * np.cumsum(f) / XS) * np.sin(np.pi * np.arange(L) / L) ** 2
    return x
add("CHIRPS", chirps(), XS, loop=0, kind=2)
def modem():
    n = int(0.8 * XS); bits = rng.integers(0, 2, n // 110 + 1)
    f = np.repeat(np.where(bits, 2100, 1300), 110)[:n]
    return np.sin(2 * np.pi * np.cumsum(f) / XS) * 0.8 + 0.1 * noise(n)
add("MODEM", modem(), XS, loop=0, kind=2)
def babble():
    """robot speech: syllables of formant buzz, invented, no words"""
    sr = XS; out = []
    for _ in range(8):
        v = "AOEUI"[rng.integers(0, 5)]; L = rng.uniform(0.07, 0.16)
        src = buzz(L, sr, rng.uniform(110, 170)) + (0.6 * noise(int(L * sr)) if rng.random() < .3 else 0)
        s = formant(src, sr, *VOWELS[v]) * np.sin(np.pi * np.arange(int(L * sr)) / int(L * sr))
        out.append(s); out.append(np.zeros(int(rng.uniform(0.01, 0.05) * sr)))
    return np.concatenate(out)
add("BABBLE", babble(), XS, loop=0, kind=2)
def tape():
    n = int(0.8 * XS); t = t_of(0.8, XS)
    return lp(noise(n), 0.6) * 0.3 + 0.4 * np.sin(2 * np.pi * 50 * t) * (1 + 0.3 * np.sin(2 * np.pi * 0.8 * t))
add("HUM", tape(), XS, loop=0, kind=2)

# ----------------------------------------------------------- loops (bars) ---
LS = 11025
def bar_loop(pattern, bpm=120):
    """a bar of 16ths built from the kit's own hits, for the slicer"""
    step = int(LS * 60 / bpm / 4); x = np.zeros(step * 16)
    hits = {n: d for n, d, *_ in kit}
    for i, names in enumerate(pattern):
        for nm in names:
            h = hits[nm]; h = np.interp(np.arange(0, len(h), 22050 / LS), np.arange(len(h)), h)
            e = min(len(h), len(x) - i * step); x[i * step:i * step + e] += h[:e] * 0.6
    return x
add("BREAK", bar_loop([["KICK"], [], ["HAT"], ["SNARE"], [], ["KICK"], ["HAT"], [], ["KICK"], ["RIM"], ["SNARE"], [],
                       ["HAT"], ["KICK"], ["SNARE", "HAT"], ["CLICK"]]), LS, loop=0, kind=3)
add("BROKEN", bar_loop([["KICK"], ["CLICK"], [], ["SNAP"], ["HAT"], [], ["KICK", "ZAP"], [], [], ["CRUNCH"], ["SNARE"],
                        ["HAT"], ["THUD"], [], ["BLIP"], ["SNAP"]]), LS, loop=0, kind=3)

# -------------------------------------------------------- breaks (jungle) ---
# Two breaks of a drummer that never was: a round kick, a snare that rattles, ghost notes, hats and a ride, swung a
# little, in a small room. Original patterns, played at 136 BPM; the BREAK node cuts them in 16 and the notes re-order them.
def b_kick():
    t = t_of(0.35, SR); f = 52 + 70 * np.exp(-t / 0.02)
    x = np.sin(2 * np.pi * np.cumsum(f) / SR) * env_exp(len(t), SR, 0.11)
    x[:90] += 0.6 * lp(noise(90), 0.5) * np.linspace(1, 0, 90)   # the beater
    return np.tanh(x * 1.3)
def b_snare(ghost=False):
    n = int(0.3 * SR); t = t_of(0.3, SR)
    body = np.sin(2 * np.pi * 205 * t) * env_exp(n, SR, 0.04) + 0.6 * np.sin(2 * np.pi * 340 * t) * env_exp(n, SR, 0.025)
    rattle = lp(hp(noise(n), 0.15), 0.7) * env_exp(n, SR, 0.12 if not ghost else 0.05)
    return (body * 0.7 + rattle * 0.9) * (0.28 if ghost else 1.0)
def b_hat(open_=False):
    n = int((0.35 if open_ else 0.08) * SR); t = t_of(n / SR, SR)
    sq = sum(np.sign(np.sin(2 * np.pi * f * t)) for f in [341, 467, 613, 709, 887, 1063])
    return hp(sq * 0.15 + noise(n) * 0.8, 0.75) * env_exp(n, SR, 0.11 if open_ else 0.018) * 0.45
def b_ride():
    n = int(0.6 * SR); t = t_of(0.6, SR)
    x = sum(np.sin(2 * np.pi * f * t) for f in [612, 1347, 2205, 3511, 4473]) * 0.2 + hp(noise(n), 0.6) * 0.3
    return x * env_exp(n, SR, 0.35) * 0.35
def room(x):                             # a small room: a few early echoes, darker each time
    y = x.copy()
    for d, g in [(0.011, 0.35), (0.019, 0.28), (0.029, 0.22), (0.043, 0.15), (0.061, 0.1)]:
        k = int(d * SR); y[k:] += lp(x[:-k], 0.5) * g
    return y
def b_break(lines, bpm=136, swing=0.08):
    step = SR * 60 / bpm / 4; x = np.zeros(int(step * 16) + 1)
    hits = {"K": b_kick(), "S": b_snare(), "g": b_snare(True), "h": b_hat(), "o": b_hat(True), "r": b_ride()}
    for line in lines:
        for i, c in enumerate(line):
            if c == ".":
                continue
            h = hits[c]; at = int(i * step + (swing * step if i % 2 else 0) + rng.integers(0, 40))
            e = min(len(h), len(x) - at)
            x[at:at + e] += h[:e] * (0.75 + 0.25 * rng.random())
    return np.tanh(room(x) * 1.2)
add("TUMBLE", b_break(["K.K.......KK....", "....S..g.g..S..g", "h.h.h.h.h.h.h.o."]), SR, loop=0, kind=4)
add("ROLLER", b_break(["K......K..K..K..", "....S.g.g..gS.gS", "r.r.r.r.r.r.r.r.", "..h...h...h...h."], swing=0.12), SR,
    loop=0, kind=4)

# --------------------------------------------------------------- write ---
def q8(x):
    return np.clip(np.round(x * 127), -127, 127).astype(np.int8)

data = []; table = []; off = 0
os.makedirs(os.path.join(APP, "build", "kit"), exist_ok=True)
# the rate each is kept at: the bright hits at 22 kHz, the low ones and the tones lower, the loops lowest
KEEP = {0: 16000, 1: 11025, 2: 8000, 3: 8000, 4: 11025}
BRIGHT = {"HAT", "OPENHAT", "SNAP", "CLAP", "RIM", "ZAP", "CLICK", "CRUNCH", "BLIP", "BYTES", "SNARE"}
def to_rate(x, sr, nsr):
    if nsr >= sr:
        return x
    x = lp(x, min(1.0, 2 * np.pi * 0.45 * nsr / sr))   # a little band limit first
    return np.interp(np.arange(0, len(x), sr / nsr), np.arange(len(x)), x)
for i, (name, x, sr, loop, root, kind) in enumerate(kit):
    nsr = sr if (kind == 0 and name in BRIGHT) else KEEP[kind]
    if nsr < sr:
        kit[i] = (name, to_rate(x, sr, nsr), nsr, loop if loop <= 0 else int(loop * nsr / sr), root, kind)
for name, x, sr, loop, root, kind in kit:
    if kind == 0:                        # a hit: its tail cut where it falls under 1 % (and faded there)
        loud = np.nonzero(np.abs(x) > 0.03)[0]
        end = min(len(x), (loud[-1] if len(loud) else 0) + 64)
        x = x[:end] * np.concatenate([np.ones(max(0, end - 64)), np.linspace(1, 0, min(64, end))])
    q = q8(x); data.append(q)
    table.append((name, off, len(q), sr, loop, root, kind)); off += len(q)
    with wave.open(os.path.join(APP, "build", "kit", name.replace(" ", "_") + ".wav"), "wb") as w:
        w.setnchannels(1); w.setsampwidth(1); w.setframerate(sr)
        w.writeframes((q.astype(np.int16) + 128).astype(np.uint8).tobytes())
blob = np.concatenate(data)
with open(os.path.join(APP, "gen", "kit.h"), "w", newline="\n") as f:
    f.write("/* generated by tools/make_kit.py: WAREHOUSER's factory kit, every sound synthesized by that script */\n")
    f.write("#pragma once\n#include <stdint.h>\n")
    f.write("#define KIT_N %d\n#define KIT_BYTES %d\n" % (len(table), len(blob)))
    f.write("static const int8_t KIT_DATA[KIT_BYTES] = {\n")
    for i in range(0, len(blob), 32):
        f.write(",".join(str(int(v)) for v in blob[i:i + 32]) + ",\n")
    f.write("};\n")
    f.write("static const struct { const char *name; uint32_t off, len; uint16_t rate; int32_t loop; uint8_t root, kind; }"
            " KIT[KIT_N] = {\n")
    for name, o, n, sr, loop, root, kind in table:
        f.write('    {"%s", %d, %d, %d, %d, %d, %d},\n' % (name, o, n, sr, loop, root, kind))
    f.write("};\n")
print("%d samples, %d bytes (%.1f KB)" % (len(table), len(blob), len(blob) / 1024))
for name, o, n, sr, loop, root, kind in table:
    print("  %-8s %6d B  %5.2f s  %5d Hz  %s" % (name, n, n / sr, sr, ["HIT", "TONE", "TEXTURE", "LOOP", "BREAK"][kind]))
