// SPDX-License-Identifier: MPL-2.0
// Warehouse Planet Companion: SuperCollider code (a SynthDef, a { }.play, an Ndef) made into the FM-1's PATCH, as
// pd_import.h does with Pd. A small reading of sclang: functions and their arguments (|freq| or arg), var, binary
// operators left to right as sclang reads them, Class.ar/kr/ir(...) with keyword arguments, mul and add, .range,
// .exprange, .tanh and the other unary methods, [a, b] (the first channel), ! and .dup (one channel). Each UGen the FM-1
// has an equal for becomes a node (SinOsc osc~, Ringz ringz~, Gendy1 gendy~, LatoocarfianN maps~ ...); what it has not
// is left out and listed. freq is the note, amp the velocity, gate the gate; EnvGen is the voice's own envelope
// (Env.perc makes it a percussive one), Pan2 and Out pass their signal on. Our own reading: no SuperCollider code.
#pragma once
#include "pd_import.h"
#include <cctype>
#include <cmath>
#include <functional>

struct ScTok { int t; std::string s; float v; };   // t: 'n' number, 'i' name, 's' symbol, 'p' punctuation, 0 end

inline std::vector<ScTok> ScLex(const std::string& x) {
    std::vector<ScTok> out; size_t i = 0, n = x.size();
    while (i < n) {
        char c = x[i];
        if (isspace((unsigned char)c)) { i++; continue; }
        if (c == '/' && i + 1 < n && x[i + 1] == '/') { while (i < n && x[i] != '\n') i++; continue; }
        if (c == '/' && i + 1 < n && x[i + 1] == '*') { i += 2; while (i + 1 < n && !(x[i] == '*' && x[i + 1] == '/')) i++; i += 2; continue; }
        if (isdigit((unsigned char)c) || (c == '.' && i + 1 < n && isdigit((unsigned char)x[i + 1]))) {
            char* e = nullptr; float v = strtof(x.c_str() + i, &e); size_t k = (size_t)(e - x.c_str());
            if (k + 2 < n && x[k] == 'p' && x[k + 1] == 'i') { v *= 3.14159265f; k += 2; }
            out.push_back({ 'n', "", v }); i = k; continue;
        }
        if (isalpha((unsigned char)c) || c == '_' || c == '~') {
            size_t k = i + 1; while (k < n && (isalnum((unsigned char)x[k]) || x[k] == '_')) k++;
            std::string w = x.substr(i, k - i);
            if (k < n && x[k] == ':' && (k + 1 >= n || x[k + 1] != ':')) { out.push_back({ 'k', w, 0 }); i = k + 1; continue; }   // keyword:
            if (w == "pi") out.push_back({ 'n', "", 3.14159265f }); else out.push_back({ 'i', w, 0 });
            i = k; continue;
        }
        if (c == '\\') { size_t k = i + 1; while (k < n && (isalnum((unsigned char)x[k]) || x[k] == '_')) k++; out.push_back({ 's', x.substr(i + 1, k - i - 1), 0 }); i = k; continue; }
        if (c == '\'' || c == '"') { size_t k = i + 1; while (k < n && x[k] != c) k++; out.push_back({ 's', x.substr(i + 1, k - i - 1), 0 }); i = k + 1; continue; }
        if (c == '*' && i + 1 < n && x[i + 1] == '*') { out.push_back({ 'p', "**", 0 }); i += 2; continue; }
        out.push_back({ 'p', std::string(1, c), 0 }); i++;
    }
    out.push_back({ 0, "", 0 });
    return out;
}

// a value while reading: a number, or a signal (a node or a voice's signal) times mul plus add
struct ScV { bool num = true; float v = 0; int src = 0; float mul = 1, add = 0; bool hz = false; };

struct ScReader {
    std::vector<ScTok> tk; size_t at = 0;
    patch_t* p = nullptr; int n = 0; PdResult R; std::map<std::string, ScV> vars;
    ScV out; bool hasOut = false; int amp = -1;   // amp: AM_PERC when an Env.perc was seen

    const ScTok& cur() { return tk[at]; }
    bool is(const char* s) { return cur().t == 'p' && cur().s == s; }
    bool eat(const char* s) { if (is(s)) { at++; return true; } return false; }
    void skip(const std::string& what) { R.skipped.push_back(what); }

    static ScV Num(float v) { ScV x; x.v = v; return x; }
    static ScV Sig(int s, bool hz = false) { ScV x; x.num = false; x.src = s; x.hz = hz; return x; }

    int node(int type, int kind = 0) {
        if (n >= NNODE - 1) { skip(std::string(PD_OBJ[type]) + " (past " + std::to_string(NNODE - 1) + " nodes)"); return 0; }
        node_t& nd = p->node[n]; nd = node_t{}; nd.type = (uint8_t)type; nd.rsv = (uint8_t)kind;
        for (int k = 0; k < 3; k++) nd.val[k] = NODE_KIND[type][k] ? 64 : 0;
        return SRC_NODE0 + n++;
    }
    node_t* nd(int s) { return s >= SRC_NODE0 && s < SRC_NODE0 + NNODE ? &p->node[s - SRC_NODE0] : nullptr; }

    // a value as a plain signal (its add made a +~), 0 for a number
    int plain(ScV& x) {
        if (x.num) return 0;
        if (x.add != 0 && !x.hz) {
            int a = node(NT_ADD); if (!a) return x.src;
            nd(a)->src[0] = (uint8_t)x.src; nd(a)->val[0] = PdKnob(IK_IN, x.mul);
            nd(a)->val[1] = PdKnob(IK_LIN, std::max(-1.0f, std::min(1.0f, x.add)));
            x.src = a; x.mul = 1; x.add = 0; R.wires++;
        }
        return x.src;
    }
    // a value into inlet k of node s
    void into(int s, int k, ScV x) {
        node_t* d = nd(s); if (!d || k > 2) return;
        int kind = NODE_KIND[d->type][k]; if (!kind) return;
        if (x.num) { d->src[k] = 0; d->val[k] = PdKnob(kind, x.v); return; }
        if (kind == IK_HZ || kind == IK_PER) {   // a frequency: the note (times a ratio), or a centre moved by a signal
            if (x.hz && x.add == 0) { d->src[k] = (uint8_t)x.src; d->val[k] = (uint8_t)std::max(0.0f, std::min(127.0f, 64 + log2f(std::max(0.004f, fabsf(x.mul))) * 127.0f / 8.0f)); R.wires++; return; }
            float c = x.hz ? 440.0f : std::max(1.0f, x.add), dev = fabsf(x.mul);
            if (c <= 1.0f && !x.hz) { c = 1000.0f; dev = 0; }
            int pt = node(NT_PITCH); if (!pt) return;
            node_t* q = nd(pt);
            q->src[0] = (uint8_t)x.src; q->val[0] = 64;
            if (x.hz) { q->src[1] = (uint8_t)x.src; q->val[1] = 64; q->src[0] = 0; }
            else q->val[1] = PdKnob(IK_HZ, c);
            q->val[2] = PdKnob(IK_UNI, std::min(1.0f, log2f(1.0f + dev / c) / 8.0f));
            d->src[k] = (uint8_t)pt; d->val[k] = 64; R.wires += 2; return;
        }
        int s0 = plain(x);
        d->src[k] = (uint8_t)s0;
        float g = x.mul;
        d->val[k] = kind == IK_IN ? PdKnob(IK_IN, g) : kind == IK_LIN ? PdKnob(IK_LIN, std::max(-1.0f, std::min(1.0f, g * 0.5f)))
                  : kind == IK_UNI ? PdKnob(IK_UNI, std::min(1.0f, g * 0.5f)) : 64;
        R.wires++;
    }
    float num(const ScV& x, float def) { return x.num ? x.v : def; }

    // ------------------------------------------------------------------ reading
    std::vector<std::pair<std::string, ScV>> args() {   // ( a, key: b, ... ) after the '('
        std::vector<std::pair<std::string, ScV>> a;
        while (cur().t && !is(")")) {
            std::string key; if (cur().t == 'k') { key = cur().s; at++; }
            a.push_back({ key, expr() });
            if (!eat(",")) break;
        }
        eat(")");
        return a;
    }
    // a UGen's arguments by name or place (names in sclang's order)
    struct Arg { std::vector<std::pair<std::string, ScV>> a; std::vector<std::string> names;
        int find(const std::string& nm) {        // by keyword, else by place (an unnamed argument)
            for (size_t i = 0; i < a.size(); i++) if (a[i].first == nm) return (int)i;
            for (size_t i = 0; i < names.size() && i < a.size(); i++) if (names[i] == nm && a[i].first.empty()) return (int)i;
            return -1;
        }
        bool has(const std::string& nm) { return find(nm) >= 0; }
        ScV get(const std::string& nm, float def) { int i = find(nm); return i >= 0 ? a[i].second : Num(def); } };

    ScV mulAdd(ScV x, Arg& g) {
        ScV m = g.get("mul", 1), ad = g.get("add", 0);
        x = binop("*", x, m); return binop("+", x, ad);
    }

    ScV ugen(const std::string& cls, std::vector<std::pair<std::string, ScV>> a) {
        Arg g; g.a = std::move(a);
        auto names = [&](std::initializer_list<const char*> l) { g.names.clear(); for (auto s : l) g.names.push_back(s); };
        int s;
        auto osc = [&](int type, std::initializer_list<const char*> l) {
            names(l); s = node(type); if (!s) return Num(0);
            into(s, 0, g.get("freq", 440)); return mulAdd(Sig(s), g); };
        if (cls == "SinOsc" || cls == "FSinOsc") return osc(NT_SINE, { "freq", "phase", "mul", "add" });
        if (cls == "Saw" || cls == "LFSaw" || cls == "VarSaw") return osc(NT_SAW, { "freq", "iphase", "mul", "add" });
        if (cls == "LFTri" || cls == "LFPar" || cls == "LFCub") { s = 0; ScV r = osc(NT_SAW, { "freq", "iphase", "mul", "add" });
            if (!r.num) nd(r.src)->val[1] = 127;   // (saw..triangle all the way)
            return r; }
        if (cls == "Pulse" || cls == "LFPulse" || cls == "Square") { names({ "freq", cls == "Pulse" ? "width" : "iphase", "width", "mul", "add" });
            s = node(NT_PULSE); if (!s) return Num(0); into(s, 0, g.get("freq", 440)); into(s, 1, g.get("width", 0.5f)); return mulAdd(Sig(s), g); }
        if (cls == "WhiteNoise" || cls == "PinkNoise" || cls == "BrownNoise" || cls == "GrayNoise" || cls == "ClipNoise") {
            names({ "mul", "add" }); s = node(NT_NOISE); if (!s) return Num(0);
            nd(s)->val[0] = cls == "WhiteNoise" || cls == "ClipNoise" ? 120 : cls == "PinkNoise" ? 60 : 25; return mulAdd(Sig(s), g); }
        if (cls == "Dust" || cls == "Dust2" || cls == "Impulse") { names({ cls == "Impulse" ? "freq" : "density", "phase", "mul", "add" });
            s = node(NT_DUST); if (!s) return Num(0); into(s, 0, g.get(cls == "Impulse" ? "freq" : "density", cls == "Impulse" ? 440 : 0)); return mulAdd(Sig(s), g); }
        if (cls.rfind("LFNoise", 0) == 0 || cls.rfind("LFDNoise", 0) == 0) {
            names({ "freq", "mul", "add" }); char d = cls.back(); s = node(NT_LFNOISE, d == '0' ? 0 : d == '1' ? 1 : 2); if (!s) return Num(0);
            into(s, 0, g.get("freq", 500)); nd(s)->val[1] = 64; return mulAdd(Sig(s), g); }
        if (cls.rfind("Gendy", 0) == 0) {
            names({ "ampdist", "durdist", "adparam", "ddparam", "minfreq", "maxfreq", "ampscale", "durscale", "initCPs", "knum", "mul", "add" });
            s = node(NT_GENDY); if (!s) return Num(0);
            ScV lo = g.get("minfreq", 440), hi = g.get("maxfreq", 660);
            into(s, 0, lo.num && hi.num ? Num(sqrtf(std::max(1.0f, lo.v) * std::max(1.0f, hi.v))) : lo.num ? hi : lo);
            into(s, 1, Num(std::min(1.0f, num(g.get("ampscale", 0.5f), 0.5f)))); into(s, 2, Num(std::min(1.0f, num(g.get("durscale", 0.5f), 0.5f))));
            return mulAdd(Sig(s), g); }
        auto map = [&](int kind, float defHz, std::function<void()> ab) {
            s = node(NT_MAPS, kind); if (!s) return Num(0);
            into(s, 0, g.get("freq", defHz)); ab(); return mulAdd(Sig(s), g); };
        auto u = [](float v, float lo, float span) { return Num(std::max(0.0f, std::min(1.0f, (v - lo) / span))); };
        if (cls.rfind("Latoocarfian", 0) == 0) { names({ "freq", "a", "b", "c", "d", "xi", "yi", "mul", "add" });
            return map(0, 22050, [&] { into(s, 1, u(num(g.get("a", 1), 1), 0.5f, 2.5f)); into(s, 2, u(num(g.get("b", 3), 3), 0.5f, 2.5f)); }); }
        if (cls.rfind("Standard", 0) == 0) { names({ "freq", "k", "xi", "yi", "mul", "add" });
            return map(1, 22050, [&] { into(s, 1, u(num(g.get("k", 1), 1), 0.6f, 3.4f)); }); }
        if (cls.rfind("Gbman", 0) == 0) { names({ "freq", "xi", "yi", "mul", "add" }); return map(2, 22050, [] {}); }
        if (cls.rfind("Cusp", 0) == 0) { names({ "freq", "a", "b", "xi", "mul", "add" });
            return map(3, 22050, [&] { into(s, 1, u(num(g.get("a", 1), 1), 0.9f, 0.2f)); into(s, 2, u(num(g.get("b", 1.9f), 1.9f), 1.6f, 0.4f)); }); }
        if (cls == "Crackle") { names({ "chaosParam", "mul", "add" });
            return map(4, 20000, [&] { into(s, 1, u(num(g.get("chaosParam", 1.5f), 1.5f), 1.5f, 0.49f)); }); }
        if (cls.rfind("Henon", 0) == 0) { names({ "freq", "a", "b", "x0", "x1", "mul", "add" });
            s = node(NT_HENON); if (!s) return Num(0); into(s, 0, g.get("freq", 22050));
            into(s, 1, u(num(g.get("a", 1.4f), 1.4f), 1.05f, 0.35f)); into(s, 2, u(num(g.get("b", 0.3f), 0.3f), 0.15f, 0.2f)); return mulAdd(Sig(s), g); }
        if (cls.rfind("Lorenz", 0) == 0) { names({ "freq", "s", "r", "b", "h", "mul", "add" }); s = node(NT_LORENZ); if (!s) return Num(0); return mulAdd(Sig(s), g); }
        if (cls.rfind("Logistic", 0) == 0) { names({ "chaosParam", "freq", "init", "mul", "add" }); s = node(NT_LOGIS); if (!s) return Num(0);
            into(s, 0, g.get("freq", 1000)); return mulAdd(Sig(s), g); }
        if (cls == "Blip") { names({ "freq", "numharm", "mul", "add" }); s = node(NT_BLIP); if (!s) return Num(0);
            into(s, 0, g.get("freq", 440)); into(s, 1, u(num(g.get("numharm", 64), 64), 1, 63)); return mulAdd(Sig(s), g); }
        if (cls == "Formant") { names({ "fundfreq", "formfreq", "bwfreq", "mul", "add" }); s = node(NT_FORMANT); if (!s) return Num(0);
            into(s, 0, g.get("fundfreq", 440)); into(s, 1, g.get("formfreq", 1760)); into(s, 2, g.get("bwfreq", 880)); return mulAdd(Sig(s), g); }
        // filters and the rest: an input first
        auto filt = [&](int type, const char* f, float fdef, const char* third, std::function<ScV(ScV)> t3) {
            s = node(type); if (!s) return Num(0);
            into(s, 0, g.get("in", 0)); if (f) into(s, 1, g.get(f, fdef)); if (third && g.has(third)) into(s, 2, t3(g.get(third, 0)));
            return mulAdd(Sig(s), g); };
        auto inv = [](ScV x) { return x.num ? Num(std::max(0.0f, std::min(1.0f, 1.0f - x.v))) : x; };
        if (cls == "Ringz") { names({ "in", "freq", "decaytime", "mul", "add" }); return filt(NT_RINGZ, "freq", 440, "decaytime", [](ScV x) { return x; }); }
        if (cls == "Klank" || cls == "DynKlank") { skip(cls + " (modal~ is the FM-1's: OPEN .PD or the dice)"); return Num(0); }
        if (cls == "LPF" || cls == "OnePole" || cls == "LPZ1" || cls == "LPZ2") { names({ "in", "freq", "mul", "add" }); return filt(NT_LOP, "freq", 440, nullptr, nullptr); }
        if (cls == "HPF" || cls == "RHPF" || cls == "LeakDC") { names({ "in", "freq", "rq", "mul", "add" }); return filt(NT_HIP, "freq", cls == "LeakDC" ? 20 : 440, nullptr, nullptr); }
        if (cls == "RLPF") { names({ "in", "freq", "rq", "mul", "add" }); s = 0; ScV r = filt(NT_VCF, "freq", 440, "rq", inv); if (!g.has("rq") && !r.num) nd(r.src)->val[2] = 100; return r; }
        if (cls == "BPF" || cls == "Resonz" || cls == "BBandPass") { names({ "in", "freq", cls == "Resonz" ? "bwr" : "rq", "mul", "add" });
            return filt(NT_BP, "freq", 440, cls == "Resonz" ? "bwr" : "rq", inv); }
        if (cls == "MoogFF" || cls == "MoogLadder" || cls == "DFM1") { names({ "in", "freq", "gain", "reset", "mul", "add" });
            return filt(NT_BOB, "freq", 100, "gain", [](ScV x) { return x.num ? Num(std::min(1.0f, x.v / 4.0f)) : x; }); }
        if (cls.rfind("Comb", 0) == 0 || cls.rfind("Delay", 0) == 0 || cls.rfind("Allpass", 0) == 0) {
            names({ "in", "maxdelaytime", "delaytime", "decaytime", "mul", "add" });
            s = node(NT_DELAY); if (!s) return Num(0);
            into(s, 0, g.get("in", 0)); into(s, 1, g.get("delaytime", 0.2f));
            float dc = num(g.get("decaytime", cls.rfind("Delay", 0) == 0 ? 0 : 1), 1), dt = std::max(0.001f, num(g.get("delaytime", 0.2f), 0.2f));
            nd(s)->val[2] = PdKnob(IK_LIN, cls.rfind("Delay", 0) == 0 ? 0 : std::min(0.95f, powf(0.001f, dt / std::max(0.001f, fabsf(dc)))));
            return mulAdd(Sig(s), g); }
        if (cls == "FreqShift") { names({ "in", "freq", "phase", "mul", "add" }); return filt(NT_FSHIFT, "freq", 0, nullptr, nullptr); }
        if (cls == "PitchShift") { names({ "in", "windowSize", "pitchRatio", "pitchDispersion", "timeDispersion", "mul", "add" });
            s = node(NT_PSHIFT); if (!s) return Num(0); into(s, 0, g.get("in", 0));
            nd(s)->val[1] = PdKnob(IK_LIN, std::max(-1.0f, std::min(1.0f, 12.0f * log2f(std::max(0.25f, num(g.get("pitchRatio", 1), 1))) / 12.0f)));
            into(s, 2, g.get("windowSize", 0.2f)); return mulAdd(Sig(s), g); }
        if (cls == "Pluck") { names({ "in", "trig", "maxdelaytime", "delaytime", "decaytime", "coef", "mul", "add" });
            s = node(NT_PLUCK); if (!s) return Num(0);
            ScV d = g.get("delaytime", 0.2f); into(s, 0, d.num ? Num(1.0f / std::max(0.0001f, d.v)) : Sig(SRC_NOTE, true));
            into(s, 1, g.get("trig", 1)); into(s, 2, Num(1.0f - std::min(1.0f, num(g.get("coef", 0.5f), 0.5f)))); return mulAdd(Sig(s), g); }
        if (cls == "Decay" || cls == "Decay2") { names({ "in", cls == "Decay" ? "decayTime" : "attackTime", "decayTime", "mul", "add" });
            return filt(NT_DECAY, "decayTime", 1, nullptr, nullptr); }
        if (cls == "Lag" || cls == "Lag2" || cls == "Lag3" || cls == "LagUD") { names({ "in", "lagTime", "mul", "add" });
            s = node(NT_SLEW); if (!s) return Num(0); into(s, 0, g.get("in", 0)); into(s, 1, g.get("lagTime", 0.1f)); into(s, 2, g.get("lagTime", 0.1f)); return mulAdd(Sig(s), g); }
        if (cls == "Latch") { names({ "in", "trig" }); s = node(NT_SAMPH); if (!s) return Num(0); into(s, 0, g.get("in", 0)); into(s, 1, g.get("trig", 0)); return Sig(s); }
        if (cls == "EnvGen") { names({ "envelope", "gate", "levelScale", "levelBias", "timeScale", "doneAction" });
            return binop("*", Num(1), g.get("levelScale", 1)); }   // the voice's own envelope does it
        if (cls == "Pan2" || cls == "Balance2" || cls == "LinPan2") { names({ "in", "pos", "level" }); return binop("*", g.get("in", 0), g.get("level", 1)); }
        if (cls == "Out" || cls == "ReplaceOut" || cls == "OffsetOut") { names({ "bus", "channelsArray" }); out = g.get("channelsArray", 0); hasOut = true; return out; }
        if (cls == "Mix") { names({ "array" }); return g.get("array", 0); }
        if (cls == "MouseX" || cls == "MouseY") { names({ "minval", "maxval", "warp", "lag" });
            ScV lo = g.get("minval", 0), hi = g.get("maxval", 1); ScV k = Sig(cls == "MouseX" ? SRC_M1 : SRC_M2);
            if (lo.num && hi.num) { k.mul = hi.v - lo.v; k.add = lo.v; } return k; }
        if (cls == "Env") return Num(1);
        skip(cls); return Num(0);
    }

    // a + b, a * b ... (sclang: left to right, no precedence)
    ScV binop(const std::string& op, ScV a, ScV b) {
        if (a.num && b.num) {
            float r = op == "+" ? a.v + b.v : op == "-" ? a.v - b.v : op == "*" ? a.v * b.v : op == "/" ? (b.v != 0 ? a.v / b.v : 0) : op == "**" ? powf(a.v, b.v) : a.v;
            return Num(r);
        }
        if (op == "*" || op == "/") {
            if (b.num) { float k = op == "*" ? b.v : (b.v != 0 ? 1 / b.v : 1); a.mul *= k; a.add *= k; return a; }
            if (a.num && op == "*") { b.mul *= a.v; b.add *= a.v; return b; }
            int s = node(op == "*" ? NT_MUL : NT_DIV); if (!s) return a;
            into(s, 0, a); nd(s)->src[1] = (uint8_t)plain(b); nd(s)->val[1] = PdKnob(IK_LIN, std::max(-1.0f, std::min(1.0f, b.mul * 0.5f))); R.wires++;
            return Sig(s);
        }
        if (op == "+" || op == "-") {
            float sg = op == "-" ? -1.0f : 1.0f;
            if (b.num) { a.add += sg * b.v; return a; }
            if (a.num) { b.mul *= sg; b.add = b.add * sg + a.v; return b; }
            if (a.hz || b.hz) {          // the note and a signal: the note moved by it (Hz around a 440 centre)
                ScV hz = a.hz ? a : b, m = a.hz ? b : a; int pt = node(NT_PITCH); if (!pt) return hz;
                node_t* q = nd(pt); q->src[1] = (uint8_t)hz.src; q->val[1] = 64;
                q->src[0] = (uint8_t)plain(m); q->val[0] = 64;
                q->val[2] = PdKnob(IK_UNI, std::min(1.0f, log2f(1.0f + fabsf(m.mul * sg) / 440.0f) / 8.0f)); R.wires += 2;
                return Sig(pt, true);
            }
            int s = node(op == "+" ? NT_ADD : NT_SUB); if (!s) return a;
            into(s, 0, a); nd(s)->src[1] = (uint8_t)plain(b); nd(s)->val[1] = PdKnob(IK_LIN, std::max(-1.0f, std::min(1.0f, b.mul * 0.5f))); R.wires++;
            return Sig(s);
        }
        skip("operator " + op); return a;
    }

    ScV method(ScV x, const std::string& m, std::vector<std::pair<std::string, ScV>> a) {
        auto arg = [&](size_t i, float d) { return i < a.size() && a[i].second.num ? a[i].second.v : d; };
        if (m == "ar" || m == "kr" || m == "ir" || m == "dup" || m == "play" || m == "add" || m == "send" || m == "store" ||
            m == "value" || m == "poll" || m == "scope" || m == "plot" || m == "midicps" || m == "lag") return x;
        if (x.num) {
            float v = x.v;
            if (m == "midicps") return Num(440.0f * powf(2.0f, (v - 69) / 12.0f));
            if (m == "neg") return Num(-v);
            return Num(v);
        }
        if (m == "range" || m == "exprange") {    // a bipolar signal stretched to lo..hi
            float lo = arg(0, 0), hi = arg(1, 1); x.mul *= (hi - lo) * 0.5f; x.add = x.add * (hi - lo) * 0.5f + (hi + lo) * 0.5f; return x;
        }
        if (m == "unipolar") { x.mul *= 0.5f; x.add = x.add * 0.5f + 0.5f; return x; }
        if (m == "neg") { x.mul = -x.mul; x.add = -x.add; return x; }
        int type = m == "tanh" || m == "distort" || m == "softclip" ? NT_TANH : m == "fold2" ? NT_FOLD : m == "wrap2" ? NT_WRAP
                 : m == "abs" ? NT_RECT : m == "clip2" || m == "clip" ? NT_CLIP : m == "squared" ? NT_MUL : 0;
        if (!type) { skip("." + m); return x; }
        int s = node(type); if (!s) return x;
        into(s, 0, x);
        if (type == NT_MUL) { nd(s)->src[1] = nd(s)->src[0]; nd(s)->val[1] = 96; }
        if (type == NT_TANH) nd(s)->val[1] = 30;
        if (type == NT_CLIP) { float l = arg(0, 1); nd(s)->val[1] = PdKnob(IK_LIN, -std::min(1.0f, l)); nd(s)->val[2] = PdKnob(IK_LIN, std::min(1.0f, l)); }
        return Sig(s);
    }

    void params() {                      // |a = 1, b| or arg a = 1, b;
        while (cur().t == 'i') {
            std::string nm = cur().s; at++;
            ScV def = Num(0); if (eat("=")) def = unary();
            vars[nm] = nm == "freq" || nm == "freq1" || nm == "note" ? Sig(SRC_NOTE, true) : nm == "amp" || nm == "vel" || nm == "velocity" ? Sig(SRC_VEL)
                     : nm == "gate" || nm == "t_trig" || nm == "trig" ? Sig(SRC_GATE) : def;
            if (!eat(",")) break;
        }
    }
    ScV block() {                        // after '{': its arguments, its statements; its last value
        if (eat("|")) { params(); eat("|"); }
        ScV last = Num(0);
        while (cur().t && !is("}")) {
            if (cur().t == 'i' && cur().s == "arg") { at++; params(); eat(";"); continue; }
            if (cur().t == 'i' && cur().s == "var") {
                at++;
                while (cur().t == 'i') { std::string nm = cur().s; at++; vars[nm] = eat("=") ? expr() : Num(0); if (!eat(",")) break; }
                eat(";"); continue;
            }
            if (cur().t == 'i' && tk[at + 1].t == 'p' && tk[at + 1].s == "=" ) { std::string nm = cur().s; at += 2; vars[nm] = last = expr(); eat(";"); continue; }
            last = expr();
            if (!eat(";")) { if (!is("}") && cur().t) at++; }
        }
        eat("}");
        return last;
    }
    ScV primary() {
        const ScTok t = cur();
        if (t.t == 'n') { at++; return Num(t.v); }
        if (t.t == 'p' && t.s == "(") { at++; ScV x = expr(); while (eat(";")) { if (is(")")) break; x = expr(); } eat(")"); return x; }
        if (t.t == 'p' && t.s == "{") { at++; return block(); }
        if (t.t == 'p' && t.s == "[") { at++; ScV first = Num(0); bool got = false, more = false;   // an array: its first channel
            while (cur().t && !is("]")) { ScV x = expr(); if (!got) { first = x; got = true; } else more = true; if (!eat(",")) break; }
            eat("]"); if (more) skip("[...] (the first channel taken)"); return first; }
        if (t.t == 's') { at++;
            if (is(".")) { at++; std::string m = cur().s; at++; float def = 0; if (eat("(")) { auto a = args(); if (!a.empty() && a[0].second.num) def = a[0].second.v; }
                (void)m; std::string nm = t.s;
                return nm == "freq" ? Sig(SRC_NOTE, true) : nm == "amp" ? Sig(SRC_VEL) : nm == "gate" ? Sig(SRC_GATE) : Num(def); }
            return Num(0); }
        if (t.t == 'i') {
            at++;
            if (t.s == "SynthDef" || t.s == "Ndef" || t.s == "Pdef" || t.s == "Instr") {   // the function inside
                ScV last = Num(0); if (eat("(")) { auto a = args(); for (auto& x : a) if (!x.second.num || x.second.v != 0) last = x.second; } return last;
            }
            if (isupper((unsigned char)t.s[0])) {   // a class: Class.ar(...) or Class(...)
                std::string m = "new";
                if (is(".") && tk[at + 1].t == 'i') { m = tk[at + 1].s; at += 2; }
                if (t.s == "Env") { if (m == "perc") amp = AM_PERC; if (eat("(")) args(); return Num(1); }
                std::vector<std::pair<std::string, ScV>> a; if (eat("(")) a = args();
                return ugen(t.s, a);
            }
            if (vars.count(t.s)) return vars[t.s];
            if (t.s == "thisThread" || t.s == "s" || t.s == "nil" || t.s == "true" || t.s == "false" || t.s == "inf") return Num(0);
            skip(t.s); return Num(0);
        }
        at++; return Num(0);
    }
    ScV postfix() {
        ScV x = primary();
        while (true) {
            if (is(".") && tk[at + 1].t == 'i') {
                std::string m = tk[at + 1].s; at += 2;
                std::vector<std::pair<std::string, ScV>> a; if (eat("(")) a = args();
                x = method(x, m, a);
            } else if (is("!")) { at++; unary(); }            // x ! 2: one channel
            else break;
        }
        return x;
    }
    ScV unary() {
        if (eat("-")) { ScV x = postfix(); if (x.num) x.v = -x.v; else { x.mul = -x.mul; x.add = -x.add; } return x; }
        return postfix();
    }
    ScV expr() {
        ScV x = unary();
        while (cur().t == 'p' && (cur().s == "+" || cur().s == "-" || cur().s == "*" || cur().s == "/" || cur().s == "**")) {
            std::string op = cur().s; at++;
            x = binop(op, x, unary());
        }
        return x;
    }
};

inline PdResult ScImport(const std::string& text, sound_t& s, int* ampType = nullptr) {
    ScReader r; r.tk = ScLex(text); r.p = &s.p;
    for (auto& nd : s.p.node) nd = node_t{};
    ScV last = ScReader::Num(0);
    for (int guard = 0; r.cur().t && guard < 64; guard++) {   // the top: statements, the last a function or a SynthDef
        if (r.cur().t == 'i' && r.cur().s == "var") { r.at++; while (r.cur().t == 'i') { std::string nm = r.cur().s; r.at++; r.vars[nm] = r.eat("=") ? r.expr() : ScReader::Num(0); if (!r.eat(",")) break; } r.eat(";"); continue; }
        ScV x = r.expr();
        if (!x.num) last = x;
        if (!r.eat(";") && r.cur().t) r.at++;
    }
    ScV o = r.hasOut ? r.out : last;
    PdResult R = r.R;
    if (o.num) { R.error = "nothing in it the FM-1 has (it takes SinOsc, Saw, Ringz, Gendy1, LFNoise1, RLPF ...)"; R.nodes = r.n; return R; }
    int src = r.plain(o);
    if (r.n >= NNODE) r.n = NNODE - 1;
    node_t& out = s.p.node[r.n];
    out = node_t{}; out.type = NT_OUT; out.src[0] = (uint8_t)src; out.val[0] = PdKnob(IK_IN, std::min(2.0f, fabsf(o.mul)) * 2.0f);
    out.val[2] = 100; R.wires++;
    R.nodes = r.n + 1;
    if (ampType) *ampType = r.amp;
    return R;
}

// the code in track t, as PdToTrack does with a patch
inline void ScToTrack(int t, const std::string& text, const std::string& label) {
    sound_t s = A.tr[t].s; int amp = -1;
    PdResult r = ScImport(text, s, &amp);
    if (!r.error.empty()) { Say(label + ": " + r.error, true); return; }
    PushUndo(t, A.tr[t].s);
    s.p.slot[SL_OSCA].type = OA_PATCH;
    s.p.slot[SL_OSCB].type = OB_OFF;
    s.p.slot[SL_SHAPE].type = SH_OFF;
    s.p.slot[SL_FILT].type = FI_OFF;
    s.p.slot[SL_FX].type = FX_OFF;
    if (amp >= 0) s.p.slot[SL_AMP].type = (uint8_t)amp;
    for (auto& md : s.p.mod) md = mod_t{};
    std::string nm = label;
    for (auto& c : nm) c = (char)toupper((unsigned char)c);
    memset(s.p.name, 0, sizeof s.p.name); memcpy(s.p.name, nm.c_str(), std::min<size_t>(12, nm.size()));
    core_bend_roll(&s, -1, Seed());
    core_level(&s);
    A.tr[t].s = s; A.tr[t].laid = false; Layout(t);
    Apply(t);
    std::set<std::string> seen; std::string left;
    for (auto& k : r.skipped) if (seen.insert(k).second) left += (left.empty() ? "" : " ") + k;
    Say(F("%s: %d nodes, %d cables", nm.c_str(), r.nodes, r.wires) + (left.empty() ? std::string(", all of it") : "; left out: " + left), !left.empty());
}
