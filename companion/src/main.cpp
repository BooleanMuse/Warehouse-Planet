// SPDX-License-Identifier: MPL-2.0
// Warehouse Planet Companion: a C++/raylib app for Windows and Android that plays the Warehouse Planet firmware's sounds itself
// and keeps the FM-1's files (its tracks' sounds, recipes, banks, songs, samples, mascots) over USB-MIDI.
//   WarehousePlanet.exe                     the app
//   WarehousePlanet.exe --sim "CMD"         the simulator's command line (THE SIMULATOR button)
//   WarehousePlanet.exe --test OUTDIR       a self test against the simulator, screenshots in OUTDIR
#include "pd_import.h"
#include "sc_import.h"
#include "page_more.h"
#include "cards.h"
#include <cstdlib>

#ifdef _WIN32
std::string ExeDir();                               // plat_win.cpp
std::string PlatDataDir() { return (fs::path(ExeDir()) / "warehouser_data").string(); }
std::string PlatShownDir() { return PlatDataDir(); }
bool OpenFileDialog(int kind, std::string& path);   // plat_win.cpp
void PlatPick(int kind) {
    std::string p; Bytes b;
    if (OpenFileDialog(kind, p) && LoadBytes(p, b)) PlatPushPicked(b, fs::path(p).filename().string());
}
// the simulator: app/build/host/warehouse-planet_host --serve, in WSL, from this checkout
std::string DefaultSim() {
    fs::path root = fs::path(ExeDir()).parent_path().parent_path();   // (companion/build_pc -> the checkout)
    std::string r = root.string(), w;
    if (r.size() >= 2 && r[1] == ':') { w = "/mnt/"; w += (char)tolower((unsigned char)r[0]); for (size_t i = 2; i < r.size(); i++) w += r[i] == '\\' ? '/' : r[i]; }
    return "wsl.exe -d kali-linux -- " + w + "/app/build/host/warehouse-planet_host --serve " + w + "/companion/build_pc/sim";
}
#endif

static std::mutex g_pickM; static std::deque<std::pair<Bytes, std::string>> g_picked;
void PlatPushPicked(const Bytes& d, const std::string& n) { std::lock_guard<std::mutex> l(g_pickM); g_picked.push_back({ d, n }); }
bool PlatPicked(Bytes& d, std::string& n) { std::lock_guard<std::mutex> l(g_pickM); if (g_picked.empty()) return false; d = g_picked.front().first; n = g_picked.front().second; g_picked.pop_front(); return true; }

// ------------------------------------------------------------- connecting ---
void Disconnect() {
    A.wk.Stop();
    delete A.link; A.link = nullptr; A.connected = false; A.files.clear();
    Say("disconnected");
}
void Connect(bool sim) {
    if (A.link) Disconnect();
    std::string err;
#ifdef _WIN32
    A.link = sim ? OpenSimLink(A.simCmd.empty() ? DefaultSim() : A.simCmd, err) : OpenMidiLink(err);
#else
    A.link = sim ? nullptr : OpenMidiLink(err);
#endif
    if (!A.link) { Say(err, true); return; }
    A.wk.Start(A.link);
    auto info = std::make_shared<DevInfo>();
    A.wk.Add("hello", [info](Client& c, std::string&) { return c.Hello(*info); }, [info](bool ok, const std::string& m) {
        if (!ok) { Say(m, true); Disconnect(); return; }
        A.info = *info; A.connected = true;
        if (A.info.extras.find("editor=warehouser/") == std::string::npos) { Say(A.info.name + ": not the Warehouser firmware", true); return; }
        if (A.info.extras.find("sound=" + std::to_string(sizeof(sound_t))) == std::string::npos) Say("another version of the Warehouser firmware: sounds may not fit", true);
        else Say("connected: " + A.info.name + " " + A.info.appVersion);
        RefreshFiles([] { for (int t = 0; t < NTRACK; t++) GetTrack(t);
            for (int t = 0; t < NTRACK; t++) { FileInfo* f = FileOf("mascot" + std::to_string(t + 1) + ".wsp"); if (f && f->size) GetFile(f->name, [t](const Bytes& b) { if (WspRead(b.data(), b.size(), A.masc[t])) A.mascCustom[t] = true; }, true); } });
    });
}

// ------------------------------------------------------------------ audio ---
static void AudioCb(void* buf, unsigned int frames) { core_render((float*)buf, (int)frames); }

// ------------------------------------------------------------------ test ---
struct Test {
    bool on = false, drag = false, cards = false; std::string dir; int step = 0, wait = 0, fails = 0; std::string log;
    std::string Wsl(const std::string& p) { std::string r = fs::absolute(p).string(), w; if (r.size() >= 2 && r[1] == ':') { w = "/mnt/"; w += (char)tolower((unsigned char)r[0]); for (size_t i = 2; i < r.size(); i++) w += r[i] == '\\' ? '/' : r[i]; return w; } return r; }
    void Ok(bool c, const std::string& what) { std::string l = (c ? "  ok " : "FAIL ") + what; TraceLog(LOG_INFO, "TEST %s", l.c_str()); log += l + "\n"; if (!c) fails++; }
    bool Idle() { return !A.link || A.wk.Pending() == 0; }
    uint32_t meterMax = 0;
} T;
static RenderTexture2D g_rt;
static void Shot(const std::string& name) {
    Image im = LoadImageFromTexture(g_rt.texture); ImageFlipVertical(&im);
    ExportImage(im, (T.dir + "/" + name).c_str()); UnloadImage(im);
}
static void Tap(Vector2 p) { ui::fakeOn = true; ui::fakePos = p; ui::fakePhase = 1; }
static std::string Dev(const std::string& c) { return A.link ? A.link->Cmd(c) : ""; }
static void DevTap(int btn) { Dev("buttons " + std::to_string(1 << btn)); Dev("run 120"); Dev("buttons 0"); Dev("run 200"); }
static int TrackNodes(int t) { int n = 0; for (auto& x : A.tr[t].s.p.node) n += x.type != 0; return n; }
static void TestStep() {
    if (ui::fakePhase == 1 && !T.drag) { ui::fakePhase = 2; return; }   // a tap: down one frame, up the next
    if (ui::fakePhase == 2) { ui::fakePhase = 0; ui::fakeOn = false; T.drag = false; return; }
    if (T.wait > 0) { T.wait--; return; }
    if (!T.Idle()) return;
    static std::string name0; static int added = -1;
    switch (T.step++) {
    case 0: A.page = P_DEVICE; Connect(true); T.wait = 10; break;
    case 1: T.Ok(A.connected && A.files.size() == 33, "connected to the simulator, 33 files (" + std::to_string(A.files.size()) + ")"); Shot("t0-device.png"); break;
    case 2: A.page = P_TRACKS; T.Ok(A.tr[0].s.p.name[0] != 0 && TrackNodes(0) > 0, "track 1 from the FM-1: " + Name12(A.tr[0].s.p.name)); name0 = Name12(A.tr[1].s.p.name); T.wait = 3; break;
    case 3: Shot("t1-tracks.png"); Tap({ 16 + 316 + 12 + 60, 68 + 236 + 20 }); break;    // DICE on track 2
    case 4: T.Ok(Name12(A.tr[1].s.p.name) != name0, "DICE on track 2: " + name0 + " -> " + Name12(A.tr[1].s.p.name)); break;
    case 5: {                                                            // PATCH: a node added and wired into outlet~
        A.page = P_PATCH; A.cur = 0; AddNode(0);
        patch_t& p = A.tr[0].s.p; added = g_sel; int out = -1;
        for (int j = 0; j < NNODE; j++) if (p.node[j].type == NT_OUT) out = j;
        T.Ok(added >= 0 && out >= 0, F("a node added (N%d), the outlet~ is N%d", added + 1, out + 1));
        if (added >= 0 && out >= 0) {                                    // wired with the finger: outlet to inlet B
            Rectangle o = Outlet(Box(0, added)), in = Inlet(Box(0, out), 1);
            ui::fakeOn = true; ui::fakePos = { o.x + 8, o.y + 3 }; ui::fakePhase = 1; T.drag = true;
            T.wait = 0; T.step = 50; (void)in;
        }
        break;
    }
    case 50: { int out = -1; patch_t& p = A.tr[0].s.p; for (int j = 0; j < NNODE; j++) if (p.node[j].type == NT_OUT) out = j;
        Rectangle in = Inlet(Box(0, out), 1); ui::fakeOn = true; ui::fakePhase = 3; ui::fakePos = { in.x + 8, in.y + 3 }; T.step = 51; break; }
    case 51: ui::fakePhase = 2; T.step = 52; break;                      // let go over the inlet
    case 52: { int out = -1; patch_t& p = A.tr[0].s.p; for (int j = 0; j < NNODE; j++) if (p.node[j].type == NT_OUT) out = j;
        T.Ok(out >= 0 && p.node[out].src[1] == SRC_NODE0 + added, F("the cable drawn by hand: N%d -> outlet~ B (%d)", added + 1, out >= 0 ? p.node[out].src[1] : -1));
        g_tab = 0; T.step = 6; T.wait = 2; break; }
    case 6: Shot("t2-patch.png"); SendTrack(0); break;
    case 7: { Bytes mine((uint8_t*)&A.tr[0].s, (uint8_t*)&A.tr[0].s + sizeof(sound_t)); auto keep = std::make_shared<Bytes>(mine);
        GetFile("track1.wsnd", [keep](const Bytes& b) { T.Ok(b == *keep, "the edited sound is the FM-1's track 1 now (read back the same)"); }, true);
        Dev("run 300"); Dev("shot " + T.Wsl(T.dir) + "/d1-fm1-patch.png"); break; }
    case 8: {                                                            // RECIPES: BEAT from MODAL + CODEC only
        A.page = P_RECIPES; A.rcpRole = 0; recipe_t& R = A.rcp.r[0]; RecipeDefaults(R); R.on = 1; R.src[RS_MODAL] = 9; R.fx[FX_CODEC] = 9; SaveRecipes();
        PutFile("recipes.wrcp", Bytes((uint8_t*)&A.rcp, (uint8_t*)&A.rcp + sizeof A.rcp)); T.wait = 2; break; }
    case 9: { Tap({ 848 + 200, 420 + 20 }); break; }                     // ROLL FOUR
    case 10: { bool all = A.tries.size() == 4; for (auto& s : A.tries) all = all && s.p.slot[SL_FX].type == FX_CODEC; T.Ok(all, "four tries here, each with the CODEC");
        Dev("expect track 0"); Dev("turn 2 1"); Dev("run 100"); std::string r = Dev("expect node32 1");
        T.Ok(r.find("  ok") != std::string::npos, "the FM-1's dice follow the recipe sent: " + r.substr(0, r.find('\n'))); Shot("t3-recipes.png"); break; }
    case 11: {                                                           // SAMPLES: a WAV in, slot 2
        std::vector<float> x(22050); for (size_t i = 0; i < x.size(); i++) x[i] = 0.7f * sinf(6.2832f * (200 + 1800 * i / 22050.0f) * i / 44100.0f) * (1 - i / 22050.0f);
        PlatPushPicked(WavWrite(x, 44100), "testchirp.wav"); TakePicked(); A.smpSel = 1; g_imp.rate = 2; T.wait = 2; break; }
    case 12: { T.Ok(g_imp.on && A.page == P_SAMPLES, "a WAV opened for import");
        Import keep = g_imp; BreakAuto();                                  // MAKE IT A BREAK: kind, root, whole
        T.Ok(g_imp.kind == SK_BREAK && g_imp.root == 48 && ImportMake().d.size() <= SMP_USER_FRAMES, "MAKE IT A BREAK: BREAK, C3, fits a slot");
        g_imp = keep;
        int brk = 0; core_recipes(nullptr); core_style(ST_JUNGLE);           // STYLE JUNGLE (no recipe on): BEAT rolls breaks
        for (int i = 0; i < 12; i++) { sound_t s{}; core_dice(&s, 0, 777u + i * 31u); brk += s.made == RS_BREAK + 1; }
        int grp = 0;                                                         // RAVE KEYS VOX BREAKS: their own sources
        static const uint32_t OWN[4] = { 1u << RS_HOOVER | 1u << RS_REESE | 1u << RS_STAB | 1u << RS_SAW | 1u << RS_FM | 1u << RS_SQUARE,
            1u << RS_PIANO | 1u << RS_STAB | 1u << RS_PLUCK | 1u << RS_MODAL | 1u << RS_WTBL | 1u << RS_FM | 1u << RS_STRING,
            1u << RS_VOX | 1u << RS_VOICE | 1u << RS_SLICE | 1u << RS_GRAIN | 1u << RS_SAMPLE,
            1u << RS_BREAK | 1u << RS_SLICE | 1u << RS_DROP | 1u << RS_SAMPLE };
        for (int r = R_RAVE; r <= R_BREAKS; r++) for (int i = 0; i < 4; i++) { sound_t s{}; core_dice(&s, r, 91u + i * 17u + r); grp += s.role == r && s.made && (OWN[r - R_RAVE] >> (s.made - 1) & 1u); }
        core_style(ST_EXPERIMENTAL); core_recipes(&A.rcp);
        T.Ok(grp == 16, "RAVE, KEYS, VOX, BREAKS: " + std::to_string(grp) + " of 16 dice from their own sources");
        T.Ok(brk >= 4, "STYLE JUNGLE: " + std::to_string(brk) + " of 12 BEAT dice made a BREAK");
        {                                                               // a held box (phase 8): a biquad~ outlives five dice
            sound_t s{}; core_dice(&s, R_LEAD, 4242u); int kept = 0;
            node_t bq{}; bq.type = NT_BIQUAD; bq.src[0] = SRC_NODE0; bq.val[0] = 64; bq.val[1] = 77; bq.val[2] = 90; bq.rsv = 4;
            s.p.node[3] = bq; s.p.lock[0] = 1u << 3;
            for (int i = 0; i < 5; i++) { core_dice(&s, R_LEAD, 500u + i * 7u); kept += s.p.node[3].type == NT_BIQUAD && s.p.node[3].val[1] == 77 && s.p.node[3].rsv == 4 && node_locked(&s.p, 3); }
            T.Ok(kept == 5, "a held biquad~ through 5 dice: " + std::to_string(kept) + " of 5");
            sound_t e{}; core_dice(&e, R_EXPER, 1234u);         // EXPERIMENTAL: a seed for its keys' variants
            uint32_t a = eng_vx_sig(&e.p, 60), b2 = eng_vx_sig(&e.p, 64);
            T.Ok(e.role == R_EXPER && e.p.rsv && a != b2 && a == eng_vx_sig(&e.p, 60), "EXPERIMENTAL: a variant a key, the same again");
            cr_img_t c1, c2; cr_make(&c1, cr_seed(e.p.name, 12), 500, 0); cr_make(&c2, cr_seed(e.p.name, 12), 500, 0);
            int filled = 0; for (int j = 0; j < CR_H; j++) for (int i = 0; i < CR_W; i++) filled += c1.px[j][i] != 0;
            T.Ok(!memcmp(&c1, &c2, sizeof c1) && filled > 60, "its creature: the same from its name (" + std::to_string(filled) + " px)");
        } }
        Shot("t4a-import.png"); Tap({ 718 + 260, 540 + 25 }); break;  // SEND TO SLOT 2
    case 13: { T.wait = 1; RefreshFiles();                             // a Pure Data patch opened: into track 3
        std::string pd = "#N canvas 0 50 450 300 12;\n#X obj 30 30 r note;\n#X obj 30 60 osc~;\n#X obj 30 90 lop~ 800;\n"
                         "#X obj 30 120 *~ 0.3;\n#X obj 30 150 dac~;\n#X msg 200 30 bang;\n#X obj 200 60 metro 100;\n#X text 200 90 a comment\\; here;\n"
                         "#X connect 0 0 1 0;\n#X connect 1 0 2 0;\n#X connect 2 0 3 0;\n#X connect 3 0 4 0;\n#X connect 3 0 4 1;\n#X connect 5 0 6 0;\n";
        A.cur = 2; PlatPushPicked(Bytes(pd.begin(), pd.end()), "testpatch.pd"); TakePicked();
        const patch_t& p = A.tr[2].s.p; int used = 0; for (auto& n : p.node) used += n.type != 0;
        T.Ok(used == 5 && p.node[4].type == NT_METRO && p.node[0].type == NT_SINE && p.node[0].src[0] == SRC_NOTE && p.node[1].type == NT_LOP && p.node[1].src[0] == SRC_NODE0 &&
             p.node[2].type == NT_MUL && p.node[2].src[0] == SRC_NODE0 + 1 && p.node[3].type == NT_OUT && p.node[3].src[0] == SRC_NODE0 + 2 &&
             p.node[3].src[1] == SRC_NODE0 + 2 && p.slot[SL_OSCA].type == OA_PATCH && A.page == P_PATCH && A.msg.find("msg") != std::string::npos,   // [metro] is one now (phase 8)
             "a .pd made into a PATCH: " + A.msg);
        {   // SuperCollider code (phase 11): a SynthDef read into nodes, on its own sound
            sound_t sc = A.tr[2].s; int amp = -1;
            const char* code = "SynthDef(\\bell, { |freq = 440, amp = 0.3, gate = 1|\n"
                               "  var exc = Dust.ar(3) * 0.5; // a comment\n"
                               "  var sig = Ringz.ar(exc, freq * 2, 0.4) + Gendy1.ar(minfreq: 100, maxfreq: 300, mul: 0.2);\n"
                               "  sig = RLPF.ar(sig, LFNoise1.kr(0.5).range(400, 3000), 0.2).tanh;\n"
                               "  sig = sig * EnvGen.kr(Env.perc(0.01, 1), gate, doneAction: 2);\n"
                               "  Out.ar(0, Pan2.ar(sig * amp, 0));\n}).add;";
            PdResult r = ScImport(code, sc, &amp);
            int has[NNT] = {}; for (auto& n : sc.p.node) has[n.type]++;
            const node_t* rz = nullptr; for (auto& n : sc.p.node) if (n.type == NT_RINGZ) rz = &n;
            T.Ok(r.error.empty() && has[NT_DUST] == 1 && has[NT_RINGZ] == 1 && has[NT_GENDY] == 1 && has[NT_VCF] == 1 && has[NT_LFNOISE] == 1 &&
                 has[NT_TANH] == 1 && has[NT_OUT] == 1 && amp == AM_PERC && rz && rz->src[1] == SRC_NOTE && r.skipped.empty(),
                 F("SuperCollider code made into a PATCH: %d nodes, %d cables, %d left out", r.nodes, r.wires, (int)r.skipped.size()));
            PdResult bad = ScImport("{ Klank.ar(`[[800], nil, [1]], Impulse.ar(2)) }.play", sc);
            PdResult none = ScImport("\"hello\".postln;", sc);
            T.Ok(!bad.skipped.empty() && !none.error.empty(), "SuperCollider code it has no equal for: left out and said (" + none.error + ")");
            A.cur = 0; PlatPushPicked(Bytes(code, code + strlen(code)), "bell.scd"); TakePicked(); A.cur = 2;
            T.Ok(A.tr[0].s.p.slot[SL_OSCA].type == OA_PATCH && !memcmp(A.tr[0].s.p.name, "BELL", 4) && A.msg.find("all of it") != std::string::npos,
                 "a .scd opened: into track 1 (" + A.msg + ")");
            A.page = P_PATCH;
        }
        break; }
    case 14: { FileInfo* f = FileOf("sample2.wsmp"); T.Ok(f && f->size > 1000, "sample2.wsmp on the FM-1: " + std::to_string(f ? f->size : 0) + " bytes"); Shot("t4b-pd.png"); A.page = P_SAMPLES; T.wait = 2; break; }
    case 15: Shot("t4-samples.png"); A.page = P_MASCOTS; A.mascSel = 2; for (auto& f : A.masc[2].frames) for (int i = 0; i < 64; i++) f[i] = 10; A.mascCustom[2] = true; T.wait = 2; break;
    case 16: Shot("t5-mascots.png"); PutFile("mascot3.wsp", WspWrite(A.masc[2])); break;
    case 17: Dev("run 300"); Dev("shot " + T.Wsl(T.dir) + "/d2-fm1-mascot.png"); RefreshFiles(); break;
    case 18: { FileInfo* f = FileOf("mascot3.wsp"); T.Ok(f && f->size == WspWrite(A.masc[2]).size(), "mascot3.wsp on the FM-1"); A.page = P_BANKS; for (int b = 0; b < 4; b++) GetBank(b); break; }
    case 19: A.bankSel = 0; A.bank[0][0].s = A.tr[0].s; A.bank[0][0].used = true; A.bank[0][3].s = A.tr[1].s; A.bank[0][3].used = true;
        PutFile("bank1.wbank", BankBytes(0)); break;
    case 20: for (auto& s : A.bank[0]) s = BankSlot{}; GetBank(0); break;
    case 21: T.Ok(A.bank[0][0].used && A.bank[0][3].used && !memcmp(&A.bank[0][3].s, &A.tr[1].s, sizeof(sound_t)), "bank 1 written and read back (slots 1 and 4)"); T.wait = 2; break;
    case 22: Shot("t6-banks.png"); DevTap(9); DevTap(9); DevTap(7); RefreshFiles(); break;   // on the FM-1: SEQ, SEQ, SAVE: song 1
    case 23: { FileInfo* f = FileOf("song1.wsong"); T.Ok(f && f->size > 1000, "song1 saved on the FM-1's panel: " + std::to_string(f ? f->size : 0) + " bytes");
        A.page = P_SONGS; GetFile("song1.wsong", [](const Bytes& b) { A.song[0].data = b; ParseSong(A.song[0]); }, true); break; }
    case 24: { T.Ok(A.song[0].there, "song 1 read: " + A.song[0].name); A.songSel = 0; Tap({ 28 + 145, 568 + 22 }); break; }   // KEEP IN THE LIBRARY
    case 25: { ScanLib(); T.Ok(!A.lib.empty(), "kept in the library: " + (A.lib.empty() ? std::string("-") : A.lib.back())); A.libSel = (int)A.lib.size() - 1; A.songSel = 4; Tap({ 658 + 297, 568 + 22 }); break; }  // to slot 5
    case 26: RefreshFiles(); T.wait = 2; break;
    case 27: { FileInfo* f = FileOf("song5.wsong"); T.Ok(f && f->size == A.song[0].size, "the song sent to slot 5 (the FM-1 checked its sum)"); Shot("t7-songs.png"); break; }
    case 28: { A.page = P_TRACKS; T.meterMax = 0; core_note(0, 60, 110); T.wait = 20; break; }
    case 29: { T.Ok(T.meterMax > 0, "the sound plays here (meter up to " + std::to_string(T.meterMax) + ")"); core_note(0, 60, 0); A.playing = true; core_play(1); T.wait = 60; break; }
    case 30: Shot("t8-play.png"); A.playing = false; core_play(0); A.page = P_DEVICE; Tap({ 36 + 135, 456 + 22 }); break;     // BACK UP ALL
    case 31: { int n = 0; std::error_code e; for (auto& d : fs::recursive_directory_iterator(fs::path(DataPath("backups/x")).parent_path(), e)) n += d.is_regular_file(); T.Ok(n >= 10, "backup files written: " + std::to_string(n)); T.wait = 2; break; }
    case 32: Shot("t9-backup.png"); break;
    default: {
        T.log += T.fails ? "EXPECTATIONS FAILED\n" : "all ok\n";
        SaveBytes(T.dir + "/test.log", Bytes(T.log.begin(), T.log.end()));
        TraceLog(LOG_INFO, "TEST %s (%d failed)", T.fails ? "FAILED" : "all ok", T.fails);
        Disconnect(); CloseWindow(); exit(T.fails ? 1 : 0);
    }
    }
}

// ------------------------------------------------------------------ main ---
int main(int argc, char** argv) {
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--test" && i + 1 < argc) { T.on = true; T.dir = argv[++i]; }
        else if (a == "--sim" && i + 1 < argc) A.simCmd = argv[++i];
        else if (a == "--cards" && i + 1 < argc) { T.on = true; T.dir = argv[++i]; T.cards = true; }
    }
    SetTraceLogLevel(T.on ? LOG_INFO : LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT | (T.on ? FLAG_WINDOW_UNFOCUSED : 0));
    InitWindow(T.on ? 640 : 1280, T.on ? 360 : 720, "Warehouse Planet");
    if (T.on) { SetWindowPosition(8, 40); fs::create_directories(T.dir); }
    SetTargetFPS(60);
    g_rt = LoadRenderTexture(CW, CH);
    SetTextureFilter(g_rt.texture, TEXTURE_FILTER_POINT);
    ui::font = WbFont();
    core_init();
    { Bytes b; if (LoadBytes(DataPath("recipes.wrcp"), b) && RecipesFrom(b, A.rcp)) {}
      else for (auto& r : A.rcp.r) RecipeDefaults(r);
      core_recipes(&A.rcp); }
    static const int ROLE0[NTRACK] = { R_BEAT, R_GLITCH, R_LEAD, R_DRONE };
    for (int t = 0; t < NTRACK; t++) { core_dice(&A.tr[t].s, ROLE0[t], Seed() + t); Apply(t, false); BuiltIn(t); }
    core_harmony(A.key, A.mode, A.tempo);
    if (T.cards) { int r = CardsSelfTest(T.dir); fflush(stdout); CloseWindow(); return r; }
    InitAudioDevice();
    SetAudioStreamBufferSizeDefault(1024);
    AudioStream st = LoadAudioStream(44100, 32, 2);
    SetAudioStreamCallback(st, AudioCb);
    PlayAudioStream(st);
    while (!WindowShouldClose()) {
        float sc = std::min(GetScreenWidth() / (float)CW, GetScreenHeight() / (float)CH);
        float ox = (GetScreenWidth() - CW * sc) / 2, oy = (GetScreenHeight() - CH * sc) / 2;
        Vector2 mp = GetMousePosition();
        ui::wheel = GetMouseWheelMove();
        ui::Begin({ (mp.x - ox) / sc, (mp.y - oy) / sc }, IsMouseButtonDown(MOUSE_BUTTON_LEFT));
        if (A.link) A.wk.Pump();
        if (A.link && !A.link->Alive()) { Disconnect(); Say("the connection is gone", true); }
        for (int t = 0; t < NTRACK; t++) if (A.tr[t].liveAt && GetTime() > A.tr[t].liveAt && A.wk.Pending() == 0) { A.tr[t].liveAt = 0; SendTrack(t, true); }
#ifndef __ANDROID__
        if (IsFileDropped()) { FilePathList fl = LoadDroppedFiles(); for (unsigned i = 0; i < fl.count; i++) { Bytes b; if (LoadBytes(fl.paths[i], b)) PlatPushPicked(b, fs::path(fl.paths[i]).filename().string()); } UnloadDroppedFiles(fl); }
#endif
        TakePicked();
        // undo for the PATCH page's edits (a sound changed by a drag: kept once, when it began)
        static sound_t before; static bool editing = false;
        if (ui::pressed && A.page == P_PATCH) { before = A.tr[A.cur].s; editing = true; }
        static double introUntil = T.on ? 0 : GetTime() + 2.5;
        if (introUntil && (GetTime() > introUntil || ui::pressed || GetKeyPressed())) introUntil = 0;
        if (introUntil) {                                 // the title (gen/art_builtin.h: Art Base's), as the FM-1 boots
            static Texture2D title{};
            if (!title.id) {
                Image im = GenImageColor(TITLE_W, TITLE_H, BLANK);
                for (int y = 0; y < TITLE_H; y++)
                    for (int x = 0; x < TITLE_W; x++) {
                        uint8_t bb = TITLE_PX[(y * TITLE_W + x) >> 1], ix = (x & 1) ? bb & 15 : bb >> 4;
                        if (!ix) continue;
                        uint32_t c = From565(TITLE_PAL[ix]);
                        ImageDrawPixel(&im, x, y, { (unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c, 255 });
                    }
                title = LoadTextureFromImage(im); UnloadImage(im);
                SetTextureFilter(title, TEXTURE_FILTER_POINT);
            }
            BeginTextureMode(g_rt);
            ClearBackground(C_BG);
            float k = 4;
            DrawTextureEx(title, { (CW - TITLE_W * k) / 2, (CH - TITLE_H * k) / 2 - 30 }, 0, k, WHITE);
            TextC("ROLL  MUTATE  EVOLVE", { 0, (CH + TITLE_H * k) / 2 - 10, (float)CW, 40 }, 20, C_MUTE);
            EndTextureMode();
            ui::End();
            BeginDrawing(); ClearBackground(BLACK);
            DrawTexturePro(g_rt.texture, { 0, 0, (float)CW, -(float)CH }, { ox, oy, CW * sc, CH * sc }, { 0, 0 }, 0, WHITE);
            EndDrawing();
            continue;
        }
        BeginTextureMode(g_rt);
        ClearBackground(C_BG);
        TitleBar({ 0, 0, CW, 58 });          // the screen's title bar, a copper bar under it
        Copper({ 0, 58, CW, 6 }, ROLE_COL[(int)(GetTime() * 0.5) % 4]);
        DrawRectangle(8, 6, 144, 46, C_BG); Bevel({ 8, 6, 144, 46 }, true);
        Text("WAREHOUSE", 14, 9, 20, ROLE_COL[2]); Text("PLANET", 14, 30, 20, ROLE_COL[0]);
        static const Color PC[NPAGE] = { ROLE_COL[0], C_TXT, C_TXT, ROLE_COL[4], ROLE_COL[3], ROLE_COL[3], ROLE_COL[1], ROLE_COL[2], ROLE_COL[5] };
        int pg = Tabs({ 160, 8, 1000, 42 }, PAGE_NAME, NPAGE, A.page, PC, 20);
        if (pg != A.page) { A.page = pg; core_all_off(); }
        DrawCircle(1200, 29, 9, A.connected ? ROLE_COL[0] : C_RED);
        Text(A.connected ? "FM-1" : "OFF", 1214, 22, 10, A.connected ? ROLE_COL[0] : C_RED);
        switch (A.page) {
        case P_DEVICE: PageDevice(); break;
        case P_TRACKS: PageTracks(); break;
        case P_PATCH: PagePatch(); break;
        case P_RECIPES: PageRecipes(); break;
        case P_BANKS: PageBanks(); break;
        case P_SONGS: PageSongs(); break;
        case P_SAMPLES: PageSamples(); break;
        case P_CARDS: PageCards(); break;
        default: PageMascots(); break;
        }
        TitleBar({ 0, CH - 26, CW, 26 });
        std::string now = A.connected ? A.wk.Now() : "";
        if (!now.empty()) { DrawRectangle(8, CH - 22, (int)TextW((now + "...").c_str(), 10) + 8, 18, C_BAR); Text((now + "...").c_str(), 12, CH - 18, 10, C_LO); DrawRectangle(300, CH - 18, (int)(200 * A.wk.progress), 8, ROLE_COL[2]); }
        else if (GetTime() - A.msgAt < 8) { DrawRectangle(8, CH - 22, (int)TextW(A.msg.c_str(), 10) + 8, 18, C_BAR); Text(A.msg.c_str(), 12, CH - 18, 10, A.msgBad ? Color{ 170, 0, 0, 255 } : C_LO); }
        EndTextureMode();
        if (ui::released && editing) { editing = false; if (memcmp(&before, &A.tr[A.cur].s, sizeof(sound_t)) && (A.tr[A.cur].undo.empty() || memcmp(&A.tr[A.cur].undo.back(), &before, sizeof(sound_t)))) PushUndo(A.cur, before); }
        ui::End();
        BeginDrawing();
        ClearBackground(BLACK);
        DrawTexturePro(g_rt.texture, { 0, 0, (float)CW, -(float)CH }, { ox, oy, CW * sc, CH * sc }, { 0, 0 }, 0, WHITE);
        EndDrawing();
        if (T.on) { T.meterMax = std::max(T.meterMax, core_meter(0)); TestStep(); }
    }
    if (A.link) Disconnect();
    UnloadAudioStream(st);
    CloseAudioDevice();
    CloseWindow();
    return 0;
}
