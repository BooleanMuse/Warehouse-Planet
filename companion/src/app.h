// SPDX-License-Identifier: MPL-2.0
// Warehouser Companion: what the app holds (four tracks, recipes, banks, songs, samples, mascots, the FM-1 link)
// and the moves every page shares. Part of main.cpp's build.
#pragma once
#include <filesystem>
#include <fstream>
#include <map>
#include <ctime>
#include <memory>
#include "core.h"
#include "ui_defs.h"
#include "creature.h"
#include "gen/art_builtin.h"
#include "link.h"
#include "media.h"
#include "ui.h"

namespace fs = std::filesystem;
using namespace ui;

// ------------------------------------------------------- platform glue ---
std::string PlatDataDir();                         // where the app keeps its files
std::string PlatShownDir();                        // where a person finds exports (a path to show)
void PlatPick(int kind);                           // 0 a WAV, 1 a PNG, 2 a .pd: the file comes back through PlatPicked
bool PlatPicked(Bytes& data, std::string& name);
void PlatPushPicked(const Bytes& data, const std::string& name);

static const char* const PD_OBJ[NNT] = { "", "osc~", "saw~", "pulse~", "phasor~", "noise~", "dust~", "sah~",
    "logistic~", "lorenz~", "bytebeat~", "+~", "*~", "mix~", "tanh~", "fold~", "wrap~", "crush~", "abs~", "lop~",
    "hip~", "bp~", "vcf~", "delread~", "adsr~", "decay~", "slew~", "mtof~", "outlet~", "tabplay~", "slice~", "grain~", "modal~",
    "pluck~", "vowel~", "wtbl~", ">~", "count~", "super~", "organ~", "piano~", "vox~", "break~",
    "-~", "/~", "min~", "max~", "clip~", "pow~", "exp~", "log~", "sqrt~", "cos~", "sig~", "dbtorms~", "%~", "samphold~", "rpole~", "rzero~", "biquad~", "bob~", "slop~", "cpole~", "rzero_rev~", "vd~", "line~", "vline~", "threshold~", "env~", "bonk~", "metro", "random", "drunk", "delay", "spigot", "tabread4~", "tabosc4~", "lrshift~", "sigmund~", "fexpr~", "ftom~", "select", "moses",
    "paf~", "freqshift~", "blow~", "pitchshift~", "henon~", "reverse~", "shatter~", "glitch~", "melt~",
    "gendy~", "maps~", "ringz~", "blip~", "formant~", "lfnoise~" };
static const char* const PD_SRC[NSRC - SRC_NOTE] = { "r note", "r gate", "r vel", "r press", "r rand", "r k1", "r k2",
    "r k3", "r k4", "r lfo1", "r lfo2", "r env1", "r env2", "inlet~" };
static const char* const RS_NAME[NRS] = { "SAMPLE", "SLICE", "GRAIN", "DROP", "MODAL", "PLUCK", "VOICE", "WTBL", "FM",
    "SAW", "SQUARE", "STRING", "CHAOS", "NOISE", "HOOVER", "REESE", "STAB", "PIANO", "VOX", "BREAK",
    "TABLE", "EARS", "MATH", "BLOW" };
static const char* const FX_NAME[NFX] = { "DRY", "ECHO", "COMB", "DECIM", "STUT", "RING", "CODEC", "CHORUS", "PHASER" };
static const char* const CH_NAME[7] = { "DIRT", "FILTER", "FEEDBACK", "CHOP", "LAYER", "BUSY", "WANDER" };
static const char* const CH_HELP[7] = { "shapers: fold, crush, tanh", "filters after the source", "cables back (loops)",
    "ratchets: chopped hits", "a second voice under it", "steps that fire (PLAY)", "how far notes jump" };
static const char* const DIV_TXT[4] = { "1/16", "1/8", "1/4", "BAR" };
static const uint8_t DIV_VAL[4] = { 1, 2, 4, 16 };
static const char* const CURVE_TXT[NBC] = { "LIN", "FOLD", "STEP", "SQ" };
static const char* const PAGE_NAME[9] = { "FM-1", "TRACKS", "PATCH", "RECIPES", "BANKS", "SONGS", "SAMPLES", "MASCOTS", "CARDS" };
enum { P_DEVICE, P_TRACKS, P_PATCH, P_RECIPES, P_BANKS, P_SONGS, P_SAMPLES, P_MASCOTS, P_CARDS, NPAGE };

struct Track {
    sound_t s{};
    int level = 100, pan = 64;
    std::vector<sound_t> undo;
    Vector2 pos[NNODE]{};
    bool laid = false;
    double liveAt = 0;                    // LIVE: when it goes to the FM-1
};
struct BankSlot { sound_t s{}; bool used = false; };
struct DevSong { bool there = false; std::string name; int tempo = 0, key = 0, mode = 0; uint32_t size = 0; Bytes data; };

struct App {
    int page = P_TRACKS, cur = 0;
    Track tr[NTRACK];
    recipes_t rcp{};
    int rcpRole = 0;
    std::vector<sound_t> tries;           // RECIPES: TRY's four
    int key = 0, mode = 3, tempo = 60, style = 0;
    bool live = false, playing = false;
    // the FM-1
    Link* link = nullptr;
    Worker wk;
    bool connected = false;
    DevInfo info;
    std::vector<FileInfo> files;
    std::string simCmd;                   // the simulator's command line (PC)
    // banks, songs, samples, mascots
    BankSlot bank[4][8]; bool bankGot[4] = {}, bankDirty[4] = {}; int bankSel = 0;
    DevSong song[8]; int songSel = 0, libSel = -1; std::vector<std::string> lib;
    SlotSample smp[8]; bool smpGot[8] = {}; int smpSel = 0;
    Sprite masc[4]; bool mascCustom[4] = {}; int mascSel = 0;
    // the status line
    std::string msg; double msgAt = 0; bool msgBad = false;
    uint32_t seed = 0x9E3779B9u;
    int pianoOct = 4; int held[NTRACK] = { -1, -1, -1, -1 };
};
inline App A;

inline uint32_t Seed() { A.seed ^= (uint32_t)(GetTime() * 1e6); A.seed ^= A.seed << 13; A.seed ^= A.seed >> 17; A.seed ^= A.seed << 5; return A.seed; }
inline void Say(const std::string& m, bool bad = false) { A.msg = m; A.msgAt = GetTime(); A.msgBad = bad; TraceLog(LOG_INFO, "SAY: %s", m.c_str()); }
inline std::string Name12(const char* n) { return std::string(n, strnlen(n, 12)); }
// a sound's creature and graffiti tag, in place of its name (the FM-1's own, ../app/creature.h)
inline void Creature(const char* name, float x, float y, float sc, int level) {
    static cr_img_t im; cr_make(&im, cr_seed(name, 12), (uint32_t)(GetTime() * 1000.0), level);
    for (int j = 0; j < CR_H; j++) for (int i = 0; i < CR_W; i++) if (im.px[j][i]) {
        const uint8_t* c = im.rgb[im.px[j][i]];
        DrawRectangle((int)(x + i * sc), (int)(y + j * sc), (int)sc, (int)sc, Color{ c[0], c[1], c[2], 255 });
    }
}
inline void TagDraw(const char* name, float x, float y, int w, int h, float sc) {
    tag_make(cr_seed(name, 12), w, h);
    for (int j = 0; j < tag_h; j++) for (int i = 0; i < tag_w; i++) if (tag_px[j][i]) {
        const uint8_t* c = tag_rgb[tag_px[j][i]];
        DrawRectangle((int)(x + i * sc), (int)(y + j * sc), (int)sc, (int)sc, Color{ c[0], c[1], c[2], 255 });
    }
}

// ----------------------------------------------------------------- files ---
inline std::string DataPath(const std::string& sub) { fs::path p = fs::path(PlatDataDir()) / sub; std::error_code e; fs::create_directories(p.parent_path(), e); return p.string(); }
inline bool SaveBytes(const std::string& path, const Bytes& b) { std::error_code e; fs::create_directories(fs::path(path).parent_path(), e); std::ofstream f(path, std::ios::binary); f.write((const char*)b.data(), b.size()); return (bool)f; }
inline bool LoadBytes(const std::string& path, Bytes& b) { std::ifstream f(path, std::ios::binary); if (!f) return false; b.assign(std::istreambuf_iterator<char>(f), {}); return true; }
inline std::string Stamp() { time_t t = time(nullptr); char b[32]; strftime(b, sizeof b, "%Y%m%d-%H%M%S", localtime(&t)); return b; }

// ---------------------------------------------------------------- tracks ---
inline void Apply(int t, bool toDevice = true) {
    core_track(t, &A.tr[t].s, A.tr[t].level, A.tr[t].pan);
    if (toDevice && A.live && A.connected) A.tr[t].liveAt = GetTime() + 0.25;
}
inline void PushUndo(int t, const sound_t& s) {
    auto& u = A.tr[t].undo;
    u.push_back(s);
    if (u.size() > 40) u.erase(u.begin());
}
inline void Undo(int t) {
    auto& u = A.tr[t].undo;
    if (u.empty()) { Say("nothing to undo"); return; }
    A.tr[t].s = u.back(); u.pop_back(); A.tr[t].laid = false; Apply(t); Say("undone");
}
inline void Dice(int t, int role) {
    PushUndo(t, A.tr[t].s);
    core_dice(&A.tr[t].s, role, Seed());
    A.tr[t].laid = false;
    Apply(t);
    Say(F("track %d: %s, a new %s", t + 1, Name12(A.tr[t].s.p.name).c_str(), ROLE_NAME[role]));
}
inline void Mutate(int t, int amount) {
    PushUndo(t, A.tr[t].s);
    core_mutate(&A.tr[t].s, amount, Seed());
    char* n = A.tr[t].s.p.name; core_name_mut(n, 1, Seed());
    Apply(t);
    Say(F("track %d mutated: %s", t + 1, Name12(n).c_str()));
}
inline void SaveRecipes() {
    A.rcp.magic = RCP_MAGIC; A.rcp.size = sizeof(recipes_t);
    SaveBytes(DataPath("recipes.wrcp"), Bytes((uint8_t*)&A.rcp, (uint8_t*)&A.rcp + sizeof A.rcp));
    core_recipes(&A.rcp);
}
inline void RecipeDefaults(recipe_t& r) {   // (SC let in or not stays: it is not the recipe's)
    uint8_t scon = r.scon, scfx = r.scfx; memset(&r, 0, sizeof r); r.dirt = r.filt = r.fb = r.chop = r.layer = r.busy = r.wander = 64;
    r.scon = scon; r.scfx = scfx; }

// ------------------------------------------------------------ the FM-1 ---
inline int FileIdx(const std::string& name) { for (auto& f : A.files) if (f.name == name) return f.index; return -1; }
inline FileInfo* FileOf(const std::string& name) { for (auto& f : A.files) if (f.name == name) return &f; return nullptr; }
inline bool Need() { if (!A.connected) { Say("connect the FM-1 first (the FM-1 page)", true); return false; } return true; }
// a file read off the FM-1 by name, its bytes to done
inline void GetFile(const std::string& name, std::function<void(const Bytes&)> done, bool quiet = false) {
    if (!Need()) return;
    int i = FileIdx(name);
    if (i < 0) { Say("the FM-1 has no " + name, true); return; }
    auto data = std::make_shared<Bytes>();
    A.wk.Add("reading " + name, [i, data](Client& c, std::string&) { return c.Read(i, *data, [](float p) { A.wk.progress = p; }); },
             [name, data, done, quiet](bool ok, const std::string& m) { if (!ok) { Say(name + ": " + m, true); return; } if (!quiet) Say(name + ": " + std::to_string(data->size()) + " bytes"); done(*data); });
}
inline void PutFile(const std::string& name, const Bytes& b, std::function<void()> done = nullptr, bool quiet = false) {
    if (!Need()) return;
    int i = FileIdx(name);
    if (i < 0) { Say("the FM-1 has no " + name, true); return; }
    A.wk.Add("sending " + name, [i, b](Client& c, std::string&) { return c.Write(i, b, [](float p) { A.wk.progress = p; }); },
             [name, done, quiet, n = b.size()](bool ok, const std::string& m) { if (!ok) { Say(name + ": " + m, true); return; } if (!quiet) Say(name + " sent (" + std::to_string(n) + " bytes, checked)"); if (done) done(); });
}
inline void DelFile(const std::string& name, std::function<void()> done = nullptr) {
    if (!Need()) return;
    int i = FileIdx(name);
    if (i < 0) return;
    A.wk.Add("emptying " + name, [i](Client& c, std::string&) { return c.Delete(i); },
             [name, done](bool ok, const std::string& m) { if (!ok) { Say(name + ": " + m, true); return; } Say(name + " emptied"); if (done) done(); });
}
inline void RefreshFiles(std::function<void()> done = nullptr) {
    if (!A.connected) return;
    auto out = std::make_shared<std::vector<FileInfo>>();
    A.wk.Add("listing files", [out](Client& c, std::string&) { return c.Files(*out); },
             [out, done](bool ok, const std::string& m) { if (!ok) { Say(m, true); return; } A.files = *out; if (done) done(); });
}
inline void SendTrack(int t, bool quiet = false) {
    Bytes b((uint8_t*)&A.tr[t].s, (uint8_t*)&A.tr[t].s + sizeof(sound_t));
    PutFile("track" + std::to_string(t + 1) + ".wsnd", b, nullptr, quiet);
}
inline void GetTrack(int t) {
    GetFile("track" + std::to_string(t + 1) + ".wsnd", [t](const Bytes& b) {
        if (b.size() != sizeof(sound_t)) { Say("not a sound of this version", true); return; }
        PushUndo(t, A.tr[t].s);
        memcpy(&A.tr[t].s, b.data(), sizeof(sound_t));
        A.tr[t].laid = false; Apply(t, false);
        Say(F("track %d from the FM-1: %s", t + 1, Name12(A.tr[t].s.p.name).c_str()));
    }, true);
}
void Disconnect();
void Connect(bool sim);
