#include "ui/hud_renderer.h"

#include <dwrite_1.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace hunger {
namespace {

constexpr float kPi = 3.14159265358979f;

// Layout in 1080p pixels; multiplied by the scale.
constexpr float kPad = 10, kIcon = 30, kIconGap = 10;
constexpr float kBlockW = 17, kBlockH = 8, kBlockGap = 3, kSkew = 3;
constexpr float kLabelSize = 11, kInfoSize = 10.5f, kDebugSize = 11;
constexpr float kBlocksY = kPad + 16;
constexpr float kInfoY = kBlocksY + kBlockH + 6;
constexpr float kDebugLine = 14;
constexpr float kRow = kInfoY - kPad + 6;  // height of one bar row (the sickness bar sits below hunger)

D2D1_COLOR_F C(const Rgba& c, float alpha = 1.0f) { return D2D1::ColorF(c.r, c.g, c.b, c.a * alpha); }
D2D1_COLOR_F Mix(const Rgba& a, const Rgba& b, float t, float alpha = 1.0f) {
    return D2D1::ColorF(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t,
                        (a.a + (b.a - a.a) * t) * alpha);
}

const Rgba& FillFor(const HudStyle& s, Tier t) {
    switch (t) {
        case Tier::Hungry: return s.fillHungry;
        case Tier::VeryHungry: return s.fillVeryHungry;
        case Tier::Starving:
        case Tier::Empty: return s.fillStarving;
        default: return s.fill;
    }
}

template <typename T>
void SafeRelease(T*& p) {
    if (p) { p->Release(); p = nullptr; }
}

ID2D1PathGeometry* Parallelogram(ID2D1Factory* f, float x, float y, float w, float h, float skew) {
    ID2D1PathGeometry* g = nullptr;
    if (FAILED(f->CreatePathGeometry(&g))) return nullptr;
    ID2D1GeometrySink* sink = nullptr;
    g->Open(&sink);
    sink->BeginFigure(D2D1::Point2F(x + skew, y), D2D1_FIGURE_BEGIN_FILLED);
    D2D1_POINT_2F pts[3] = {{x + skew + w, y}, {x + w, y + h}, {x, y + h}};
    sink->AddLines(pts, 3);
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();
    sink->Release();
    return g;
}

ID2D1PathGeometry* Arc(ID2D1Factory* f, D2D1_POINT_2F c, float r, float progress) {
    ID2D1PathGeometry* g = nullptr;
    if (FAILED(f->CreatePathGeometry(&g))) return nullptr;
    ID2D1GeometrySink* sink = nullptr;
    g->Open(&sink);
    float a = std::clamp(progress, 0.0f, 0.9999f) * 2 * kPi;
    sink->BeginFigure(D2D1::Point2F(c.x, c.y - r), D2D1_FIGURE_BEGIN_HOLLOW);
    sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(c.x + r * std::sin(a), c.y - r * std::cos(a)), D2D1::SizeF(r, r), 0,
                                  D2D1_SWEEP_DIRECTION_CLOCKWISE, a > kPi ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    sink->Close();
    sink->Release();
    return g;
}

// Button prompt glyphs, in the same language as the bar: dark translucent body,
// thin light outline, cream label, bar fill colour for the active part.
struct GlyphStyle {
    Rgba body, outline, accent;
    float alpha;
};

constexpr float kGlyphH = 13;

// XInput bits (see ParsePadButtons), in display order. The d-pad is drawn as one glyph.
enum PadBit : int {
    kUp = 0x0001, kDown = 0x0002, kLeft = 0x0004, kRight = 0x0008, kMenu = 0x0010, kView = 0x0020,
    kLS = 0x0040, kRS = 0x0080, kLB = 0x0100, kRB = 0x0200, kA = 0x1000, kB = 0x2000, kX = 0x4000, kY = 0x8000,
    kLT = kPadLeftTrigger, kRT = kPadRightTrigger,
};

// Draws the key cap and gamepad glyphs from x (layout units); returns the end x.
template <typename Text, typename Measure>
float DrawControls(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, const GlyphStyle& g, const std::wstring& key,
                   int pad, float x, float y, float k, Text text, Measure measure, D2D1_COLOR_F sepColor) {
    const float a = g.alpha;
    const float H = kGlyphH, cy = y + H / 2;
    const D2D1_COLOR_F body = C(g.body, a * 1.2f);
    const D2D1_COLOR_F stroke = D2D1::ColorF(1, 1, 1, std::min(1.0f, g.outline.a * 2.6f) * a);
    const D2D1_COLOR_F label = D2D1::ColorF(0.93f, 0.89f, 0.80f, 0.92f * a);
    const D2D1_COLOR_F accent = C(g.accent, 0.95f * a);
    auto P = [&](float px, float py) { return D2D1::Point2F(px * k, py * k); };
    auto centered = [&](const std::wstring& s, float cx, float size) {
        float w = measure(s, size);
        text(s, cx - w / 2, cy - size * 0.66f, size, DWRITE_FONT_WEIGHT_SEMI_BOLD, label, 0.2f);
    };
    auto roundRect = [&](float rx, float ry, float w, float h, float rad) {
        D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(rx * k, ry * k, (rx + w) * k, (ry + h) * k), rad * k, rad * k);
        brush->SetColor(D2D1::ColorF(0, 0, 0, 0.45f * a));  // drop shadow, like the blocks
        D2D1_ROUNDED_RECT sh = rr;
        sh.rect.left += 1; sh.rect.right += 1; sh.rect.top += 1; sh.rect.bottom += 1;
        rt->FillRoundedRectangle(sh, brush);
        brush->SetColor(body);
        rt->FillRoundedRectangle(rr, brush);
        brush->SetColor(stroke);
        rt->DrawRoundedRectangle(rr, brush, 1.0f * k);
    };
    auto circle = [&](float cx, float r) {
        brush->SetColor(D2D1::ColorF(0, 0, 0, 0.45f * a));
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx * k + 1, cy * k + 1), r * k, r * k), brush);
        brush->SetColor(body);
        rt->FillEllipse(D2D1::Ellipse(P(cx, cy), r * k, r * k), brush);
        brush->SetColor(stroke);
        rt->DrawEllipse(D2D1::Ellipse(P(cx, cy), r * k, r * k), brush, 1.0f * k);
    };
    auto separator = [&](const wchar_t* s) {
        x += 3;
        float w = measure(s, 9.0f);
        text(s, x, cy - 9.0f * 0.66f, 9.0f, DWRITE_FONT_WEIGHT_NORMAL, sepColor, 0.0f);
        x += w + 3;
    };

    if (!key.empty()) {  // keyboard key cap with a slightly raised face
        float size = key.size() > 3 ? 6.5f : 7.5f;
        float w = std::max(H + 2, measure(key, size) + 8);
        roundRect(x, y, w, H, 2.5f);
        brush->SetColor(D2D1::ColorF(1, 1, 1, 0.10f * a));
        rt->DrawLine(P(x + 2.5f, y + H - 2.2f), P(x + w - 2.5f, y + H - 2.2f), brush, 1.0f * k);
        centered(key, x + w / 2, size);
        x += w;
        if (pad) separator(L"/");
    }

    bool first = true;
    auto next = [&] {
        if (!first) separator(L"+");
        first = false;
    };
    const std::pair<int, const wchar_t*> shoulders[] = {{kLB, L"LB"}, {kRB, L"RB"}, {kLT, L"LT"}, {kRT, L"RT"}};
    for (auto [bit, name] : shoulders) {
        if (!(pad & bit)) continue;
        next();
        bool trigger = bit == kLT || bit == kRT;
        float w = trigger ? 15.0f : 19.0f;
        if (trigger) roundRect(x, y - 0.5f, w, H + 1, 5.0f);   // taller, rounder: a trigger
        else roundRect(x, y + 2, w, H - 4, 4.5f);              // flat pill: a bumper
        centered(name, x + w / 2, 6.5f);
        x += w;
    }
    const std::pair<int, const wchar_t*> sticks[] = {{kLS, L"L"}, {kRS, L"R"}};
    for (auto [bit, name] : sticks) {
        if (!(pad & bit)) continue;
        next();
        circle(x + H / 2, H / 2);
        brush->SetColor(D2D1::ColorF(1, 1, 1, 0.35f * a));
        rt->DrawEllipse(D2D1::Ellipse(P(x + H / 2, cy), H * 0.3f * k, H * 0.3f * k), brush, 0.8f * k);
        centered(name, x + H / 2, 6.0f);
        x += H;
    }
    if (pad & kView) {  // two overlapping windows
        next();
        circle(x + H / 2, H / 2);
        brush->SetColor(label);
        float cx = x + H / 2;
        rt->DrawRectangle(D2D1::RectF((cx - 3.2f) * k, (cy - 2.6f) * k, (cx + 1.0f) * k, (cy + 0.8f) * k), brush, 0.9f * k);
        rt->DrawRectangle(D2D1::RectF((cx - 1.0f) * k, (cy - 0.8f) * k, (cx + 3.2f) * k, (cy + 2.6f) * k), brush, 0.9f * k);
        x += H;
    }
    if (pad & kMenu) {  // three lines
        next();
        circle(x + H / 2, H / 2);
        brush->SetColor(label);
        float cx = x + H / 2;
        for (float dy : {-2.2f, 0.0f, 2.2f}) rt->DrawLine(P(cx - 3, cy + dy), P(cx + 3, cy + dy), brush, 0.9f * k);
        x += H;
    }
    const std::pair<int, const wchar_t*> faces[] = {{kA, L"A"}, {kB, L"B"}, {kX, L"X"}, {kY, L"Y"}};
    for (auto [bit, name] : faces) {
        if (!(pad & bit)) continue;
        next();
        circle(x + H / 2, H / 2);
        centered(name, x + H / 2, 7.5f);
        x += H;
    }
    if (int dirs = pad & (kUp | kDown | kLeft | kRight)) {  // d-pad cross, pressed arms lit
        next();
        ID2D1Factory* f = nullptr;
        rt->GetFactory(&f);
        float cx = x + H / 2, t = H * 0.42f / 2, e = H / 2 + 0.5f;
        ID2D1PathGeometry* cross = nullptr;
        if (f && SUCCEEDED(f->CreatePathGeometry(&cross))) {
            ID2D1GeometrySink* sink = nullptr;
            cross->Open(&sink);
            D2D1_POINT_2F pts[12] = {P(cx - t, cy - e), P(cx + t, cy - e), P(cx + t, cy - t), P(cx + e, cy - t),
                                     P(cx + e, cy + t), P(cx + t, cy + t), P(cx + t, cy + e), P(cx - t, cy + e),
                                     P(cx - t, cy + t), P(cx - e, cy + t), P(cx - e, cy - t), P(cx - t, cy - t)};
            sink->BeginFigure(pts[0], D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLines(pts + 1, 11);
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
            sink->Release();
            D2D1_MATRIX_3X2_F saved;
            rt->GetTransform(&saved);
            brush->SetColor(D2D1::ColorF(0, 0, 0, 0.45f * a));
            rt->SetTransform(D2D1::Matrix3x2F::Translation(1, 1) * saved);
            rt->FillGeometry(cross, brush);
            rt->SetTransform(saved);
            brush->SetColor(body);
            rt->FillGeometry(cross, brush);
            brush->SetColor(accent);
            float in = 1.3f;  // keep the lit arm inside the outline
            if (dirs & kUp) rt->FillRectangle(D2D1::RectF((cx - t + 0.6f) * k, (cy - e + in) * k, (cx + t - 0.6f) * k, (cy - t) * k), brush);
            if (dirs & kDown) rt->FillRectangle(D2D1::RectF((cx - t + 0.6f) * k, (cy + t) * k, (cx + t - 0.6f) * k, (cy + e - in) * k), brush);
            if (dirs & kLeft) rt->FillRectangle(D2D1::RectF((cx - e + in) * k, (cy - t + 0.6f) * k, (cx - t) * k, (cy + t - 0.6f) * k), brush);
            if (dirs & kRight) rt->FillRectangle(D2D1::RectF((cx + t) * k, (cy - t + 0.6f) * k, (cx + e - in) * k, (cy + t - 0.6f) * k), brush);
            brush->SetColor(stroke);
            rt->DrawGeometry(cross, brush, 1.0f * k);
            cross->Release();
        }
        if (f) f->Release();
        x += H;
    }
    return x;
}

}  // namespace

HudRenderer::~HudRenderer() {
    for (auto& f : formats_) SafeRelease(f.format);
}

IDWriteTextFormat* HudRenderer::Format(const std::wstring& family, float size, DWRITE_FONT_WEIGHT weight) {
    for (auto& f : formats_)
        if (f.family == family && std::fabs(f.size - size) < 0.01f && f.weight == weight) return f.format;
    IDWriteTextFormat* fmt = nullptr;
    if (FAILED(dwrite_->CreateTextFormat(family.c_str(), nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                         DWRITE_FONT_STRETCH_SEMI_CONDENSED, size, L"en-us", &fmt))) {
        // Font missing: fall back to Segoe UI.
        if (FAILED(dwrite_->CreateTextFormat(L"Segoe UI", nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                             DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &fmt)))
            return nullptr;
    }
    fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    formats_.push_back({family, size, weight, fmt});
    return fmt;
}

D2D1_SIZE_F HudRenderer::LayoutSize(const HudStyle& s, float scale, size_t debugLines) const {
    float w = kPad + kIcon + kIconGap + s.blocks * (kBlockW + kBlockGap) + kSkew + 60 + kPad;
    w = std::max(w, kPad + kIcon + kIconGap + 300.0f);  // room for the recipe line
    float h = kInfoY + kRow + 28 + kPad;  // room for the sickness row and its cure line
    if (debugLines) {
        w = std::max(w, 520.0f);
        h += 6 + debugLines * kDebugLine;
    }
    return D2D1::SizeF(std::ceil(w * scale), std::ceil(h * scale));
}

void HudRenderer::Draw(ID2D1RenderTarget* rt, const HudStyle& s, const HudState& st, float k) {
    float vis = (float)std::clamp(st.visibility, 0.0, 1.0);
    if (vis <= 0.001f && st.debugLines.empty()) return;

    ID2D1SolidColorBrush* brush = nullptr;
    if (FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0), &brush))) return;
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    const Rgba& tierFill = FillFor(s, st.tier);
    bool starving = st.tier == Tier::Starving || st.tier == Tier::Empty;
    float pulse = starving ? 0.70f + 0.30f * std::sin((float)st.time * 4.5f) : 1.0f;
    Rgba shadow{0, 0, 0, 0.55f};
    Rgba white{1, 1, 1, 1};

    auto text = [&](const std::wstring& str, float x, float y, float size, DWRITE_FONT_WEIGHT weight,
                    D2D1_COLOR_F color, float spacing) {
        IDWriteTextFormat* fmt = Format(s.fontFamily, size * k, weight);
        if (!fmt || str.empty()) return 0.0f;
        IDWriteTextLayout* layout = nullptr;
        if (FAILED(dwrite_->CreateTextLayout(str.c_str(), (UINT32)str.size(), fmt, 2000, 200, &layout))) return 0.0f;
        IDWriteTextLayout1* layout1 = nullptr;
        if (spacing > 0 && SUCCEEDED(layout->QueryInterface(&layout1))) {
            layout1->SetCharacterSpacing(0, spacing * k, 0, DWRITE_TEXT_RANGE{0, (UINT32)str.size()});
            layout1->Release();
        }
        brush->SetColor(D2D1::ColorF(0, 0, 0, 0.6f * color.a));
        rt->DrawTextLayout(D2D1::Point2F(x * k + 1, y * k + 1), layout, brush);
        brush->SetColor(color);
        rt->DrawTextLayout(D2D1::Point2F(x * k, y * k), layout, brush);
        DWRITE_TEXT_METRICS m{};
        layout->GetMetrics(&m);
        layout->Release();
        return m.widthIncludingTrailingWhitespace / k;
    };

    auto measure = [&](const std::wstring& str, float size) {
        IDWriteTextFormat* fmt = Format(s.fontFamily, size * k, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        IDWriteTextLayout* layout = nullptr;
        if (!fmt || str.empty() ||
            FAILED(dwrite_->CreateTextLayout(str.c_str(), (UINT32)str.size(), fmt, 2000, 200, &layout)))
            return 0.0f;
        DWRITE_TEXT_METRICS m{};
        layout->GetMetrics(&m);
        layout->Release();
        return m.width / k;
    };

    if (vis > 0.001f) {
        // ---- icon: diamond frame with a drumstick ----
        D2D1_POINT_2F c = D2D1::Point2F((kPad + kIcon / 2) * k, (kBlocksY + kBlockH / 2 - 4) * k);
        float r = 13 * k;
        ID2D1PathGeometry* diamond = nullptr;
        if (SUCCEEDED(d2d_->CreatePathGeometry(&diamond))) {
            ID2D1GeometrySink* sink = nullptr;
            diamond->Open(&sink);
            sink->BeginFigure(D2D1::Point2F(c.x, c.y - r), D2D1_FIGURE_BEGIN_FILLED);
            D2D1_POINT_2F pts[3] = {{c.x + r, c.y}, {c.x, c.y + r}, {c.x - r, c.y}};
            sink->AddLines(pts, 3);
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
            sink->Release();
            brush->SetColor(C(s.empty, vis));
            rt->FillGeometry(diamond, brush);
            brush->SetColor(Mix(s.outline, tierFill, starving ? 0.8f * pulse : 0.25f, vis * 1.6f));
            rt->DrawGeometry(diamond, brush, 1.2f * k);
            diamond->Release();
        }
        D2D1_COLOR_F iconColor = C(st.tier == Tier::Satiated ? white : tierFill, vis * (starving ? pulse : 0.95f));
        brush->SetColor(iconColor);
        float u = k;
        // Drumstick: a wide meat body tapering into a short bone with two knobs.
        D2D1_POINT_2F meat = D2D1::Point2F(c.x - 1.8f * u, c.y - 1.8f * u);
        D2D1_MATRIX_3X2_F saved;
        rt->GetTransform(&saved);
        rt->SetTransform(D2D1::Matrix3x2F::Rotation(45, meat) * saved);
        rt->FillEllipse(D2D1::Ellipse(meat, 6.6f * u, 5.0f * u), brush);
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(meat.x + 4.0f * u, meat.y), 3.6f * u, 3.0f * u), brush);
        rt->SetTransform(saved);
        rt->DrawLine(D2D1::Point2F(c.x + 2.0f * u, c.y + 2.0f * u), D2D1::Point2F(c.x + 5.4f * u, c.y + 5.4f * u), brush,
                     2.6f * u);
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(c.x + 7.0f * u, c.y + 4.9f * u), 1.9f * u, 1.9f * u), brush);
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(c.x + 4.9f * u, c.y + 7.0f * u), 1.9f * u, 1.9f * u), brush);
        // Darker inner "cut" so it reads as meat, not a flat blob.
        brush->SetColor(D2D1::ColorF(0, 0, 0, 0.28f * vis));
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(meat.x - 1.6f * u, meat.y - 1.6f * u), 2.0f * u, 1.6f * u), brush);

        // ---- hold-to-craft ring ----
        if (st.crafting && !st.recipeMedicine) {
            float rr = 17.5f * k;
            brush->SetColor(D2D1::ColorF(0, 0, 0, 0.45f * vis));
            rt->DrawEllipse(D2D1::Ellipse(c, rr, rr), brush, 2.6f * k);
            if (ID2D1PathGeometry* arc = Arc(d2d_, c, rr, (float)st.craftProgress)) {
                brush->SetColor(C(white, vis));
                rt->DrawGeometry(arc, brush, 2.0f * k);
                arc->Release();
            }
        }

        // ---- label + tier ----
        float x0 = kPad + kIcon + kIconGap;
        float lw = s.showLabel ? text(s.label, x0, kPad, kLabelSize, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                      C(white, 0.9f * vis), 2.0f)
                               : 0.0f;
        if (st.tier != Tier::Satiated) {
            std::wstring tier = std::wstring(s.showLabel ? L"\u00B7  " : L"") + TierName(st.tier);
            text(tier, x0 + lw + (s.showLabel ? 6 : 0), kPad, kLabelSize, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                 C(tierFill, vis * pulse), 2.0f);
        }

        // ---- blocks ----
        int n = s.blocks;
        double per = 100.0 / n;
        double filled = std::clamp(st.hunger, 0.0, 100.0);
        double preview = std::clamp(st.hunger + st.pending, 0.0, 100.0);
        for (int i = 0; i < n; ++i) {
            float bx = (x0 + i * (kBlockW + kBlockGap)) * k;
            float by = kBlocksY * k;
            ID2D1PathGeometry* g = Parallelogram(d2d_, bx, by, kBlockW * k, kBlockH * k, kSkew * k);
            if (!g) continue;
            brush->SetColor(C(shadow, vis));
            rt->SetTransform(D2D1::Matrix3x2F::Translation(1, 1) * saved);
            rt->FillGeometry(g, brush);
            rt->SetTransform(saved);
            brush->SetColor(C(s.empty, vis));
            rt->FillGeometry(g, brush);

            auto fillPart = [&](double from, double to, D2D1_COLOR_F color) {
                double a = std::clamp((from - i * per) / per, 0.0, 1.0);
                double b = std::clamp((to - i * per) / per, 0.0, 1.0);
                if (b <= a) return;
                float left = bx + (float)a * (kBlockW + kSkew) * k;
                float right = bx + (float)b * (kBlockW + kSkew) * k;
                rt->PushAxisAlignedClip(D2D1::RectF(left, by - 1, right, by + kBlockH * k + 1), D2D1_ANTIALIAS_MODE_ALIASED);
                brush->SetColor(color);
                rt->FillGeometry(g, brush);
                rt->PopAxisAlignedClip();
            };
            fillPart(filled, preview, C(tierFill, 0.38f * vis));                     // incoming food
            fillPart(0, filled, C(tierFill, vis * pulse));                          // current value
            if (st.flash > 0) fillPart(0, filled, D2D1::ColorF(1, 1, 1, (float)st.flash * 0.7f * vis));

            brush->SetColor(C(s.outline, vis));
            rt->DrawGeometry(g, brush, 1.0f * k);
            g->Release();
        }

        // ---- value text after the blocks ----
        float tx = x0 + n * (kBlockW + kBlockGap) + kSkew + 4;
        if (s.showPercent) {
            wchar_t buf[16];
            swprintf_s(buf, L"%d%%", (int)std::ceil(filled));
            tx += text(buf, tx, kBlocksY - 3, kInfoSize, DWRITE_FONT_WEIGHT_SEMI_BOLD, C(white, 0.9f * vis), 0.5f) + 4;
        }
        if (st.pending > 0.5) {
            wchar_t buf[16];
            swprintf_s(buf, L"+%d", (int)std::ceil(st.pending));
            text(buf, tx, kBlocksY - 3, kInfoSize, DWRITE_FONT_WEIGHT_SEMI_BOLD, C(tierFill, 0.85f * vis), 0.5f);
        }

        // ---- sickness bar: a second row, yellow -> purple -> red blocks ----
        float infoY = kInfoY;
        if (st.sick) {
            const float dy = kRow;
            infoY += dy;
            double sick = std::clamp(st.sickness, 0.0, 100.0);
            double after = std::clamp(st.sickness - st.sickPending, 0.0, 100.0);
            int lastBlock = std::clamp((int)std::ceil(sick / per) - 1, 0, n - 1);
            auto blockColor = [&](int i) -> const Rgba& {
                if (i < s.sickLowBlocks) return s.sickLow;
                if (i < s.sickLowBlocks + s.sickMidBlocks) return s.sickMid;
                return s.sickHigh;
            };
            const Rgba& head = blockColor(lastBlock);
            bool critical = lastBlock >= s.sickLowBlocks + s.sickMidBlocks;
            float spulse = critical ? 0.70f + 0.30f * std::sin((float)st.time * 4.5f) : 1.0f;

            // Icon: the same diamond frame, with a medical cross.
            D2D1_POINT_2F sc = D2D1::Point2F(c.x, c.y + dy * k);
            ID2D1PathGeometry* sd = nullptr;
            if (SUCCEEDED(d2d_->CreatePathGeometry(&sd))) {
                ID2D1GeometrySink* sink = nullptr;
                sd->Open(&sink);
                sink->BeginFigure(D2D1::Point2F(sc.x, sc.y - r), D2D1_FIGURE_BEGIN_FILLED);
                D2D1_POINT_2F pts[3] = {{sc.x + r, sc.y}, {sc.x, sc.y + r}, {sc.x - r, sc.y}};
                sink->AddLines(pts, 3);
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();
                sink->Release();
                brush->SetColor(C(s.empty, vis));
                rt->FillGeometry(sd, brush);
                brush->SetColor(Mix(s.outline, head, 0.6f * spulse, vis * 1.6f));
                rt->DrawGeometry(sd, brush, 1.2f * k);
                sd->Release();
            }
            brush->SetColor(C(head, vis * spulse));
            rt->FillRectangle(D2D1::RectF(sc.x - 1.8f * k, sc.y - 6.0f * k, sc.x + 1.8f * k, sc.y + 6.0f * k), brush);
            rt->FillRectangle(D2D1::RectF(sc.x - 6.0f * k, sc.y - 1.8f * k, sc.x + 6.0f * k, sc.y + 1.8f * k), brush);
            if (st.crafting && st.recipeMedicine) {
                float rr = 17.5f * k;
                brush->SetColor(D2D1::ColorF(0, 0, 0, 0.45f * vis));
                rt->DrawEllipse(D2D1::Ellipse(sc, rr, rr), brush, 2.6f * k);
                if (ID2D1PathGeometry* arc = Arc(d2d_, sc, rr, (float)st.craftProgress)) {
                    brush->SetColor(C(white, vis));
                    rt->DrawGeometry(arc, brush, 2.0f * k);
                    arc->Release();
                }
            }

            // Label: SICKNESS · DISEASE NAME
            float sw = s.showLabel ? text(s.sicknessLabel, x0, kPad + dy, kLabelSize, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                          C(white, 0.9f * vis), 2.0f)
                                   : 0.0f;
            std::wstring dn = st.diseaseName;
            std::transform(dn.begin(), dn.end(), dn.begin(), ::towupper);
            text(std::wstring(s.showLabel ? L"\u00B7  " : L"") + dn, x0 + sw + (s.showLabel ? 6 : 0), kPad + dy,
                 kLabelSize, DWRITE_FONT_WEIGHT_SEMI_BOLD, C(head, vis * spulse), 2.0f);

            for (int i = 0; i < n; ++i) {
                float bx = (x0 + i * (kBlockW + kBlockGap)) * k;
                float by = (kBlocksY + dy) * k;
                ID2D1PathGeometry* g = Parallelogram(d2d_, bx, by, kBlockW * k, kBlockH * k, kSkew * k);
                if (!g) continue;
                brush->SetColor(C(shadow, vis));
                rt->SetTransform(D2D1::Matrix3x2F::Translation(1, 1) * saved);
                rt->FillGeometry(g, brush);
                rt->SetTransform(saved);
                brush->SetColor(C(s.empty, vis));
                rt->FillGeometry(g, brush);
                auto fillPart = [&](double from, double to, D2D1_COLOR_F color) {
                    double a = std::clamp((from - i * per) / per, 0.0, 1.0);
                    double b = std::clamp((to - i * per) / per, 0.0, 1.0);
                    if (b <= a) return;
                    float left = bx + (float)a * (kBlockW + kSkew) * k;
                    float right = bx + (float)b * (kBlockW + kSkew) * k;
                    rt->PushAxisAlignedClip(D2D1::RectF(left, by - 1, right, by + kBlockH * k + 1), D2D1_ANTIALIAS_MODE_ALIASED);
                    brush->SetColor(color);
                    rt->FillGeometry(g, brush);
                    rt->PopAxisAlignedClip();
                };
                const Rgba& bc = blockColor(i);
                fillPart(0, after, C(bc, vis * (critical ? spulse : 1.0f)));  // what stays after the medicine
                fillPart(after, sick, C(bc, 0.38f * vis));                    // being cured
                brush->SetColor(C(s.outline, vis));
                rt->DrawGeometry(g, brush, 1.0f * k);
                g->Release();
            }
            float stx = x0 + n * (kBlockW + kBlockGap) + kSkew + 4;
            if (s.showPercent) {
                wchar_t buf[16];
                swprintf_s(buf, L"%d%%", (int)std::ceil(sick));
                stx += text(buf, stx, kBlocksY + dy - 3, kInfoSize, DWRITE_FONT_WEIGHT_SEMI_BOLD, C(white, 0.9f * vis), 0.5f) + 4;
            }
            if (st.sickPending > 0.5) {
                wchar_t buf[16];
                swprintf_s(buf, L"-%d", (int)std::ceil(st.sickPending));
                text(buf, stx, kBlocksY + dy - 3, kInfoSize, DWRITE_FONT_WEIGHT_SEMI_BOLD, C(head, 0.85f * vis), 0.5f);
            }
        }

        // ---- recipe / toast line ----
        if (st.toastAlpha > 0.01 && !st.toast.empty()) {
            text(st.toast, x0, infoY, kInfoSize, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                 D2D1::ColorF(0.95f, 0.45f, 0.35f, (float)st.toastAlpha * vis), 1.5f);
        } else if (st.recipeAlpha > 0.01 && !st.recipeName.empty()) {
            float a = (float)st.recipeAlpha * vis;
            std::wstring name = st.recipeName;
            std::transform(name.begin(), name.end(), name.begin(), ::towupper);
            float w = text(L"\u25C6 " + name, x0, infoY, kInfoSize, DWRITE_FONT_WEIGHT_SEMI_BOLD, C(white, a), 1.5f);
            wchar_t buf[96];
            std::wstring line;
            bool afford;
            if (!st.recipeDetail.empty()) {
                line = st.recipeDetail;
                afford = st.recipeAfford;
            } else {
                if (st.totalMeat >= 0)
                    swprintf_s(buf, L"%d MEAT  \u2192  +%d     HAVE %d", st.recipeCost, (int)std::lround(st.recipeRestore), st.totalMeat);
                else
                    swprintf_s(buf, L"%d MEAT  \u2192  +%d", st.recipeCost, (int)std::lround(st.recipeRestore));
                line = buf;
                afford = st.totalMeat < 0 || st.totalMeat >= st.recipeCost;
            }
            text(line, x0 + w + 10, infoY, kInfoSize, DWRITE_FONT_WEIGHT_NORMAL,
                 afford ? D2D1::ColorF(0.85f, 0.85f, 0.82f, a) : D2D1::ColorF(0.95f, 0.45f, 0.35f, a), 1.0f);
        }
        // ---- discreet controls hint, fades out while the recipe line shows ----
        float hintAlpha = vis * (1.0f - (float)std::clamp(std::max(st.recipeAlpha, st.toastAlpha), 0.0, 1.0));
        if (hintAlpha > 0.01f && st.showControls && (!st.controlKey.empty() || st.controlPad)) {
            std::wstring name = st.recipeName;
            std::transform(name.begin(), name.end(), name.begin(), ::towupper);
            const float size = kInfoSize * 0.85f;
            const float y = infoY + 1;
            D2D1_COLOR_F dimText = D2D1::ColorF(0.85f, 0.85f, 0.82f, 0.55f * hintAlpha);
            float hx = x0;
            if (!name.empty())
                hx += text(name, hx, y, size, DWRITE_FONT_WEIGHT_SEMI_BOLD, C(white, 0.6f * hintAlpha), 1.2f) + 8;
            GlyphStyle gs{s.empty, s.outline, s.fill, hintAlpha};
            hx = DrawControls(rt, brush, gs, st.controlKey, st.controlPad, hx, infoY - 1, k, text, measure, dimText);
            text(st.recipeMedicine ? L"TAP NEXT  \u00B7  HOLD TAKE" : L"TAP NEXT  \u00B7  HOLD EAT", hx + 6, y, size,
                 DWRITE_FONT_WEIGHT_NORMAL, dimText, 0.8f);
        }
        // ---- what cures the disease, under everything while sick ----
        if (st.sick && !st.cureHint.empty()) {
            text(st.cureHint, x0, infoY + 14, kInfoSize * 0.85f, DWRITE_FONT_WEIGHT_NORMAL,
                 D2D1::ColorF(0.85f, 0.85f, 0.82f, 0.55f * vis), 0.8f);
        }
    }

    // ---- debug panel ----
    if (!st.debugLines.empty()) {
        float y = kInfoY + kRow + 28 + 6;
        D2D1_SIZE_F size = LayoutSize(s, 1.0f, st.debugLines.size());
        brush->SetColor(D2D1::ColorF(0, 0, 0, 0.6f));
        rt->FillRectangle(D2D1::RectF(kPad * k, (y - 3) * k, (size.width - kPad) * k,
                                      (y + st.debugLines.size() * kDebugLine + 3) * k), brush);
        std::wstring saveFamily = s.fontFamily;
        for (const auto& line : st.debugLines) {
            IDWriteTextFormat* fmt = Format(L"Consolas", kDebugSize * k, DWRITE_FONT_WEIGHT_NORMAL);
            if (fmt) {
                brush->SetColor(D2D1::ColorF(0.8f, 1.0f, 0.8f, 1.0f));
                rt->DrawText(line.c_str(), (UINT32)line.size(), fmt,
                             D2D1::RectF((kPad + 6) * k, y * k, 2000, (y + kDebugLine) * k), brush);
            }
            y += kDebugLine;
        }
    }
    brush->Release();
}

void HudRenderer::DrawVignette(ID2D1RenderTarget* rt, float w, float h, const Rgba& color) {
    D2D1_GRADIENT_STOP stops[3] = {
        {0.0f, D2D1::ColorF(color.r, color.g, color.b, 0.0f)},
        {0.62f, D2D1::ColorF(color.r, color.g, color.b, 0.0f)},
        {1.0f, D2D1::ColorF(color.r, color.g, color.b, color.a)},
    };
    ID2D1GradientStopCollection* coll = nullptr;
    if (FAILED(rt->CreateGradientStopCollection(stops, 3, &coll))) return;
    ID2D1RadialGradientBrush* rb = nullptr;
    D2D1_POINT_2F c = D2D1::Point2F(w / 2, h / 2);
    if (SUCCEEDED(rt->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(c, D2D1::Point2F(0, 0), w * 0.72f, h * 0.80f),
                                                coll, &rb))) {
        rt->FillRectangle(D2D1::RectF(0, 0, w, h), rb);
        rb->Release();
    }
    coll->Release();
}

}  // namespace hunger
