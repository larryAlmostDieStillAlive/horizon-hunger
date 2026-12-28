#include "ui/overlay.h"

#include <d2d1.h>
#include <dwrite.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#include <thread>

#include "game/log.h"

namespace hunger {
namespace {

constexpr wchar_t kClassName[] = L"HungerModOverlay";

std::mutex g_frameMu;
OverlayFrame g_frame;
std::atomic<bool> g_running{false};
// Heap-allocated on purpose: a global std::thread that is still joinable when the
// game exits would call std::terminate from its destructor and crash the game.
std::thread* g_thread = nullptr;

// A layered window backed by a 32-bit premultiplied DIB that Direct2D draws into.
struct LayerWindow {
    HWND hwnd = nullptr;
    HDC memDC = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ oldBitmap = nullptr;
    int width = 0, height = 0;
    bool visible = false;

    void Create(HINSTANCE inst) {
        hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                               kClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, inst, nullptr);
    }

    bool EnsureSize(int w, int h) {
        if (w == width && h == height && memDC) return false;
        Release();
        HDC screen = GetDC(nullptr);
        memDC = CreateCompatibleDC(screen);
        ReleaseDC(nullptr, screen);
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h;  // top-down
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        bitmap = CreateDIBSection(memDC, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        oldBitmap = SelectObject(memDC, bitmap);
        width = w;
        height = h;
        return true;
    }

    // Uploads the DIB. With `contentChanged` false only position/alpha change.
    void Present(int x, int y, BYTE alpha, bool contentChanged) {
        POINT dst{x, y};
        SIZE size{width, height};
        POINT src{0, 0};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA};
        HDC screen = GetDC(nullptr);
        UpdateLayeredWindow(hwnd, screen, &dst, &size, contentChanged || !visible ? memDC : nullptr,
                            contentChanged || !visible ? &src : nullptr, 0, &blend, ULW_ALPHA);
        ReleaseDC(nullptr, screen);
        if (!visible) {
            ShowWindow(hwnd, SW_SHOWNOACTIVATE);
            visible = true;
        }
    }

    void Hide() {
        if (visible && hwnd) ShowWindow(hwnd, SW_HIDE);
        visible = false;
    }

    void Release() {
        if (memDC) {
            SelectObject(memDC, oldBitmap);
            DeleteDC(memDC);
            memDC = nullptr;
        }
        if (bitmap) { DeleteObject(bitmap); bitmap = nullptr; }
        width = height = 0;
    }

    void Destroy() {
        Release();
        if (hwnd) DestroyWindow(hwnd);
        hwnd = nullptr;
    }
};

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCHITTEST) return HTTRANSPARENT;
    return DefWindowProcW(h, m, w, l);
}

bool DrawInto(ID2D1DCRenderTarget* rt, LayerWindow& win, auto draw) {
    RECT r{0, 0, win.width, win.height};
    if (FAILED(rt->BindDC(win.memDC, &r))) return false;
    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));
    draw();
    return SUCCEEDED(rt->EndDraw());
}

void OverlayThread() {
    HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);

    ID2D1Factory* d2d = nullptr;
    IDWriteFactory* dwrite = nullptr;
    ID2D1DCRenderTarget* rt = nullptr;
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d);
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&dwrite));
    if (d2d) {
        auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                                  D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        d2d->CreateDCRenderTarget(&props, &rt);
    }
    if (!d2d || !dwrite || !rt) {
        Log(L"Overlay: Direct2D init failed, HUD disabled");
        g_running = false;
    }

    std::unique_ptr<HudRenderer> hud;
    if (rt) hud = std::make_unique<HudRenderer>(d2d, dwrite);
    LayerWindow hudWin, vigWin;
    hudWin.Create(inst);
    vigWin.Create(inst);
    Rgba lastVigColor{-1, -1, -1, -1};

    while (g_running) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        OverlayFrame f;
        {
            std::lock_guard<std::mutex> lock(g_frameMu);
            f = g_frame;
        }
        RECT client{};
        bool canShow = f.show && f.game && IsWindow(f.game) && !IsIconic(f.game) && GetForegroundWindow() == f.game &&
                       GetClientRect(f.game, &client) && client.right > 0 && client.bottom > 0;
        if (!canShow) {
            hudWin.Hide();
            vigWin.Hide();
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 100, QS_ALLINPUT);
            continue;
        }
        POINT origin{0, 0};
        ClientToScreen(f.game, &origin);
        int cw = client.right, ch = client.bottom;

        // Vignette: re-rendered only when the size or color changes; alpha pulses cheaply.
        if (f.vignetteAlpha > 0.01f) {
            const Rgba& vc = f.style.vignette;
            bool colorChanged = vc.r != lastVigColor.r || vc.g != lastVigColor.g || vc.b != lastVigColor.b || vc.a != lastVigColor.a;
            bool resized = vigWin.EnsureSize(cw, ch);
            bool redraw = resized || colorChanged;
            if (redraw) {
                DrawInto(rt, vigWin, [&] { HudRenderer::DrawVignette(rt, (float)cw, (float)ch, vc); });
                lastVigColor = vc;
            }
            vigWin.Present(origin.x, origin.y, (BYTE)std::lround(std::clamp(f.vignetteAlpha, 0.0f, 1.0f) * 255), redraw);
        } else {
            vigWin.Hide();
        }

        float scale = (float)(f.style.scale * ch / 1080.0);
        D2D1_SIZE_F size = hud->LayoutSize(f.style, scale, f.hud.debugLines.size());
        hudWin.EnsureSize((int)size.width, (int)size.height);
        if (DrawInto(rt, hudWin, [&] { hud->Draw(rt, f.style, f.hud, scale); })) {
            int x = origin.x + (int)std::lround(f.style.posX * cw);
            int y = origin.y + (int)std::lround(f.style.posY * ch);
            hudWin.Present(x, y, 255, true);
        }
        // Keep above the game without stealing focus.
        SetWindowPos(hudWin.hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 33, QS_ALLINPUT);
    }

    hudWin.Destroy();
    vigWin.Destroy();
    hud.reset();
    if (rt) rt->Release();
    if (dwrite) dwrite->Release();
    if (d2d) d2d->Release();
    UnregisterClassW(kClassName, inst);
    if (SUCCEEDED(co)) CoUninitialize();
}

}  // namespace

bool Overlay::Start() {
    if (g_running.exchange(true)) return true;
    g_thread = new std::thread(OverlayThread);
    return true;
}

void Overlay::Stop() {
    g_running = false;
    if (g_thread && g_thread->joinable()) g_thread->join();
    delete g_thread;
    g_thread = nullptr;
}

void Overlay::Submit(const OverlayFrame& frame) {
    std::lock_guard<std::mutex> lock(g_frameMu);
    g_frame = frame;
}

}  // namespace hunger
