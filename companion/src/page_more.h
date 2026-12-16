// SPDX-License-Identifier: MPL-2.0
// Warehouser Companion: RECIPES (what the dice favour, role by role), BANKS (the FM-1's 32 kept sounds), SONGS (its
// song bank), SAMPLES (WAV into its 8-bit slots) and MASCOTS (a pixel editor for the tracks' characters).
// Part of main.cpp's build.
#pragma once
#include "page_patch.h"
// recipes as read (the FM-1's file, a saved one, a card): this version's, or an older one of eighteen roles grown
inline bool RecipesFrom(const Bytes& b, recipes_t& out) {
    if (b.size() > sizeof(recipes_t) || b.size() < 8) return false;
    recipes_t r{}; memcpy(&r, b.data(), b.size());
    if (!rcp_upgrade(&r, (uint32_t)b.size())) return false;
    out = r; return true;
}

// ---------------------------------------------------------------- recipes ---
inline void PageRecipes() {
    int r = A.rcpRole; recipe_t& R = A.rcp.r[r]; Color c = ROLE_COL[r];
    A.rcpRole = r = Tabs({ 16, 64, 820, 40 }, ROLE_NAME, NROLE, r, ROLE_COL);
    bool on = R.on, ch = false;
    if (Toggle({ 846, 64, 200, 40 }, on ? "RECIPE ON" : "RECIPE OFF", on, c)) { R.on = on; ch = true; }
    if (Button({ 1056, 64, 208, 40 }, "AS BUILT", C_MUTE)) { RecipeDefaults(R); ch = true; Say(std::string(ROLE_NAME[r]) + ": back to the role as built"); }
    Text(R.on ? "The dice follow this recipe for every track of this role (here and on the FM-1 once sent)."
              : "Off: this role rolls as it was built. Turn it on to steer the dice.", 16, 112, 10, R.on ? c : C_MUTE);
    Panel({ 16, 130, 400, 500 }, "SOURCES: where it starts", c);
    Text("0 = never. All at 0: the role picks as built.", 28, 158, 10, C_MUTE);
    const float rh = 452.0f / (NRS + 1);
    for (int i = 0; i < NRS; i++) { int v = R.src[i]; if (Slider({ 28, 174 + i * rh, 376, rh - 2.0f }, RS_NAME[i], v, 0, 15, c)) { R.src[i] = (uint8_t)v; ch = true; } }
    { int v = R.sc; if (Slider({ 28, 174 + NRS * rh, 376, rh - 2.0f }, "SC (gendy maps ringz...)", v, 0, 15, ROLE_COL[R_STOCH])) { R.sc = (uint8_t)v; ch = true; } }
    Panel({ 426, 130, 400, 330 }, "FX: what it ends in", c);
    Text("0 = never. All at 0: the role picks as built.", 438, 156, 10, C_MUTE);
    for (int i = 0; i < NFX; i++) { int v = R.fx[i]; if (Slider({ 438, 172 + i * 32.0f, 376, 28 }, FX_NAME[i], v, 0, 15, c)) { R.fx[i] = (uint8_t)v; ch = true; } }
    Panel({ 426, 470, 400, 160 }, nullptr);
    if (Button({ 438, 482, 180, 44 }, "GET FROM FM-1", ROLE_COL[3])) GetFile("recipes.wrcp", [](const Bytes& b) {
        if (!RecipesFrom(b, A.rcp)) { Say("the FM-1 has no recipes yet (or another version)"); return; }
        SaveRecipes(); Say("recipes from the FM-1"); });
    if (Button({ 626, 482, 188, 44 }, "SEND TO FM-1", ROLE_COL[2]) && Need()) { SaveRecipes(); PutFile("recipes.wrcp", Bytes((uint8_t*)&A.rcp, (uint8_t*)&A.rcp + sizeof A.rcp)); }
    Text("Recipes live in the FM-1's flash: its PRESET dice", 438, 540, 10, C_MUTE);
    Text("use them right away, at every boot.", 438, 554, 10, C_MUTE);
    if (role_sc_own(r))                  // SuperCollider's boxes: SC's own groups always; a Pd group when let in
        Text(F("%s is one of SC's own groups: gendy~ maps~ ringz~ ...", ROLE_NAME[r]).c_str(), 438, 590, 10, ROLE_COL[R_STOCH]);
    else {
        bool sc = R.scon, fx = R.scfx;   // a Pd group: SC's sounds and SC's FX (tape, RINGZ, DRIFT, CHAOS) each let in or not
        if (Toggle({ 438, 576, 186, 40 }, sc ? "SC SOUNDS: ON" : "SC SOUNDS: OFF", sc, ROLE_COL[R_STOCH])) {
            R.scon = sc; ch = true;
            Say(std::string(ROLE_NAME[r]) + (sc ? ": SuperCollider's sounds let in (send it to the FM-1 too)" : ": Pure Data sounds only"));
        }
        if (Toggle({ 628, 576, 186, 40 }, fx ? "SC FX: ON" : "SC FX: OFF", fx, ROLE_COL[R_STOCH])) {
            R.scfx = fx; ch = true;
            Say(std::string(ROLE_NAME[r]) + (fx ? ": SC's FX let in (for its FX circuit, when turned on)" : ": the usual FX only"));
        }
    }
    Panel({ 836, 112, 428, 270 }, "CHANCES (64 = as built)", c);
    uint8_t* chv[7] = { &R.dirt, &R.filt, &R.fb, &R.chop, &R.layer, &R.busy, &R.wander };
    for (int i = 0; i < 7; i++) {
        int v = *chv[i];
        if (Slider({ 848, 140 + i * 34.0f, 404, 30 }, CH_NAME[i], v, 0, 127, c, F("%d  %s", v, CH_HELP[i]).c_str())) { *chv[i] = (uint8_t)v; ch = true; }
    }
    if (ch) { if (R.dirt == 0 && R.filt == 0 && !R.on) RecipeDefaults(R); SaveRecipes(); }
    Panel({ 836, 392, 428, 238 }, "TRY IT HERE", c);
    if (Button({ 848, 420, 404, 40 }, "ROLL FOUR WITH THIS RECIPE", c)) {
        recipes_t tmp = A.rcp; tmp.magic = RCP_MAGIC; tmp.r[r].on = 1; core_recipes(&tmp);
        A.tries.assign(4, sound_t{});
        for (auto& s : A.tries) core_dice(&s, r, Seed());
        core_recipes(&A.rcp);
    }
    for (int i = 0; i < (int)A.tries.size(); i++) {
        Rectangle b = { 848 + (i % 2) * 204.0f, 468 + (i / 2) * 78.0f, 200, 72 };
        sound_t& s = A.tries[i];
        DrawRectangleRec(b, C_PANEL); DrawRectangleLinesEx(b, 1, c);
        Creature(s.p.name, b.x + 6, b.y + 4, 1, 0); TagDraw(s.p.name, b.x + 30, b.y + 4, 80, 18, 1);
        int ns = 0; std::string kinds; for (auto& n : s.p.node) if (n.type) { ns++; if (n.type >= NT_SAMP && n.type != NT_COMP && n.type != NT_COUNT) kinds += std::string(NODE_NAME[n.type]) + " "; }
        Text(F("%d nodes, FX %s", ns, FX_T[s.p.slot[SL_FX].type % NFX].name).c_str(), b.x + 8, b.y + 30, 10, C_MUTE);
        Text(kinds.substr(0, 30).c_str(), b.x + 8, b.y + 44, 10, C_MUTE);
        if (Button({ b.x + 120, b.y + 48, 76, 20 }, "TO TRACK", C_TXT, false, 10)) { PushUndo(A.cur, A.tr[A.cur].s); A.tr[A.cur].s = s; A.tr[A.cur].laid = false; Apply(A.cur); Say(F("%s is on track %d", Name12(s.p.name).c_str(), A.cur + 1)); }
        else if (In(b) && released) { core_track(A.cur, &s, A.tr[A.cur].level, A.tr[A.cur].pan); core_note(A.cur, 60, 100); }
    }
    if (!down && A.page == P_RECIPES && released) core_note(A.cur, 60, 0);
    Piano({ 16, 640, 820, 50 });
}

// ---------------------------------------------------------------- banks ---
#define BANK_MAGIC_V 0x344B4257u
inline void GetBank(int b) {
    GetFile("bank" + std::to_string(b + 1) + ".wbank", [b](const Bytes& d) {
        for (auto& s : A.bank[b]) s = BankSlot{};
        A.bankGot[b] = true; A.bankDirty[b] = false;
        if (d.size() != 8 + 8 * sizeof(sound_t) || Get32(d, 0) != BANK_MAGIC_V) return;
        uint32_t used = Get32(d, 4);
        for (int i = 0; i < 8; i++) { A.bank[b][i].used = used >> i & 1; memcpy(&A.bank[b][i].s, d.data() + 8 + i * sizeof(sound_t), sizeof(sound_t)); }
    }, true);
}
inline Bytes BankBytes(int b) {
    Bytes d; Put<uint32_t>(d, BANK_MAGIC_V); uint32_t used = 0;
    for (int i = 0; i < 8; i++) used |= (uint32_t)A.bank[b][i].used << i;
    Put<uint32_t>(d, used);
    for (int i = 0; i < 8; i++) d.insert(d.end(), (uint8_t*)&A.bank[b][i].s, (uint8_t*)&A.bank[b][i].s + sizeof(sound_t));
    return d;
}
inline void PageBanks() {
    Text("The FM-1's BANK: 4 x 8 sounds (SAVE on the FM-1 keeps one, EDIT brings it back).", 16, 66, 10, C_MUTE);
    if (Button({ 16, 84, 200, 40 }, "GET ALL BANKS", ROLE_COL[3])) for (int b = 0; b < 4; b++) GetBank(b);
    for (int b = 0; b < 4; b++) {
        float y = 136 + b * 104.0f;
        Text(F("BANK %d", b + 1).c_str(), 16, y, 20, A.bankDirty[b] ? ROLE_COL[2] : C_MUTE);
        if (Button({ 16, y + 30, 100, 34 }, A.bankDirty[b] ? "SEND *" : "SEND", ROLE_COL[2], false, 10) && Need()) PutFile("bank" + std::to_string(b + 1) + ".wbank", BankBytes(b), [b] { A.bankDirty[b] = false; RefreshFiles(); });
        if (Button({ 16, y + 66, 100, 28 }, "SAVE FILE", C_MUTE, false, 10)) { std::string p = DataPath("banks/bank" + std::to_string(b + 1) + "-" + Stamp() + ".wbank"); SaveBytes(p, BankBytes(b)); Say("saved " + p); }
        for (int i = 0; i < 8; i++) {
            Rectangle c = { 130 + i * 140.0f, y, 134, 94 };
            BankSlot& S = A.bank[b][i]; int k = b * 8 + i;
            Color rc = S.used ? ROLE_COL[S.s.role % NROLE] : C_FAINT;
            DrawRectangleRec(c, k == A.bankSel ? C_PANEL : C_PANEL2);
            DrawRectangleLinesEx(c, k == A.bankSel ? 3 : 1, k == A.bankSel ? rc : C_FAINT);
            Text(std::to_string(i + 1).c_str(), c.x + 6, c.y + 6, 10, C_MUTE);
            if (S.used) { Creature(S.s.p.name, c.x + 88, c.y + 4, 2, 0); TagDraw(S.s.p.name, c.x + 6, c.y + 44, 52, 15, 2); }
            else Text(A.bankGot[b] ? "-" : "?", c.x + 8, c.y + 30, 20, rc);
            if (S.used) Text(ROLE_NAME[S.s.role % NROLE], c.x + 8, c.y + 80, 10, rc);
            if (In(c) && released) { A.bankSel = k; if (S.used) { core_track(A.cur, &S.s, 100, 64); core_note(A.cur, 60, 100); } }
        }
    }
    if (released) core_note(A.cur, 60, 0);
    BankSlot& S = A.bank[A.bankSel / 8][A.bankSel % 8]; int b = A.bankSel / 8;
    float y = 560;
    Text(F("SLOT %d.%d   track %d", b + 1, A.bankSel % 8 + 1, A.cur + 1).c_str(), 16, y + 10, 20, C_TXT);
    if (Button({ 300, y, 220, 44 }, "TO THE TRACK", C_TXT) && S.used) { PushUndo(A.cur, A.tr[A.cur].s); A.tr[A.cur].s = S.s; A.tr[A.cur].laid = false; Apply(A.cur); Say("on track " + std::to_string(A.cur + 1)); }
    if (Button({ 530, y, 220, 44 }, "FROM THE TRACK", C_TXT)) { S.s = A.tr[A.cur].s; S.used = true; A.bankDirty[b] = true; Say("kept here: SEND the bank to put it on the FM-1"); }
    if (Button({ 760, y, 160, 44 }, "EMPTY", C_RED) && S.used) { S = BankSlot{}; A.bankDirty[b] = true; }
    for (int t = 0; t < NTRACK; t++) if (Button({ 940 + t * 80.0f, y, 74, 44 }, F("TRK %d", t + 1).c_str(), TRACK_COL[t], t == A.cur, 10)) A.cur = t;
    Piano({ 16, 616, 1248, 74 });
}

// ---------------------------------------------------------------- songs ---
inline void ParseSong(DevSong& s) {
    s.there = s.data.size() >= 32 && Get32(s.data, 0) == 0x32425357u;
    if (!s.there) return;
    s.name.assign((const char*)s.data.data() + 12, strnlen((const char*)s.data.data() + 12, 12));
    s.tempo = s.data[24]; s.key = s.data[25]; s.mode = s.data[26]; s.size = (uint32_t)s.data.size();
}
inline void ScanLib() {
    A.lib.clear(); std::error_code e;
    for (auto& f : fs::directory_iterator(fs::path(DataPath("songs/x")).parent_path(), e)) if (f.path().extension() == ".wsong") A.lib.push_back(f.path().filename().string());
    std::sort(A.lib.begin(), A.lib.end());
}
inline void PageSongs() {
    static bool scanned = false; if (!scanned) { ScanLib(); scanned = true; }
    Panel({ 16, 64, 620, 560 }, "THE FM-1's SONG BANK (SEQ twice on the FM-1)");
    if (Button({ 420, 70, 200, 32 }, "GET ALL", ROLE_COL[3], false, 10))
        for (int i = 0; i < 8; i++) {
            FileInfo* f = FileOf("song" + std::to_string(i + 1) + ".wsong");
            if (f && f->size) GetFile(f->name, [i](const Bytes& b) { A.song[i].data = b; ParseSong(A.song[i]); }, true);
            else A.song[i] = DevSong{};
        }
    for (int i = 0; i < 8; i++) {
        DevSong& s = A.song[i]; Rectangle r = { 28, 112 + i * 56.0f, 596, 50 };
        DrawRectangleRec(r, i == A.songSel ? C_PANEL : C_PANEL2);
        DrawRectangleLinesEx(r, i == A.songSel ? 2 : 1, i == A.songSel ? ROLE_COL[3] : C_FAINT);
        Text(std::to_string(i + 1).c_str(), r.x + 10, r.y + 15, 20, C_MUTE);
        FileInfo* f = FileOf("song" + std::to_string(i + 1) + ".wsong");
        if (s.there) {
            Text(s.name.c_str(), r.x + 50, r.y + 6, 20, C_TXT);
            Text(F("%d BPM  %s %s  %u bytes", 60 + s.tempo, KEY_NAME[s.key % 12], MODE_NAME[s.mode % 8], s.size).c_str(), r.x + 50, r.y + 30, 10, C_MUTE);
        } else Text(f && f->size ? "(there: GET ALL to see it)" : "-", r.x + 50, r.y + 15, 20, C_FAINT);
        if (In(r) && released) A.songSel = i;
    }
    if (Button({ 28, 568, 290, 44 }, "KEEP IN THE LIBRARY", ROLE_COL[0]) && A.song[A.songSel].there) {
        std::string nm = A.song[A.songSel].name + "-" + Stamp() + ".wsong";
        SaveBytes(DataPath("songs/" + nm), A.song[A.songSel].data); ScanLib(); Say("kept: " + nm);
    }
    static double armed = 0; bool sure = GetTime() - armed < 4;
    if (Button({ 330, 568, 290, 44 }, sure ? "SURE? TAP AGAIN" : "EMPTY THE SLOT", C_RED)) {
        if (!sure) armed = GetTime();
        else { armed = 0; int i = A.songSel; DelFile("song" + std::to_string(i + 1) + ".wsong", [i] { A.song[i] = DevSong{}; RefreshFiles(); }); }
    }
    Panel({ 646, 64, 618, 560 }, "THE LIBRARY (on this computer / phone)");
    for (int i = 0; i < (int)A.lib.size() && i < 14; i++)
        if (Button({ 658, 112 + i * 34.0f, 594, 30 }, A.lib[i].c_str(), C_TXT, i == A.libSel, 10)) A.libSel = i;
    if (A.lib.empty()) Text("Nothing yet: KEEP a song from the FM-1.", 658, 120, 10, C_MUTE);
    if (Button({ 658, 568, 594, 44 }, F("SEND TO SLOT %d", A.songSel + 1).c_str(), ROLE_COL[2]) && A.libSel >= 0 && A.libSel < (int)A.lib.size() && Need()) {
        Bytes b; int i = A.songSel;
        if (LoadBytes(DataPath("songs/" + A.lib[A.libSel]), b)) PutFile("song" + std::to_string(i + 1) + ".wsong", b, [i, b] { A.song[i].data = b; ParseSong(A.song[i]); RefreshFiles(); });
    }
    Text(("Library folder: " + DataPath("songs")).c_str(), 16, 640, 10, C_MUTE);
}

// ---------------------------------------------------------------- samples ---
struct Import { bool on = false; std::string name; Audio src; int start = 0, end = 0, rate = 1, kind = SK_TONE, root = 60; bool loop = false, norm = true; };
inline Import g_imp;
static const int RATES[4] = { 8000, 11025, 16000, 22050 };
static const char* const RATE_TXT[4] = { "8 kHz", "11 kHz", "16 kHz", "22 kHz" };
static const char* const KIND_TXT[5] = { "HIT", "TONE", "TEXTURE", "LOOP", "BREAK" };
inline SlotSample ImportMake() {
    SlotSample s; s.rate = RATES[g_imp.rate]; s.kind = g_imp.kind; s.root = g_imp.root;
    std::string n; for (char c : g_imp.name) if (isalnum((unsigned char)c) && n.size() < 8) n.push_back((char)toupper((unsigned char)c));
    s.name = n.empty() ? "SAMPLE" : n;
    std::vector<float> cut(g_imp.src.x.begin() + g_imp.start, g_imp.src.x.begin() + std::max(g_imp.start, g_imp.end));
    std::vector<float> y = Resample(cut, g_imp.src.rate, s.rate);
    if (y.size() > SMP_USER_FRAMES) y.resize(SMP_USER_FRAMES);
    float pk = 1e-6f; for (float v : y) pk = std::max(pk, fabsf(v));
    float g = g_imp.norm ? 0.98f / pk : 1.0f;
    s.d.resize(y.size());
    for (size_t i = 0; i < y.size(); i++) s.d[i] = (int8_t)std::max(-127, std::min(127, (int)lrintf(y[i] * g * 127)));
    if (g_imp.loop || s.kind == SK_LOOP) s.loop = 0;
    return s;
}
inline void Hear(const SlotSample& s) {
    static Sound snd{}; static bool have = false;
    if (have) { StopSound(snd); UnloadSound(snd); have = false; }
    if (s.d.empty()) return;
    std::vector<int16_t> pcm(s.d.size()); for (size_t i = 0; i < s.d.size(); i++) pcm[i] = (int16_t)(s.d[i] * 256);
    Wave w{ (unsigned int)pcm.size(), (unsigned int)s.rate, 16, 1, pcm.data() };
    snd = LoadSoundFromWave(w); have = true; PlaySound(snd);
}
inline void Wave8(Rectangle r, const std::vector<int8_t>& d, Color c) {
    DrawRectangleRec(r, C_PANEL2);
    if (d.empty()) return;
    for (int x = 0; x < (int)r.width; x++) {
        size_t a = d.size() * x / (size_t)r.width, b = std::max(a + 1, d.size() * (x + 1) / (size_t)r.width);
        int lo = 0, hi = 0; for (size_t i = a; i < b && i < d.size(); i++) { lo = std::min(lo, (int)d[i]); hi = std::max(hi, (int)d[i]); }
        DrawLine((int)(r.x + x), (int)(r.y + r.height / 2 - hi * r.height / 256), (int)(r.x + x), (int)(r.y + r.height / 2 - lo * r.height / 256) + 1, c);
    }
}
// a drum break, made ready: the quiet cut off both ends, the rate that holds it whole, BREAK (the dice's break
// builder plays it in 16 slices, root C3: slice = the note's low 4 bits), normalized, no loop
inline void BreakAuto() {
    auto& x = g_imp.src.x; int n = (int)x.size();
    if (!n) return;
    float pk = 0; for (float v : x) pk = std::max(pk, fabsf(v));
    float th = pk * 0.06f; int a = 0, b = n;
    while (a < n - 1 && fabsf(x[a]) < th) a++;
    while (b > a + 1 && fabsf(x[b - 1]) < th * 0.5f) b--;
    g_imp.start = std::max(0, a - g_imp.src.rate / 400); g_imp.end = b;
    float secs = (b - a) / (float)g_imp.src.rate;
    g_imp.rate = 0;                      // the best rate that keeps it whole
    for (int r = 3; r >= 0; r--) if (secs * RATES[r] <= (float)SMP_USER_FRAMES) { g_imp.rate = r; break; }
    g_imp.kind = SK_BREAK; g_imp.root = 48; g_imp.loop = false; g_imp.norm = true;
    Say(F("BREAK: %.2f s from its first hit, %d Hz, cut in 16 (the dice's JUNGLE leans on it)", secs, RATES[g_imp.rate]));
}
inline void PageSamples() {
    Panel({ 16, 64, 420, 626 }, "SAMPLE SLOTS");
    if (Button({ 236, 70, 190, 30 }, "GET ALL", ROLE_COL[3], false, 10))
        for (int i = 0; i < 8; i++) {
            FileInfo* f = FileOf("sample" + std::to_string(i + 1) + ".wsmp");
            if (f && f->size) GetFile(f->name, [i](const Bytes& b) { A.smpGot[i] = SmpUnpack(b, A.smp[i]); }, true);
            else { A.smp[i] = SlotSample{}; A.smpGot[i] = true; }
        }
    for (int i = 0; i < 8; i++) {
        Rectangle r = { 28, 110 + i * 62.0f, 396, 56 };
        SlotSample& s = A.smp[i];
        DrawRectangleRec(r, i == A.smpSel ? C_PANEL : C_PANEL2);
        DrawRectangleLinesEx(r, i == A.smpSel ? 2 : 1, i == A.smpSel ? ROLE_COL[3] : C_FAINT);
        Text(F("%d", i + 1).c_str(), r.x + 8, r.y + 6, 20, C_MUTE);
        if (!s.d.empty()) {
            Text(s.name.c_str(), r.x + 36, r.y + 6, 20, C_TXT);
            Text(F("%s  %d Hz  %.2f s", KIND_TXT[s.kind % 5], s.rate, s.d.size() / (float)s.rate).c_str(), r.x + 36, r.y + 30, 10, C_MUTE);
            Wave8({ r.x + 250, r.y + 6, 140, 44 }, s.d, ROLE_COL[3]);
        } else Text(A.smpGot[i] ? "empty" : "?", r.x + 36, r.y + 16, 20, C_FAINT);
        if (In(r) && released) { A.smpSel = i; if (!s.d.empty()) Hear(s); }
    }
    SlotSample& S = A.smp[A.smpSel];
    if (Button({ 28, 610, 128, 40 }, "TO WAV", C_MUTE, false, 10) && !S.d.empty()) {
        std::vector<float> x(S.d.size()); for (size_t i = 0; i < x.size(); i++) x[i] = S.d[i] / 128.0f;
        std::string p = DataPath("exports/" + S.name + "-" + Stamp() + ".wav"); SaveBytes(p, WavWrite(x, S.rate)); Say("saved " + p);
    }
    static double armed = 0; bool sure = GetTime() - armed < 4;
    if (Button({ 162, 610, 128, 40 }, sure ? "SURE?" : "EMPTY SLOT", C_RED, false, 10)) {
        if (!sure) armed = GetTime();
        else { armed = 0; int i = A.smpSel; DelFile("sample" + std::to_string(i + 1) + ".wsmp", [i] { A.smp[i] = SlotSample{}; core_sample(i, nullptr, 0); RefreshFiles(); }); }
    }
    if (Button({ 296, 610, 128, 40 }, "USE HERE", C_MUTE, false, 10) && !S.d.empty()) { Bytes b = SmpPack(S); core_sample(A.smpSel, b.data(), (uint32_t)b.size()); Say("the circuits here can play it now (SAMPLE nodes)"); }
    // the import
    Panel({ 446, 64, 818, 626 }, "BRING IN A SOUND");
    if (Button({ 458, 100, 260, 44 }, "OPEN A WAV", ROLE_COL[0])) PlatPick(0);
#ifndef __ANDROID__
    Text("or drop a .wav on the window", 730, 114, 10, C_MUTE);
#endif
    if (!g_imp.on) { Text("Any WAV (8 to 32-bit, mono or stereo). It becomes 8-bit, as the FM-1 keeps it:", 458, 170, 10, C_MUTE); Text(F("up to %u frames a slot (1.5 s at 16 kHz, 3 s at 8 kHz).", (unsigned)SMP_USER_FRAMES).c_str(), 458, 184, 10, C_MUTE); return; }
    Text(g_imp.name.c_str(), 458, 156, 20, C_TXT);
    Rectangle w = { 458, 186, 794, 140 };
    DrawRectangleRec(w, C_PANEL2);
    auto& x = g_imp.src.x; int n = (int)x.size();
    for (int i = 0; i < (int)w.width && n; i++) {
        size_t a = (size_t)n * i / (size_t)w.width, b = std::max(a + 1, (size_t)n * (i + 1) / (size_t)w.width);
        float lo = 0, hi = 0; for (size_t k = a; k < b && k < (size_t)n; k++) { lo = std::min(lo, x[k]); hi = std::max(hi, x[k]); }
        bool inside = (int)a >= g_imp.start && (int)a < g_imp.end;
        DrawLine((int)(w.x + i), (int)(w.y + 70 - hi * 68), (int)(w.x + i), (int)(w.y + 70 - lo * 68) + 1, inside ? ROLE_COL[0] : C_FAINT);
    }
    float sx = w.x + w.width * g_imp.start / std::max(1, n), ex = w.x + w.width * g_imp.end / std::max(1, n);
    DrawRectangle((int)sx - 2, (int)w.y, 4, (int)w.height, ROLE_COL[2]); DrawRectangle((int)ex - 2, (int)w.y, 4, (int)w.height, ROLE_COL[1]);
    static int grab = 0;
    if (In(w) && pressed) { grab = fabsf(m.x - sx) < fabsf(m.x - ex) ? 1 : 2; active = Id(w, 4); }
    if (grab && down) { int v = (int)((m.x - w.x) / w.width * n); v = std::max(0, std::min(n, v)); if (grab == 1) g_imp.start = std::min(v, g_imp.end - 1); else g_imp.end = std::max(v, g_imp.start + 1); }
    if (!down) grab = 0;
    if (g_imp.kind == SK_BREAK)          // the 16 slices the BREAK node cuts it in
        for (int k = 1; k < 16; k++) { float kx = sx + (ex - sx) * k / 16; DrawRectangle((int)kx, (int)w.y + (k % 4 ? 110 : 96), 1, k % 4 ? 30 : 44, k % 4 ? C_MUTE : C_TXT); }
    Text("drag the yellow start and the pink end", 458, 330, 10, C_MUTE);
    if (Button({ 1062, 100, 190, 44 }, "MAKE IT A BREAK", ROLE_COL[4], false, 10)) BreakAuto();
    SlotSample s = ImportMake();
    float secs = s.d.size() / (float)s.rate; bool cut = (g_imp.end - g_imp.start) / (float)g_imp.src.rate > secs + 0.01f;
    Text(F("%zu frames, %.2f s at %d Hz%s", s.d.size(), secs, s.rate, cut ? "  (cut to fit a slot)" : "").c_str(), 760, 330, 10, cut ? C_RED : C_MUTE);
    Cycle({ 458, 350, 390, 36 }, "RATE", g_imp.rate, 4, RATE_TXT, ROLE_COL[0]);
    Cycle({ 858, 350, 394, 36 }, "KIND", g_imp.kind, 5, KIND_TXT, ROLE_COL[0]);
    Slider({ 458, 392, 390, 36 }, "ROOT", g_imp.root, 24, 96, C_TXT, F("%s%d", KEY_NAME[g_imp.root % 12], g_imp.root / 12 - 1).c_str());
    Toggle({ 858, 392, 190, 36 }, "LOOPS", g_imp.loop, ROLE_COL[0]);
    Toggle({ 1058, 392, 194, 36 }, "NORMALIZE", g_imp.norm, ROLE_COL[0]);
    Wave8({ 458, 436, 794, 90 }, s.d, ROLE_COL[3]);
    if (Button({ 458, 540, 250, 50 }, "HEAR IT (8-BIT)", C_TXT)) Hear(s);
    if (Button({ 718, 540, 534, 50 }, F("SEND TO SLOT %d", A.smpSel + 1).c_str(), ROLE_COL[2]) && Need()) {
        int i = A.smpSel; Bytes b = SmpPack(s);
        PutFile("sample" + std::to_string(i + 1) + ".wsmp", b, [i, s, b] { A.smp[i] = s; A.smpGot[i] = true; core_sample(i, b.data(), (uint32_t)b.size()); RefreshFiles(); });
    }
    Text("Pick the slot on the left. The FM-1's dice then use it (RECIPES: SAMPLE, SLICE, GRAIN).", 458, 600, 10, C_MUTE);
}
void CardsPhoto(const Bytes& b);   // cards.h
inline void TakePicked() {
    Bytes b; std::string name;
    while (PlatPicked(b, name)) {
        std::string low = name; for (auto& c : low) c = (char)tolower((unsigned char)c);
        if (low.size() > 3 && low.substr(low.size() - 3) == ".pd") { PdToTrack(A.cur, b, name); A.page = P_PATCH; continue; }
        if ((low.size() > 4 && low.substr(low.size() - 4) == ".scd") || (low.size() > 3 && low.substr(low.size() - 3) == ".sc")) {
            ScToTrack(A.cur, std::string(b.begin(), b.end()), fs::path(name).stem().string()); A.page = P_PATCH; continue; }
        auto ends = [&](const char* e) { size_t n = strlen(e); return low.size() > n && low.compare(low.size() - n, n, e) == 0; };
        if (A.page == P_CARDS && (ends(".jpg") || ends(".jpeg") || ends(".png") || ends(".bmp"))) { CardsPhoto(b); continue; }
        if (low.size() > 4 && low.substr(low.size() - 4) == ".png") {
            Image im = LoadImageFromMemory(".png", b.data(), (int)b.size());
            if (!im.data) { Say("not a PNG this can read", true); continue; }
            ImageFormat(&im, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
            Sprite& s = A.masc[A.mascSel]; Color* px = (Color*)im.data;
            int nf = std::max(1, std::min(16, im.width / s.w));
            for (int f = 0; f < nf && f < (int)s.frames.size(); f++)
                for (int y = 0; y < s.h && y < im.height; y++)
                    for (int x = 0; x < s.w; x++) {
                        Color c = px[y * im.width + f * s.w + x]; int best = 0, bd = 1 << 30;
                        if (c.a >= 128) for (int i = 1; i < 16; i++) { uint32_t p = s.pal[i]; int dr = c.r - (int)(p >> 16 & 255), dg = c.g - (int)(p >> 8 & 255), db = c.b - (int)(p & 255); int d = dr * dr + dg * dg + db * db; if (d < bd) { bd = d; best = i; } }
                        s.frames[f][y * s.w + x] = (uint8_t)best;
                    }
            UnloadImage(im); A.mascCustom[A.mascSel] = true;
            Say(F("%s: %d frames into mascot %d (its palette kept)", name.c_str(), nf, A.mascSel + 1));
            A.page = P_MASCOTS;
            continue;
        }
        std::string err;
        if (!WavRead(b, g_imp.src, err)) { Say(name + ": " + err, true); continue; }
        g_imp.on = true; g_imp.name = fs::path(name).stem().string(); g_imp.start = 0; g_imp.end = (int)g_imp.src.x.size();
        g_imp.kind = g_imp.src.x.size() < (size_t)g_imp.src.rate / 2 ? SK_HIT : SK_TONE;
        A.page = P_SAMPLES;
        Say(F("%s: %.2f s at %d Hz", name.c_str(), g_imp.src.x.size() / (float)g_imp.src.rate, g_imp.src.rate));
    }
}

// ---------------------------------------------------------------- mascots ---
inline void BuiltIn(int t) { WspRead(MASCOT_BUILTIN[t], 8192, A.masc[t]); A.mascCustom[t] = false; }
inline void PageMascots() {
    static int frame = 0, col = 3, tool = 0; static bool onion = true;
    int t = A.mascSel; Sprite& s = A.masc[t];
    for (int k = 0; k < NTRACK; k++) {
        Rectangle b = { 16, 64 + k * 116.0f, 200, 110 };
        DrawRectangleRec(b, k == t ? C_PANEL : C_PANEL2); DrawRectangleLinesEx(b, 2, k == t ? TRACK_COL[k] : C_FAINT);
        Mascot(A.masc[k], b.x + 8, b.y + 8, 3, k);
        Text(F("TRACK %d", k + 1).c_str(), b.x + 110, b.y + 10, 10, TRACK_COL[k]);
        Text(A.mascCustom[k] ? "own" : MASCOT_NAME[k], b.x + 110, b.y + 26, 10, C_MUTE);
        if (In(b) && released) { A.mascSel = k; frame = 0; }
    }
    float y = 532;
    if (Button({ 16, y, 200, 36 }, "GET FROM FM-1", ROLE_COL[3], false, 10)) {
        FileInfo* f = FileOf("mascot" + std::to_string(t + 1) + ".wsp");
        if (f && f->size) GetFile(f->name, [t](const Bytes& b) { if (WspRead(b.data(), b.size(), A.masc[t])) A.mascCustom[t] = true; }); else if (Need()) { BuiltIn(t); Say("the FM-1 shows the built-in one"); }
    }
    if (Button({ 16, y + 40, 200, 36 }, "SEND TO FM-1", ROLE_COL[2], false, 10) && Need()) PutFile("mascot" + std::to_string(t + 1) + ".wsp", WspWrite(s), [] { RefreshFiles(); });
    if (Button({ 16, y + 80, 200, 36 }, "BUILT-IN BACK", C_MUTE, false, 10)) { BuiltIn(t); if (A.connected) DelFile("mascot" + std::to_string(t + 1) + ".wsp", [] { RefreshFiles(); }); }
    if (Button({ 16, y + 120, 98, 36 }, "PNG IN", C_MUTE, false, 10)) PlatPick(1);
    if (Button({ 118, y + 120, 98, 36 }, "PNG OUT", C_MUTE, false, 10)) {
        Image im = GenImageColor(s.w * (int)s.frames.size(), s.h, BLANK);
        for (int f = 0; f < (int)s.frames.size(); f++) for (int yy = 0; yy < s.h; yy++) for (int xx = 0; xx < s.w; xx++) { int c = s.frames[f][yy * s.w + xx]; if (c) { uint32_t p = s.pal[c]; ImageDrawPixel(&im, f * s.w + xx, yy, { (unsigned char)(p >> 16), (unsigned char)(p >> 8), (unsigned char)p, 255 }); } }
        std::string p = DataPath("exports/mascot" + std::to_string(t + 1) + "-" + Stamp() + ".png"); ExportImage(im, p.c_str()); UnloadImage(im); Say("saved " + p);
    }
    // the canvas
    frame = std::min(frame, (int)s.frames.size() - 1);
    float k = floorf(544.0f / std::max(s.w, s.h)); Rectangle cv = { 232, 64, s.w * k, s.h * k };
    DrawRectangleRec(cv, { 34, 30, 38, 255 });
    for (int yy = 0; yy < s.h; yy++) for (int xx = 0; xx < s.w; xx++) {
        Rectangle px = { cv.x + xx * k, cv.y + yy * k, k, k };
        if (((xx + yy) & 1)) DrawRectangleRec(px, { 44, 40, 48, 255 });
        int c = s.frames[frame][yy * s.w + xx];
        if (!c && onion && frame > 0) { int o = s.frames[frame - 1][yy * s.w + xx]; if (o) { uint32_t p = s.pal[o]; DrawRectangleRec(px, { (unsigned char)(p >> 16), (unsigned char)(p >> 8), (unsigned char)p, 50 }); } }
        if (c) { uint32_t p = s.pal[c]; DrawRectangleRec(px, { (unsigned char)(p >> 16), (unsigned char)(p >> 8), (unsigned char)p, 255 }); }
    }
    DrawRectangleLinesEx(cv, 2, TRACK_COL[t]);
    if (In(cv) && down) {
        int xx = (int)((m.x - cv.x) / k), yy = (int)((m.y - cv.y) / k);
        if (xx >= 0 && yy >= 0 && xx < s.w && yy < s.h) {
            uint8_t& p = s.frames[frame][yy * s.w + xx];
            if (tool == 2) col = p;
            else if (tool == 1 && pressed) {                      // fill
                uint8_t from = p, to = (uint8_t)col;
                if (from != to) { std::vector<int> st{ yy * s.w + xx }; while (!st.empty()) { int q = st.back(); st.pop_back(); if (s.frames[frame][q] != from) continue; s.frames[frame][q] = to; int qx = q % s.w, qy = q / s.w; if (qx > 0) st.push_back(q - 1); if (qx < s.w - 1) st.push_back(q + 1); if (qy > 0) st.push_back(q - s.w); if (qy < s.h - 1) st.push_back(q + s.w); } }
            } else if (tool == 0) p = (uint8_t)col;
            else if (tool == 3) p = 0;
            A.mascCustom[t] = true;
        }
    }
    // the frames, the palette, the tools, the preview
    float rx = 232 + s.w * k + 16;
    for (int f = 0; f < (int)s.frames.size(); f++) {
        Rectangle b = { rx + (f % 3) * 112.0f, 64 + (f / 3) * 76.0f, 106, 70 };
        DrawRectangleRec(b, f == frame ? C_PANEL : C_PANEL2); DrawRectangleLinesEx(b, f == frame ? 2 : 1, f == frame ? TRACK_COL[t] : C_FAINT);
        Sprite one = s; one.tags.clear(); one.frames = { s.frames[f] };
        Mascot(one, b.x + 4, b.y + 3, 2, t, false);
        std::string tg; for (auto& g : s.tags) if (f >= g.from && f <= g.to) tg = g.name;
        Text(tg.c_str(), b.x + 72, b.y + 54, 10, C_MUTE);
        if (In(b) && released) frame = f;
    }
    float py = 64 + ((int)s.frames.size() + 2) / 3 * 76.0f + 8;
    for (int i = 0; i < 16; i++) {
        Rectangle b = { rx + (i % 8) * 42.0f, py + (i / 8) * 42.0f, 38, 38 };
        uint32_t p = s.pal[i];
        DrawRectangleRec(b, i ? Color{ (unsigned char)(p >> 16), (unsigned char)(p >> 8), (unsigned char)p, 255 } : C_BG);
        if (!i) Text("x", b.x + 14, b.y + 10, 20, C_FAINT);
        DrawRectangleLinesEx(b, i == col ? 3 : 1, i == col ? C_TXT : C_FAINT);
        if (In(b) && released) { col = i; if (tool == 3) tool = 0; }
    }
    py += 92;
    if (col) {
        uint32_t& p = s.pal[col]; int rr = p >> 16 & 255, gg = p >> 8 & 255, bb = p & 255;
        bool ch = Slider({ rx, py, 330, 26 }, "R", rr, 0, 255, C_RED) | Slider({ rx, py + 30, 330, 26 }, "G", gg, 0, 255, ROLE_COL[0]) | Slider({ rx, py + 60, 330, 26 }, "B", bb, 0, 255, ROLE_COL[3]);
        if (ch) { p = (uint32_t)rr << 16 | gg << 8 | bb; p = From565(To565(p)); A.mascCustom[t] = true; }
    }
    py += 96;
    static const char* const TOOLS[4] = { "PEN", "FILL", "PICK", "ERASE" };
    tool = Tabs({ rx, py, 336, 36 }, TOOLS, 4, tool, nullptr, 10);
    Toggle({ rx, py + 42, 160, 32 }, "ONION", onion, C_MUTE);
    Text("Frames: idle, half, open (the mouth),", rx, py + 82, 10, C_MUTE); Text("blink, bad, scream, sleep.", rx, py + 96, 10, C_MUTE);
    Mascot(s, rx + 250, py + 42, 2, t);
}
