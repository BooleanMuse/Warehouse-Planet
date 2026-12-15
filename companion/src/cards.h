// SPDX-License-Identifier: MPL-2.0
// Warehouser Companion: MOD MAKER, printable cards that carry a sound, the dice's recipes, a mascot, a song or a
// sample (modcard.h) in their dot code (wpcode.h). MAKE draws a set's cards (fronts at 600 dpi, the backs from Art
// Base) and saves them as PNGs or a PDF sheet (nine cards a page, the code drawn as vectors, the backs on the next
// page for double-sided printing); READ takes a photo (camera, file, drag and drop), finds and reads the code, puts
// a set's cards together and loads what they carry here or into the FM-1.
#pragma once
#include "modcard.h"
#include "wpcode.h"
#include "gen/card_art.h"
#include <thread>
#include <atomic>

extern "C" unsigned char* card_img_load(const unsigned char* data, int n, int* w, int* h, int comp);
extern "C" void card_img_free(unsigned char* p);

// ------------------------------------------------------------------ the set ---
static const int CARD_W = 1500, CARD_H = 2100;              // 63.5 x 88.9 mm at 600 dpi
static const int CARD_MPX[6] = { 14, 12, 11, 10, 9, 8 };     // a module, px at 600 dpi (0.59 .. 0.34 mm)
inline Rectangle CardCodeArea(int kind) { return kind == MOD_SAMPLE ? Rectangle{ 50, 400, 1400, 1650 } : Rectangle{ 50, 990, 1400, 1060 }; }

struct CardMake {
    int kind = 0;
    std::string name, info1, info2;
    Bytes set;
    int count = 0, mpx = 14, W = 0, H = 0, chunk = 0;
    sound_t snd{};
    Sprite spr;
    SlotSample smp;
    int head = 0;                                            // the character on SONG and RECIPES cards
    bool ok() const { return count > 0; }
};

// the code's size: the biggest modules that carry the set on one card, else several cards of 9 px modules
inline bool CardPlan(CardMake& c) {
    Rectangle a = CardCodeArea(c.kind);
    c.count = 0;
    for (int i = 0; i < 6; i++) {
        int m = CARD_MPX[i], W = (int)(a.width / m) - 8, H = (int)(a.height / m) - 8;
        if (!(W & 1)) W--;
        if (!(H & 1)) H--;
        int cap = wpc_capacity(W, H) - MOD_HEAD;
        bool last = i == 5 || (c.kind != MOD_SAMPLE && m == 9);
        if ((int)c.set.size() <= cap || last) {
            int k = ((int)c.set.size() + cap - 1) / cap;
            if (k > MOD_MAXPARTS) return false;
            c.mpx = m; c.W = W; c.H = H; c.chunk = cap; c.count = k;
            if ((int)c.set.size() <= cap || last) return true;
        }
    }
    return false;
}
inline bool CardPack(CardMake& c, const Bytes& file) {
    c.set.assign(MOD_MAXSET, 0);
    int n = mod_pack(c.kind, c.name.c_str(), file.data(), (int)file.size(), c.set.data(), MOD_MAXSET);
    if (n < 0) { c.set.clear(); c.count = 0; return false; }
    c.set.resize(n);
    return CardPlan(c);
}

// a sample brought down to 8 kHz (fewer cards), linear
inline SlotSample SmpTo8k(const SlotSample& s) {
    if (s.rate <= 8000 || s.d.empty()) return s;
    SlotSample o = s; o.rate = 8000;
    double step = s.rate / 8000.0; size_t n = (size_t)(s.d.size() / step);
    o.d.resize(n);
    for (size_t i = 0; i < n; i++) { double p = i * step; size_t k = (size_t)p; double f = p - k; int a = s.d[k], b = k + 1 < s.d.size() ? s.d[k + 1] : a; o.d[i] = (int8_t)lround(a + (b - a) * f); }
    if (s.loop >= 0) o.loop = (int)(s.loop / step);
    return o;
}

// ------------------------------------------------------------ the drawing ---
namespace card {
inline Font hand{};
inline Image backSample{}, backSoft{}, modder{}, heads[4]{};
inline void Init() {
    if (hand.texture.id) return;
    hand = LoadFontFromMemory(".ttf", CARD_FONT_TTF, (int)sizeof CARD_FONT_TTF, 160, nullptr, 0);
    auto load = [](const unsigned char* d, int n) {
        int w, h; unsigned char* p = card_img_load(d, n, &w, &h, 4);
        Image im = GenImageColor(w, h, BLANK);
        if (p) { memcpy(im.data, p, (size_t)w * h * 4); card_img_free(p); }
        return im;
    };
    backSample = load(CARD_BACK_SAMPLE_JPG, (int)sizeof CARD_BACK_SAMPLE_JPG);
    backSoft = load(CARD_BACK_SOFT_JPG, (int)sizeof CARD_BACK_SOFT_JPG);
    modder = load(CARD_MODDER_PNG, (int)sizeof CARD_MODDER_PNG);
    const unsigned char* H[4] = { CARD_HEAD1_PNG, CARD_HEAD2_PNG, CARD_HEAD3_PNG, CARD_HEAD4_PNG };
    const int HN[4] = { (int)sizeof CARD_HEAD1_PNG, (int)sizeof CARD_HEAD2_PNG, (int)sizeof CARD_HEAD3_PNG, (int)sizeof CARD_HEAD4_PNG };
    for (int i = 0; i < 4; i++) heads[i] = load(H[i], HN[i]);
}
inline void Put(Image& d, int x, int y, Color c) {
    if (x < 0 || y < 0 || x >= d.width || y >= d.height) return;
    Color* p = (Color*)d.data + y * d.width + x;
    if (c.a == 255) { *p = c; return; }
    float a = c.a / 255.0f;
    p->r = (unsigned char)(p->r + (c.r - p->r) * a); p->g = (unsigned char)(p->g + (c.g - p->g) * a); p->b = (unsigned char)(p->b + (c.b - p->b) * a);
}
inline void Round(Image& d, Rectangle r, float rad, Color c) {
    for (int y = (int)r.y; y < (int)(r.y + r.height); y++)
        for (int x = (int)r.x; x < (int)(r.x + r.width); x++) {
            float dx = std::max({ r.x + rad - x, 0.0f, x - (r.x + r.width - rad) }), dy = std::max({ r.y + rad - y, 0.0f, y - (r.y + r.height - rad) });
            if (dx * dx + dy * dy <= rad * rad) Put(d, x, y, c);
        }
}
inline void Blit(Image& d, const Image& s, float x, float y, float w, float h, bool nn = false) {
    Image t = ImageCopy(s);
    if (nn) ImageResizeNN(&t, (int)w, (int)h); else ImageResize(&t, (int)w, (int)h);
    ImageDraw(&d, t, { 0, 0, (float)t.width, (float)t.height }, { x, y, (float)t.width, (float)t.height }, WHITE);
    UnloadImage(t);
}
// the FM-1's letters, k times their size (whole pixels)
inline float Pix(Image& d, const std::string& s, float x, float y, int k, Color c, bool measure = false) {
    Image t = ImageTextEx(ui::font, s.c_str(), 10, 1, c);
    float w = (float)t.width * k;
    if (!measure) { ImageResizeNN(&t, t.width * k, t.height * k); ImageDraw(&d, t, { 0, 0, (float)t.width, (float)t.height }, { x, y, (float)t.width, (float)t.height }, WHITE); }
    UnloadImage(t);
    return w;
}
// Skarmuse's lettering, as big as fits w
inline void Hand(Image& d, const std::string& s, float x, float y, float size, float w, Color c) {
    if (s.empty()) return;
    Vector2 m = MeasureTextEx(hand, s.c_str(), 160, 4);
    float k = std::min(size / 160.0f, w / std::max(1.0f, m.x));
    Image t = ImageTextEx(hand, s.c_str(), 160, 4, c);
    ImageResize(&t, std::max(1, (int)(t.width * k)), std::max(1, (int)(t.height * k)));
    ImageDraw(&d, t, { 0, 0, (float)t.width, (float)t.height }, { x, y, (float)t.width, (float)t.height }, WHITE);
    UnloadImage(t);
}
// the code's modules: the frame and the corner block solid, the rest round dots
inline bool Solid(int x, int y, int W, int H) { return x < 2 || y < 2 || x >= W - 2 || y >= H - 2 || (x >= 4 && x <= 6 && y >= 4 && y <= 6); }
inline Rectangle CodeRect(const CardMake& c) {
    Rectangle a = CardCodeArea(c.kind);
    float w = (float)c.W * c.mpx, h = (float)c.H * c.mpx;
    return { a.x + (float)(int)((a.width - w) / 2), a.y + (float)(int)((a.height - h) / 2), w, h };
}
inline std::vector<uint8_t> Modules(const CardMake& c, int part) {
    std::vector<uint8_t> card(8192), mods((size_t)c.W * c.H);
    int n = mod_part(c.set.data(), (int)c.set.size(), part, c.count, c.chunk, card.data());
    wpc_encode(card.data(), n, c.W, c.H, mods.data());
    return mods;
}
}  // namespace card

static const Color INK = { 18, 16, 20, 255 };
// a card's front (600 dpi); without its code for the PDF, which draws the code itself
inline Image CardFront(const CardMake& c, int part, bool withCode = true) {
    using namespace card;
    Init();
    bool smp = c.kind == MOD_SAMPLE;
    Image d = GenImageColor(CARD_W, CARD_H, BLANK);
    for (int y = 0; y < CARD_H; y++) {                       // the body: the backs' teal, or a black floppy
        float t = (float)y / CARD_H;
        Color col = smp ? Color{ (unsigned char)(44 - 24 * t), (unsigned char)(98 - 44 * t), (unsigned char)(112 - 50 * t), 255 }
                        : Color{ (unsigned char)(30 - 10 * t), (unsigned char)(30 - 10 * t), (unsigned char)(36 - 12 * t), 255 };
        ImageDrawLine(&d, 0, y, CARD_W - 1, y, col);
    }
    // the key, as on the back ("SAMPLE MOD"), and which card of how many
    Round(d, { 60, 56, 1010, 130 }, 18, { 60, 60, 64, 255 });
    Round(d, { 64, 60, 1002, 122 }, 16, { 184, 186, 188, 255 });
    std::string key = smp ? "SAMPLE MOD" : "SOFTWARE MOD";
    float kw = Pix(d, key, 0, 0, 9, INK, true);
    Pix(d, key, 64 + (1002 - kw) / 2, 76, 9, INK);
    Round(d, { 1100, 56, 340, 130 }, 18, { 10, 10, 12, 255 });
    std::string pt = std::to_string(part + 1) + "/" + std::to_string(c.count);
    float pw = Pix(d, pt, 0, 0, 9, INK, true);
    Pix(d, pt, 1100 + (340 - pw) / 2, 76, 9, { 255, 228, 40, 255 });
    if (smp) {
        // the screen with the wave, yellow on black, the name beside it
        Round(d, { 60, 220, 700, 150 }, 14, { 10, 10, 12, 255 });
        int n = (int)c.smp.d.size();
        for (int x = 0; x < 660 && n; x++) {
            int a = x * n / 660, b = std::max(a + 1, (x + 1) * n / 660), lo = 127, hi = -128;
            for (int i = a; i < b && i < n; i++) { lo = std::min(lo, (int)c.smp.d[i]); hi = std::max(hi, (int)c.smp.d[i]); }
            ImageDrawLine(&d, 80 + x, 295 - hi * 60 / 128, 80 + x, 295 - lo * 60 / 128 + 1, { 255, 228, 40, 255 });
        }
        Hand(d, c.name, 790, 214, 120, 640, { 255, 255, 255, 255 });
        Pix(d, c.info1, 792, 340, 4, { 200, 230, 235, 255 });
    } else {
        // the shutter: the picture's window, what it is, its name, MOD MAKER
        Round(d, { 60, 220, 1380, 740 }, 22, { 150, 152, 156, 255 });
        Round(d, { 90, 250, 640, 680 }, 14, { 10, 10, 12, 255 });
        Rectangle w = { 110, 270, 600, 640 };
        if (c.kind == MOD_SOUND) {
            static cr_img_t im; cr_make(&im, cr_seed(c.snd.p.name, 12), 0, 400);
            float k = 22, ox = w.x + (w.width - CR_W * k) / 2, oy = w.y + 20;
            for (int j = 0; j < CR_H; j++) for (int i = 0; i < CR_W; i++) if (im.px[j][i]) {
                const uint8_t* cc = im.rgb[im.px[j][i]];
                ImageDrawRectangle(&d, (int)(ox + i * k), (int)(oy + j * k), (int)k, (int)k, { cc[0], cc[1], cc[2], 255 });
            }
            tag_make(cr_seed(c.snd.p.name, 12), 96, 24);
            float t = 6, tx = w.x + (w.width - tag_w * t) / 2, ty = w.y + w.height - tag_h * t - 10;
            for (int j = 0; j < tag_h; j++) for (int i = 0; i < tag_w; i++) if (tag_px[j][i]) {
                const uint8_t* cc = tag_rgb[tag_px[j][i]];
                ImageDrawRectangle(&d, (int)(tx + i * t), (int)(ty + j * t), (int)t, (int)t, { cc[0], cc[1], cc[2], 255 });
            }
        } else if (c.kind == MOD_MASCOT && !c.spr.frames.empty()) {
            const Sprite& s = c.spr; float k = std::floor(std::min(w.width / s.w, w.height / s.h));
            float ox = w.x + (w.width - s.w * k) / 2, oy = w.y + (w.height - s.h * k) / 2;
            for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) {
                int ix = s.frames[0][y * s.w + x]; if (!ix) continue;
                uint32_t p = s.pal[ix];
                ImageDrawRectangle(&d, (int)(ox + x * k), (int)(oy + y * k), (int)k + 1, (int)k + 1, { (unsigned char)(p >> 16), (unsigned char)(p >> 8), (unsigned char)p, 255 });
            }
        } else {
            // RECIPES and SONG: the crew's heads, one big
            Blit(d, heads[c.head & 3], w.x + 60, w.y + 40, 480, 480);
            for (int i = 0; i < 4; i++) Blit(d, heads[i], w.x + 30 + i * 140, w.y + w.height - 130, 120, 120);
        }
        Pix(d, MOD_KIND_NAME[c.kind], 770, 270, 8, INK);
        Hand(d, c.name, 766, 360, 170, 640, INK);
        Pix(d, c.info1, 772, 560, 4, INK);
        Pix(d, c.info2, 772, 610, 4, INK);
        { float lh = 290, lw = lh * modder.width / modder.height; Blit(d, modder, 770 + (640 - lw) / 2, 652, lw, lh); }
    }
    // the label: white paper, the code on it
    Rectangle a = CardCodeArea(c.kind);
    Round(d, a, 20, { 246, 244, 238, 255 });
    if (withCode && c.ok()) {
        Rectangle r = CodeRect(c);
        std::vector<uint8_t> mods = Modules(c, part);
        int m = c.mpx; float rad = 0.46f * m;
        for (int y = 0; y < c.H; y++)
            for (int x = 0; x < c.W; x++) {
                if (!mods[y * c.W + x]) continue;
                int px = (int)r.x + x * m, py = (int)r.y + y * m;
                if (Solid(x, y, c.W, c.H)) { ImageDrawRectangle(&d, px, py, m, m, INK); continue; }
                for (int j = 0; j < m; j++) for (int i = 0; i < m; i++) {
                    float dx = i + 0.5f - m / 2.0f, dy = j + 0.5f - m / 2.0f;
                    if (dx * dx + dy * dy <= rad * rad) Put(d, px + i, py + j, INK);
                }
            }
    }
    return d;
}
inline Image CardBack(int kind) { card::Init(); Image b = ImageCopy(kind == MOD_SAMPLE ? card::backSample : card::backSoft); ImageResize(&b, CARD_W, CARD_H); return b; }

// ------------------------------------------------------------------ the PDF ---
// zlib: raylib's raw DEFLATE (sdefl) with zlib's head and Adler-32 foot, as PDF's FlateDecode reads it
inline std::string Zlib(const void* p, int n) {
    int zn = 0; unsigned char* z = CompressData((const unsigned char*)p, n, &zn);
    std::string o = "\x78\x9C"; o.append((const char*)z, zn); MemFree(z);
    uint32_t a = 1, b = 0; const uint8_t* d = (const uint8_t*)p;
    for (int i = 0; i < n; i++) { a = (a + d[i]) % 65521; b = (b + a) % 65521; }
    uint32_t ad = b << 16 | a;
    for (int i = 3; i >= 0; i--) o.push_back((char)(ad >> (8 * i)));
    return o;
}
struct Pdf {
    std::vector<std::string> obj;                           // obj[i] is object i + 1
    int Add(const std::string& s) { obj.push_back(s); return (int)obj.size(); }
    int Stream(const std::string& dict, const std::string& data) { return Add("<< " + dict + " /Length " + std::to_string(data.size()) + " >>\nstream\n" + data + "\nendstream"); }
    std::string Out(int root) {
        std::string o = "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n"; std::vector<size_t> at;
        for (size_t i = 0; i < obj.size(); i++) { at.push_back(o.size()); o += std::to_string(i + 1) + " 0 obj\n" + obj[i] + "\nendobj\n"; }
        size_t x = o.size();
        o += "xref\n0 " + std::to_string(obj.size() + 1) + "\n0000000000 65535 f \n";
        for (size_t a : at) { char b[24]; snprintf(b, sizeof b, "%010zu 00000 n \n", a); o += b; }
        o += "trailer\n<< /Size " + std::to_string(obj.size() + 1) + " /Root " + std::to_string(root) + " 0 R >>\nstartxref\n" + std::to_string(x) + "\n%%EOF\n";
        return o;
    }
};
struct SheetCard { std::shared_ptr<CardMake> c; int part = 0; };
// the cards nine a page (2.5 x 3.5 in), each page's backs on the page after, mirrored for flipping on the long edge
inline std::string SheetPdf(const std::vector<SheetCard>& cards, bool a4) {
    Pdf p;
    double PW = a4 ? 595.28 : 612, PH = a4 ? 841.89 : 792, cw = 180, ch = 252, x0 = (PW - 3 * cw) / 2, y0 = (PH - 3 * ch) / 2;
    int pages = p.Add(""), font = p.Add("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>");
    int backS = p.Stream("/Type /XObject /Subtype /Image /Width 750 /Height 1050 /ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /DCTDecode",
                         std::string((const char*)CARD_BACK_SAMPLE_JPG, sizeof CARD_BACK_SAMPLE_JPG));
    int backF = p.Stream("/Type /XObject /Subtype /Image /Width 750 /Height 1050 /ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /DCTDecode",
                         std::string((const char*)CARD_BACK_SOFT_JPG, sizeof CARD_BACK_SOFT_JPG));
    std::vector<int> kids;
    auto num = [](double v) { char b[32]; snprintf(b, sizeof b, "%.3f", v); return std::string(b); };
    auto marks = [&](std::string& s) {                     // the cutting marks, outside the cards
        s += "0.3 w 0 G ";
        for (int i = 0; i <= 3; i++) {
            double x = x0 + i * cw, y = y0 + i * ch;
            s += num(x) + " " + num(y0 - 18) + " m " + num(x) + " " + num(y0 - 4) + " l S " + num(x) + " " + num(y0 + 3 * ch + 4) + " m " + num(x) + " " + num(y0 + 3 * ch + 18) + " l S ";
            s += num(x0 - 18) + " " + num(y) + " m " + num(x0 - 4) + " " + num(y) + " l S " + num(x0 + 3 * cw + 4) + " " + num(y) + " m " + num(x0 + 3 * cw + 18) + " " + num(y) + " l S ";
        }
    };
    auto page = [&](const std::string& content, const std::string& xobj) {
        int cs = p.Stream("/Filter /FlateDecode", Zlib(content.data(), (int)content.size()));
        kids.push_back(p.Add("<< /Type /Page /Parent " + std::to_string(pages) + " 0 R /MediaBox [0 0 " + num(PW) + " " + num(PH) +
                             "] /Resources << /Font << /F1 " + std::to_string(font) + " 0 R >> /XObject << " + xobj + " >> >> /Contents " + std::to_string(cs) + " 0 R >>"));
    };
    for (size_t first = 0; first < cards.size(); first += 9) {
        std::string s, xo, sb, xb = "/BS " + std::to_string(backS) + " 0 R /BF " + std::to_string(backF) + " 0 R ";
        for (size_t k = first; k < cards.size() && k < first + 9; k++) {
            const CardMake& c = *cards[k].c; int i = (int)(k - first), col = i % 3, row = i / 3;
            double x = x0 + col * cw, y = y0 + (2 - row) * ch, sc = cw / CARD_W;
            Image art = CardFront(c, cards[k].part, false);
            ImageResize(&art, 750, 1050); ImageFormat(&art, PIXELFORMAT_UNCOMPRESSED_R8G8B8);
            int im = p.Stream("/Type /XObject /Subtype /Image /Width 750 /Height 1050 /ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /FlateDecode",
                              Zlib(art.data, 750 * 1050 * 3));
            UnloadImage(art);
            std::string nm = "/C" + std::to_string(i);
            xo += nm + " " + std::to_string(im) + " 0 R ";
            s += "q " + num(cw) + " 0 0 " + num(ch) + " " + num(x) + " " + num(y) + " cm " + nm + " Do Q\n";
            // the code, as vectors: squares for the solid parts, round dots (zero-length round-capped lines)
            Rectangle r = card::CodeRect(c);
            std::vector<uint8_t> mods = card::Modules(c, cards[k].part);
            double m = c.mpx * sc;
            auto X = [&](double px) { return x + px * sc; };
            auto Y = [&](double py) { return y + (CARD_H - py) * sc; };
            s += "0 g 0 G 1 J " + num(m * 0.92) + " w\n";
            for (int yy = 0; yy < c.H; yy++)
                for (int xx = 0; xx < c.W; xx++) {
                    if (!mods[yy * c.W + xx]) continue;
                    double px = r.x + xx * c.mpx, py = r.y + yy * c.mpx;
                    if (card::Solid(xx, yy, c.W, c.H)) s += num(X(px)) + " " + num(Y(py + c.mpx)) + " " + num(m + 0.01) + " " + num(m + 0.01) + " re f\n";
                    else { std::string cx = num(X(px + c.mpx / 2.0)), cy = num(Y(py + c.mpx / 2.0)); s += cx + " " + cy + " m " + cx + " " + cy + " l S\n"; }
                }
            double bx = x0 + (2 - col) * cw;                   // its back: the same row, the other side
            sb += "q " + num(cw) + " 0 0 " + num(ch) + " " + num(bx) + " " + num(y) + " cm " + (c.kind == MOD_SAMPLE ? "/BS" : "/BF") + " Do Q\n";
        }
        marks(s); marks(sb);
        s += "BT /F1 7 Tf " + num(x0) + " " + num(y0 - 30) + " Td (WAREHOUSE PLANET - MOD MAKER. Print at 100% \\(actual size, no fit to page\\), both sides, flip on the long edge.) Tj ET\n";
        page(s, xo); page(sb, xb);
    }
    std::string k; for (int id : kids) k += std::to_string(id) + " 0 R ";
    p.obj[pages - 1] = "<< /Type /Pages /Kids [" + k + "] /Count " + std::to_string(kids.size()) + " >>";
    int root = p.Add("<< /Type /Catalog /Pages " + std::to_string(pages) + " 0 R >>");
    return p.Out(root);
}

// ------------------------------------------------------------------- reading ---
struct CardRead {
    std::thread th; std::atomic<int> state{ 0 };            // 0 idle, 1 reading, 2 done
    int n = -1; wpc_info_t info{}; std::vector<uint8_t> out = std::vector<uint8_t>(8192); int iw = 0, ih = 0;
    void Start(Bytes photo) {
        if (state == 1) return;
        if (th.joinable()) th.join();
        state = 1;
        th = std::thread([this, photo] {
            int w = 0, h = 0; unsigned char* g = card_img_load(photo.data(), (int)photo.size(), &w, &h, 1);
            iw = w; ih = h; n = -2;
            if (g) { memset(&info, 0, sizeof info); n = wpc_decode(g, w, h, out.data(), (int)out.size(), &info); card_img_free(g); }
            state = 2;
        });
    }
};

struct CardsUI {
    int kind = MOD_SOUND, slot = 0; bool to8k = true;
    CardMake make; bool dirty = true; int part = 0;
    Texture2D prev{}; int prevFor = -1;
    std::vector<SheetCard> sheet; bool a4 = false;
    CardRead rd; mod_join_t* join = nullptr;
    wmod_t got{}; bool have = false; int dest = 0;
    std::string readMsg = "Open a photo of a card (or drop one here).";
};
inline CardsUI CU;

static const char* const CARD_KINDS[5] = { "SOUND", "RECIPES", "MASCOT", "SONG", "SAMPLE" };
inline void CardsBuild() {
    CardsUI& u = CU; CardMake c; c.kind = u.kind; Bytes file;
    int s = u.slot;
    switch (u.kind) {
    case MOD_SOUND:
        c.snd = A.tr[s].s; c.name = Name12(c.snd.p.name);
        c.info1 = F("TRACK %d", s + 1); c.info2 = std::string(ROLE_NAME[c.snd.role % NROLE]);
        file.assign((uint8_t*)&c.snd, (uint8_t*)&c.snd + sizeof(sound_t)); break;
    case MOD_RECIPES: {
        int on = 0; for (auto& r : A.rcp.r) on += r.on;
        c.name = "MY DICE"; c.info1 = F("%d OF %d GROUPS", on, NROLE); c.info2 = "THE DICE'S RECIPES"; c.head = 1;
        SaveRecipes();
        file.assign((uint8_t*)&A.rcp, (uint8_t*)&A.rcp + sizeof A.rcp); break; }
    case MOD_MASCOT: {
        static const char* const NM[4] = { "BASS", "BIMBAM", "DILLY", "DJ ZAZ" };
        c.spr = A.masc[s]; c.name = A.mascCustom[s] ? F("MASCOT %d", s + 1) : NM[s];
        c.info1 = F("TRACK %d", s + 1); c.info2 = F("%dx%d, %d FRAMES", c.spr.w, c.spr.h, (int)c.spr.frames.size());
        file = WspWrite(c.spr); break; }
    case MOD_SONG:
        if (!A.song[s].there) { u.make = CardMake{}; u.make.kind = u.kind; u.make.info1 = "get the song from the FM-1 (SONGS page) first"; u.dirty = false; return; }
        c.name = A.song[s].name; c.info1 = F("%d BPM", 60 + A.song[s].tempo); c.info2 = F("SONG BANK %d", s + 1); c.head = 3;
        file = A.song[s].data; break;
    default: {
        if (A.smp[s].d.empty()) { u.make = CardMake{}; u.make.kind = u.kind; u.make.info1 = "this slot is empty (SAMPLES page)"; u.dirty = false; return; }
        c.smp = u.to8k ? SmpTo8k(A.smp[s]) : A.smp[s];
        c.name = c.smp.name; if (c.name.empty()) c.name = F("SAMPLE %d", s + 1);
        c.info1 = F("%.2f S AT %d HZ", c.smp.d.size() / (double)c.smp.rate, c.smp.rate);
        file = SmpPack(c.smp); break; }
    }
    if (!CardPack(c, file)) c.info2 = "too big for cards";
    u.make = c; u.part = 0; u.prevFor = -1; u.dirty = false;
}

inline std::string CardFileName(const CardMake& c, int part) {
    std::string n; for (char ch : c.name) n += isalnum((unsigned char)ch) ? (char)tolower((unsigned char)ch) : '-';
    return DataPath("exports/cards/" + std::string(MOD_KIND_NAME[c.kind]) + "-" + n + "-" + std::to_string(part + 1) + "of" + std::to_string(c.count) + ".png");
}

// a card's bytes read: put with the others; a whole set unpacked
inline void CardsTake(const uint8_t* b, int n) {
    CardsUI& u = CU;
    if (!u.join) { u.join = new mod_join_t; mod_join_reset(u.join); }
    int r = mod_join_add(u.join, b, n);
    if (r < 0) { u.readMsg = "That code isn't a MOD MAKER card."; return; }
    if (r < 2) { u.readMsg = F("Card %d of %d read. %d to go.", b[4] + 1, u.join->count, u.join->count - u.join->have); return; }
    if (u.have) mod_free(&u.got);
    u.have = mod_unpack(u.join->buf, (int)u.join->total, &u.got) == 0;
    u.readMsg = u.have ? F("Read: %s \"%s\", %d bytes.", MOD_KIND_NAME[u.got.kind], u.got.name, u.got.n) : "The cards read, but what they carry is damaged.";
    mod_join_reset(u.join);
}
void CardsPhoto(const Bytes& b) { CU.rd.Start(b); CU.readMsg = "Looking for the code..."; }

// what a read set carries, here (and to the FM-1)
inline bool CardsApply(bool send) {
    CardsUI& u = CU; wmod_t& m = u.got; int d = u.dest;
    Bytes b(m.file, m.file + m.n);
    switch (m.kind) {
    case MOD_SOUND:
        if (m.n != (int)sizeof(sound_t)) return false;
        PushUndo(d, A.tr[d].s); memcpy(&A.tr[d].s, m.file, sizeof(sound_t)); A.tr[d].laid = false; Apply(d, false);
        if (send && Need()) SendTrack(d);
        Say(F("track %d: %s, from a card", d + 1, Name12(A.tr[d].s.p.name).c_str())); return true;
    case MOD_RECIPES:
        if (m.n != (int)sizeof(recipes_t)) return false;
        memcpy(&A.rcp, m.file, sizeof A.rcp); SaveRecipes();
        if (send && Need()) PutFile("recipes.wrcp", b);
        Say("the dice's recipes, from a card"); return true;
    case MOD_MASCOT:
        if (!WspRead(m.file, m.n, A.masc[d])) return false;
        A.mascCustom[d] = true;
        if (send && Need()) PutFile("mascot" + std::to_string(d + 1) + ".wsp", b, [] { RefreshFiles(); });
        Say(F("track %d's mascot, from a card", d + 1)); return true;
    case MOD_SONG: {
        std::string n; for (char ch : std::string(m.name)) n += isalnum((unsigned char)ch) ? ch : '-';
        SaveBytes(DataPath("songs/" + (n.empty() ? std::string("card") : n) + ".wsong"), b); ScanLib();
        if (send && Need()) PutFile("song" + std::to_string(d + 1) + ".wsong", b, [d, b] { A.song[d].data = b; ParseSong(A.song[d]); RefreshFiles(); });
        Say(F("the song \"%s\" is in the library (SONGS page)", m.name)); return true; }
    case MOD_SAMPLE: {
        SlotSample s; if (!SmpUnpack(b, s)) return false;
        A.smp[d] = s; A.smpGot[d] = true; core_sample(d, b.data(), (uint32_t)b.size());
        if (send && Need()) PutFile("sample" + std::to_string(d + 1) + ".wsmp", b, [] { RefreshFiles(); });
        Say(F("sample slot %d: %s, from a card", d + 1, s.name.c_str())); return true; }
    }
    return false;
}

inline void PageCards() {
    using namespace ui;
    CardsUI& u = CU;
    if (u.rd.state == 2) {
        u.rd.state = 0;
        if (u.rd.n >= 0) CardsTake(u.rd.out.data(), u.rd.n);
        else u.readMsg = u.rd.n == -2 ? "That picture couldn't be opened." :
            F("No code found in the %dx%d photo. Fill the picture with the card, light it evenly, hold still.", u.rd.iw, u.rd.ih);
    }
    // MAKE
    Panel({ 16, 76, 700, 610 }, "MAKE CARDS");
    int k = u.kind - 1;
    if (Cycle({ 32, 112, 220, 40 }, "WHAT", k, 5, CARD_KINDS, ROLE_COL[2])) { u.kind = k + 1; u.dirty = true; }
    int nslot = u.kind == MOD_RECIPES ? 1 : (u.kind == MOD_SONG || u.kind == MOD_SAMPLE) ? 8 : 4;
    if (u.slot >= nslot) u.slot = 0;
    static const char* const SL[8] = { "1", "2", "3", "4", "5", "6", "7", "8" };
    if (nslot > 1 && Cycle({ 262, 112, 150, 40 }, u.kind == MOD_SOUND || u.kind == MOD_MASCOT ? "TRACK" : "SLOT", u.slot, nslot, SL, ROLE_COL[3])) u.dirty = true;
    if (u.kind == MOD_SAMPLE && Toggle({ 422, 112, 120, 40 }, "8 KHZ", u.to8k, ROLE_COL[0])) u.dirty = true;
    if (Button({ 552, 112, 150, 40 }, "REFRESH", C_MUTE, false, 10)) u.dirty = true;
    if (u.dirty) CardsBuild();
    CardMake& c = u.make;
    // the preview
    Rectangle pv = { 32, 166, 300, 420 };
    if (c.ok()) {
        int key = u.part * 1000 + u.kind * 10 + u.slot;
        if (u.prevFor != key || !u.prev.id) {
            Image im = CardFront(c, u.part); ImageResize(&im, 300, 420);
            if (u.prev.id) UnloadTexture(u.prev);
            u.prev = LoadTextureFromImage(im); UnloadImage(im); u.prevFor = key;
        }
        DrawTexture(u.prev, (int)pv.x, (int)pv.y, WHITE);
    } else DrawRectangleRec(pv, C_PANEL2);
    Bevel(pv, true);
    float x = 350, y = 170;
    Text(c.name.empty() ? "-" : c.name.c_str(), x, y, 20, C_TXT); y += 30;
    Text(c.info1.c_str(), x, y, 10, C_MUTE); y += 18;
    Text(c.info2.c_str(), x, y, 10, C_MUTE); y += 26;
    if (c.ok()) {
        Text(F("%d bytes on %d card%s", (int)c.set.size(), c.count, c.count > 1 ? "s" : "").c_str(), x, y, 10, C_TXT); y += 18;
        Text(F("dots %.2f mm, %dx%d", c.mpx * 25.4 / 600, c.W, c.H).c_str(), x, y, 10, C_MUTE); y += 26;
        if (c.count > 1) {
            if (Button({ x, y, 80, 34 }, "<", C_TXT, false, 10)) u.part = (u.part + c.count - 1) % c.count;
            Text(F("CARD %d/%d", u.part + 1, c.count).c_str(), x + 92, y + 12, 10, C_TXT);
            if (Button({ x + 200, y, 80, 34 }, ">", C_TXT, false, 10)) u.part = (u.part + 1) % c.count;
            y += 46;
        }
        if (Button({ x, y, 340, 40 }, "SAVE AS PNG", ROLE_COL[2], false, 10)) {
            for (int i = 0; i < c.count; i++) { Image im = CardFront(c, i); ExportImage(im, CardFileName(c, i).c_str()); UnloadImage(im); }
            Image b = CardBack(c.kind); ExportImage(b, DataPath(std::string("exports/cards/back-") + (c.kind == MOD_SAMPLE ? "sample" : "software") + ".png").c_str()); UnloadImage(b);
            Say("saved in " + PlatShownDir() + "/exports/cards");
        }
        y += 50;
        if (Button({ x, y, 340, 40 }, "ADD TO THE PRINT SHEET", ROLE_COL[0], false, 10)) {
            auto sp = std::make_shared<CardMake>(c);
            for (int i = 0; i < c.count; i++) u.sheet.push_back({ sp, i });
            Say(F("%d card%s on the sheet", (int)u.sheet.size(), u.sheet.size() > 1 ? "s" : ""));
        }
        y += 50;
    }
    y = 520;
    Text(F("PRINT SHEET: %d card%s, %d page%s", (int)u.sheet.size(), u.sheet.size() == 1 ? "" : "s", (int)(u.sheet.size() + 8) / 9 * 2, (u.sheet.size() + 8) / 9 * 2 == 1 ? "" : "s").c_str(), x, y, 10, C_TXT);
    static const char* const PAPER[2] = { "LETTER", "A4" };
    int pa = u.a4;
    if (Cycle({ x, y + 18, 150, 40 }, "PAPER", pa, 2, PAPER, C_MUTE)) u.a4 = pa;
    if (Button({ x + 160, y + 18, 90, 40 }, "PDF", ROLE_COL[1], false, 10) && !u.sheet.empty()) {
        std::string pdf = SheetPdf(u.sheet, u.a4), path = DataPath("exports/cards/sheet-" + Stamp() + ".pdf");
        SaveBytes(path, Bytes(pdf.begin(), pdf.end()));
        Say("saved " + path);
    }
    if (Button({ x + 260, y + 18, 80, 40 }, "CLEAR", C_MUTE, false, 10)) u.sheet.clear();

    // READ
    Panel({ 732, 76, 532, 610 }, "READ CARDS");
    float rx = 748, ry = 112;
#ifdef __ANDROID__
    if (Button({ rx, ry, 240, 44 }, "CAMERA", ROLE_COL[2], false, 20)) PlatPick(3);
    if (Button({ rx + 252, ry, 240, 44 }, "PHOTO", ROLE_COL[3], false, 20)) PlatPick(4);
#else
    if (Button({ rx, ry, 300, 44 }, "OPEN A PHOTO", ROLE_COL[2], false, 20)) PlatPick(4);
#endif
    ry += 60;
    if (u.rd.state == 1) Text("reading...", rx, ry, 20, ROLE_COL[2]);
    // the message, cut into lines
    {
        std::string m = u.readMsg, line; float ly = ry + 30;
        size_t at = 0;
        while (at < m.size()) {
            size_t sp = m.find(' ', at); std::string w = m.substr(at, sp == std::string::npos ? std::string::npos : sp - at + 1);
            if (TextW((line + w).c_str(), 10) > 490) { Text(line.c_str(), rx, ly, 10, C_TXT); ly += 16; line.clear(); }
            line += w; at = sp == std::string::npos ? m.size() : sp + 1;
        }
        Text(line.c_str(), rx, ly, 10, C_TXT);
    }
    ry += 90;
    if (u.join && u.join->count > 1 && u.join->have < u.join->count) {
        for (int i = 0; i < u.join->count; i++) {
            Rectangle b = { rx + i * 34.0f, ry, 28, 28 };
            DrawRectangleRec(b, u.join->got[i] ? ROLE_COL[0] : C_PANEL2); Bevel(b, !u.join->got[i]);
            TextC(SL[i % 8], b, 10, u.join->got[i] ? C_LO : C_MUTE);
        }
        ry += 44;
    }
    if (u.have) {
        wmod_t& m = u.got;
        Text(F("%s  \"%s\"", MOD_KIND_NAME[m.kind], m.name).c_str(), rx, ry, 20, ROLE_COL[2]); ry += 34;
        if (m.kind == MOD_SOUND && m.n == (int)sizeof(sound_t)) { Creature(((sound_t*)m.file)->p.name, rx, ry, 4, 0); TagDraw(((sound_t*)m.file)->p.name, rx + 100, ry + 20, 96, 24, 3); ry += 100; }
        int nd = m.kind == MOD_RECIPES ? 0 : (m.kind == MOD_SONG || m.kind == MOD_SAMPLE) ? 8 : 4;
        if (u.dest >= std::max(1, nd)) u.dest = 0;
        if (nd) Cycle({ rx, ry, 220, 40 }, m.kind == MOD_SOUND || m.kind == MOD_MASCOT ? "TO TRACK" : "TO SLOT", u.dest, nd, SL, ROLE_COL[3]);
        ry += 54;
        if (Button({ rx, ry, 240, 44 }, "LOAD HERE", ROLE_COL[0], false, 10)) { if (!CardsApply(false)) Say("what the card carries doesn't fit here", true); }
        if (Button({ rx + 252, ry, 240, 44 }, "SEND TO FM-1", ROLE_COL[1], false, 10)) { if (!CardsApply(true)) Say("what the card carries doesn't fit here", true); }
    }
}

// --cards DIR: every kind made into cards, saved (PNG, a PDF sheet) and read back from the PNGs, whole and at half
// size; 0 when everything read back as it was made
inline int CardsSelfTest(const std::string& dir) {
    CardsUI& u = CU; int bad = 0;
    fs::create_directories(dir);
    // a sample to carry: 0.6 s at 16 kHz, a falling chirp
    SlotSample s; s.name = "CHIRPZ"; s.rate = 16000; s.root = 60; s.kind = SK_HIT;
    for (int i = 0; i < 9600; i++) s.d.push_back((int8_t)(110 * sin(i * (0.25 - i * 0.00002)) * exp(-i / 3000.0)));
    A.smp[0] = s; A.smpGot[0] = true;
    A.song[0].data.assign(7600, 0); for (int i = 0; i < 7600; i++) A.song[0].data[i] = (uint8_t)(i % 368 < 120 ? (i * 13) % 40 : (i / 7) % 3);
    A.song[0].there = true; A.song[0].name = "NIGHT BUS"; A.song[0].tempo = 64;
    for (int t = 0; t < 4; t++) BuiltIn(t);
    std::vector<SheetCard> sheet;
    for (int kind = MOD_SOUND; kind < MOD_KINDS; kind++) {
        u.kind = kind; u.slot = kind == MOD_MASCOT ? 1 : 0; u.to8k = true; CardsBuild();
        CardMake& c = u.make;
        Bytes want;
        switch (kind) {
        case MOD_SOUND: want.assign((uint8_t*)&A.tr[0].s, (uint8_t*)&A.tr[0].s + sizeof(sound_t)); break;
        case MOD_RECIPES: want.assign((uint8_t*)&A.rcp, (uint8_t*)&A.rcp + sizeof A.rcp); break;
        case MOD_MASCOT: want = WspWrite(A.masc[1]); break;
        case MOD_SONG: want = A.song[0].data; break;
        default: want = SmpPack(SmpTo8k(s)); break;
        }
        printf("%-8s \"%s\": file %d B, set %d B, %d card(s), dots %d px, %dx%d\n", MOD_KIND_NAME[kind], c.name.c_str(), (int)want.size(), (int)c.set.size(), c.count, c.mpx, c.W, c.H);
        auto sp = std::make_shared<CardMake>(c);
        for (int half = 0; half < 2; half++) {
            mod_join_reset(u.join ? u.join : (u.join = new mod_join_t));
            if (u.have) { mod_free(&u.got); u.have = false; }
            for (int i = c.count - 1; i >= 0; i--) {
                Image im = CardFront(c, i);
                if (half) ImageResize(&im, CARD_W / 2, CARD_H / 2);
                std::string p = dir + "/" + MOD_KIND_NAME[kind] + "-" + std::to_string(i + 1) + (half ? "-half" : "") + ".png";
                ExportImage(im, p.c_str()); UnloadImage(im);
                if (!half) sheet.push_back({ sp, i });
                Bytes png; LoadBytes(p, png);
                int w, h; unsigned char* g = card_img_load(png.data(), (int)png.size(), &w, &h, 1);
                std::vector<uint8_t> out(8192); wpc_info_t in{};
                double t0 = GetTime();
                int n = g ? wpc_decode(g, w, h, out.data(), (int)out.size(), &in) : -2;
                if (g) card_img_free(g);
                printf("   card %d/%d %s: %s (%.0f ms, fixed %d)\n", i + 1, c.count, half ? "300 dpi" : "600 dpi", n >= 0 ? "read" : "NOT READ", (GetTime() - t0) * 1000, in.fixed);
                if (n >= 0) CardsTake(out.data(), n);
            }
            bool same = u.have && u.got.kind == kind && u.got.n == (int)want.size() &&
                        (kind == MOD_SAMPLE ? !memcmp(u.got.file, want.data(), 24) : !memcmp(u.got.file, want.data(), want.size()));
            printf("   %s\n", same ? "ok: the same back" : "FAIL");
            bad += !same;
        }
    }
    for (int a4 = 0; a4 < 2; a4++) {
        std::string pdf = SheetPdf(sheet, a4);
        SaveBytes(dir + (a4 ? "/sheet-a4.pdf" : "/sheet-letter.pdf"), Bytes(pdf.begin(), pdf.end()));
        printf("sheet %s: %d cards, %d KB\n", a4 ? "A4" : "letter", (int)sheet.size(), (int)pdf.size() / 1024);
    }
    Image b = CardBack(MOD_SAMPLE); ExportImage(b, (dir + "/back-sample.png").c_str()); UnloadImage(b);
    printf(bad ? "%d FAILED\n" : "all ok\n", bad);
    return bad ? 1 : 0;
}
