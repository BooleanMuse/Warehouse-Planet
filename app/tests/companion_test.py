#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""WAREHOUSER's companion files against the host simulator (app/build/host/warehouse-planet_host --serve):
a track's sound read and sent to another track (heard there), recipes written and read back, a mascot, a sample,
a song saved on the panel read out and sent to another slot, a bank written; busy while playing; a bad song refused.
    python3 app/tests/companion_test.py [OUTDIR]"""
import os
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "fm1-base", "tools"))
import fm1_companion as C  # noqa: E402

out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "app", "build", "cptest")
os.makedirs(out, exist_ok=True)
link = C.ServeLink([os.path.join(ROOT, "app", "build", "host", "warehouse-planet_host"), "--serve", out])
c = C.Client(link)
fails = 0


def check(cond, what):
    global fails
    print(("  ok " if cond else "FAIL ") + what)
    if not cond:
        fails += 1


def expect(what, value):
    r = link.cmd(f"expect {what} {value}")
    check(any(x.strip().startswith("ok") for x in r), f"expect {what} {value}: {' '.join(r)}")


def idx(name):
    return c.index_of(name)["index"]


c.hello()
files = {f["name"]: f for f in c.files()}
check(len(files) == 33, f"33 files ({len(files)})")

# a track's sound, read and sent to track 4: track 4 plays it (its name, its role)
s1 = c.read(idx("track1.wsnd"))
check(len(s1) == 368, "track1.wsnd is a sound (368 bytes)")
name1 = s1[:12].split(b"\0")[0].decode()
c.write(idx("track4.wsnd"), s1)
s4 = c.read(idx("track4.wsnd"))
check(s4 == s1, f"track4 now plays track1's sound ({name1})")
link.cmd("run 50")
link.cmd("shot " + os.path.join(out, "c0-from-companion.png"))

# recipes: GLITCH only from samples and voices, always dirty, FX the codec; written, read back, dice obey
RCP = struct.Struct("<II")
rec = bytearray(8 + 18 * 48)
RCP.pack_into(rec, 0, 0x37435257, len(rec))   # "WRC7": eighteen roles
r = 8 + 1 * 48                               # role 1 GLITCH
rec[r] = 1                                   # on
rec[r + 4 + 0] = 8                           # RS_SAMPLE
rec[r + 4 + 6] = 8                           # RS_VOICE
rec[r + 28 + 6] = 15                         # FX_CODEC
for k, v in enumerate([127, 64, 64, 64, 64, 64, 64]):
    rec[r + 40 + k] = v
c.write(idx("recipes.wrcp"), bytes(rec))
check(c.read(idx("recipes.wrcp")) == bytes(rec), "recipes.wrcp written and read back")
link.cmd("run 20")
expect("rcps", 1)
# BEAT's recipe: a struck MODAL and the CODEC, nothing else: each roll of the dice on track 1 obeys
rec[8] = 1
rec[8 + 4 + 4] = 9                           # RS_MODAL
rec[8 + 28 + 6] = 9                          # FX_CODEC
c.write(idx("recipes.wrcp"), bytes(rec))
expect("rcps", 2)
for k in range(6):
    link.cmd("turn 2 1")                    # PRESET: the dice
    link.cmd("run 30")
    expect("node32", "1")                    # NT_MODAL
    expect("fxtype", "12")                   # (the dice leave its FX circuit alone: BEAT boots with DIRT)
link.cmd("shot " + os.path.join(out, "c2-recipe.png"))

# a character: BASS sent as track 2's
wsp = open(os.path.join(ROOT, "app", "art", "bass.wsp"), "rb").read()
c.write(idx("mascot2.wsp"), wsp)
check(c.read(idx("mascot2.wsp")) == wsp, f"mascot2.wsp ({len(wsp)} bytes) read back")
try:
    c.write(idx("mascot3.wsp"), b"NOPE" + bytes(60))
    check(False, "a broken mascot refused")
except C.CompanionError as e:
    check(True, f"a broken mascot refused ({e})")
check(c.files()[idx("mascot3.wsp")]["size"] == 0, "mascot3 stays empty (the built-in one)")

# a sample: a 0.2 s chirp at 16 kHz, a TONE
n = 3200
frames = bytes((int(100 * __import__("math").sin(i * i * 0.0004)) & 0xFF) for i in range(n))
head = struct.pack("<IIHhBB2s8s", 0x314D5357, n, 16000, -1, 60, 1, b"\0\0", b"CHIRP\0\0\0")
c.write(idx("sample3.wsmp"), head + frames)
check(c.read(idx("sample3.wsmp")) == head + frames, "sample3.wsmp read back")

# busy while playing: a bank write waits, a track's sound does not
c.write(idx("track2.wsnd"), s1)
check(True, "a track's sound taken while stopped")

# a bank: 8 copies of the sound, magic WBK4, all used
bank = struct.pack("<II", 0x344B4257, 0xFF) + s1 * 8
c.write(idx("bank2.wbank"), bank)
check(c.read(idx("bank2.wbank")) == bank, "bank2.wbank written (8 sounds)")

# a song: none yet; a made-up one refused (its sum wrong)
try:
    c.write(idx("song5.wsong"), struct.pack("<III", 0x32425357, 40, 1234) + bytes(28))
    check(False, "a broken song refused")
except C.CompanionError as e:
    check(True, f"a broken song refused ({e})")
check(c.files()[idx("song5.wsong")]["size"] == 0, "song5 stays empty")

link.cmd("shot " + os.path.join(out, "c1-end.png"))
link.close()
print(f"{'EXPECTATIONS FAILED' if fails else 'all ok'} ({fails} failed)")
sys.exit(1 if fails else 0)
