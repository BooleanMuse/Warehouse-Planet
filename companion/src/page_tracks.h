// SPDX-License-Identifier: MPL-2.0
// Warehouser Companion: the FM-1 page (connect, files, backup and restore) and the TRACKS page (four sounds, the
// dice, PLAY here), and the piano both play. Part of main.cpp's build.
#pragma once
#include "app.h"

// ---------------------------------------------------------------- piano ---
// two octaves under the page; the computer's keys too (Z S X D C V G B H N J M, Q 2 W 3 E R 5 T 6 Y 7 U)
inline void NoteOn(int n) { if (A.held[A.cur] >= 0) core_note(A.cur, A.held[A.cur], 0); A.held[A.cur] = n; core_note(A.cur, n, 100); }
inline void NoteOff() { if (A.held[A.cur] >= 0) core_note(A.cur, A.held[A.cur], 0); A.held[A.cur] = -1; }
inline void Piano(Rectangle r) {
    static const int WK[7] = { 0, 2, 4, 5, 7, 9, 11 }, BK[5] = { 1, 3, 6, 8, 10 }, BX[5] = { 0, 1, 3, 4, 5 };
    float ww = (r.width - 90) / 14.0f;
    int over = -1;
    for (int pass = 0; pass < 2; pass++)
        for (int o = 0; o < 2; o++) {
            for (int i = 0; i < (pass ? 5 : 7); i++) {
                int n = 12 * (A.pianoOct + o) + (pass ? BK[i] : WK[i]);
                Rectangle k = pass ? Rectangle{ r.x + 90 + (o * 7 + BX[i] + 0.65f) * ww, r.y, ww * 0.7f, r.height * 0.6f }
                                   : Rectangle{ r.x + 90 + (o * 7 + i) * ww, r.y, ww - 2, r.height };
                bool on = A.held[A.cur] == n;
                DrawRectangleRec(k, on ? TRACK_COL[A.cur] : pass ? C_INK : C_PAPER);
                if (!pass) DrawRectangleLinesEx(k, 1, C_FAINT);
                if (In(k)) over = n;                              // (the black keys, drawn last, win)
            }
        }
    if (Button({ r.x, r.y, 40, r.height }, "-", C_MUTE)) A.pianoOct = std::max(1, A.pianoOct - 1);
    if (Button({ r.x + 44, r.y, 40, r.height }, "+", C_MUTE)) A.pianoOct = std::min(7, A.pianoOct + 1);
    Text(F("C%d", A.pianoOct).c_str(), r.x + 94, r.y + r.height - 14, 10, C_FAINT);
    static bool fingerOn = false;
    if (pressed && over >= 0) { NoteOn(over); fingerOn = true; active = Id(r, 99); }
    else if (fingerOn && down && over >= 0 && over != A.held[A.cur]) NoteOn(over);
    if (fingerOn && !down) { NoteOff(); fingerOn = false; }
    static const int KEYS[24] = { KEY_Z, KEY_S, KEY_X, KEY_D, KEY_C, KEY_V, KEY_G, KEY_B, KEY_H, KEY_N, KEY_J, KEY_M,
                                  KEY_Q, KEY_TWO, KEY_W, KEY_THREE, KEY_E, KEY_R, KEY_FIVE, KEY_T, KEY_SIX, KEY_Y, KEY_SEVEN, KEY_U };
    for (int i = 0; i < 24; i++) {
        int n = 12 * A.pianoOct + i;
        if (IsKeyPressed(KEYS[i])) NoteOn(n);
        if (IsKeyReleased(KEYS[i]) && A.held[A.cur] == n) NoteOff();
    }
}

// ---------------------------------------------------------------- the FM-1 ---
inline void PageDevice() {
    Panel({ 20, 70, 600, 300 }, "CONNECT");
    float y = 110;
    Text(A.connected ? F("CONNECTED: %s", A.link->Name().c_str()).c_str() : "NOT CONNECTED", 36, y, 20, A.connected ? ROLE_COL[0] : C_RED);
    y += 36;
    if (!A.connected) {
        if (Button({ 36, y, 270, 44 }, "CONNECT THE FM-1", ROLE_COL[0])) Connect(false);
#ifdef _WIN32
        if (Button({ 320, y, 280, 44 }, "THE SIMULATOR", ROLE_COL[3])) Connect(true);
#endif
    } else if (Button({ 36, y, 270, 44 }, "DISCONNECT", C_MUTE)) Disconnect();
    y += 60;
    Text("Plug the FM-1 in with USB, with the Warehouser firmware on it.", 36, y, 10, C_MUTE);
    Text("Its MIDI ports are called WAREHOUSE PLANET. Close other programs that hold them.", 36, y + 14, 10, C_MUTE);
    if (A.connected) {
        y += 40;
        Text(F("%s %s   (%s)", A.info.name.c_str(), A.info.appVersion.c_str(), A.info.identity.c_str()).c_str(), 36, y, 20, C_TXT);
        Text(F("companion protocol %d, %d files, tags: %s", A.info.version, (int)A.files.size(), A.info.extras.c_str()).c_str(), 36, y + 26, 10, C_MUTE);
    }
    Panel({ 20, 384, 600, 300 }, "BACKUP");
    Text("Every file of the FM-1 (sounds, banks, songs, samples, mascots, recipes)", 36, 420, 10, C_MUTE);
    Text(("into " + DataPath("backups") + "/<date>").c_str(), 36, 434, 10, C_MUTE);
    if (Button({ 36, 456, 270, 44 }, "BACK UP ALL", ROLE_COL[2]) && Need()) {
        std::string dir = DataPath("backups/" + Stamp());
        auto n = std::make_shared<int>(0);
        for (auto& f : A.files)
            if ((f.flags & 1) && f.size) {
                std::string nm = f.name;
                GetFile(nm, [dir, nm, n](const Bytes& b) { SaveBytes(dir + "/" + nm, b); (*n)++; Say(F("backed up %d files into %s", *n, dir.c_str())); }, true);
            }
    }
    static std::vector<std::string> backups; static int bsel = -1; static double armed = 0;
    if (Button({ 320, 456, 280, 44 }, "LIST BACKUPS", C_MUTE)) {
        backups.clear(); std::error_code e;
        for (auto& d : fs::directory_iterator(fs::path(DataPath("backups/x")).parent_path(), e)) if (d.is_directory()) backups.push_back(d.path().filename().string());
        std::sort(backups.rbegin(), backups.rend());
    }
    for (int i = 0; i < (int)backups.size() && i < 5; i++)
        if (Button({ 36, 512 + i * 32.0f, 270, 28 }, backups[i].c_str(), C_TXT, bsel == i, 10)) bsel = i;
    if (bsel >= 0 && bsel < (int)backups.size()) {
        bool sure = GetTime() - armed < 4;
        if (Button({ 320, 512, 280, 44 }, sure ? "SURE? TAP AGAIN" : "RESTORE IT", sure ? C_RED : ROLE_COL[1]) && Need()) {
            if (!sure) armed = GetTime();
            else {
                armed = 0; std::error_code e; int n = 0;
                for (auto& f : fs::directory_iterator(fs::path(DataPath("backups/x")).parent_path() / backups[bsel], e)) {
                    Bytes b; std::string nm = f.path().filename().string(); FileInfo* fi = FileOf(nm);
                    if (fi && (fi->flags & 2) && LoadBytes(f.path().string(), b)) { PutFile(nm, b, nullptr, true); n++; }
                }
                A.wk.Add("restore", [](Client&, std::string&) { return true; }, [n](bool, const std::string&) { Say(F("restored %d files", n)); RefreshFiles(); });
            }
        }
    }
    Panel({ 640, 70, 620, 614 }, "FILES ON THE FM-1");
    if (A.connected && Button({ 1130, 76, 120, 30 }, "REFRESH", C_MUTE, false, 10)) RefreshFiles();
    static const char* const KIND[] = { "other", "project", "preset", "sample", "bank", "pattern", "settings", "text", "log" };
    for (int i = 0; i < (int)A.files.size(); i++) {
        auto& f = A.files[i]; float yy = 114 + i * 17.0f;
        if (yy > 670) break;
        Text(f.name.c_str(), 656, yy, 10, f.size ? C_TXT : C_FAINT);
        Text(f.kind < 9 ? KIND[f.kind] : "?", 860, yy, 10, C_MUTE);
        Text(F("%u / %u", f.size, f.room).c_str(), 960, yy, 10, f.size ? C_TXT : C_FAINT);
        Text(F("%s%s%s%s", f.flags & 1 ? "r" : "-", f.flags & 2 ? "w" : "-", f.flags & 4 ? "d" : "-", f.flags & 8 ? " live" : "").c_str(), 1120, yy, 10, C_MUTE);
    }
}

// ---------------------------------------------------------------- tracks ---
// the fill's tone moved by the sound, as on the FM-1 (mascot.h mascot_tint): the hue turns, the colour deepens
inline uint32_t Tint(uint32_t c, float g) {
    if (g <= 0.01f) return c;
    float r = (c >> 16 & 255) / 255.0f, gr = (c >> 8 & 255) / 255.0f, b = (c & 255) / 255.0f;
    float mx = std::max(r, std::max(gr, b)), mn = std::min(r, std::min(gr, b)), d = mx - mn, h = 0;
    float s = mx > 0 ? d / mx : 0, v = mx;
    if (d > 0) h = mx == r ? (gr - b) / d : mx == gr ? 2 + (b - r) / d : 4 + (r - gr) / d;
    h = h / 6 + 0.2f * g; h -= floorf(h);
    s += (1 - s) * 0.55f * g; v += (1 - v) * 0.5f * g;
    h *= 6; int i = (int)h; float f = h - i, p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    switch (i % 6) { case 0: r = v; gr = t; b = p; break; case 1: r = q; gr = v; b = p; break; case 2: r = p; gr = v; b = t; break;
                     case 3: r = p; gr = q; b = v; break; case 4: r = t; gr = p; b = v; break; default: r = v; gr = p; b = q; }
    return (uint32_t)(r * 255 + 0.5f) << 16 | (uint32_t)(gr * 255 + 0.5f) << 8 | (uint32_t)(b * 255 + 0.5f);
}
// a character: k is the pixel size a 32-pixel sprite would get (a 64 one gets half); its fill glows with its track
inline void Mascot(const Sprite& s, float x, float y, float k, int track, bool live = true) {
    if (s.frames.empty()) return;
    static float glow[NTRACK];
    k = k * 32.0f / std::max(s.w, s.h);
    int fr = 0; double t = GetTime() + track * 0.37;
    float g = 0;
    if (live) {
        float lv = core_meter(track) / 1000.0f, want = std::min(1.0f, lv * 3);
        glow[track & 3] += (want - glow[track & 3]) * (want > glow[track & 3] ? 0.6f : 0.12f);
        g = glow[track & 3];
        const char* tag = lv > 0.28f ? "scream" : fmod(t, 4.0) < 0.13 ? "blink" : "idle";
        const Tag* tg = s.tags.empty() ? nullptr : &s.tags[0];
        for (auto& q : s.tags) if (!strncmp(q.name, tag, 8)) tg = &q;
        if (tg) { int n = tg->to - tg->from + 1; fr = tg->from + (int)(t * 1000 / std::max(10, tg->ms10 * 10)) % std::max(1, n); }
    }
    fr = std::min(fr, (int)s.frames.size() - 1);
    uint32_t fill = Tint(s.pal[3], g);
    for (int yy = 0; yy < s.h; yy++)
        for (int xx = 0; xx < s.w; xx++) {
            int c = s.frames[fr][yy * s.w + xx];
            if (!c) continue;
            uint32_t p = c == 3 ? fill : s.pal[c];
            DrawRectangle((int)(x + xx * k), (int)(y + yy * k), (int)ceilf(k), (int)ceilf(k), { (unsigned char)(p >> 16), (unsigned char)(p >> 8), (unsigned char)p, 255 });
        }
}
inline void Lane(Rectangle r, const life_t& l, int pos, Color c) {
    int n = l.steps ? l.steps : 16; float w = r.width / 16;
    for (int i = 0; i < n; i++) {
        Rectangle k = { r.x + i * w + 1, r.y, w - 2, r.height };
        bool on = l.trig >> i & 1;
        DrawRectangleRec(k, on ? ((l.acc >> i & 1) ? c : Dim(c, 0.55f)) : C_PANEL);
        if (A.playing && i == pos) DrawRectangleLinesEx(k, 2, C_TXT);
        if (l.slide >> i & 1) DrawRectangle((int)(k.x + k.width - 3), (int)k.y, 3, (int)k.height, C_TXT);
    }
}
inline void PageTracks() {
    for (int t = 0; t < NTRACK; t++) {
        Track& T = A.tr[t]; sound_t& s = T.s; Color c = ROLE_COL[s.role % NROLE];
        float x = 16 + t * 316.0f, y = 68;
        Rectangle card = { x, y, 304, 470 };
        DrawRectangleRec(card, t == A.cur ? C_PANEL : C_PANEL2);
        DrawRectangleLinesEx(card, 2, t == A.cur ? TRACK_COL[t] : C_FAINT);
        if (In(card) && pressed) A.cur = t;
        DrawRectangle((int)x, (int)y, 34, 34, TRACK_COL[t]);
        Text(std::to_string(t + 1).c_str(), x + 10, y + 7, 20, C_BG);
        int role = s.role % NROLE;
        if (Cycle({ x + 40, y + 4, 258, 28 }, "ROLE", role, NROLE, ROLE_NAME, c)) Dice(t, role);
        Creature(s.p.name, x + 12, y + 40, 2, core_meter(t));   // the sound: its creature and its tag
        TagDraw(s.p.name, x + 60, y + 42, 112, 22, 2);
        Mascot(A.masc[t], x + 8, y + 92, 3, t);
        float mtr = core_meter(t) / 1000.0f;
        DrawRectangle((int)x + 120, (int)y + 186, 170, 8, C_PANEL2);
        DrawRectangle((int)x + 120, (int)y + 186, (int)(170 * mtr), 8, TRACK_COL[t]);
        Text(F("%d nodes", (int)std::count_if(s.p.node, s.p.node + NNODE, [](const node_t& n) { return n.type != NT_OFF; })).c_str(), x + 120, y + 100, 10, C_MUTE);
        Text(F("FX %s  F %s", FX_T[s.p.slot[SL_FX].type % NFX].name, FILT_T[s.p.slot[SL_FILT].type % NFI].name).c_str(), x + 120, y + 116, 10, C_MUTE);
        Text(F("%d mutations", s.muts).c_str(), x + 120, y + 132, 10, C_MUTE);
        Lane({ x + 12, y + 206, 280, 18 }, s.life, core_pos(t), TRACK_COL[t]);
        float by = y + 236;
        if (Button({ x + 12, by, 136, 40 }, "DICE", c)) { A.cur = t; Dice(t, role); }
        if (Button({ x + 156, by, 136, 40 }, "MUTATE", c)) { A.cur = t; Mutate(t, 2); }
        if (Button({ x + 12, by + 46, 136, 40 }, "UNDO", C_MUTE)) Undo(t);
        if (Button({ x + 156, by + 46, 136, 40 }, "EDIT", C_TXT)) { A.cur = t; A.page = P_PATCH; }
        if (Button({ x + 12, by + 92, 136, 40 }, "GET", ROLE_COL[3])) GetTrack(t);
        if (Button({ x + 156, by + 92, 136, 40 }, "SEND", ROLE_COL[2]) && Need()) SendTrack(t);
        if (Slider({ x + 12, by + 142, 280, 30 }, "LEVEL", T.level, 0, 127, TRACK_COL[t])) Apply(t);
        if (Slider({ x + 12, by + 178, 280, 30 }, "PAN", T.pan, 0, 127, TRACK_COL[t])) Apply(t);
    }
    float y = 548;
    if (Button({ 16, y, 150, 44 }, A.playing ? "STOP" : "PLAY", ROLE_COL[0], A.playing)) { A.playing = !A.playing; core_play(A.playing); }
    if (Slider({ 176, y, 180, 44 }, "TEMPO", A.tempo, 0, 140, C_TXT, F("%d BPM", 60 + A.tempo).c_str())) core_harmony(A.key, A.mode, A.tempo);
    if (Cycle({ 366, y, 120, 44 }, "KEY", A.key, 12, KEY_NAME)) core_harmony(A.key, A.mode, A.tempo);
    if (Cycle({ 496, y, 200, 44 }, "MODE", A.mode, 8, MODE_NAME)) core_harmony(A.key, A.mode, A.tempo);
    if (Cycle({ 706, y, 236, 44 }, "STYLE", A.style, NSTYLE, STYLE_SHORT, ROLE_COL[4])) {   // where the dice lean
        core_style(A.style);
        if (STYLE_BPM[A.style]) { A.tempo = STYLE_BPM[A.style] - 60; core_harmony(A.key, A.mode, A.tempo); }
        Say(std::string("STYLE ") + STYLE_NAME[A.style] + ": the next DICE lean that way" + (STYLE_BPM[A.style] ? F(", %d BPM", STYLE_BPM[A.style]) : std::string()));
    }
    if (Toggle({ 952, y, 100, 44 }, "LIVE", A.live, ROLE_COL[1]) && A.live) Say("LIVE: each change goes to the FM-1 as you make it");
    if (Button({ 1062, y, 104, 44 }, "SEND ALL", ROLE_COL[2], false, 10) && Need()) for (int t = 0; t < NTRACK; t++) SendTrack(t, t < 3);
    if (Button({ 1174, y, 90, 44 }, "GET ALL", ROLE_COL[3], false, 10) && Need()) for (int t = 0; t < NTRACK; t++) GetTrack(t);
    Piano({ 16, 604, 1248, 86 });
}
