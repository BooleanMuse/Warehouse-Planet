// SPDX-License-Identifier: MPL-2.0
// Warehouser Companion: PATCH, the sound's circuit as Pure Data draws it, with real cables. Drag a box to move it,
// drag from its outlet (or from an "r note" on the left) to an inlet to wire it, tap a cable to cut it. The panel on
// the right edits the node picked, the chain after the circuit, the modulations, the knobs' bend points and the
// life (PLAY's pattern). Part of main.cpp's build.
#pragma once
#include "page_tracks.h"

static const Rectangle CANVAS = { 10, 112, 820, 486 };
inline void ScToTrack(int t, const std::string& text, const std::string& label);   // sc_import.h
inline int g_sel = -1;                     // the node picked
inline int g_tab = 0;
inline int g_drag = 0, g_dragSrc = 0, g_dragNode = -1; inline Vector2 g_dragOff;

// ------------------------------------------------------------- the values ---
inline std::string Hz(float hz) { return hz >= 1000 ? F("%.1fk", hz / 1000) : hz >= 10 ? F("%.0f Hz", hz) : F("%.2f Hz", hz); }
inline std::string InletTxt(int kind, bool con, int v) {
    switch (kind) {
    case IK_HZ: return con ? F("x%.2f", powf(2, (v - 64) * 8.0f / 127)) : Hz(powf(2, v * 15.29f / 127) / 2);
    case IK_PER: return con ? F("x%.2f", powf(2, (v - 64) * 8.0f / 127)) : F("%.1f ms", powf(2, v * 13.0f / 127) / 2);
    case IK_MS: return F("%.1f ms", powf(2, v * 13.0f / 127) / 2);
    case IK_LIN: return F("%+.2f", (v - 64) / 64.0f);
    case IK_UNI: return F("%d%%", v * 100 / 127);
    case IK_IN: return F("x%.2f", v / 64.0f);
    default: return std::to_string(v);
    }
}
inline std::string SrcTxt(const patch_t& p, int s) {
    if (!s) return "-";
    if (s < SRC_NODE0 + NNODE) return F("N%d %s", s - SRC_NODE0 + 1, PD_OBJ[p.node[s - SRC_NODE0].type % NNT]);
    if (s < NSRC) return PD_SRC[s - SRC_NOTE];
    return "?";
}
inline std::string BendTxt(const patch_t& p, int tgt) {
    if (tgt == 0xFF) return "-";
    if (tgt == BT_ENV2D) return "ENV2 DECAY";
    if (tgt < BT_SLOT0) { int j = tgt / 3, k = tgt % 3; const char* in = NODE_IN[p.node[j].type % NNT][k]; return F("N%d %s %s", j + 1, NODE_NAME[p.node[j].type % NNT], in ? in : "?"); }
    if (tgt < BT_N) { int s = (tgt - BT_SLOT0) / 4, k = (tgt - BT_SLOT0) % 4; const char* kn = SLOT_T[s][p.slot[s].type % SLOT_NT[s]].k[k].name; return F("%s %s", SLOT_NAME[s], kn ? kn : "-"); }
    return "?";
}

// ------------------------------------------------------------- the layout ---
inline float BoxW(const node_t& n) { return std::max(76.0f, TextW(PD_OBJ[n.type % NNT], 20) + 22); }
inline Rectangle Box(int t, int j) { const node_t& n = A.tr[t].s.p.node[j]; return { A.tr[t].pos[j].x, A.tr[t].pos[j].y, BoxW(n), 30 }; }
inline Rectangle Inlet(Rectangle b, int k) { float x = k == 0 ? b.x : k == 1 ? b.x + b.width / 2 - 8 : b.x + b.width - 16; return { x, b.y - 2, 16, 7 }; }
inline Rectangle Outlet(Rectangle b) { return { b.x, b.y + b.height - 5, 16, 7 }; }
inline Rectangle Chip(int i) { return { CANVAS.x + 6, CANVAS.y + 8 + i * 36.0f, 82, 26 }; }
inline void Layout(int t) {                 // rows by depth (a node under what it hears), left to right in order
    patch_t& p = A.tr[t].s.p; int depth[NNODE] = {}, row[16] = {};
    for (int j = 0; j < NNODE; j++) {
        if (!p.node[j].type) continue;
        int d = 0;
        for (int k = 0; k < 3; k++) { int s = p.node[j].src[k]; if (s >= SRC_NODE0 && s < SRC_NODE0 + NNODE && s - SRC_NODE0 < j) d = std::max(d, depth[s - SRC_NODE0] + 1); }
        depth[j] = std::min(d, 9);
    }
    for (int j = 0; j < NNODE; j++) {
        if (!p.node[j].type) { A.tr[t].pos[j] = { CANVAS.x + 120, CANVAS.y + CANVAS.height - 40 }; continue; }
        int d = depth[j], r = row[d]++;
        A.tr[t].pos[j] = { CANVAS.x + 110 + (r % 5) * 140.0f + (d & 1) * 50, CANVAS.y + 22 + d * 48.0f + (r / 5) * 24.0f };
    }
    A.tr[t].laid = true;
}
inline float SegDist(Vector2 p, Vector2 a, Vector2 b) {
    Vector2 ab = { b.x - a.x, b.y - a.y }; float l = ab.x * ab.x + ab.y * ab.y;
    float u = l > 0 ? std::max(0.0f, std::min(1.0f, ((p.x - a.x) * ab.x + (p.y - a.y) * ab.y) / l)) : 0;
    float dx = a.x + ab.x * u - p.x, dy = a.y + ab.y * u - p.y; return sqrtf(dx * dx + dy * dy);
}
inline Vector2 SrcPoint(int t, int s) {
    if (s >= SRC_NODE0 && s < SRC_NODE0 + NNODE) { Rectangle b = Box(t, s - SRC_NODE0); return { b.x + 8, b.y + b.height }; }
    Rectangle c = Chip(s - SRC_NOTE); return { c.x + c.width, c.y + c.height / 2 };
}
inline void Wire(int t, int j, int k, int s) {
    node_t& n = A.tr[t].s.p.node[j];
    if (!NODE_KIND[n.type % NNT][k] || s == SRC_NODE0 + j) return;
    PushUndo(t, A.tr[t].s);
    n.src[k] = (uint8_t)s; n.val[k] = 64;
    Apply(t);
    Say(F("%s -> N%d %s", SrcTxt(A.tr[t].s.p, s).c_str(), j + 1, NODE_IN[n.type % NNT][k] ? NODE_IN[n.type % NNT][k] : ""));
}
inline void DeleteNode(int t, int j) {
    patch_t& p = A.tr[t].s.p;
    PushUndo(t, A.tr[t].s);
    p.node[j] = node_t{};
    for (auto& n : p.node) for (int k = 0; k < 3; k++) if (n.src[k] == SRC_NODE0 + j) n.src[k] = 0;
    g_sel = -1; Apply(t);
}
inline void AddNode(int t) {
    patch_t& p = A.tr[t].s.p;
    if (!A.tr[t].laid) Layout(t);
    for (int j = 0; j < NNODE; j++)
        if (!p.node[j].type) {
            PushUndo(t, A.tr[t].s);
            p.node[j] = node_t{ NT_SINE, { SRC_NOTE, 0, 0 }, { 64, 0, 0 }, 0 };
            A.tr[t].pos[j] = { CANVAS.x + 360, CANVAS.y + CANVAS.height / 2 };
            g_sel = j; g_tab = 0; Apply(t);
            Say(F("N%d added: an osc~ on the note. Wire it into outlet~ to hear it.", j + 1));
            return;
        }
    Say("the circuit is full (16 nodes)", true);
}

// ------------------------------------------------------------- the canvas ---
inline void Canvas(int t) {
    Track& T = A.tr[t]; patch_t& p = T.s.p;
    if (!T.laid) Layout(t);
    BeginScissorMode((int)CANVAS.x, (int)CANVAS.y, (int)CANVAS.width, (int)CANVAS.height);
    DrawRectangleRec(CANVAS, C_PAPER);
    float lvl[NNODE] = {};
    for (int j = 0; j < NNODE; j++) if (p.node[j].type) { float b[32]; uint32_t n = core_probe(t, j, b, 32); float s = 0; for (uint32_t i = 0; i < n; i++) s += b[i] * b[i]; lvl[j] = n ? sqrtf(s / n) : 0; }
    // the sources on the left
    for (int i = 0; i < NSRC - SRC_NOTE; i++) {
        Rectangle c = Chip(i);
        DrawRectangleLinesEx(c, 1, C_INK);
        Text(PD_SRC[i], c.x + 5, c.y + 8, 10, C_INK);
        if (In(c) && pressed) { g_drag = 1; g_dragSrc = SRC_NOTE + i; active = Id(c, 5); }
    }
    // the cables
    int cut = -1, cutK = 0;
    static Vector2 pressAt; if (pressed) pressAt = m;           // (a cut is a tap on the cable: down and up on it)
    for (int j = 0; j < NNODE; j++) {
        const node_t& n = p.node[j]; if (!n.type) continue;
        Rectangle b = Box(t, j);
        for (int k = 0; k < 3; k++) {
            int s = n.src[k]; if (!s || s >= NSRC || !NODE_KIND[n.type % NNT][k]) continue;
            if (s < SRC_NODE0 + NNODE && !p.node[s - SRC_NODE0].type) continue;
            Vector2 a = SrcPoint(t, s); Rectangle in = Inlet(b, k); Vector2 z = { in.x + 8, in.y };
            bool back = s < SRC_NODE0 + NNODE && s - SRC_NODE0 >= j;                // a loop: one block late
            float g = s < SRC_NODE0 + NNODE ? std::min(1.0f, lvl[s - SRC_NODE0] * 3) : 0.3f;
            Color c = back ? Color{ 200, 40, 90, 255 } : Color{ (unsigned char)(20 + 200 * g), (unsigned char)(18 + 60 * g), 22, 255 };
            DrawLineEx(a, z, s < SRC_NODE0 + NNODE ? 2.5f : 1.5f, c);
            if (released && active == 0 && g_drag == 0 && SegDist(m, a, z) < 5 && SegDist(pressAt, a, z) < 5 && In(CANVAS)) { cut = j; cutK = k; }
        }
    }
    // the boxes
    for (int j = 0; j < NNODE; j++) {
        const node_t& n = p.node[j]; if (!n.type) continue;
        Rectangle b = Box(t, j);
        DrawRectangleRec(b, j == g_sel ? Color{ 255, 250, 200, 255 } : C_PAPER);
        DrawRectangleLinesEx(b, j == g_sel ? 3 : 1.5f, C_INK);
        std::string lab = PD_OBJ[n.type % NNT];
        if (node_smp(n.type)) lab += std::string(" ") + core_sample_name(n.rsv);
        Text(lab.c_str(), b.x + 6, b.y + 6, 20, C_INK);
        Text(F("N%d", j + 1).c_str(), b.x + b.width - 22, b.y + b.height + 1, 10, C_MUTE);
        for (int k = 0; k < 3; k++) if (NODE_KIND[n.type % NNT][k]) DrawRectangleRec(Inlet(b, k), C_INK);
        DrawRectangleRec(Outlet(b), C_INK);
        if (node_locked(&p, j)) {                          // held: the dice and mutations leave it (a padlock)
            Color lk = { 220, 130, 0, 255 };
            DrawRectangle((int)(b.x + b.width - 12), (int)(b.y - 7), 10, 8, lk);
            DrawRectangleLines((int)(b.x + b.width - 10), (int)(b.y - 12), 6, 6, lk);
        }
        float g = std::min(1.0f, lvl[j] * 3); DrawRectangle((int)(b.x + 20), (int)(b.y + b.height - 3), (int)((b.width - 26) * g), 2, ROLE_COL[0]);
    }
    // the hand: wire, move, pick
    if (pressed && In(CANVAS) && g_drag == 0)
        for (int j = NNODE - 1; j >= 0; j--) {
            if (!p.node[j].type) continue;
            Rectangle b = Box(t, j), o = Outlet(b);
            Rectangle og = { o.x - 4, o.y - 4, o.width + 8, o.height + 8 };
            if (In(og)) { g_drag = 1; g_dragSrc = SRC_NODE0 + j; active = Id(b, 6); break; }
            if (In(b)) { g_drag = 2; g_dragNode = j; g_dragOff = { m.x - b.x, m.y - b.y }; g_sel = j; g_tab = 0; active = Id(b, 6); break; }
        }
    if (g_drag == 2 && down && g_dragNode >= 0) T.pos[g_dragNode] = { std::max(CANVAS.x + 96, std::min(CANVAS.x + CANVAS.width - 80, m.x - g_dragOff.x)), std::max(CANVAS.y + 4, std::min(CANVAS.y + CANVAS.height - 34, m.y - g_dragOff.y)) };
    if (g_drag == 1) {
        DrawLineEx(SrcPoint(t, g_dragSrc), m, 2, C_RED);
        if (released) {
            for (int j = 0; j < NNODE; j++) {
                if (!p.node[j].type) continue;
                Rectangle b = Box(t, j);
                for (int k = 0; k < 3; k++) { Rectangle in = Inlet(b, k); Rectangle ig = { in.x - 6, in.y - 10, in.width + 12, in.height + 16 }; if (In(ig) && NODE_KIND[p.node[j].type % NNT][k]) Wire(t, j, k, g_dragSrc); }
            }
        }
    }
    if (!down) g_drag = 0;
    if (cut >= 0) {
        PushUndo(t, T.s); p.node[cut].src[cutK] = 0; Apply(t);
        Say(F("cable into N%d cut (UNDO brings it back)", cut + 1));
    }
    EndScissorMode();
    DrawRectangleLinesEx(CANVAS, 2, C_FAINT);
}

// ------------------------------------------------------------- the panel ---
inline void TabNode(int t, Rectangle r) {
    patch_t& p = A.tr[t].s.p;
    if (g_sel < 0 || !p.node[g_sel].type) { Text("Tap a box to edit it.", r.x, r.y, 20, C_MUTE); Text("+ NODE adds one. Wire boxes from their outlet (the", r.x, r.y + 30, 10, C_MUTE); Text("black tab under a box) to an inlet (the tabs on top).", r.x, r.y + 44, 10, C_MUTE); return; }
    node_t& n = p.node[g_sel];
    Text(F("N%d  %s  (%s)", g_sel + 1, PD_OBJ[n.type % NNT], NODE_NAME[n.type % NNT]).c_str(), r.x, r.y, 20, ROLE_COL[0]);
    float y = r.y + 30;
    for (int i = 1; i < NNT; i++) {                       // the type: every object (Pd vanilla's own in the last rows)
        Rectangle b = { r.x + ((i - 1) % 8) * 53.0f, y + ((i - 1) / 8) * 20.0f, 51, 18 };
        if (Button(b, NODE_NAME[i], i == NT_OUT ? ROLE_COL[2] : i >= NT_SUB ? ROLE_COL[1] : i >= NT_SAMP ? ROLE_COL[3] : C_TXT, n.type == i, 10)) {
            PushUndo(t, A.tr[t].s); n.type = (uint8_t)i;
            if (node_smp(i) && !core_sample_name(n.rsv)[0]) n.rsv = 0;
            if (node_kinds(i)) n.rsv = (uint8_t)(n.rsv % node_kinds(i));
            Apply(t);
        }
    }
    y += ((NNT - 2) / 8 + 1) * 20.0f + 8;
    {                                                    // held: the FM-1's dice and mutations leave the box as it is
        bool held = node_locked(&p, g_sel);
        if (Button({ r.x, y, 200, 26 }, held ? "HELD (FREE IT)" : "HOLD THIS BOX", held ? ROLE_COL[2] : C_TXT, held, 10)) {
            p.lock[g_sel >> 3] ^= (uint8_t)(1u << (g_sel & 7)); Apply(t);
        }
        if (node_kinds(n.type)) {
            static const char* BQ[NBIQ] = { "LOW PASS", "HIGH PASS", "BAND PASS", "NOTCH", "PEAK", "ALL PASS" };
            static const char* FX[NFEXPR] = { "1 TWO POLES", "2 SINE LOOP", "3 HOT LOOP", "4 TIMES LOOP", "5 SMOOTH", "6 PEAK", "7 FOLD", "8 SQUARE MAP" };
            int at = n.rsv % node_kinds(n.type);
            if (Cycle({ r.x + 210, y, 210, 26 }, n.type == NT_BIQUAD ? "KIND" : "FORMULA", at, node_kinds(n.type), n.type == NT_BIQUAD ? BQ : FX, ROLE_COL[1])) {
                PushUndo(t, A.tr[t].s); n.rsv = (uint8_t)at; Apply(t);
            }
        }
        y += 32;
    }
    static std::vector<std::string> names; static std::vector<const char*> ptrs; static std::vector<int> codes;
    names.clear(); codes.clear(); names.push_back("-"); codes.push_back(0);
    for (int j = 0; j < NNODE; j++) if (p.node[j].type && j != g_sel) { names.push_back(SrcTxt(p, SRC_NODE0 + j)); codes.push_back(SRC_NODE0 + j); }
    for (int s = SRC_NOTE; s < NSRC; s++) { names.push_back(PD_SRC[s - SRC_NOTE]); codes.push_back(s); }
    ptrs.clear(); for (auto& s : names) ptrs.push_back(s.c_str());
    for (int k = 0; k < 3; k++) {
        int kind = NODE_KIND[n.type % NNT][k]; if (!kind) continue;
        const char* nm = NODE_IN[n.type % NNT][k];
        int at = 0; for (int i = 0; i < (int)codes.size(); i++) if (codes[i] == n.src[k]) at = i;
        if (Cycle({ r.x, y, 420, 28 }, nm ? nm : "IN", at, (int)codes.size(), ptrs.data(), ROLE_COL[3])) { PushUndo(t, A.tr[t].s); n.src[k] = (uint8_t)codes[at]; Apply(t); }
        int v = n.val[k];
        if (Slider({ r.x, y + 32, 420, 28 }, n.src[k] ? "SCALE" : "VALUE", v, 0, 127, C_TXT, InletTxt(kind, n.src[k] != 0, v).c_str())) { n.val[k] = (uint8_t)v; Apply(t); }
        y += 68;
    }
    if (node_smp(n.type)) {
        static std::vector<std::string> sn; static std::vector<const char*> sp; static std::vector<int> si;
        sn.clear(); sp.clear(); si.clear();
        for (int i = 0; i < core_sample_n(); i++) if (core_sample_name(i)[0]) { sn.push_back(core_sample_name(i)); si.push_back(i); }
        for (auto& s : sn) sp.push_back(s.c_str());
        int at = 0; for (int i = 0; i < (int)si.size(); i++) if (si[i] == n.rsv) at = i;
        if (!si.empty() && Cycle({ r.x, y, 420, 28 }, "SAMPLE", at, (int)si.size(), sp.data(), ROLE_COL[3])) { n.rsv = (uint8_t)si[at]; Apply(t); }
        y += 34;
    }
    if (Button({ r.x, y + 4, 200, 34 }, "DELETE NODE", C_RED)) DeleteNode(t, g_sel);
}
inline void TabChain(int t, Rectangle r) {
    patch_t& p = A.tr[t].s.p; float y = r.y;
    Text("OSC A is the circuit (the canvas). After it:", r.x, y, 10, C_MUTE); y += 16;
    for (int s = SL_OSCB; s < NSLOT; s++) {
        int ty = p.slot[s].type % SLOT_NT[s];
        static const char* nm[12]; for (int i = 0; i < SLOT_NT[s]; i++) nm[i] = SLOT_T[s][i].name;
        if (Cycle({ r.x, y, 420, 26 }, SLOT_NAME[s], ty, SLOT_NT[s], nm, ROLE_COL[2])) { PushUndo(t, A.tr[t].s); p.slot[s].type = (uint8_t)ty; Apply(t); }
        y += 28;
        for (int k = 0; k < NKNOB; k++) {
            const char* kn = SLOT_T[s][ty].k[k].name; if (!kn) continue;
            int v = p.slot[s].k[k];
            if (Slider({ r.x + (k & 1) * 212.0f, y + (k / 2) * 26.0f, 208, 24 }, kn, v, 0, 127)) { p.slot[s].k[k] = (uint8_t)v; Apply(t); }
        }
        y += 56;
    }
    int v[4] = { p.env2.a, p.env2.d, p.env2.s, p.env2.r };
    Text("ENV2 (the filter's)", r.x, y, 10, C_MUTE); y += 14;
    for (int k = 0; k < 4; k++) if (Slider({ r.x + (k & 1) * 212.0f, y + (k / 2) * 26.0f, 208, 24 }, ENV_K[k].name, v[k], 0, 127)) { p.env2.a = (uint8_t)v[0]; p.env2.d = (uint8_t)v[1]; p.env2.s = (uint8_t)v[2]; p.env2.r = (uint8_t)v[3]; Apply(t); }
    y += 56;
    int lv = p.level, pn = p.pan, mo = p.mono, gl = p.glide;
    if (Slider({ r.x, y, 208, 24 }, "LEVEL", lv, 0, 127) | Slider({ r.x + 212, y, 208, 24 }, "MONO", mo, 0, 127) |
        Slider({ r.x, y + 26, 208, 24 }, "GLIDE", gl, 0, 127)) { p.level = (uint8_t)lv; p.mono = (uint8_t)mo; p.glide = (uint8_t)gl; Apply(t); }
    (void)pn;
}
inline void TabMod(int t, Rectangle r) {
    patch_t& p = A.tr[t].s.p; float y = r.y;
    for (int l = 0; l < 2; l++) {
        int sh = p.lfo[l].shape % NLS, ra = p.lfo[l].rate, fa = p.lfo[l].fade; bool rt = p.lfo[l].retrig > 63;
        Text(l ? "LFO2" : "LFO1", r.x, y + 6, 20, ROLE_COL[3]);
        bool ch = Cycle({ r.x + 70, y, 350, 28 }, "SHAPE", sh, NLS, LFO_SHAPE);
        ch |= Slider({ r.x, y + 32, 170, 26 }, "RATE", ra, 0, 127);
        ch |= Slider({ r.x + 174, y + 32, 160, 26 }, "FADE", fa, 0, 127);
        ch |= Toggle({ r.x + 338, y + 32, 82, 26 }, "RETRIG", rt);
        if (ch) { p.lfo[l].shape = (uint8_t)sh; p.lfo[l].rate = (uint8_t)ra; p.lfo[l].fade = (uint8_t)fa; p.lfo[l].retrig = rt ? 127 : 0; Apply(t); }
        y += 66;
    }
    static std::vector<std::string> dn; static std::vector<const char*> dp;
    dn.clear(); dp.clear(); dn.push_back("OFF"); dn.push_back("PITCH"); dn.push_back("LEVEL"); dn.push_back("PAN");
    for (int s = 0; s < NSLOT; s++) for (int k = 0; k < NKNOB; k++) { const char* kn = SLOT_T[s][p.slot[s].type % SLOT_NT[s]].k[k].name; dn.push_back(std::string(SLOT_SHORT[s]) + " " + (kn ? kn : "-")); }
    for (auto& s : dn) dp.push_back(s.c_str());
    Text("MODULATIONS: from, to, how much", r.x, y, 10, C_MUTE); y += 14;
    for (int i = 0; i < NMOD; i++) {
        mod_t& md = p.mod[i]; int sr = md.src % NMS, de = md.dest % NMD, am = md.amt;
        bool ch = Cycle({ r.x, y, 120, 26 }, "", sr, NMS, SRC_NAME, md.src ? ROLE_COL[1] : C_FAINT);
        ch |= Cycle({ r.x + 124, y, 170, 26 }, "", de, NMD, dp.data(), md.src ? C_TXT : C_FAINT);
        ch |= Slider({ r.x + 298, y, 122, 26 }, "", am, -64, 63, ROLE_COL[1]);
        if (ch) { md.src = (uint8_t)sr; md.dest = (uint8_t)de; md.amt = (int8_t)am; Apply(t); }
        y += 30;
    }
}
inline void TabKnobs(int t, Rectangle r) {
    sound_t& s = A.tr[t].s; float y = r.y;
    static std::vector<std::string> tn; static std::vector<const char*> tp; static std::vector<int> tc;
    tn.clear(); tp.clear(); tc.clear(); tn.push_back("-"); tc.push_back(0xFF);
    for (int j = 0; j < NNODE; j++) for (int k = 0; k < 3; k++) if (s.p.node[j].type && NODE_KIND[s.p.node[j].type % NNT][k]) { tn.push_back(BendTxt(s.p, j * 3 + k)); tc.push_back(j * 3 + k); }
    for (int b = BT_SLOT0; b < BT_N; b++) { int sl = (b - BT_SLOT0) / 4, k = (b - BT_SLOT0) % 4; if (SLOT_T[sl][s.p.slot[sl].type % SLOT_NT[sl]].k[k].name) { tn.push_back(BendTxt(s.p, b)); tc.push_back(b); } }
    tn.push_back("ENV2 DECAY"); tc.push_back(BT_ENV2D);
    for (auto& x : tn) tp.push_back(x.c_str());
    Text("Each knob moves 2 or 3 hidden points at once (as on the FM-1).", r.x, y, 10, C_MUTE); y += 16;
    for (int k = 0; k < NKNOB; k++) {
        int v = s.knob[k];
        if (Slider({ r.x, y, 330, 30 }, F("K%d", k + 1).c_str(), v, 0, 127, TRACK_COL[k])) { s.knob[k] = (uint8_t)v; Apply(t); }
        if (Button({ r.x + 336, y, 84, 30 }, "REROLL", C_MUTE, false, 10)) { PushUndo(t, s); core_bend_roll(&s, k, Seed()); Apply(t); }
        y += 34;
        for (int i = 0; i < NBEND; i++) {
            bend_t& b = s.bend[k][i]; int at = 0;
            for (int q = 0; q < (int)tc.size(); q++) if (tc[q] == b.tgt) at = q;
            int d = b.depth, cv = b.curve % NBC;
            bool ch = Cycle({ r.x, y, 236, 22 }, "", at, (int)tc.size(), tp.data(), b.tgt == 0xFF ? C_FAINT : C_TXT);
            ch |= Slider({ r.x + 240, y, 110, 22 }, "", d, -127, 127, TRACK_COL[k]);
            ch |= Cycle({ r.x + 354, y, 66, 22 }, "", cv, NBC, CURVE_TXT);
            if (ch) { b.tgt = (uint8_t)tc[at]; b.depth = (int8_t)d; b.curve = (uint8_t)cv; Apply(t); }
            y += 24;
        }
        y += 8;
    }
}
inline void TabLife(int t, Rectangle r) {
    life_t& l = A.tr[t].s.life; float y = r.y;
    int st = l.steps ? l.steps : 16, len = l.len, pr = l.prob, ro = l.root, ra = l.ratchet, dv = 0;
    for (int i = 0; i < 4; i++) if (DIV_VAL[i] == l.div) dv = i;
    bool tonal = l.flags & LF_TONAL, ch = false;
    ch |= Slider({ r.x, y, 208, 28 }, "STEPS", st, 1, 16);
    ch |= Cycle({ r.x + 212, y, 208, 28 }, "STEP", dv, 4, DIV_TXT);
    ch |= Slider({ r.x, y + 32, 208, 28 }, "LENGTH", len, 1, 64);
    ch |= Slider({ r.x + 212, y + 32, 208, 28 }, "SURE", pr, 0, 127);
    ch |= Slider({ r.x, y + 64, 208, 28 }, "ROOT", ro, 24, 96, C_TXT, F("%s%d", KEY_NAME[ro % 12], ro / 12 - 1).c_str());
    ch |= Slider({ r.x + 212, y + 64, 120, 28 }, "STUT", ra, 0, 127);
    ch |= Toggle({ r.x + 336, y + 64, 84, 28 }, "TONAL", tonal);
    if (ch) { l.steps = (uint8_t)st; l.div = DIV_VAL[dv]; l.len = (uint8_t)len; l.prob = (uint8_t)pr; l.root = (uint8_t)ro; l.ratchet = (uint8_t)ra; l.flags = tonal ? LF_TONAL : 0; Apply(t); }
    y += 104;
    static const char* const ROW[4] = { "HIT", "ACC", "SLIDE", "UP" };
    uint16_t* bits[4] = { &l.trig, &l.acc, &l.slide, &l.up };
    float w = 420.0f / 16;
    for (int row = 0; row < 4; row++) {
        Text(ROW[row], r.x, y + row * 30 + 8, 10, C_MUTE);
        for (int i = 0; i < 16; i++) {
            Rectangle c = { r.x + 46 + i * (w - 2.9f), y + row * 30, w - 5, 26 };
            bool on = *bits[row] >> i & 1, dead = i >= st;
            DrawRectangleRec(c, dead ? C_BG : on ? (row ? ROLE_COL[row] : TRACK_COL[t]) : C_PANEL);
            if (A.playing && core_pos(t) == i) DrawRectangleLinesEx(c, 2, C_TXT);
            if (!dead && In(c) && released) { *bits[row] ^= (uint16_t)(1u << i); Apply(t); }
        }
    }
    y += 126;
    Text(tonal ? "NOTE (degrees of the mode): drag up or down" : "NOTE (semitones): drag up or down", r.x, y, 10, C_MUTE); y += 14;
    static int dragI = -1; static float dragY = 0; static int dragV = 0;
    for (int i = 0; i < st; i++) {
        Rectangle c = { r.x + 46 + i * (w - 2.9f), y, w - 5, 120 };
        DrawRectangleRec(c, C_PANEL2);
        int v = l.note[i]; float mid = c.y + 60;
        DrawRectangle((int)c.x, (int)std::min(mid, mid - v * 2.4f), (int)c.width, (int)std::max(2.0f, fabsf(v * 2.4f)), TRACK_COL[t]);
        Text(std::to_string(v).c_str(), c.x + 2, c.y + 122, 10, C_MUTE);
        if (In(c) && pressed) { dragI = i; dragY = m.y; dragV = v; active = Id(c, 9); }
    }
    if (dragI >= 0 && down) { int nv = std::max(-24, std::min(24, dragV + (int)((dragY - m.y) / 6))); if (nv != l.note[dragI]) { l.note[dragI] = (int8_t)nv; Apply(t); } }
    if (!down) dragI = -1;
}

inline void PagePatch() {
    int t = A.cur; Track& T = A.tr[t]; sound_t& s = T.s; Color rc = ROLE_COL[s.role % NROLE];
    for (int k = 0; k < NTRACK; k++) if (Button({ 10 + k * 46.0f, 64, 42, 42 }, std::to_string(k + 1).c_str(), TRACK_COL[k], k == t)) { A.cur = k; g_sel = -1; }
    Creature(s.p.name, 196, 60, 2, core_meter(t));
    TagDraw(s.p.name, 240, 64, 92, 18, 2);
    Text(s.role % NROLE == R_EXPER ? "EXPERIMENTAL: EVERY KEY ITS OWN VARIANT" : ROLE_NAME[s.role % NROLE], 200, 102, 10, rc);
    float bx = 430;
    if (Button({ bx, 64, 70, 42 }, "DICE", rc, false, 10)) { Dice(t, s.role % NROLE); g_sel = -1; }
    if (Button({ bx + 74, 64, 70, 42 }, "MUTATE", rc, false, 10)) Mutate(t, 1);
    if (Button({ bx + 148, 64, 60, 42 }, "UNDO", C_MUTE, false, 10)) Undo(t);
    if (Button({ bx + 212, 64, 60, 42 }, "LEVEL", C_MUTE, false, 10)) { PushUndo(t, s); if (core_level(&s)) Say("silent or exploding: check the outlet~", true); else Say("level set as the dice would"); Apply(t); }
    if (Button({ bx + 276, 64, 60, 42 }, "+ NODE", ROLE_COL[0], false, 10)) AddNode(t);
    if (Button({ bx + 340, 64, 60, 42 }, "TIDY", C_MUTE, false, 10)) Layout(t);
    Canvas(t);
    if (Button({ CANVAS.x + CANVAS.width - 128, CANVAS.y + 6, 122, 30 }, "OPEN .PD/.SCD", ROLE_COL[1], false, 10)) PlatPick(2);
    if (Button({ CANVAS.x + CANVAS.width - 254, CANVAS.y + 6, 122, 30 }, "PASTE SC", ROLE_COL[R_STOCH], false, 10)) {   // SuperCollider code copied
        const char* c = GetClipboardText();
        if (c && *c) ScToTrack(t, c, "SC CODE"); else Say("copy some SuperCollider code first ({ SinOsc.ar(440) } ...)", true);
    }
    Piano({ 10, 604, 820, 86 });
    Rectangle side = { 840, 64, 430, 626 };
    Panel(side);
    static const char* const TABS[5] = { "NODE", "CHAIN", "MOD", "KNOBS", "LIFE" };
    g_tab = Tabs({ side.x + 4, side.y + 4, side.width - 8, 34 }, TABS, 5, g_tab, nullptr, 10);
    Rectangle in = { side.x + 5, side.y + 48, side.width - 10, side.height - 100 };
    switch (g_tab) { case 0: TabNode(t, in); break; case 1: TabChain(t, in); break; case 2: TabMod(t, in); break; case 3: TabKnobs(t, in); break; default: TabLife(t, in); }
    if (Button({ side.x + 5, side.y + side.height - 48, 205, 42 }, A.live ? "LIVE ON" : "SEND TO FM-1", ROLE_COL[2], A.live) && Need()) SendTrack(t);
    if (Button({ side.x + 220, side.y + side.height - 48, 205, 42 }, "GET FROM FM-1", ROLE_COL[3])) GetTrack(t);
}
