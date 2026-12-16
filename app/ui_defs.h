/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSE PLANET: what the screen calls each slot, type and knob, and how a knob's value reads. App side only. */
#pragma once
#include "dsp/patch.h"

enum { F_NONE, F_NUM, F_PCT, F_BI, F_SEMI, F_SEMI48, F_RATIO, F_SW, F_OCT, F_TIME, F_VOWEL, F_HZ, F_SHAPE,
       F_NHZ, F_XR, F_GAIN, F_NMS, F_BPM,
       F_DIV, F_T60, F_KEY, F_MODE, F_CHORDS, F_PROG, F_LEN, F_TRANS, F_STYLE, F_CHAN };   /* the PATCH inlets: 0.5 Hz..20k, a ratio, a gain, 0.5 ms..4 s */
typedef struct { const char *name; uint8_t fmt; } knob_t;
typedef struct { const char *name; knob_t k[NKNOB]; } type_t;

#define NO {0, F_NONE}
static const char *const SLOT_NAME[NSLOT] = {"OSC A", "OSC B", "SHAPE", "FILTER", "AMP", "FX"};
static const char *const SLOT_SHORT[NSLOT] = {"A", "B", "SH", "F", "AMP", "FX"};

static const type_t OSCA_T[NOA] = {
    {"VA", {{"TUNE", F_SEMI}, {"DETUNE", F_PCT}, {"SHAPE", F_PCT}, {"DRIFT", F_PCT}}},
    {"FM", {{"TUNE", F_SEMI}, {"RATIO", F_RATIO}, {"INDEX", F_PCT}, {"FDBK", F_PCT}}},
    {"FOLD", {{"TUNE", F_SEMI}, {"FOLD", F_PCT}, {"BIAS", F_BI}, {"HARM", F_PCT}}},
    {"NOISE", {{"TUNE", F_SEMI}, {"COLOR", F_PCT}, {"GRIT", F_PCT}, {"METAL", F_SW}}},
    {"CHAOS", {{"TUNE", F_SEMI}, {"CHAOS", F_PCT}, {"SMOOTH", F_PCT}, {"JUMP", F_PCT}}},
    {"PATCH", {{"M1", F_PCT}, {"M2", F_PCT}, {"M3", F_PCT}, {"M4", F_PCT}}},
    {"OFF", {NO, NO, NO, NO}},
};
static const type_t OSCB_T[NOB] = {
    {"OFF", {NO, NO, NO, NO}},
    {"SUB", {{"OCT", F_OCT}, {"WAVE", F_PCT}, {"LEVEL", F_PCT}, NO}},
    {"MIX", {{"TUNE", F_SEMI}, {"FINE", F_BI}, {"LEVEL", F_PCT}, {"SHAPE", F_PCT}}},
    {"RING", {{"TUNE", F_SEMI}, {"FINE", F_BI}, {"AMOUNT", F_PCT}, {"FIXED", F_SW}}},
    {"PM", {{"TUNE", F_SEMI}, {"FINE", F_BI}, {"DEPTH", F_PCT}, {"FDBK", F_PCT}}},
    {"SYNC", {{"SYNC", F_SEMI48}, {"FINE", F_BI}, NO, NO}},
    {"NOISE", {{"COLOR", F_PCT}, {"LEVEL", F_PCT}, {"DECAY", F_TIME}, NO}},
};
static const type_t SHAPE_T[NSH] = {
    {"OFF", {NO, NO, NO, NO}},
    {"DRIVE", {{"AMOUNT", F_PCT}, {"BIAS", F_BI}, {"TONE", F_PCT}, {"MIX", F_PCT}}},
    {"FOLD", {{"AMOUNT", F_PCT}, {"BIAS", F_BI}, NO, {"MIX", F_PCT}}},
    {"CRUSH", {{"BITS", F_PCT}, {"RATE", F_PCT}, NO, {"MIX", F_PCT}}},
    {"RECT", {{"AMOUNT", F_PCT}, {"EVEN", F_BI}, NO, {"MIX", F_PCT}}},
    {"WRAP", {{"AMOUNT", F_PCT}, {"BIAS", F_BI}, NO, {"MIX", F_PCT}}},
};
static const type_t FILT_T[NFI] = {
    {"OFF", {NO, NO, NO, NO}},
    {"LP", {{"CUTOFF", F_HZ}, {"RESO", F_PCT}, {"ENV", F_BI}, {"KEY", F_PCT}}},
    {"BP", {{"CUTOFF", F_HZ}, {"RESO", F_PCT}, {"ENV", F_BI}, {"KEY", F_PCT}}},
    {"HP", {{"CUTOFF", F_HZ}, {"RESO", F_PCT}, {"ENV", F_BI}, {"KEY", F_PCT}}},
    {"NOTCH", {{"CUTOFF", F_HZ}, {"RESO", F_PCT}, {"ENV", F_BI}, {"KEY", F_PCT}}},
    {"VOWEL", {{"VOWEL", F_VOWEL}, {"RESO", F_PCT}, {"ENV", F_BI}, {"SHIFT", F_BI}}},
    {"COMB", {{"FREQ", F_PCT}, {"FDBK", F_BI}, {"ENV", F_BI}, {"KEY", F_PCT}}},
    {"ACID", {{"CUTOFF", F_HZ}, {"RESO", F_PCT}, {"ENV", F_BI}, {"KEY", F_PCT}}},
};
static const type_t AMP_T[NAM] = {
    {"ADSR", {{"ATTACK", F_TIME}, {"DECAY", F_TIME}, {"SUSTAIN", F_PCT}, {"RELEASE", F_TIME}}},
    {"PERC", {{"ATTACK", F_TIME}, {"DECAY", F_TIME}, {"CURVE", F_PCT}, {"PUNCH", F_PCT}}},
};
static const type_t FX_T[NFX] = {
    {"OFF", {NO, NO, NO, NO}},
    {"ECHO", {{"TIME", F_PCT}, {"FDBK", F_PCT}, {"WOW", F_PCT}, {"MIX", F_PCT}}},
    {"COMB", {{"FREQ", F_PCT}, {"FDBK", F_PCT}, {"DAMP", F_PCT}, {"MIX", F_PCT}}},
    {"DECIM", {{"RATE", F_PCT}, {"BITS", F_PCT}, NO, {"MIX", F_PCT}}},
    {"STUT", {{"SIZE", F_PCT}, {"CHANCE", F_PCT}, {"PITCH", F_BI}, {"MIX", F_PCT}}},
    {"RING", {{"FREQ", F_HZ}, NO, NO, {"MIX", F_PCT}}},
    {"CODEC", {{"RATE", F_PCT}, {"LOSS", F_PCT}, {"FRAME", F_PCT}, {"MIX", F_PCT}}},
    {"CHORUS", {{"RATE", F_PCT}, {"DEPTH", F_PCT}, {"FDBK", F_PCT}, {"MIX", F_PCT}}},
    {"PHASER", {{"RATE", F_PCT}, {"DEPTH", F_PCT}, {"FDBK", F_PCT}, {"MIX", F_PCT}}},
};
static const type_t *const SLOT_T[NSLOT] = {OSCA_T, OSCB_T, SHAPE_T, FILT_T, AMP_T, FX_T};
static const uint8_t SLOT_NT[NSLOT] = {NOA, NOB, NSH, NFI, NAM, NFX};

static const knob_t ENV_K[NKNOB] = {{"ATTACK", F_TIME}, {"DECAY", F_TIME}, {"SUSTAIN", F_PCT}, {"RELEASE", F_TIME}};
static const knob_t LFO_K[NKNOB] = {{"SHAPE", F_SHAPE}, {"RATE", F_NUM}, {"FADE", F_TIME}, {"RETRIG", F_SW}};
static const knob_t HOME_K[NKNOB] = {{"LEVEL", F_PCT}, {"PAN", F_BI}, {"LIFE", F_PCT}, {"VARY", F_PCT}};
#define NGLO 6
static const knob_t GLO_K[NGLO][NKNOB] = {{{"PAULA", F_SW}, {"RATE", F_NUM}, {"LED", F_SW}, {"STEREO", F_PCT}},
                                      {{"DRIVE", F_PCT}, {"A500", F_SW}, {"TEMPO", F_BPM}, {"LOAD TEST", F_SW}},
                                      {{"KEY", F_KEY}, {"MODE", F_MODE}, {"CHORDS", F_CHORDS}, {"PROG", F_PROG}},
                                      {{"EXT CLOCK", F_SW}, {"CLOCK OUT", F_SW}, {"NOTES OUT", F_SW}, {"STEMS", F_SW}},
                                      {{"STYLE", F_STYLE}, {"TEMPO", F_BPM}, {"ROLL ALL", F_SW}, {"BPM FOLLOWS", F_SW}},
                                      {{"VIDEO", F_SW}, {"CHANNEL", F_CHAN}, {"LEVELS CC", F_SW}, {"USB PULSE", F_SW}}};
static const char *const GLO_ROW[NGLO] = {"PAULA", "MASTER", "HARMONY", "SYNC", "STYLE", "VIDEO"};
static const char *const STYLE_SHORT[7] = {"EXPER", "TECHNO", "RAVE", "HAPPY", "JUNGLE", "ORGANIC", "AMBIENT"};
/* the SPACE bus: the track's sends and the bus's level; the echo; the cloud */
static const knob_t SPACE_K[3][NKNOB] = {{{"ECHO", F_PCT}, {"SPACE", F_PCT}, {"DUCK", F_PCT}, {"RETURN", F_PCT}},
                                         {{"TIME", F_DIV}, {"FDBK", F_PCT}, {"TONE", F_PCT}, {"WOW", F_PCT}},
                                         {{"SIZE", F_PCT}, {"DECAY", F_T60}, {"TONE", F_PCT}, {"FREEZE", F_SW}}};
#define NSPROW 5
static const char *const SPACE_ROW[NSPROW] = {"SENDS", "ECHO", "CLOUD", "INSERT", "MASTER FX"};   /* INSERT: the track's
                                          * FX circuit, MASTER FX: the master's (fxgen.h, docs/FX_CIRCUITS.md) */
/* SONG: how long the form's sections, the bars a change fades over, how much the sounds drift, the form on */
static const knob_t DJ_K[NKNOB] = {{"CROSSFADE", F_PCT}, {"NUDGE", F_BI}, {"FILTER A", F_BI}, {"FILTER B", F_BI}};
static const knob_t SONG_K[NKNOB] = {{"LENGTH", F_LEN}, {"TRANS", F_TRANS}, {"EVOLVE", F_PCT}, {"SONG", F_SW}};
static const char *const LEN_NAME[3] = {"SHORT", "AS MADE", "LONG"};
static const char *const DIV_NAME[8] = {"1/16", "1/8T", "1/8", "1/4T", "3/16", "1/4", "3/8", "1/2"};
static const char *const KEY_NAME[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const MODE_NAME[8] = {"MIN PENTA", "MAJ PENTA", "DORIAN", "AEOLIAN", "LYDIAN", "PHRYGIAN",
                                         "WHOLE TONE", "HIRAJOSHI"};
static const char *const CHORDS_NAME[5] = {"OFF", "1 BAR", "2 BARS", "4 BARS", "8 BARS"};
static const char *const LFO_SHAPE[NLS] = {"SINE", "TRI", "SAW", "SQUARE", "S&H", "DRUNK"};
static const char *const SRC_NAME[NMS] = {"OFF", "ENV1", "ENV2", "LFO1", "LFO2", "VEL", "KEY", "PRESS", "RAND", "NEAR"};
static const char *const FM_RATIO_TXT[16] = {"0.5", "1", "1.5", "2", "2.5", "3", "3.5", "4",
                                             "5", "6", "7", "9", "1.41", "2.72", "3.14", "11.3"};
#undef NO

/* ------------------------------------------------------------------ PATCH --- */
static const char *const NODE_NAME[NNT] = {"-", "SINE", "SAW", "PULSE", "PHASOR", "NOISE", "DUST", "S+H", "LOGIS",
    "LORENZ", "BYTE", "ADD", "MUL", "MIX", "TANH", "FOLD", "WRAP", "CRUSH", "RECT", "LOP", "HIP", "BP", "VCF", "DELAY",
    "ENV", "DECAY", "SLEW", "PITCH", "OUT", "SAMPLE", "SLICE", "GRAIN", "MODAL", "PLUCK", "VOWEL", "WTBL", "COMP",
    "COUNT", "SUPER", "ORGAN", "PIANO", "VOX", "BREAK",
    "SUB", "DIV", "MIN", "MAX", "CLIP", "POW", "EXP", "LOG", "SQRT", "COS", "SIG", "DBAMP", "MOD", "SAMPH", "RPOLE",
    "RZERO", "BIQUAD", "BOB", "SLOP", "CPOLE", "APASS", "VD", "LINE", "VLINE", "THRESH", "ENVF", "BONK", "METRO",
    "RANDOM", "DRUNK", "TDEL", "SPIGOT", "TABRD", "TABOSC", "SHIFT", "TRACK", "FEXPR", "FTOM", "SELECT", "MOSES",
    "PAF", "FSHIFT", "BLOW", "PSHIFT", "HENON", "REVERSE", "SHATTER", "GLITCH", "MELT",
    "GENDY", "MAPS", "RINGZ", "BLIP", "FORMANT", "LFNOISE"};
static const char *const NODE_IN[NNT][3] = {
    {0, 0, 0}, {"FREQ", "PM", "FDBK"}, {"FREQ", "TRI", 0}, {"FREQ", "WIDTH", 0}, {"FREQ", 0, 0}, {"COLOR", 0, 0},
    {"RATE", 0, 0}, {"IN", "CLOCK", 0}, {"CLOCK", "CHAOS", 0}, {"SPEED", "RHO", "AXIS"}, {"CLOCK", "FORMULA", "TWIST"},
    {"A", "B", 0}, {"A", "B", 0}, {"A", "B", "A>B"}, {"IN", "DRIVE", 0}, {"IN", "GAIN", "BIAS"}, {"IN", "GAIN", "BIAS"},
    {"IN", "BITS", "RATE"}, {"IN", 0, 0}, {"IN", "CUTOFF", 0}, {"IN", "CUTOFF", 0}, {"IN", "FREQ", "Q"},
    {"IN", "CUTOFF", "RESO"}, {"IN", "TIME", "FDBK"}, {"ATTACK", "DECAY", "SUSTAIN"}, {"TRIG", "TIME", 0},
    {"IN", "RISE", "FALL"}, {"IN", "CENTRE", "OCTAVES"}, {"A", "B", "LEVEL"}, {"PITCH", "TRIG", "START"},
    {"PITCH", "CLOCK", "CHAOS"}, {"PITCH", "POS", "DENSE"}, {"STRIKE", "FREQ", "MATTER"}, {"FREQ", "TRIG", "BRIGHT"},
    {"IN", "VOWEL", "SHIFT"}, {"FREQ", "MORPH", "WARP"}, {"A", "B", 0}, {"CLOCK", "STEPS", "RESET"},
    {"FREQ", "DETUNE", "SHAPE"}, {"FREQ", "CHORD", "BARS"}, {"FREQ", "TRIG", "CHORD"}, {"PITCH", "TRIG", "WORD"},
    {"RATE", "TRIG", "CHOP"},
    {"A", "B", 0}, {"A", "B", 0}, {"A", "B", 0}, {"A", "B", 0}, {"IN", "LOW", "HIGH"}, {"IN", "POWER", 0},
    {"IN", "STEEP", 0}, {"IN", "FLAT", 0}, {"IN", 0, 0}, {"IN", "GAIN", 0}, {"VALUE", 0, 0}, {"IN", "RANGE", 0},
    {"IN", "MOD", 0}, {"IN", "CTRL", 0}, {"IN", "COEF", 0}, {"IN", "COEF", 0}, {"IN", "FREQ", "Q"},
    {"IN", "CUTOFF", "RESO"}, {"IN", "CUTOFF", "SPEED"}, {"IN", "FREQ", "RING"}, {"IN", "FREQ", "FDBK"},
    {"IN", "TIME", "FDBK"}, {"TARGET", "TIME", 0}, {"TRIG", "TIME", "FALL"}, {"IN", "LEVEL", "GAP"}, {"IN", "TIME", 0},
    {"IN", "SENSE", "WAIT"}, {"RATE", "WIDTH", 0}, {"TRIG", "STEPS", 0}, {"TRIG", "STRIDE", 0}, {"TRIG", "TIME", 0},
    {"IN", "CTRL", 0}, {"INDEX", "SPAN", 0}, {"FREQ", "WHERE", 0}, {"IN", "SHIFT", "MIX"}, {"IN", "SMOOTH", 0},
    {"X", "A", "B"}, {"HZ", 0, 0}, {"IN", "VALUE", "WIDTH"}, {"IN", "SPLIT", 0},
    {"FREQ", "CENTRE", "BW"}, {"IN", "SHIFT", "DIR"}, {"FREQ", "BREATH", "TONE"}, {"IN", "SHIFT", "WINDOW"},
    {"CLOCK", "A", "B"}, {"IN", "LENGTH", "CHANCE"}, {"IN", "RANGE", "RATE"}, {"IN", "CHANCE", "SIZE"},
    {"IN", "WOW", "LOSS"}, {"FREQ", "AMP", "TIME"}, {"CLOCK", "A", "B"}, {"IN", "FREQ", "DECAY"},
    {"FREQ", "HARMS", ""}, {"FREQ", "FORMNT", "WIDTH"}, {"FREQ", "DEPTH", ""}};
/* a box's kind (node_t.rsv) by name: biquad~'s filter, fexpr~'s formula, maps~'s map, lfnoise~'s joins */
static const char *kind_name(int t, int k)
{
    static const char *const BQ[NBIQ] = {"LOW PASS", "HIGH PASS", "BAND PASS", "NOTCH", "PEAK", "ALL PASS"},
                      *const MP[NMAPS] = {"LATOOCARFIAN", "STANDARD", "GINGERBREAD", "CUSP", "CRACKLE"},
                      *const LF[NLFN] = {"STEPS", "LINES", "CURVES"};
    static const char *const FX[NFEXPR] = {"FORMULA 1", "FORMULA 2", "FORMULA 3", "FORMULA 4", "FORMULA 5",
                                           "FORMULA 6", "FORMULA 7", "FORMULA 8"};
    return t == NT_BIQUAD ? BQ[k % NBIQ] : t == NT_FEXPR ? FX[k % NFEXPR] : t == NT_MAPS ? MP[k % NMAPS]
         : t == NT_LFNOISE ? LF[k % NLFN] : "";
}
static const char *const NSRC_NAME[NSRC - SRC_NOTE] = {"NOTE", "GATE", "VEL", "PRESS", "RAND", "M1", "M2", "M3",
                                                        "M4", "LFO1", "LFO2", "ENV1", "ENV2", "IN~"};
/* how an inlet's knob reads, open or with a cable in */
static uint8_t node_fmt(uint8_t kind, int con)
{
    switch (kind) {
    case IK_HZ: return con ? F_XR : F_NHZ;
    case IK_LIN: return F_BI;
    case IK_UNI: return F_PCT;
    case IK_IN: return F_GAIN;
    case IK_MS: return F_NMS;
    case IK_PER: return con ? F_XR : F_NMS;
    default: return F_NONE;
    }
}
static void src_name(char *b, uint8_t s)
{
    const char *n = 0;
    if (!s)
        n = "-";
    else if (s < SRC_NODE0 + NNODE) {
        int k = s - SRC_NODE0 + 1;
        b[0] = 'N';
        if (k >= 10) {
            b[1] = '1';
            b[2] = (char)('0' + k - 10);
            b[3] = 0;
        } else {
            b[1] = (char)('0' + k);
            b[2] = 0;
        }
        return;
    } else if (s < NSRC)
        n = NSRC_NAME[s - SRC_NOTE];
    else
        n = "?";
    while ((*b++ = *n++) != 0) {
    }
}
