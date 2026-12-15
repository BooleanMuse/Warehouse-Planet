// SPDX-License-Identifier: MPL-2.0
// Warehouser Companion: WAV in and out, the FM-1's sample slots (.wsmp: smp_head_t then signed 8-bit frames) and
// its mascots (.wsp: WSP1, app/tools/make_art.py).
#pragma once
#include <cstdint>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include "link.h"
#include "dsp/smp.h"

// ---------------------------------------------------------------- WAV ---
struct Audio { std::vector<float> x; int rate = 44100; };          // mono

inline bool WavRead(const Bytes& b, Audio& a, std::string& err) {
    if (b.size() < 44 || memcmp(b.data(), "RIFF", 4) || memcmp(b.data() + 8, "WAVE", 4)) { err = "not a WAV file"; return false; }
    int fmt = 0, ch = 0, bits = 0; size_t at = 12; const uint8_t* data = nullptr; size_t dn = 0;
    while (at + 8 <= b.size()) {
        uint32_t n = Get32(b, at + 4); const uint8_t* p = b.data() + at + 8;
        if (!memcmp(b.data() + at, "fmt ", 4) && n >= 16) {
            fmt = p[0] | p[1] << 8; ch = p[2] | p[3] << 8; a.rate = (int)Get32(b, at + 12); bits = p[14] | p[15] << 8;
            if (fmt == 0xFFFE && n >= 26) fmt = p[24] | p[25] << 8;       // WAVE_FORMAT_EXTENSIBLE: its subformat
        } else if (!memcmp(b.data() + at, "data", 4)) { data = p; dn = std::min<size_t>(n, b.size() - at - 8); }
        at += 8 + n + (n & 1);
    }
    if (!data || !ch || (fmt != 1 && fmt != 3) || a.rate < 1000) { err = "a WAV this cannot read (PCM or float only)"; return false; }
    int bpf = bits / 8 * ch; size_t frames = bpf ? dn / bpf : 0;
    a.x.assign(frames, 0.0f);
    for (size_t i = 0; i < frames; i++) {
        float s = 0;
        for (int c = 0; c < ch; c++) {
            const uint8_t* q = data + i * bpf + c * (bits / 8); float v = 0;
            if (fmt == 3 && bits == 32) memcpy(&v, q, 4);
            else if (bits == 8) v = (q[0] - 128) / 128.0f;
            else if (bits == 16) v = (int16_t)(q[0] | q[1] << 8) / 32768.0f;
            else if (bits == 24) v = (int32_t)((uint32_t)q[0] << 8 | (uint32_t)q[1] << 16 | (uint32_t)q[2] << 24) / 2147483648.0f;
            else if (bits == 32) v = (int32_t)Get32(b, q - b.data()) / 2147483648.0f;
            s += v;
        }
        a.x[i] = s / (float)ch;
    }
    return true;
}
inline Bytes WavWrite(const std::vector<float>& x, int rate) {
    Bytes b; uint32_t n = (uint32_t)x.size() * 2;
    auto tag = [&](const char* t) { b.insert(b.end(), t, t + 4); };
    tag("RIFF"); Put<uint32_t>(b, 36 + n); tag("WAVE"); tag("fmt "); Put<uint32_t>(b, 16); Put<uint16_t>(b, 1); Put<uint16_t>(b, 1);
    Put<uint32_t>(b, (uint32_t)rate); Put<uint32_t>(b, (uint32_t)rate * 2); Put<uint16_t>(b, 2); Put<uint16_t>(b, 16); tag("data"); Put<uint32_t>(b, n);
    for (float v : x) Put<int16_t>(b, (int16_t)lrintf(std::max(-1.0f, std::min(1.0f, v)) * 32767.0f));
    return b;
}
// to another rate: linear, with a simple low pass first when going down
inline std::vector<float> Resample(const std::vector<float>& x, int from, int to) {
    std::vector<float> y; if (x.empty() || from <= 0 || to <= 0) return y;
    std::vector<float> s = x;
    if (to < from) {                       // a two-pole smoothing at about the new Nyquist
        float a = 1.0f - expf(-2.0f * 3.14159f * 0.45f * (float)to / (float)from), z1 = 0, z2 = 0;
        for (auto& v : s) { z1 += (v - z1) * a; z2 += (z1 - z2) * a; v = z2; }
    }
    double step = (double)from / (double)to; size_t n = (size_t)((double)s.size() / step);
    y.resize(n);
    for (size_t i = 0; i < n; i++) { double p = i * step; size_t k = (size_t)p; float f = (float)(p - k); float a0 = s[k], a1 = k + 1 < s.size() ? s[k + 1] : a0; y[i] = a0 + (a1 - a0) * f; }
    return y;
}

// ---------------------------------------------------------------- .wsmp ---
struct SlotSample { std::string name; int rate = 16000, loop = -1, root = 60, kind = SK_TONE; std::vector<int8_t> d; };
inline Bytes SmpPack(const SlotSample& s) {
    smp_head_t h{}; h.magic = SMP_MAGIC; h.len = (uint32_t)s.d.size(); h.rate = (uint16_t)s.rate; h.loop = (int16_t)s.loop;
    h.root = (uint8_t)s.root; h.kind = (uint8_t)s.kind;
    for (size_t i = 0; i < 8 && i < s.name.size(); i++) h.name[i] = s.name[i];
    Bytes b((uint8_t*)&h, (uint8_t*)&h + sizeof h);
    b.insert(b.end(), (const uint8_t*)s.d.data(), (const uint8_t*)s.d.data() + s.d.size());
    return b;
}
inline bool SmpUnpack(const Bytes& b, SlotSample& s) {
    smp_head_t h;
    if (b.size() < sizeof h) return false;
    memcpy(&h, b.data(), sizeof h);
    if (h.magic != SMP_MAGIC || sizeof h + h.len > b.size()) return false;
    s.name.assign(h.name, strnlen(h.name, 8)); s.rate = h.rate; s.loop = h.loop; s.root = h.root; s.kind = h.kind;
    s.d.assign((const int8_t*)b.data() + sizeof h, (const int8_t*)b.data() + sizeof h + h.len);
    return true;
}

// ---------------------------------------------------------------- .wsp ---
struct Tag { char name[9] = {}; int from = 0, to = 0, ms10 = 10; };
struct Sprite {
    int w = 32, h = 32;
    uint32_t pal[16] = {};                                            // 0xRRGGBB; index 0 is clear
    std::vector<Tag> tags;
    std::vector<std::vector<uint8_t>> frames;                         // a byte (0..15) a pixel
};
inline uint32_t From565(uint16_t c) { int r = c >> 11 & 31, g = c >> 5 & 63, b = c & 31; return (uint32_t)((r * 255 / 31) << 16 | (g * 255 / 63) << 8 | b * 255 / 31); }
inline uint16_t To565(uint32_t c) { return (uint16_t)(((c >> 19) & 31) << 11 | ((c >> 10) & 63) << 5 | ((c >> 3) & 31)); }
inline bool WspRead(const uint8_t* d, size_t n, Sprite& s) {
    if (n < 40 || memcmp(d, "WSP1", 4)) return false;
    s.w = d[4]; s.h = d[5]; int nf = d[6], nt = d[7];
    if (!s.w || !s.h || s.w > 64 || s.h > 64 || (s.w & 1) || !nf || nt > 16) return false;
    size_t need = 40 + 12 * (size_t)nt + (size_t)nf * s.w * s.h / 2;
    if (need > n) return false;
    for (int i = 0; i < 16; i++) s.pal[i] = From565((uint16_t)(d[8 + 2 * i] | d[9 + 2 * i] << 8));
    s.tags.clear();
    for (int i = 0; i < nt; i++) { Tag t; memcpy(t.name, d + 40 + 12 * i, 8); t.from = d[48 + 12 * i]; t.to = d[49 + 12 * i]; t.ms10 = d[50 + 12 * i]; s.tags.push_back(t); }
    s.frames.assign(nf, std::vector<uint8_t>(s.w * s.h));
    const uint8_t* f = d + 40 + 12 * nt;
    for (int k = 0; k < nf; k++)
        for (int i = 0; i < s.w * s.h; i += 2) { uint8_t b = f[(size_t)k * s.w * s.h / 2 + i / 2]; s.frames[k][i] = b >> 4; s.frames[k][i + 1] = b & 15; }
    return true;
}
inline Bytes WspWrite(const Sprite& s) {
    Bytes b = { 'W', 'S', 'P', '1', (uint8_t)s.w, (uint8_t)s.h, (uint8_t)s.frames.size(), (uint8_t)s.tags.size() };
    for (int i = 0; i < 16; i++) Put<uint16_t>(b, To565(s.pal[i]));
    for (auto& t : s.tags) { b.insert(b.end(), t.name, t.name + 8); b.push_back((uint8_t)t.from); b.push_back((uint8_t)t.to); b.push_back((uint8_t)t.ms10); b.push_back(0); }
    for (auto& f : s.frames) for (int i = 0; i < s.w * s.h; i += 2) b.push_back((uint8_t)(f[i] << 4 | f[i + 1]));
    return b;
}
