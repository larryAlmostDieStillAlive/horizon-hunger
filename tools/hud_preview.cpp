// Renders the HUD in several states to a PNG, for visual checks without the game.
// Usage: hud_preview.exe out.png [HungerMod.ini]
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>

#include <cstdio>
#include <string>
#include <vector>

#include "core/config.h"
#include "ui/hud_renderer.h"

using namespace hunger;

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) {
        std::printf("usage: hud_preview out.png [config.ini]\n");
        return 2;
    }
    Config cfg = argc > 2 ? LoadConfigFile(argv[2], nullptr) : Config{};
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    ID2D1Factory* d2d = nullptr;
    IDWriteFactory* dw = nullptr;
    IWICImagingFactory* wic = nullptr;
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d);
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&dw));
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    if (!d2d || !dw || !wic) return 1;

    const float scale = 2.0f;  // zoomed for inspection
    const UINT W = 1400, H = 3800;
    IWICBitmap* bmp = nullptr;
    wic->CreateBitmap(W, H, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bmp);
    ID2D1RenderTarget* rt = nullptr;
    d2d->CreateWicBitmapRenderTarget(bmp, D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                         D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
                                     &rt);
    HudRenderer hud(d2d, dw);

    struct Sample {
        const wchar_t* title;
        HudState st;
    };
    std::vector<Sample> samples;
    auto add = [&](const wchar_t* title, double hunger, auto tweak) {
        HudState s;
        s.hunger = hunger;
        s.tier = TierFor(hunger, cfg);
        s.time = 0.35;
        tweak(s);
        samples.push_back({title, s});
    };
    auto recipe = [&](HudState& s, int i, int meat) {
        s.recipeName = cfg.recipes[i].name;
        s.recipeCost = cfg.recipes[i].meatCost;
        s.recipeRestore = cfg.recipes[i].restore;
        s.recipeAlpha = 1.0;
        s.totalMeat = meat;
    };
    add(L"Full", 100, [](HudState&) {});
    add(L"Hungry, idle: controls hint", 45, [&](HudState& s) {
        s.recipeName = cfg.recipes[0].name;
        s.showControls = true;
        s.controlKey = L"F7";
        s.controlPad = 0x0100 | 0x0002;  // LB + d-pad down
    });
    add(L"Controls hint: other glyphs", 80, [&](HudState& s) {
        s.recipeName = cfg.recipes[2].name;
        s.showControls = true;
        s.controlKey = L"MOUSE5";
        s.controlPad = kPadRightTrigger | 0x8000 | 0x0080 | 0x0020;  // RT + Y + RS + View
    });
    add(L"Controls hint: face buttons", 80, [&](HudState& s) {
        s.recipeName = cfg.recipes[1].name;
        s.showControls = true;
        s.controlPad = 0x1000 | 0x2000 | 0x4000 | 0x0010 | 0x0008;  // A B X Menu Right
    });
    add(L"Satiated, recipe selected", 72, [&](HudState& s) { recipe(s, 0, 7); });
    add(L"Hungry, crafting Hearty Ration (60%)", 41, [&](HudState& s) { recipe(s, 1, 7); s.crafting = true; s.craftProgress = 0.6; });
    add(L"Very hungry, eating (pending +55)", 18, [&](HudState& s) { s.pending = 55; s.flash = 0.4; recipe(s, 1, 4); });
    add(L"Starving, not enough meat", 6, [&](HudState& s) { recipe(s, 2, 2); s.toast = L"NOT ENOUGH MEAT"; s.toastAlpha = 1; });
    auto sick = [&](HudState& s, const wchar_t* disease, const wchar_t* hint, double value) {
        s.sick = true;
        s.sickness = value;
        s.diseaseName = disease;
        s.cureHint = hint;
    };
    add(L"Food by hunger: white + green", 45, [&](HudState& s) {
        recipe(s, 1, 9);
        s.recipeDetail = L"3 WILD MEAT + 3 GREEN MEAT  \u2192  +55     HAVE 4";
    });
    add(L"Sick (tier 1), mild", 70, [&](HudState& s) {
        sick(s, L"Rust Cough", L"CURE: METAL SHARDS  (ANY MACHINE, CRATES, SELLING)", 22);
    });
    add(L"Sick (tier 2), medicine selected", 55, [&](HudState& s) {
        sick(s, L"Grazer Fever", L"CURE: GRAZER CIRCULATOR  (GRAZER)", 48);
        s.recipeName = L"Strong Dose";
        s.recipeMedicine = true;
        s.recipeAlpha = 1;
        s.recipeDetail = L"2 GRAZER CIRCULATOR  \u2192  -45     HAVE 3";
    });
    add(L"Sick, taking medicine (cure in progress)", 55, [&](HudState& s) {
        sick(s, L"Grazer Fever", L"CURE: GRAZER CIRCULATOR  (GRAZER)", 64);
        s.sickPending = 45;
        s.recipeName = L"Strong Dose";
        s.recipeMedicine = true;
        s.recipeAlpha = 1;
        s.crafting = true;
        s.craftProgress = 0.7;
        s.recipeDetail = L"2 GRAZER CIRCULATOR  \u2192  -45     HAVE 1";
    });
    add(L"Sick (tier 4), critical", 20, [&](HudState& s) {
        sick(s, L"Tideripper Plague", L"CURE: APEX TIDERIPPER HEART  (APEX TIDERIPPER)", 93);
    });
    add(L"Debug panel", 63, [&](HudState& s) {
        s.debugLines = {L"Health: 412.0 / 500.0 (OK)   cap 100%", L"Meat1 'Meat': 7 (OK)",
                        L"Save: loaded quicksave0.dat -> 63.0", L"Decay: 5.0 h to empty, active"};
    });

    rt->BeginDraw();
    // Fake game backdrop: dusky sky to foliage.
    ID2D1GradientStopCollection* stops = nullptr;
    D2D1_GRADIENT_STOP gs[3] = {{0, D2D1::ColorF(0.36f, 0.45f, 0.52f)}, {0.5f, D2D1::ColorF(0.55f, 0.48f, 0.38f)},
                                {1, D2D1::ColorF(0.16f, 0.22f, 0.14f)}};
    rt->CreateGradientStopCollection(gs, 3, &stops);
    ID2D1LinearGradientBrush* bg = nullptr;
    rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, (float)H)),
                                  stops, &bg);
    rt->FillRectangle(D2D1::RectF(0, 0, (float)W, (float)H), bg);

    IDWriteTextFormat* caption = nullptr;
    dw->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                         DWRITE_FONT_STRETCH_NORMAL, 16, L"en-us", &caption);
    ID2D1SolidColorBrush* capBrush = nullptr;
    rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 0.75f), &capBrush);

    float y = 16;
    for (auto& s : samples) {
        rt->DrawText(s.title, (UINT32)wcslen(s.title), caption, D2D1::RectF(20, y, 1400, y + 24), capBrush);
        y += 24;
        rt->SetTransform(D2D1::Matrix3x2F::Translation(20, y));
        hud.Draw(rt, cfg.hud, s.st, scale);
        rt->SetTransform(D2D1::Matrix3x2F::Identity());
        y += hud.LayoutSize(cfg.hud, scale, s.st.debugLines.size()).height + 12;
    }
    HRESULT hr = rt->EndDraw();

    // Small vignette sample in the bottom-right corner.
    IWICBitmapEncoder* enc = nullptr;
    IWICStream* stream = nullptr;
    wic->CreateStream(&stream);
    stream->InitializeFromFilename(argv[1], GENERIC_WRITE);
    wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc);
    enc->Initialize(stream, WICBitmapEncoderNoCache);
    IWICBitmapFrameEncode* frame = nullptr;
    enc->CreateNewFrame(&frame, nullptr);
    frame->Initialize(nullptr);
    frame->WriteSource(bmp, nullptr);
    frame->Commit();
    enc->Commit();
    std::printf("EndDraw hr=0x%08lx, wrote %ls (%zu states)\n", (unsigned long)hr, argv[1], samples.size());
    return SUCCEEDED(hr) ? 0 : 1;
}
