#include "welcome_window.hpp"

#include "resource.h"

#include <dwmapi.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <cwchar>

namespace fixtb {
namespace {

constexpr wchar_t kWelcomeClassName[] = L"FixTB_WelcomeWindow";
constexpr float kWinWidthDip  = 460.0f;
constexpr float kWinHeightDip = 310.0f;

constexpr D2D1_COLOR_F kColBg        = { 0x17 / 255.0f, 0x15 / 255.0f, 0x12 / 255.0f, 1.0f };
constexpr D2D1_COLOR_F kColCard      = { 0x26 / 255.0f, 0x22 / 255.0f, 0x1D / 255.0f, 1.0f };
constexpr D2D1_COLOR_F kColText      = { 0xF2 / 255.0f, 0xEB / 255.0f, 0xDD / 255.0f, 1.0f };
constexpr D2D1_COLOR_F kColMuted     = { 0xA3 / 255.0f, 0x9A / 255.0f, 0x8B / 255.0f, 1.0f };
constexpr D2D1_COLOR_F kColBorder    = { 0x34 / 255.0f, 0x30 / 255.0f, 0x2A / 255.0f, 1.0f };
constexpr D2D1_COLOR_F kColAccent    = { 0x7B / 255.0f, 0x91 / 255.0f, 0xFF / 255.0f, 1.0f };
constexpr D2D1_COLOR_F kColAccentInk = { 0x17 / 255.0f, 0x15 / 255.0f, 0x12 / 255.0f, 1.0f };

template <typename T>
void SafeRelease(T*& ptr) {
    if (ptr) {
        ptr->Release();
        ptr = nullptr;
    }
}

void ApplyDarkTitleBar(HWND hwnd) {
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));
    const COLORREF caption = RGB(0x17, 0x15, 0x12);
    const COLORREF text    = RGB(0xF2, 0xEB, 0xDD);
    const COLORREF border  = RGB(0x34, 0x30, 0x2A);
    DwmSetWindowAttribute(hwnd, 35, &caption, sizeof(caption));
    DwmSetWindowAttribute(hwnd, 36, &text, sizeof(text));
    DwmSetWindowAttribute(hwnd, 34, &border, sizeof(border));
}

bool PtIn(const D2D1_RECT_F& r, float x, float y) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

} // namespace

WelcomeWindow::~WelcomeWindow() {
    Close();
}

void WelcomeWindow::Open(HINSTANCE hInstance, HWND ownerHwnd, bool initialStartWithWindows, DoneCallback onDone) {
    if (m_hwnd) {
        SetForegroundWindow(m_hwnd);
        return;
    }

    m_hInstance = hInstance;
    m_startWithWindows = initialStartWithWindows;
    m_onDone = std::move(onDone);
    m_closing = false;
    m_focus = 1;
    m_hover = -1;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &WelcomeWindow::WindowProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = static_cast<HICON>(LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR));
    wc.hIconSm = static_cast<HICON>(LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
    wc.lpszClassName = kWelcomeClassName;
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    RegisterClassExW(&wc);

    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);

    UINT dpi = 96;
    if (HMODULE u = GetModuleHandleW(L"user32.dll")) {
        using GetDpiForSystemFn = UINT(WINAPI*)();
        if (auto fn = reinterpret_cast<GetDpiForSystemFn>(GetProcAddress(u, "GetDpiForSystem"))) {
            dpi = fn();
        }
    }
    m_dpi = dpi ? dpi : 96;

    const int w = static_cast<int>(std::round(DipToPx(kWinWidthDip)));
    const int h = static_cast<int>(std::round(DipToPx(kWinHeightDip)));
    const int x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - w) / 2;
    const int y = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - h) / 2;

    m_hwnd = CreateWindowExW(
        0,
        kWelcomeClassName,
        L"Welcome to FixTB",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        x, y, w, h,
        ownerHwnd,
        nullptr,
        hInstance,
        this);
    if (!m_hwnd) {
        return;
    }

    m_dpi = GetDpiForWindow(m_hwnd);
    if (m_dpi == 0) m_dpi = 96;

    ApplyDarkTitleBar(m_hwnd);
    CreateResources();
    ShowWindow(m_hwnd, SW_SHOW);
    SetForegroundWindow(m_hwnd);
    UpdateWindow(m_hwnd);
}

void WelcomeWindow::Close() {
    if (!m_hwnd) {
        ReleaseResources();
        return;
    }
    m_closing = true;
    HWND hwnd = m_hwnd;
    m_hwnd = nullptr;
    ReleaseResources();
    DestroyWindow(hwnd);
}

bool WelcomeWindow::CreateResources() {
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &m_d2dFactory);
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&m_dwriteFactory));
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&m_wicFactory));

    if (m_dwriteFactory) {
        m_dwriteFactory->CreateTextFormat(L"Segoe UI Variable Display", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 22.0f, L"", &m_fmtTitle);
        m_dwriteFactory->CreateTextFormat(L"Segoe UI Variable Text", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 13.5f, L"", &m_fmtBody);
        m_dwriteFactory->CreateTextFormat(L"Segoe UI Variable Text", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 14.0f, L"", &m_fmtButton);
        if (m_fmtBody) m_fmtBody->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, 19.5f, 15.0f);
        if (m_fmtButton) {
            m_fmtButton->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_fmtButton->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
    }

    RECT rc{};
    GetClientRect(m_hwnd, &rc);
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties();
    props.dpiX = static_cast<float>(m_dpi);
    props.dpiY = static_cast<float>(m_dpi);
    if (m_d2dFactory && SUCCEEDED(m_d2dFactory->CreateHwndRenderTarget(
            props,
            D2D1::HwndRenderTargetProperties(m_hwnd, D2D1::SizeU(std::max(1L, rc.right - rc.left), std::max(1L, rc.bottom - rc.top))),
            &m_rt))) {
        m_rt->CreateSolidColorBrush(kColText, &m_brush);
        m_bmpLogo = LoadIconResource(IDI_APP_ICON, 64);
        m_bmpBrushOk = LoadPngResource(IDR_ART_BRUSH_OK);
        m_bmpMountainsRight = LoadPngResource(IDR_ART_MOUNTAINS_RIGHT);
    }
    return m_rt != nullptr;
}

void WelcomeWindow::ReleaseResources() {
    SafeRelease(m_bmpMountainsRight);
    SafeRelease(m_bmpBrushOk);
    SafeRelease(m_bmpLogo);
    SafeRelease(m_brush);
    SafeRelease(m_rt);
    SafeRelease(m_fmtButton);
    SafeRelease(m_fmtBody);
    SafeRelease(m_fmtTitle);
    SafeRelease(m_wicFactory);
    SafeRelease(m_dwriteFactory);
    SafeRelease(m_d2dFactory);
}

ID2D1Bitmap* WelcomeWindow::LoadPngResource(UINT id) {
    if (!m_rt || !m_wicFactory) return nullptr;
    HRSRC res = FindResourceW(m_hInstance, MAKEINTRESOURCEW(id), RT_RCDATA);
    if (!res) return nullptr;
    HGLOBAL loaded = LoadResource(m_hInstance, res);
    if (!loaded) return nullptr;
    const DWORD size = SizeofResource(m_hInstance, res);
    void* data = LockResource(loaded);
    if (!data || size == 0) return nullptr;

    IWICStream* stream = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    ID2D1Bitmap* bmp = nullptr;
    if (SUCCEEDED(m_wicFactory->CreateStream(&stream)) &&
        SUCCEEDED(stream->InitializeFromMemory(static_cast<BYTE*>(data), size)) &&
        SUCCEEDED(m_wicFactory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnLoad, &decoder)) &&
        SUCCEEDED(decoder->GetFrame(0, &frame)) &&
        SUCCEEDED(m_wicFactory->CreateFormatConverter(&converter)) &&
        SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        m_rt->CreateBitmapFromWicBitmap(converter, nullptr, &bmp);
    }
    SafeRelease(converter);
    SafeRelease(frame);
    SafeRelease(decoder);
    SafeRelease(stream);
    return bmp;
}

ID2D1Bitmap* WelcomeWindow::LoadIconResource(UINT id, UINT sizePx) {
    if (!m_rt || !m_wicFactory) return nullptr;
    HICON hIcon = static_cast<HICON>(LoadImageW(m_hInstance, MAKEINTRESOURCEW(id), IMAGE_ICON, static_cast<int>(sizePx), static_cast<int>(sizePx), LR_DEFAULTCOLOR));
    if (!hIcon) return nullptr;
    IWICBitmap* wic = nullptr;
    IWICFormatConverter* conv = nullptr;
    ID2D1Bitmap* bmp = nullptr;
    if (SUCCEEDED(m_wicFactory->CreateBitmapFromHICON(hIcon, &wic)) &&
        SUCCEEDED(m_wicFactory->CreateFormatConverter(&conv)) &&
        SUCCEEDED(conv->Initialize(wic, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        m_rt->CreateBitmapFromWicBitmap(conv, nullptr, &bmp);
    }
    SafeRelease(conv);
    SafeRelease(wic);
    DestroyIcon(hIcon);
    return bmp;
}

void WelcomeWindow::Render() {
    if (!m_rt || m_closing) return;
    const D2D1_SIZE_F sz = m_rt->GetSize();

    m_rt->BeginDraw();
    m_rt->Clear(kColBg);

    if (m_bmpMountainsRight) {
        m_rt->DrawBitmap(m_bmpMountainsRight, D2D1::RectF(sz.width - 240.0f, 0.0f, sz.width, 114.0f), 0.85f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }

    if (m_bmpLogo) {
        m_rt->DrawBitmap(m_bmpLogo, D2D1::RectF(28.0f, 24.0f, 70.0f, 66.0f), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }

    m_brush->SetColor(kColText);
    if (m_fmtTitle) {
        const wchar_t* title = L"FixTB is running";
        m_rt->DrawText(title, static_cast<UINT32>(wcslen(title)), m_fmtTitle, D2D1::RectF(84.0f, 28.0f, sz.width - 28.0f, 64.0f), m_brush);
    }

    m_brush->SetColor(kColMuted);
    if (m_fmtBody) {
        const wchar_t* body =
            L"FixTB stays in the system tray near the clock (possibly under the ^ arrow). "
            L"Closing Settings does not quit FixTB — right-click the tray icon and choose Exit.\n\n"
            L"Signed automatic updates are enabled by default and can be turned off in Settings.";
        m_rt->DrawText(body, static_cast<UINT32>(wcslen(body)), m_fmtBody, D2D1::RectF(28.0f, 84.0f, sz.width - 28.0f, 182.0f), m_brush);
    }

    // Start with Windows checkbox
    const float footerY = sz.height - 70.0f;
    m_checkRect = D2D1::RectF(28.0f, footerY + 18.0f, 240.0f, footerY + 46.0f);
    const D2D1_RECT_F box = D2D1::RectF(m_checkRect.left, m_checkRect.top + 4.0f, m_checkRect.left + 20.0f, m_checkRect.top + 24.0f);
    m_brush->SetColor(m_startWithWindows ? kColAccent : kColCard);
    m_rt->FillRoundedRectangle(D2D1::RoundedRect(box, 5.0f, 5.0f), m_brush);
    m_brush->SetColor(m_startWithWindows ? kColAccent : (m_focus == 0 ? kColAccent : kColBorder));
    m_rt->DrawRoundedRectangle(D2D1::RoundedRect(box, 5.0f, 5.0f), m_brush, m_focus == 0 ? 1.8f : 1.0f);
    if (m_startWithWindows) {
        m_brush->SetColor(kColAccentInk);
        m_rt->DrawLine(D2D1::Point2F(box.left + 4.5f, box.top + 10.5f), D2D1::Point2F(box.left + 8.5f, box.top + 14.5f), m_brush, 2.0f);
        m_rt->DrawLine(D2D1::Point2F(box.left + 8.5f, box.top + 14.5f), D2D1::Point2F(box.left + 15.5f, box.top + 6.0f), m_brush, 2.0f);
    }
    m_brush->SetColor(kColText);
    if (m_fmtBody) {
        const wchar_t* chk = L"Start with Windows";
        m_rt->DrawText(chk, static_cast<UINT32>(wcslen(chk)), m_fmtBody, D2D1::RectF(box.right + 10.0f, box.top, m_checkRect.right, box.bottom), m_brush);
    }

    // Divider line
    m_brush->SetColor(kColBorder);
    m_rt->DrawLine(D2D1::Point2F(0.0f, footerY), D2D1::Point2F(sz.width, footerY), m_brush, 1.0f);

    // Get started button
    m_buttonRect = D2D1::RectF(sz.width - 166.0f, footerY + 14.0f, sz.width - 28.0f, footerY + 54.0f);
    if (m_bmpBrushOk) {
        m_rt->DrawBitmap(m_bmpBrushOk, D2D1::RectF(m_buttonRect.left - 4.0f, m_buttonRect.top - 4.0f, m_buttonRect.right + 4.0f, m_buttonRect.bottom + 4.0f),
                         m_hover == 1 ? 0.9f : 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    } else {
        m_brush->SetColor(kColAccent);
        m_rt->FillRoundedRectangle(D2D1::RoundedRect(m_buttonRect, 8.0f, 8.0f), m_brush);
    }
    m_brush->SetColor(kColAccentInk);
    if (m_fmtButton) {
        const wchar_t* btn = L"Get started";
        m_rt->DrawText(btn, static_cast<UINT32>(wcslen(btn)), m_fmtButton, m_buttonRect, m_brush);
    }

    m_rt->EndDraw();
}

void WelcomeWindow::Finish(bool openSettings) {
    const bool startWithWin = m_startWithWindows;
    auto cb = m_onDone;
    Close();
    if (cb) {
        cb(startWithWin, openSettings);
    }
}

LRESULT CALLBACK WelcomeWindow::WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    WelcomeWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<WelcomeWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<WelcomeWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self && !self->m_closing) {
        return self->HandleMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT WelcomeWindow::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        Render();
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEMOVE: {
        const float x = PxToDip(GET_X_LPARAM(lParam));
        const float y = PxToDip(GET_Y_LPARAM(lParam));
        const int h = PtIn(m_buttonRect, x, y) ? 1 : (PtIn(m_checkRect, x, y) ? 0 : -1);
        if (h != m_hover) {
            m_hover = h;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        const float x = PxToDip(GET_X_LPARAM(lParam));
        const float y = PxToDip(GET_Y_LPARAM(lParam));
        if (PtIn(m_checkRect, x, y)) {
            m_startWithWindows = !m_startWithWindows;
            m_focus = 0;
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (PtIn(m_buttonRect, x, y)) {
            Finish(true);
        }
        return 0;
    }
    case WM_KEYDOWN:
        if (wParam == VK_TAB) {
            m_focus = (m_focus == 0) ? 1 : 0;
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (wParam == VK_SPACE && m_focus == 0) {
            m_startWithWindows = !m_startWithWindows;
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (wParam == VK_RETURN) {
            Finish(true);
        } else if (wParam == VK_ESCAPE) {
            Finish(false);
        }
        return 0;
    case WM_CLOSE:
        Finish(false);
        return 0;
    case WM_DESTROY:
        ReleaseResources();
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

} // namespace fixtb
