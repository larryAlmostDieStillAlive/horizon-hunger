#pragma once

#include <d2d1.h>
#include <dwrite.h>

#include <string>
#include <vector>

#include "core/config.h"
#include "core/hunger.h"

namespace hunger {

// Everything the HUD needs for one frame.
struct HudState {
    double hunger = 100.0;
    double pending = 0.0;          // queued food, drawn as a light preview
    Tier tier = Tier::Satiated;
    double time = 0.0;             // seconds, drives pulses
    double flash = 0.0;            // 0..1 right after a ration was crafted
    double visibility = 1.0;       // 0..1 (auto-hide fade)

    // Crafting
    bool crafting = false;
    double craftProgress = 0.0;    // 0..1 ring around the icon
    std::wstring recipeName;
    int recipeCost = 0;
    double recipeRestore = 0.0;
    double recipeAlpha = 0.0;      // recipe line visibility
    int totalMeat = -1;            // -1 = unknown (no meat pointers)
    // Cost line of the selected option, e.g. "3 WILD MEAT + 3 GREEN MEAT -> +55   HAVE 4".
    // When set it replaces the "n MEAT" line built from recipeCost/totalMeat.
    std::wstring recipeDetail;
    bool recipeAfford = true;
    bool recipeMedicine = false;

    // Sickness bar (second row, only while sick).
    bool sick = false;
    double sickness = 0.0;
    double sickPending = 0.0;      // medicine still being applied, drawn as a light area
    std::wstring diseaseName;      // e.g. "Grazer Fever"
    std::wstring cureHint;         // e.g. "CURE: GRAZER CIRCULATOR (GRAZER)"
    // Controls hint, drawn as a key cap and gamepad button glyphs.
    bool showControls = false;
    std::wstring controlKey;       // e.g. "F7"; empty = no keyboard key
    int controlPad = 0;            // XInput mask (see ParsePadButtons); 0 = no gamepad

    std::wstring toast;            // short message, e.g. "NOT ENOUGH MEAT"
    double toastAlpha = 0.0;

    std::vector<std::wstring> debugLines;
};

class HudRenderer {
public:
    HudRenderer(ID2D1Factory* d2d, IDWriteFactory* dwrite) : d2d_(d2d), dwrite_(dwrite) {}
    ~HudRenderer();

    // Size of the HUD canvas in pixels for the given scale.
    D2D1_SIZE_F LayoutSize(const HudStyle& style, float scale, size_t debugLines) const;

    // Draws at the render target origin. The caller clears the target.
    void Draw(ID2D1RenderTarget* rt, const HudStyle& style, const HudState& state, float scale);

    // Red-ish edges that pulse when starving.
    static void DrawVignette(ID2D1RenderTarget* rt, float width, float height, const Rgba& color);

private:
    IDWriteTextFormat* Format(const std::wstring& family, float size, DWRITE_FONT_WEIGHT weight);

    ID2D1Factory* d2d_;
    IDWriteFactory* dwrite_;
    struct CachedFormat {
        std::wstring family;
        float size;
        DWRITE_FONT_WEIGHT weight;
        IDWriteTextFormat* format;
    };
    std::vector<CachedFormat> formats_;
};

}  // namespace hunger
