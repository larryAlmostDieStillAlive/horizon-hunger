#pragma once

#include <windows.h>

#include "core/config.h"
#include "ui/hud_renderer.h"

namespace hunger {

struct OverlayFrame {
    HWND game = nullptr;
    bool show = false;         // false hides everything (menus, alt-tab)
    HudStyle style;
    HudState hud;
    float vignetteAlpha = 0.0f; // 0 = no vignette
};

// Click-through, non-activating layered windows drawn above the game window.
// No swap-chain hooks: works with DLSS/FSR frame generation, but needs the game
// in borderless or windowed mode.
class Overlay {
public:
    bool Start();
    void Stop();
    void Submit(const OverlayFrame& frame);  // thread-safe, latest frame wins
};

}  // namespace hunger
