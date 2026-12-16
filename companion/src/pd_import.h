// Warehouse Planet Companion: a Pure Data patch (.pd) made into the FM-1's PATCH (OSC A's 24 nodes). The objects the
// FM-1 has an equal for become nodes, the cables become wires, the numbers typed after a name become the inlets' knobs;
// what has no equal (messages, control objects, subpatches, arrays) is left out and listed. [sig~ N] and numbers sent
// into an inlet set its knob. [r note] [r gate] [r vel] [r press] [r k1..k4] (and [inlet~], [mtof] on the note) are the
// voice's own signals. [delwrite~ x] + [delread~ x] / [vd~ x] make a DELAY; [dac~] and [outlet~] the OUT.
#pragma once
#include "page_patch.h"
#include <map>
#include <set>
#include <sstream>

struct PdObj { std::string name; std::vector<std::string> args; bool isObj = true; };
struct PdResult { int nodes = 0, wires = 0; std::vector<std::string> skipped; std::string error; };

inline std::vector<std::string> PdStatements(const std::string& text) {   // ';' ends one, '\;' does not
    std::vector<std::string> out; std::string cur;
    for (size_t i = 0; i < text.size(); i++) {
        char c = text[i];
        if (c == '\\' && i + 1 < text.size()) { cur += text[++i]; continue; }
        if (c == ';') { out.push_back(cur); cur.clear(); continue; }
        cur += (c == '\n' || c == '\r' || c == '\t') ? ' ' : c;
    }
    return out;
}
inline std::vector<std::string> PdWords(const std::string& s) { std::istringstream is(s); std::vector<std::string> w; std::string x; while (is >> x) w.push_back(x); return w; }
inline bool PdNum(const std::string& s, float& v) { char* e = nullptr; v = strtof(s.c_str(), &e); return e && *e == 0 && !s.empty(); }

// a number (Hz, a gain, seconds, 0..1) as the inlet's knob, the inverse of app/dsp/nodes.c
inline uint8_t PdKnob(int kind, float x) {
    auto c = [](float v) { return (uint8_t)std::max(0.0f, std::min(127.0f, roundf(v))); };
    switch (kind) {
    case IK_HZ: return c(log2f(std::max(0.5f, x) / 0.5f) * 127.0f / 15.29f);
    case IK_LIN: return c(64 + x * 64);
    case IK_UNI: return c(x * 127);
    case IK_IN: return c(x * 64);
    case IK_MS: case IK_PER: return c(log2f(std::max(0.0005f, x) / 0.0005f) * 127.0f / 13.0f);
    default: return 0;
    }
}
inline uint8_t PdWired(int kind) { return kind == IK_LIN ? 96 : 64; }   // the knob of a connected inlet: x1

inline PdResult PdImport(const std::string& text, sound_t& s) {
    PdResult R;
    auto st = PdStatements(text);
    if (st.empty() || st[0].find("#N canvas") == std::string::npos) { R.error = "not a Pure Data patch"; return R; }
    // the top canvas' objects, numbered as Pd numbers them (a subpatch is one object of its parent)
    std::vector<PdObj> obj; struct Con { int a, o, b, i; }; std::vector<Con> con;
    int depth = 0;
    for (size_t k = 1; k < st.size(); k++) {
        auto w = PdWords(st[k]);
        if (w.size() < 2) continue;
        if (w[0] == "#N" && w[1] == "canvas") { depth++; continue; }
        if (w[0] != "#X") continue;
        if (w[1] == "restore") { depth--; if (depth == 0) { PdObj o; o.name = w.size() > 5 ? "pd " + w[5] : "pd"; obj.push_back(o); } continue; }
        if (depth) continue;
        if (w[1] == "connect" && w.size() >= 6) { con.push_back({ atoi(w[2].c_str()), atoi(w[3].c_str()), atoi(w[4].c_str()), atoi(w[5].c_str()) }); continue; }
        if (w[1] == "obj" || w[1] == "msg" || w[1] == "floatatom" || w[1] == "symbolatom" || w[1] == "text" || w[1] == "array" ||
            w[1] == "listbox" || w[1] == "scalar") {
            PdObj o; o.isObj = w[1] == "obj";
            if (w[1] == "obj" && w.size() > 4) { o.name = w[4]; o.args.assign(w.begin() + 5, w.end()); }
            else { o.name = w[1] == "text" ? "" : w[1]; if (w[1] == "msg" && w.size() > 4) o.args.assign(w.begin() + 4, w.end()); }
            obj.push_back(o);
        }
    }
    if (obj.empty()) { R.error = "the patch is empty"; return R; }

    // what each Pd object becomes: a node type, a voice signal, a constant, or nothing
    enum { K_NONE, K_NODE, K_SRC, K_CONST, K_ALIAS, K_DWRITE };
    struct Map { int kind = K_NONE, type = 0, src = 0, node = -1, alias = -1; float value = 0; std::string del; };
    std::vector<Map> m(obj.size());
    static const std::map<std::string, int> NODES = {
        { "osc~", NT_SINE }, { "saw~", NT_SAW }, { "saw2~", NT_SAW }, { "pulse~", NT_PULSE }, { "square~", NT_PULSE }, { "phasor~", NT_PHASOR },
        { "noise~", NT_NOISE }, { "pink~", NT_NOISE }, { "dust~", NT_DUST }, { "samphold~", NT_SH }, { "logistic~", NT_LOGIS }, { "lorenz~", NT_LORENZ },
        { "bytebeat~", NT_BYTE }, { "+~", NT_ADD }, { "-~", NT_SUB }, { "*~", NT_MUL }, { "/~", NT_DIV }, { "mix~", NT_MIX }, { "xfade~", NT_MIX },
        { "tanh~", NT_TANH }, { "clip~", NT_CLIP }, { "fold~", NT_FOLD }, { "wrap~", NT_WRAP }, { "crush~", NT_CRUSH }, { "decimate~", NT_CRUSH },
        { "abs~", NT_RECT }, { "lop~", NT_LOP }, { "hip~", NT_HIP }, { "bp~", NT_BP }, { "vcf~", NT_VCF }, { "bob~", NT_BOB }, { "moog~", NT_BOB },
        { "adsr~", NT_ENV }, { "decay~", NT_DECAY }, { "slew~", NT_SLEW }, { "slop~", NT_SLOP }, { "mtof~", NT_PITCH }, { "outlet~", NT_OUT },
        { "dac~", NT_OUT }, { "tabplay~", NT_SAMP }, { "grain~", NT_GRAIN }, { "modal~", NT_MODAL }, { "pluck~", NT_PLUCK }, { "vowel~", NT_VOWEL },
        { "tabosc4~", NT_WTBL }, { ">~", NT_COMP }, { "count~", NT_COUNT }, { "delread~", NT_DELAY }, { "delread4~", NT_VD }, { "vd~", NT_VD },
        { "cos~", NT_COS },
        // Pd vanilla's own (the FM-1's phase 8); the control objects run at signal rate there (a bang is a rise)
        { "min~", NT_MIN }, { "max~", NT_MAX }, { "pow~", NT_POW }, { "exp~", NT_EXP }, { "log~", NT_LOG }, { "sqrt~", NT_SQRT },
        { "dbtorms~", NT_DBTORMS }, { "samphold~", NT_SAMPH }, { "rpole~", NT_RPOLE }, { "rzero~", NT_RZERO }, { "rzero_rev~", NT_ALLPASS },
        { "biquad~", NT_BIQUAD }, { "cpole~", NT_CPOLE }, { "line~", NT_LINE }, { "vline~", NT_VLINE }, { "threshold~", NT_THRESH },
        { "env~", NT_ENVF }, { "bonk~", NT_BONK }, { "metro", NT_METRO }, { "random", NT_RANDOM }, { "drunk", NT_DRUNK }, { "delay", NT_TDEL },
        { "del", NT_TDEL }, { "spigot", NT_SPIGOT }, { "tabread4~", NT_TABREAD }, { "lrshift~", NT_LRSHIFT }, { "sigmund~", NT_SIGMUND },
        { "fiddle~", NT_SIGMUND }, { "fexpr~", NT_FEXPR }, { "ftom~", NT_FTOM }, { "select", NT_SEL }, { "sel", NT_SEL }, { "moses", NT_MOSES },
        // the FX circuits' tape boxes (phase 10)
        { "reverse~", NT_REVERSE }, { "shatter~", NT_SHATTER }, { "glitch~", NT_GLITCH }, { "melt~", NT_MELT },
        { "gendy~", NT_GENDY }, { "maps~", NT_MAPS }, { "ringz~", NT_RINGZ }, { "blip~", NT_BLIP },
        { "formant~", NT_FORMANT }, { "lfnoise~", NT_LFNOISE } };
    static const std::map<std::string, int> SRCS = {
        { "note", SRC_NOTE }, { "gate", SRC_GATE }, { "vel", SRC_VEL }, { "press", SRC_PRESS }, { "rand", SRC_RAND }, { "k1", SRC_M1 },
        { "k2", SRC_M2 }, { "k3", SRC_M3 }, { "k4", SRC_M4 }, { "lfo1", SRC_LFO1 }, { "lfo2", SRC_LFO2 }, { "env1", SRC_ENV1 }, { "env2", SRC_ENV2 } };
    std::map<std::string, int> dwrite;                 // delwrite~'s name -> its Pd index
    for (size_t i = 0; i < obj.size(); i++) {
        const PdObj& o = obj[i]; float v;
        if (o.name.empty()) continue;                  // a comment
        if (!o.isObj && o.name == "msg" && o.args.size() == 1 && PdNum(o.args[0], v)) { m[i].kind = K_CONST; m[i].value = v; continue; }
        if (!o.isObj) { R.skipped.push_back(o.name); continue; }
        if ((o.name == "r" || o.name == "receive" || o.name == "r~" || o.name == "receive~") && !o.args.empty() && SRCS.count(o.args[0])) {
            m[i].kind = K_SRC; m[i].src = SRCS.at(o.args[0]); continue;
        }
        if (o.name == "inlet~" || o.name == "inlet") { m[i].kind = K_SRC; m[i].src = SRC_NOTE; continue; }
        if (o.name == "sig~" || o.name == "f" || o.name == "float" || PdNum(o.name, v)) {
            m[i].kind = K_CONST; m[i].value = PdNum(o.name, v) ? v : (!o.args.empty() ? (float)atof(o.args[0].c_str()) : 0); continue;
        }
        if (o.name == "mtof" || o.name == "mtof~" ) { m[i].kind = K_ALIAS; m[i].type = NT_PITCH; continue; }   // decided below
        if (o.name == "delwrite~" && !o.args.empty()) { m[i].kind = K_DWRITE; dwrite[o.args[0]] = (int)i; continue; }
        if (NODES.count(o.name)) { m[i].kind = K_NODE; m[i].type = NODES.at(o.name); if (o.name.rfind("delread", 0) == 0 || o.name == "vd~") m[i].del = o.args.empty() ? "" : o.args[0]; continue; }
        R.skipped.push_back(o.name);
    }
    // [mtof] fed by the note is the note (the FM-1's note is in Hz already); any other is a mtof~ node
    auto feeder = [&](int b, int inlet) { for (auto& c : con) if (c.b == b && c.i == inlet) return c.a; return -1; };
    for (size_t i = 0; i < obj.size(); i++) if (m[i].kind == K_ALIAS) {
        int f = feeder((int)i, 0);
        if (f >= 0 && m[f].kind == K_SRC && m[f].src == SRC_NOTE) { m[i].kind = K_SRC; m[i].src = SRC_NOTE; }
        else { m[i].kind = K_NODE; m[i].type = NT_PITCH; }
    }
    // [phasor~] -> [cos~]: one SINE (the phasor becomes it)
    for (size_t i = 0; i < obj.size(); i++) if (m[i].kind == K_NODE && obj[i].name == "cos~") {
        int f = feeder((int)i, 0);
        if (f >= 0 && m[f].kind == K_NODE && obj[f].name == "phasor~") { m[f].type = NT_SINE; m[i].kind = K_ALIAS; m[i].alias = f; }
        // (any other cos~ stays one: the FM-1 has it)
    }
    // the nodes, in Pd's order (a node reading a later one is a loop, one block late, as in Pd)
    patch_t& p = s.p; int n = 0;
    for (auto& nd : p.node) nd = node_t{};
    for (size_t i = 0; i < obj.size(); i++) if (m[i].kind == K_NODE) {
        if (n >= NNODE) { m[i].kind = K_NONE; R.skipped.push_back(obj[i].name + " (past " + std::to_string(NNODE) + " nodes)"); continue; }
        m[i].node = n++;
    }
    auto nodeOf = [&](int i) { while (i >= 0 && m[i].kind == K_ALIAS && m[i].alias >= 0) i = m[i].alias; return i >= 0 && m[i].kind == K_NODE ? m[i].node : -1; };
    for (size_t i = 0; i < obj.size(); i++) if (m[i].kind == K_NODE) {
        node_t& nd = p.node[m[i].node]; nd.type = (uint8_t)m[i].type;
        const uint8_t* kind = NODE_KIND[nd.type];
        const auto& a = obj[i].args; float v;
        // the numbers after the name: the knobs of the inlets that take numbers, as Pd's creation arguments
        switch (nd.type) {
        case NT_SINE: case NT_SAW: case NT_PULSE: case NT_PHASOR: case NT_DUST: case NT_WTBL: case NT_PLUCK:
            nd.val[0] = PdKnob(IK_HZ, a.size() && PdNum(a[0], v) ? v : 220); if (nd.type == NT_PULSE) nd.val[1] = 64; break;
        case NT_NOISE: nd.val[0] = obj[i].name == "pink~" ? 40 : 100; break;
        case NT_ADD: case NT_MUL: {
            float x = a.size() && PdNum(a[0], v) ? v : (nd.type == NT_MUL ? 1.0f : 0.0f);
            if (obj[i].name == "-~") x = -x;
            if (obj[i].name == "/~") x = x != 0 ? 1 / x : 1;
            nd.val[0] = 64; nd.val[1] = PdKnob(IK_LIN, std::max(-1.0f, std::min(1.0f, x))); break; }
        case NT_MIX: nd.val[0] = nd.val[1] = 64; nd.val[2] = 64; break;
        case NT_TANH: nd.val[0] = 64; nd.val[1] = 40; break;
        case NT_FOLD: case NT_WRAP: nd.val[0] = 64; nd.val[1] = 60; nd.val[2] = 64; break;
        case NT_CRUSH: nd.val[0] = 64; nd.val[1] = 60; nd.val[2] = PdKnob(IK_HZ, 8000); break;
        case NT_RECT: nd.val[0] = 64; break;
        case NT_LOP: case NT_HIP: nd.val[0] = 64; nd.val[1] = PdKnob(IK_HZ, a.size() && PdNum(a[0], v) ? v : 1000); break;
        case NT_BP: nd.val[0] = 64; nd.val[1] = PdKnob(IK_HZ, a.size() && PdNum(a[0], v) ? v : 1000);
            nd.val[2] = PdKnob(IK_UNI, a.size() > 1 && PdNum(a[1], v) ? std::min(1.0f, log2f(1 + v) / 7) : 0.4f); break;
        case NT_VCF: nd.val[0] = 64; nd.val[1] = PdKnob(IK_HZ, 1000);
            nd.val[2] = PdKnob(IK_UNI, a.size() && PdNum(a[0], v) ? std::min(1.0f, log2f(1 + v) / 7) : 0.4f); break;
        case NT_ENV: nd.val[0] = PdKnob(IK_MS, 0.005f); nd.val[1] = PdKnob(IK_MS, 0.3f); nd.val[2] = 80; nd.src[0] = nd.src[1] = 0; break;
        case NT_DECAY: nd.val[0] = 64; nd.val[1] = PdKnob(IK_MS, a.size() && PdNum(a[0], v) ? v / 1000 : 0.2f); break;
        case NT_SLEW: nd.val[0] = 64; nd.val[1] = nd.val[2] = PdKnob(IK_MS, 0.02f); break;
        case NT_PITCH: nd.val[0] = 64; nd.val[1] = PdKnob(IK_HZ, 440); nd.val[2] = 40; break;
        case NT_OUT: nd.val[0] = nd.val[1] = 64; nd.val[2] = 100; break;
        case NT_DELAY: nd.val[0] = 64; nd.val[1] = PdKnob(IK_MS, a.size() > 1 && PdNum(a[1], v) ? v / 1000 : 0.25f); nd.val[2] = 64; break;
        case NT_VD: nd.val[0] = 64; nd.val[1] = PdKnob(IK_MS, 0.01f); nd.val[2] = 64; break;
        case NT_SUB: case NT_DIV: case NT_MIN: case NT_MAX: case NT_MOSES:
            nd.val[0] = 64; nd.val[1] = PdKnob(IK_LIN, std::max(-1.0f, std::min(1.0f, a.size() && PdNum(a[0], v) ? v : (nd.type == NT_DIV ? 1.0f : 0.0f)))); break;
        case NT_CLIP: nd.val[0] = 64; nd.val[1] = PdKnob(IK_LIN, a.size() && PdNum(a[0], v) ? std::max(-1.0f, v) : -1);
            nd.val[2] = PdKnob(IK_LIN, a.size() > 1 && PdNum(a[1], v) ? std::min(1.0f, v) : 1); break;
        case NT_RPOLE: case NT_RZERO: nd.val[0] = 64; nd.val[1] = PdKnob(IK_LIN, a.size() && PdNum(a[0], v) ? v : 0.9f); break;
        case NT_BIQUAD: case NT_BOB: case NT_SLOP: case NT_CPOLE: case NT_ALLPASS:
            nd.val[0] = 64; nd.val[1] = PdKnob(IK_HZ, a.size() && PdNum(a[0], v) && v > 1 ? v : 1000); nd.val[2] = 64; break;
        case NT_LINE: nd.val[0] = 64; nd.val[1] = PdKnob(IK_MS, 0.05f); break;
        case NT_VLINE: nd.val[0] = 64; nd.val[1] = PdKnob(IK_MS, 0.05f); nd.val[2] = 64; break;
        case NT_THRESH: nd.val[0] = 64; nd.val[1] = PdKnob(IK_LIN, a.size() && PdNum(a[0], v) ? std::min(1.0f, v) : 0.5f); nd.val[2] = 20; break;
        case NT_ENVF: nd.val[0] = 64; nd.val[1] = PdKnob(IK_MS, 0.02f); break;
        case NT_METRO: nd.val[0] = PdKnob(IK_HZ, 1000.0f / std::max(1.0f, a.size() && PdNum(a[0], v) ? v : 250)); nd.val[1] = 30; break;
        case NT_TDEL: nd.val[0] = 64; nd.val[1] = PdKnob(IK_MS, (a.size() && PdNum(a[0], v) ? v : 100) / 1000); break;
        default: for (int k = 0; k < 3; k++) nd.val[k] = kind[k] ? 64 : 0;
        }
    }
    // the cables: into a node's inlet (Pd's inlets as the node's), or a number into it (its knob)
    auto wire = [&](int from, int fromOutlet, int to, int inlet) {
        int tn = nodeOf(to);
        if (tn < 0) return;
        node_t& nd = p.node[tn];
        int k = inlet;
        if ((nd.type == NT_DELAY || nd.type == NT_VD) && obj[to].name != "delwrite~") k = 1;   // delread~'s inlet is its time
        if (nd.type == NT_OUT && obj[to].name == "dac~") k = inlet ? 1 : 0;
        if (k > 2 || !NODE_KIND[nd.type][k]) return;
        int fk = from >= 0 ? m[from].kind : K_NONE;
        if (fk == K_CONST) {                           // a number ([sig~ 3], [440(, [f 2]): the knob
            float x = m[from].value;
            if ((nd.type == NT_DELAY || nd.type == NT_VD || nd.type == NT_TDEL || nd.type == NT_LINE) && k == 1) x /= 1000;   // Pd's times are in ms
            nd.src[k] = 0; nd.val[k] = PdKnob(NODE_KIND[nd.type][k], x); return;
        }
        int src = fk == K_SRC ? m[from].src : (nodeOf(from) >= 0 ? SRC_NODE0 + nodeOf(from) : 0);
        if (!src) return;
        if (src == SRC_NODE0 + tn && nd.type != NT_DELAY && nd.type != NT_VD) return;   // into itself: only a delay may
        nd.src[k] = (uint8_t)src; nd.val[k] = PdWired(NODE_KIND[nd.type][k]); R.wires++;
        (void)fromOutlet;
    };
    for (auto& c : con) {
        if (c.a < 0 || c.b < 0 || c.a >= (int)obj.size() || c.b >= (int)obj.size()) continue;
        if (m[c.b].kind == K_DWRITE) {                 // into a delwrite~: into every delread~ of its name
            for (size_t i = 0; i < obj.size(); i++)
                if (m[i].kind == K_NODE && (m[i].type == NT_DELAY || m[i].type == NT_VD) && m[i].del == obj[c.b].args[0]) {
                    node_t& nd = p.node[m[i].node]; int src = m[c.a].kind == K_SRC ? m[c.a].src : nodeOf(c.a) >= 0 ? SRC_NODE0 + nodeOf(c.a) : 0;
                    if (src) { nd.src[0] = (uint8_t)src; nd.val[0] = 64; R.wires++; }
                }
            continue;
        }
        wire(c.a, c.o, c.b, c.i);
    }
    R.nodes = n;
    if (!n) R.error = "nothing in it the FM-1 has (it takes the ~ objects: osc~, *~, lop~, ...)";
    return R;
}

// the patch in track t: OSC A is the PATCH, the rest of the chain left open; the bends rolled anew
inline void PdToTrack(int t, const Bytes& b, const std::string& file) {
    std::string text(b.begin(), b.end());
    sound_t s = A.tr[t].s;
    PdResult r = PdImport(text, s);
    if (!r.error.empty()) { Say(file + ": " + r.error, true); return; }
    PushUndo(t, A.tr[t].s);
    s.p.slot[SL_OSCA].type = OA_PATCH;
    s.p.slot[SL_OSCB].type = OB_OFF;
    s.p.slot[SL_SHAPE].type = SH_OFF;
    s.p.slot[SL_FILT].type = FI_OFF;
    s.p.slot[SL_FX].type = FX_OFF;
    for (auto& md : s.p.mod) md = mod_t{};
    std::string nm = fs::path(file).stem().string();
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
