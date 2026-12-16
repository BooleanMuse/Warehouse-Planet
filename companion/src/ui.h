// SPDX-License-Identifier: MPL-2.0
// Warehouser Companion: the look (the FM-1's 90s desktop: deep blue, grey striped title bars, bevels, its own
// smeared-bold letters from app/gen/wb_font.h, the tracks' rave colours) and a few
// immediate-mode widgets that work the same with a mouse and a finger. Everything is drawn on a 1280 x 720 canvas.
#pragma once
#include "raylib.h"
#include <string>
#include <cstdio>
#include <cmath>
#include <cstdarg>
#include <algorithm>

// the FM-1's own letters (app/gen/wb_font.h, tools/make_wbfont.py), its rows 3..12: 10 tall, so 10 and 20 draw whole
typedef struct { uint8_t h, pad, first, last; const uint8_t *adv, *bw; const uint16_t *off; const uint8_t *data; } felucca_font_t;
#include "gen/wb_font.h"

#define CW 1280
#define CH 720
static const Color C_BG = { 0, 26, 70, 255 }, C_PANEL = { 0, 66, 140, 255 }, C_PANEL2 = { 0, 44, 104, 255 },
                   C_TXT = { 255, 255, 255, 255 }, C_MUTE = { 168, 190, 220, 255 }, C_FAINT = { 32, 92, 168, 255 },
                   C_BAR = { 170, 170, 178, 255 }, C_STRIPE = { 124, 124, 140, 255 }, C_HI = { 255, 255, 255, 255 },
                   C_LO = { 0, 0, 0, 255 }, C_ORANGE = { 255, 136, 0, 255 },
                   C_PAPER = { 238, 236, 228, 255 }, C_INK = { 20, 18, 22, 255 }, C_RED = { 255, 70, 70, 255 };
static const Color ROLE_COL[NROLE] = { { 120, 255, 80, 255 }, { 255, 70, 170, 255 }, { 255, 228, 40, 255 }, { 70, 215, 255, 255 }, { 255, 140, 30, 255 },
                                   { 255, 80, 60, 255 }, { 255, 170, 220, 255 }, { 180, 140, 255, 255 }, { 200, 255, 210, 255 },
                                   { 255, 255, 255, 255 }, { 100, 255, 190, 255 },
                                   { 150, 210, 90, 255 }, { 200, 120, 255, 255 }, { 255, 120, 120, 255 }, { 150, 120, 200, 255 },
                                   { 255, 90, 220, 255 }, { 90, 255, 255, 255 }, { 230, 170, 90, 255 },
                                   { 255, 200, 150, 255 } };
static const Color TRACK_COL[4] = { { 120, 255, 80, 255 }, { 255, 70, 170, 255 }, { 255, 228, 40, 255 }, { 70, 215, 255, 255 } };

namespace ui {
inline Vector2 m;                          // the pointer on the canvas
inline bool down, pressed, released, wasDown;
inline int active = 0;                     // the widget being dragged
inline int hot = 0;
inline float wheel = 0;
inline Font font;
inline bool fakeOn = false; inline Vector2 fakePos; inline int fakePhase = 0;   // (tests: a finger of their own)

inline int Id(Rectangle r, int salt = 0) { return (int)(r.x * 7 + r.y * 131 + r.width * 13 + r.height * 17) * 31 + salt + 1; }
inline bool In(Rectangle r) { return CheckCollisionPointRec(m, r); }

inline Font WbFont() {
    const int N = 95, R0 = 3, GH = 10, GW = 6;
    Image im = GenImageColor(N * (GW + 2), GH, BLANK);
    Font f{};
    f.baseSize = GH; f.glyphCount = N; f.glyphPadding = 0;
    f.recs = (Rectangle*)MemAlloc(N * sizeof(Rectangle));
    f.glyphs = (GlyphInfo*)MemAlloc(N * sizeof(GlyphInfo));
    for (int g = 0; g < N; g++) {
        const uint8_t* d = FONT_WB_DATA + FONT_WB_OFF[g];
        for (int y = 0; y < GH; y++)
            for (int x = 0; x < GW; x++) {
                uint8_t b = d[(y + R0) * ((GW + 1) / 2) + x / 2];
                if ((x & 1) ? (b & 15) : (b >> 4)) ImageDrawPixel(&im, g * (GW + 2) + x, y, WHITE);
            }
    }
    for (int g = 0; g < N; g++) {
        f.recs[g] = { (float)(g * (GW + 2)), 0, (float)GW, (float)GH };
        f.glyphs[g].value = 32 + g; f.glyphs[g].advanceX = GW; f.glyphs[g].offsetX = 0; f.glyphs[g].offsetY = 0;
        f.glyphs[g].image = ImageFromImage(im, f.recs[g]);
    }
    f.texture = LoadTextureFromImage(im);
    SetTextureFilter(f.texture, TEXTURE_FILTER_POINT);
    UnloadImage(im);
    return f;
}
// a bevel: lit top and left, dark foot and right (in: the other way round, pressed in)
inline void Bevel(Rectangle r, bool in = false) {
    Color a = in ? C_LO : C_HI, b = in ? C_HI : C_LO;
    DrawRectangle((int)r.x, (int)r.y, (int)r.width, 1, a); DrawRectangle((int)r.x, (int)r.y, 1, (int)r.height, a);
    DrawRectangle((int)r.x, (int)(r.y + r.height - 1), (int)r.width, 1, b); DrawRectangle((int)(r.x + r.width - 1), (int)r.y, 1, (int)r.height, b);
}
// a window's title bar: grey, its drag stripes, raised
inline void TitleBar(Rectangle r) {
    DrawRectangleRec(r, C_BAR);
    for (float y = r.y + 4; y < r.y + r.height - 4; y += 3) DrawRectangle((int)r.x + 3, (int)y, (int)r.width - 6, 1, C_STRIPE);
    Bevel(r);
}
// a copper bar: a colour rising to white in the middle and back, one colour a line
inline void Copper(Rectangle r, Color c, Color bg = C_BG) {
    int h = (int)r.height, m = h / 2;
    for (int i = 0; i < h; i++) {
        float d = (float)(i < m ? i : h - 1 - i) / (float)(m ? m : 1);
        Color k = d > 0.8f ? ColorLerp(c, WHITE, (d - 0.8f) * 4) : ColorLerp(bg, c, std::min(1.0f, d * 1.25f));
        DrawRectangle((int)r.x, (int)r.y + i, (int)r.width, 1, k);
    }
}
inline void Text(const char* t, float x, float y, float size, Color c) { DrawTextEx(font, t, { roundf(x), roundf(y) }, size, size / 10.0f, c); }
inline float TextW(const char* t, float size) { return MeasureTextEx(font, t, size, size / 10.0f).x; }
inline void TextC(const char* t, Rectangle r, float size, Color c) { Text(t, r.x + (r.width - TextW(t, size)) / 2, r.y + (r.height - size) / 2, size, c); }
inline std::string F(const char* fmt, ...) { char b[256]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a); return b; }
inline Color Dim(Color c, float k) { return { (unsigned char)(c.r * k), (unsigned char)(c.g * k), (unsigned char)(c.b * k), c.a }; }

inline void Begin(Vector2 mouse, bool isDown) {
    if (fakeOn) { mouse = fakePos; isDown = fakePhase == 1 || fakePhase == 3; }   // (3: a test's drag, held)
    m = mouse; pressed = isDown && !wasDown; released = !isDown && wasDown; down = isDown; wasDown = isDown;
    if (!down && !released) active = 0;
}
inline void End() { if (released) active = 0; }

inline bool Button(Rectangle r, const char* t, Color c = C_TXT, bool on = false, float size = 20) {
    bool over = In(r), hit = over && released && active == Id(r);
    if (over && pressed) active = Id(r);
    bool in = active == Id(r) && over;
    Color bg = on ? c : (in ? Dim(c, 0.35f) : C_PANEL);
    DrawRectangleRec(r, bg);
    DrawRectangle((int)r.x + 2, (int)(r.y + r.height - 4), (int)r.width - 4, 2, on ? Dim(c, 0.6f) : Dim(c, 0.55f));   // the colour's mark
    Bevel(r, in || on);
    if (size > 10 && TextW(t, size) + 8 > r.width) size = 10;
    TextC(t, { r.x + (in ? 1.0f : 0.0f), r.y + (in ? 1.0f : 0.0f), r.width, r.height }, size, on ? C_LO : c);
    return hit;
}
// a value dragged sideways (or tapped where it should be); the label left, the value right
inline bool Slider(Rectangle r, const char* label, int& v, int lo, int hi, Color c = C_TXT, const char* txt = nullptr) {
    int id = Id(r, 7), old = v;
    if (In(r) && pressed) active = id;
    if (active == id && down) {
        float f = (m.x - r.x - 2) / (r.width - 4);
        v = lo + (int)lroundf(std::max(0.0f, std::min(1.0f, f)) * (float)(hi - lo));
    }
    if (In(r) && wheel != 0) v = std::max(lo, std::min(hi, v + (wheel > 0 ? 1 : -1)));
    DrawRectangleRec(r, C_PANEL2);
    float f = hi > lo ? (float)(v - lo) / (float)(hi - lo) : 0;
    DrawRectangle((int)r.x, (int)r.y, (int)(r.width * f), (int)r.height, Dim(c, active == id ? 0.55f : 0.35f));
    Bevel(r, true);
    float s = r.height >= 30 ? 20 : 10;
    std::string vt = txt ? txt : std::to_string(v);
    if (s > 10 && TextW(label, s) + TextW(vt.c_str(), s) + 20 > r.width) s = 10;   // too long: the small size
    Text(label, r.x + 6, r.y + (r.height - s) / 2, s, C_TXT);
    Text(vt.c_str(), r.x + r.width - 6 - TextW(vt.c_str(), s), r.y + (r.height - s) / 2, s, c);
    return v != old;
}
inline bool Toggle(Rectangle r, const char* t, bool& v, Color c = C_TXT) {
    if (Button(r, t, c, v)) { v = !v; return true; }
    return false;
}
// one of n: the left half steps back, the right half on
inline bool Cycle(Rectangle r, const char* label, int& v, int n, const char* const* names, Color c = C_TXT) {
    int id = Id(r, 3); bool ch = false;
    if (In(r) && pressed) active = id;
    if (active == id && released && In(r)) { v = (v + (m.x < r.x + r.width / 2 ? n - 1 : 1)) % n; ch = true; }
    DrawRectangleRec(r, C_PANEL2); Bevel(r, true);
    float s = r.height >= 30 ? 20 : 10;
    std::string t = std::string("< ") + (names ? names[v] : std::to_string(v).c_str()) + " >";
    if (s > 10 && TextW(label, s) + TextW(t.c_str(), s) + 20 > r.width) s = 10;
    Text(label, r.x + 6, r.y + (r.height - s) / 2, s, C_MUTE);
    Text(t.c_str(), r.x + r.width - 6 - TextW(t.c_str(), s), r.y + (r.height - s) / 2, s, c);
    return ch;
}
inline int Tabs(Rectangle r, const char* const* names, int n, int cur, const Color* cols = nullptr, float size = 20) {
    float w = r.width / n;
    for (int i = 0; i < n; i++) {
        Rectangle b = { r.x + i * w + 2, r.y, w - 4, r.height };
        if (Button(b, names[i], cols ? cols[i] : C_TXT, i == cur, size)) cur = i;
    }
    return cur;
}
// a window: its body, bevelled; with a title, a striped title bar, a close gadget in the colour, the words on a plate
inline void Panel(Rectangle r, const char* title = nullptr, Color c = C_MUTE) {
    DrawRectangleRec(r, C_PANEL2);
    Bevel(r);
    if (!title) return;
    TitleBar({ r.x + 1, r.y + 1, r.width - 2, 24 });
    Rectangle g = { r.x + 4, r.y + 4, 18, 18 };
    DrawRectangleRec(g, C_BAR); Bevel(g); DrawRectangle((int)g.x + 5, (int)g.y + 5, 8, 8, c); Bevel({ g.x + 5, g.y + 5, 8, 8 }, true);
    float w = TextW(title, 20);
    w = std::min(w, r.width - 40);
    DrawRectangle((int)r.x + 26, (int)r.y + 3, (int)w + 10, 20, C_BAR);
    BeginScissorMode((int)r.x + 26, (int)r.y, (int)r.width - 30, 26);
    Text(title, r.x + 31, r.y + 4, 20, C_LO);
    EndScissorMode();
}
}  // namespace ui
