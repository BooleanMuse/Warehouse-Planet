"""Peak and RMS of the WAVs a host test wrote: python3 wavstat.py DIR"""
import sys, wave, struct, math, glob, os
for f in sorted(glob.glob(os.path.join(sys.argv[1], "*.wav"))):
    w = wave.open(f); n = w.getnframes(); sw = w.getsampwidth(); raw = w.readframes(n)
    if sw == 2:
        d = struct.unpack("<%dh" % (len(raw) // 2), raw); full = 32768
    elif sw == 3:
        d = [int.from_bytes(raw[j:j + 3], "little", signed=True) for j in range(0, len(raw), 3)]; full = 8388608
    else:
        d = struct.unpack("<%di" % (len(raw) // 4), raw); full = 2 ** 31
    pk = max(abs(x) for x in d) / full
    rms = math.sqrt(sum(x * x for x in d) / max(1, len(d))) / full
    flag = " SILENT" if rms < 0.002 else " CLIP" if pk > 0.97 else ""
    print("%-14s peak %.3f rms %.3f%s" % (os.path.basename(f), pk, rms, flag))
