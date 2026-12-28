#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <functional>

namespace fixtb {

class WelcomeWindow {
public:
    using DoneCallback = std::function<void(bool startWithWindows, bool openSettings)>;

    WelcomeWindow() = default;
    ~WelcomeWindow();

    bool IsOpen() const { return m_hwnd != nullptr; }
    void Open(HINSTANCE hInstance, HWND ownerHwnd, bool initialStartWithWindows, DoneCallback onDone);
    void Close();

private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    bool CreateResources();
    void ReleaseResources();
    ID2D1Bitmap* LoadPngResource(UINT id);
    ID2D1Bitmap* LoadIconResource(UINT id, UINT sizePx);

    float DipToPx(float d) const { return d * (static_cast<float>(m_dpi) / 96.0f); }
    float PxToDip(int p) const { return static_cast<float>(p) * (96.0f / static_cast<float>(m_dpi)); }

    void Render();
    void Finish(bool openSettings);

    HWND m_hwnd = nullptr;
    HINSTANCE m_hInstance = nullptr;
    UINT m_dpi = 96;
    bool m_startWithWindows = false;
    bool m_closing = false;
    int m_focus = 1; // 0 = checkbox, 1 = Get started
    int m_hover = -1;
    DoneCallback m_onDone;

    D2D1_RECT_F m_checkRect{};
    D2D1_RECT_F m_buttonRect{};

    ID2D1Factory* m_d2dFactory = nullptr;
    ID2D1HwndRenderTarget* m_rt = nullptr;
    IDWriteFactory* m_dwriteFactory = nullptr;
    IWICImagingFactory* m_wicFactory = nullptr;
    IDWriteTextFormat* m_fmtTitle = nullptr;
    IDWriteTextFormat* m_fmtBody = nullptr;
    IDWriteTextFormat* m_fmtButton = nullptr;
    ID2D1SolidColorBrush* m_brush = nullptr;
    ID2D1Bitmap* m_bmpLogo = nullptr;
    ID2D1Bitmap* m_bmpBrushOk = nullptr;
    ID2D1Bitmap* m_bmpMountainsRight = nullptr;
};

} // namespace fixtb
