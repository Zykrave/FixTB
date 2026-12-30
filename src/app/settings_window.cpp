#include "settings_window.hpp"

#include "resource.h"
#include "tray.hpp"

#include <dwmapi.h>
#include <oleacc.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>

namespace fixtb {
namespace {

constexpr wchar_t kSettingsClassName[] = L"FixTB_SettingsWindow";
constexpr float kDefaultWidthDip  = 860.0f;
constexpr float kDefaultHeightDip = 590.0f;
constexpr float kMinWidthDip      = 720.0f;
constexpr float kMinHeightDip     = 480.0f;
constexpr float kSidebarWidthDip  = 210.0f;
constexpr float kHeaderHeightDip  = 70.0f;
constexpr float kFooterHeightDip  = 58.0f;

// Dark Cream Theme Palette
constexpr D2D1_COLOR_F kColBg       = { 0x17 / 255.0f, 0x15 / 255.0f, 0x12 / 255.0f, 1.0f }; // #171512
constexpr D2D1_COLOR_F kColSidebar  = { 0x1F / 255.0f, 0x1C / 255.0f, 0x18 / 255.0f, 1.0f }; // #1F1C18
constexpr D2D1_COLOR_F kColCard     = { 0x26 / 255.0f, 0x22 / 255.0f, 0x1D / 255.0f, 1.0f }; // #26221D
constexpr D2D1_COLOR_F kColCardHot  = { 0x2E / 255.0f, 0x29 / 255.0f, 0x23 / 255.0f, 1.0f };
constexpr D2D1_COLOR_F kColText     = { 0xF2 / 255.0f, 0xEB / 255.0f, 0xDD / 255.0f, 1.0f }; // #F2EBDD
constexpr D2D1_COLOR_F kColMuted    = { 0xA3 / 255.0f, 0x9A / 255.0f, 0x8B / 255.0f, 1.0f }; // #A39A8B
constexpr D2D1_COLOR_F kColBorder   = { 0x34 / 255.0f, 0x30 / 255.0f, 0x2A / 255.0f, 1.0f }; // #34302A
constexpr D2D1_COLOR_F kColAccent   = { 0x7B / 255.0f, 0x91 / 255.0f, 0xFF / 255.0f, 1.0f }; // #7B91FF
constexpr D2D1_COLOR_F kColAccentInk = { 0x17 / 255.0f, 0x15 / 255.0f, 0x12 / 255.0f, 1.0f }; // #171512
constexpr D2D1_COLOR_F kColDisabled = { 0x62 / 255.0f, 0x5C / 255.0f, 0x52 / 255.0f, 1.0f };

template <typename T>
void SafeRelease(T*& ptr) {
    if (ptr) {
        ptr->Release();
        ptr = nullptr;
    }
}

void ApplyDarkTitleBar(HWND hwnd) {
    constexpr DWORD kDwmUseImmersiveDarkMode = 20;
    constexpr DWORD kDwmBorderColor          = 34;
    constexpr DWORD kDwmCaptionColor         = 35;
    constexpr DWORD kDwmTextColor            = 36;

    const BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, kDwmUseImmersiveDarkMode, &dark, sizeof(dark));

    const COLORREF caption = RGB(0x17, 0x15, 0x12);
    const COLORREF text    = RGB(0xF2, 0xEB, 0xDD);
    const COLORREF border  = RGB(0x34, 0x30, 0x2A);
    DwmSetWindowAttribute(hwnd, kDwmCaptionColor, &caption, sizeof(caption));
    DwmSetWindowAttribute(hwnd, kDwmTextColor, &text, sizeof(text));
    DwmSetWindowAttribute(hwnd, kDwmBorderColor, &border, sizeof(border));
}

bool ModeUsesOpacityAndColor(TaskbarMode m) {
    return m == TaskbarMode::Acrylic || m == TaskbarMode::Solid;
}

bool MaxModeUsesOpacityAndColor(MaximizedMode m) {
    return m == MaximizedMode::Acrylic || m == MaximizedMode::Solid;
}

const wchar_t* MaximizedModeLabel(MaximizedMode m) {
    switch (m) {
    case MaximizedMode::UseSame: return L"Use Same";
    case MaximizedMode::Normal:  return L"Normal";
    case MaximizedMode::Clear:   return L"Clear";
    case MaximizedMode::Acrylic: return L"Acrylic";
    case MaximizedMode::Solid:   return L"Solid Color";
    default:                     return L"Normal";
    }
}

std::wstring PercentText(uint8_t value) {
    wchar_t buf[16]{};
    const int pct = static_cast<int>((static_cast<int>(value) * 100 + 127) / 255);
    _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%d%%", pct);
    return buf;
}

std::wstring DockScaleText(uint32_t pct) {
    wchar_t buf[16]{};
    _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%u%%", pct);
    return buf;
}

uint8_t DockScaleToByte(uint32_t pct) {
    const float frac = std::clamp((static_cast<float>(pct) - 105.0f) / (160.0f - 105.0f), 0.0f, 1.0f);
    return static_cast<uint8_t>(std::round(frac * 255.0f));
}

std::wstring HexColorText(uint8_t r, uint8_t g, uint8_t b) {
    wchar_t buf[16]{};
    _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"#%02X%02X%02X", r, g, b);
    return buf;
}

// Minimal IAccessible proxy for screen reader names/roles/values on the active control.
class SimpleControlAccessible final : public IAccessible {
public:
    SimpleControlAccessible(HWND hwnd, std::wstring name, std::wstring value, LONG role, LONG state)
        : m_hwnd(hwnd), m_name(std::move(name)), m_value(std::move(value)), m_role(role), m_state(state) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDispatch) || IsEqualIID(riid, IID_IAccessible)) {
            *ppv = static_cast<IAccessible*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&m_ref); }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG c = InterlockedDecrement(&m_ref);
        if (c == 0) delete this;
        return c;
    }

    // IDispatch stubs
    HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT* pctinfo) override { if (pctinfo) *pctinfo = 0; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT, LCID, ITypeInfo**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID, LPOLESTR*, UINT, LCID, DISPID*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Invoke(DISPID, REFIID, LCID, WORD, DISPPARAMS*, VARIANT*, EXCEPINFO*, UINT*) override { return E_NOTIMPL; }

    // IAccessible
    HRESULT STDMETHODCALLTYPE get_accParent(IDispatch** ppdispParent) override {
        if (!ppdispParent) return E_POINTER;
        *ppdispParent = nullptr;
        return AccessibleObjectFromWindow(m_hwnd, OBJID_WINDOW, IID_IDispatch, reinterpret_cast<void**>(ppdispParent));
    }
    HRESULT STDMETHODCALLTYPE get_accChildCount(long* pcountChildren) override { if (!pcountChildren) return E_POINTER; *pcountChildren = 0; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_accChild(VARIANT, IDispatch** ppdispChild) override { if (!ppdispChild) return E_POINTER; *ppdispChild = nullptr; return S_FALSE; }
    HRESULT STDMETHODCALLTYPE get_accName(VARIANT, BSTR* pszName) override {
        if (!pszName) return E_POINTER;
        *pszName = SysAllocString(m_name.c_str());
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accValue(VARIANT, BSTR* pszValue) override {
        if (!pszValue) return E_POINTER;
        *pszValue = SysAllocString(m_value.c_str());
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accDescription(VARIANT, BSTR* pszDescription) override { if (!pszDescription) return E_POINTER; *pszDescription = nullptr; return S_FALSE; }
    HRESULT STDMETHODCALLTYPE get_accRole(VARIANT, VARIANT* pvarRole) override {
        if (!pvarRole) return E_POINTER;
        VariantInit(pvarRole);
        pvarRole->vt = VT_I4;
        pvarRole->lVal = m_role;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accState(VARIANT, VARIANT* pvarState) override {
        if (!pvarState) return E_POINTER;
        VariantInit(pvarState);
        pvarState->vt = VT_I4;
        pvarState->lVal = m_state;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accHelp(VARIANT, BSTR*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE get_accHelpTopic(BSTR*, VARIANT, long*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE get_accKeyboardShortcut(VARIANT, BSTR*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE get_accFocus(VARIANT* pvarChild) override {
        if (!pvarChild) return E_POINTER;
        VariantInit(pvarChild);
        pvarChild->vt = VT_I4;
        pvarChild->lVal = CHILDID_SELF;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accSelection(VARIANT*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE get_accDefaultAction(VARIANT, BSTR*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE accSelect(long, VARIANT) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE accLocation(long* pxLeft, long* pyTop, long* pcxWidth, long* pcyHeight, VARIANT) override {
        if (!pxLeft || !pyTop || !pcxWidth || !pcyHeight) return E_POINTER;
        RECT rc{};
        GetWindowRect(m_hwnd, &rc);
        *pxLeft = rc.left;
        *pyTop = rc.top;
        *pcxWidth = rc.right - rc.left;
        *pcyHeight = rc.bottom - rc.top;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE accNavigate(long, VARIANT, VARIANT*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE accHitTest(long, long, VARIANT*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE accDoDefaultAction(VARIANT) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE put_accName(VARIANT, BSTR) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE put_accValue(VARIANT, BSTR) override { return E_NOTIMPL; }

private:
    volatile ULONG m_ref = 1;
    HWND m_hwnd = nullptr;
    std::wstring m_name;
    std::wstring m_value;
    LONG m_role = ROLE_SYSTEM_WINDOW;
    LONG m_state = 0;
};

} // namespace

SettingsWindow::~SettingsWindow() {
    CloseWithoutSaving();
}

void SettingsWindow::Open(
    HINSTANCE hInstance,
    HWND ownerHwnd,
    const AppSettings& current,
    SettingsWindowCallbacks callbacks) {
    if (m_hwnd) {
        ShowWindow(m_hwnd, SW_RESTORE);
        SetForegroundWindow(m_hwnd);
        return;
    }

    m_hInstance = hInstance;
    m_snapshot = current;
    m_draft = current;
    m_callbacks = std::move(callbacks);
    m_page = SettingsPage::Appearance;
    m_scrollY = 0.0f;
    m_focusId = kCtrlCardNormal;
    m_hoverId = static_cast<ControlId>(0);
    m_draggingSlider = static_cast<ControlId>(0);
    m_showFocusRect = false;
    m_dropdown = {};
    m_closing = false;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &SettingsWindow::WindowProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = static_cast<HICON>(LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR));
    wc.hIconSm = static_cast<HICON>(LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
    wc.lpszClassName = kSettingsClassName;
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    RegisterClassExW(&wc);

    // Center on cursor/owner monitor with correct DPI
    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);

    UINT dpi = 96;
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    using GetDpiForSystemFn = UINT(WINAPI*)();
    if (user32) {
        if (auto fn = reinterpret_cast<GetDpiForSystemFn>(GetProcAddress(user32, "GetDpiForSystem"))) {
            dpi = fn();
        }
    }
    m_dpi = dpi ? dpi : 96;

    const int w = static_cast<int>(std::round(DipToPx(kDefaultWidthDip)));
    const int h = static_cast<int>(std::round(DipToPx(kDefaultHeightDip)));
    const int x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - w) / 2;
    const int y = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - h) / 2;

    m_hwnd = CreateWindowExW(
        0,
        kSettingsClassName,
        L"FixTB Settings",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        x, y, w, h,
        ownerHwnd,
        nullptr,
        hInstance,
        this);
    if (!m_hwnd) {
        return;
    }

    UpdateDpi(GetDpiForWindow(m_hwnd));
    ApplyDarkTitleBar(m_hwnd);
    CreateGraphicsResources();
    RebuildLayout();

    ShowWindow(m_hwnd, SW_SHOW);
    SetForegroundWindow(m_hwnd);
    UpdateWindow(m_hwnd);
}

void SettingsWindow::CloseWithoutSaving() {
    if (!m_hwnd) {
        FlushPendingSave();
        ReleaseGraphicsResources();
        return;
    }
    FlushPendingSave();
    m_closing = true;
    HWND hwnd = m_hwnd;
    m_hwnd = nullptr;
    ReleaseGraphicsResources();
    DestroyWindow(hwnd);
}

void SettingsWindow::SyncFromTray(const AppSettings& current) {
    if (!m_hwnd) {
        return;
    }
    // Cancel any pending debounced slider save so it cannot overwrite the newer tray state.
    KillTimer(m_hwnd, kSliderSaveTimerId);
    m_savePending = false;
    // Keep both draft and Cancel snapshot synced so Cancel never undoes a tray change.
    m_snapshot = current;
    m_draft = current;
    m_dropdown.open = false;
    RebuildLayout();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void SettingsWindow::SyncCrashGuardReset() {
    if (!m_hwnd) {
        return;
    }
    m_snapshot.crashCount = 0;
    m_snapshot.lastAttachEpochSec = 0;
    m_snapshot.crashGuardTripped = false;
    m_draft.crashCount = 0;
    m_draft.lastAttachEpochSec = 0;
    m_draft.crashGuardTripped = false;
    RebuildLayout();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

bool SettingsWindow::CreateGraphicsResources() {
    if (!m_d2dFactory) {
        D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &m_d2dFactory);
    }
    if (!m_dwriteFactory) {
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&m_dwriteFactory));
    }
    if (!m_wicFactory) {
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&m_wicFactory));
    }

    if (m_dwriteFactory && !m_fmtTitle) {
        const wchar_t* fontName = L"Segoe UI Variable Display";
        m_dwriteFactory->CreateTextFormat(fontName, nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 26.0f, L"", &m_fmtTitle);
        m_dwriteFactory->CreateTextFormat(L"Segoe UI Variable Text", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 14.0f, L"", &m_fmtSection);
        m_dwriteFactory->CreateTextFormat(L"Segoe UI Variable Text", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 14.0f, L"", &m_fmtBody);
        m_dwriteFactory->CreateTextFormat(L"Segoe UI Variable Text", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 14.0f, L"", &m_fmtBodyBold);
        m_dwriteFactory->CreateTextFormat(L"Segoe UI Variable Text", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.0f, L"", &m_fmtSmall);
        m_dwriteFactory->CreateTextFormat(L"Segoe UI Variable Text", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 14.0f, L"", &m_fmtButton);

        if (m_fmtBody)     m_fmtBody->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        if (m_fmtBodyBold) m_fmtBodyBold->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        if (m_fmtSmall)    m_fmtSmall->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        if (m_fmtButton) {
            m_fmtButton->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            m_fmtButton->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }

    return CreateRenderTarget();
}

bool SettingsWindow::CreateRenderTarget() {
    if (m_rt || !m_d2dFactory || !m_hwnd) {
        return m_rt != nullptr;
    }

    RECT rc{};
    GetClientRect(m_hwnd, &rc);
    const D2D1_SIZE_U size = D2D1::SizeU(
        static_cast<UINT32>(std::max(1L, rc.right - rc.left)),
        static_cast<UINT32>(std::max(1L, rc.bottom - rc.top)));

    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties();
    props.dpiX = static_cast<float>(m_dpi);
    props.dpiY = static_cast<float>(m_dpi);

    const HRESULT hr = m_d2dFactory->CreateHwndRenderTarget(
        props,
        D2D1::HwndRenderTargetProperties(m_hwnd, size),
        &m_rt);
    if (FAILED(hr) || !m_rt) {
        return false;
    }

    m_rt->CreateSolidColorBrush(kColText, &m_brush);
    m_bmpLogo = LoadIconResourceBitmap(IDI_APP_ICON, 64);
    m_bmpBrushSidebar = LoadPngResourceBitmap(IDR_ART_BRUSH_SIDEBAR);
    m_bmpBrushTitle = LoadPngResourceBitmap(IDR_ART_BRUSH_TITLE);
    m_bmpBrushOk = LoadPngResourceBitmap(IDR_ART_BRUSH_OK);
    m_bmpMountainsLeft = LoadPngResourceBitmap(IDR_ART_MOUNTAINS_LEFT);
    m_bmpMountainsRight = LoadPngResourceBitmap(IDR_ART_MOUNTAINS_RIGHT);
    return true;
}

void SettingsWindow::DiscardRenderTarget() {
    SafeRelease(m_bmpMountainsRight);
    SafeRelease(m_bmpMountainsLeft);
    SafeRelease(m_bmpBrushOk);
    SafeRelease(m_bmpBrushTitle);
    SafeRelease(m_bmpBrushSidebar);
    SafeRelease(m_bmpLogo);
    SafeRelease(m_brush);
    SafeRelease(m_rt);
}

void SettingsWindow::ReleaseGraphicsResources() {
    DiscardRenderTarget();
    SafeRelease(m_fmtButton);
    SafeRelease(m_fmtSmall);
    SafeRelease(m_fmtBodyBold);
    SafeRelease(m_fmtBody);
    SafeRelease(m_fmtSection);
    SafeRelease(m_fmtTitle);
    SafeRelease(m_wicFactory);
    SafeRelease(m_dwriteFactory);
    SafeRelease(m_d2dFactory);
}

ID2D1Bitmap* SettingsWindow::LoadPngResourceBitmap(UINT resourceId) {
    if (!m_rt || !m_wicFactory) {
        return nullptr;
    }
    HRSRC res = FindResourceW(m_hInstance, MAKEINTRESOURCEW(resourceId), RT_RCDATA);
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
    ID2D1Bitmap* bitmap = nullptr;

    if (SUCCEEDED(m_wicFactory->CreateStream(&stream))) {
        if (SUCCEEDED(stream->InitializeFromMemory(static_cast<BYTE*>(data), size))) {
            if (SUCCEEDED(m_wicFactory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnLoad, &decoder))) {
                if (SUCCEEDED(decoder->GetFrame(0, &frame))) {
                    if (SUCCEEDED(m_wicFactory->CreateFormatConverter(&converter))) {
                        if (SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                            m_rt->CreateBitmapFromWicBitmap(converter, nullptr, &bitmap);
                        }
                    }
                }
            }
        }
    }

    SafeRelease(converter);
    SafeRelease(frame);
    SafeRelease(decoder);
    SafeRelease(stream);
    return bitmap;
}

ID2D1Bitmap* SettingsWindow::LoadIconResourceBitmap(UINT resourceId, UINT sizePx) {
    if (!m_rt || !m_wicFactory) {
        return nullptr;
    }
    HICON hIcon = static_cast<HICON>(LoadImageW(
        m_hInstance,
        MAKEINTRESOURCEW(resourceId),
        IMAGE_ICON,
        static_cast<int>(sizePx),
        static_cast<int>(sizePx),
        LR_DEFAULTCOLOR));
    if (!hIcon) return nullptr;

    IWICBitmap* wicBmp = nullptr;
    IWICFormatConverter* converter = nullptr;
    ID2D1Bitmap* bitmap = nullptr;

    if (SUCCEEDED(m_wicFactory->CreateBitmapFromHICON(hIcon, &wicBmp))) {
        if (SUCCEEDED(m_wicFactory->CreateFormatConverter(&converter))) {
            if (SUCCEEDED(converter->Initialize(wicBmp, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                m_rt->CreateBitmapFromWicBitmap(converter, nullptr, &bitmap);
            }
        }
    }

    SafeRelease(converter);
    SafeRelease(wicBmp);
    DestroyIcon(hIcon);
    return bitmap;
}

void SettingsWindow::UpdateDpi(UINT dpi) {
    if (dpi == 0) dpi = 96;
    m_dpi = dpi;
    if (m_rt) {
        m_rt->SetDpi(static_cast<float>(m_dpi), static_cast<float>(m_dpi));
    }
}

void SettingsWindow::RebuildLayout() {
    m_controls.clear();
    if (!m_hwnd) return;

    RECT rc{};
    GetClientRect(m_hwnd, &rc);
    const float w = PxToDip(rc.right - rc.left);
    const float h = PxToDip(rc.bottom - rc.top);

    const float contentX = kSidebarWidthDip + 28.0f;
    const float contentW = std::max(320.0f, w - contentX - 28.0f);

    // Sidebar nav items
    const wchar_t* navNames[4] = { L"Appearance", L"Behavior", L"Extras", L"About" };
    for (int i = 0; i < 4; ++i) {
        ControlRect c{};
        c.id = static_cast<ControlId>(kCtrlNavAppearance + i);
        c.kind = ControlKind::NavItem;
        c.rect = D2D1::RectF(14.0f, 84.0f + i * 48.0f, kSidebarWidthDip - 14.0f, 84.0f + i * 48.0f + 42.0f);
        c.scrollable = false;
        c.enabled = true;
        c.accessibleName = navNames[i];
        c.accessibleValue = (static_cast<int>(m_page) == i) ? L"Selected" : L"";
        c.role = ROLE_SYSTEM_LISTITEM;
        m_controls.push_back(c);
    }

    float y = 2.0f;
    if (m_page == SettingsPage::Appearance) {
        const float gap = 12.0f;
        const float cardH = 66.0f;

        // Top section: Desktop (No Maximized Window) — Normal, Acrylic
        y += 22.0f; // space for section heading
        const float deskCardW = (contentW - gap) / 2.0f;
        const TaskbarMode deskModes[2] = { TaskbarMode::Normal, TaskbarMode::Acrylic };
        const ControlId deskIds[2] = { kCtrlCardNormal, kCtrlCardAcrylic };
        const wchar_t* deskLabels[2] = { L"Normal", L"Acrylic" };
        for (int i = 0; i < 2; ++i) {
            ControlRect c{};
            c.id = deskIds[i];
            c.kind = ControlKind::ModeCard;
            const float cx = contentX + i * (deskCardW + gap);
            c.rect = D2D1::RectF(cx, y, cx + deskCardW, y + cardH);
            c.scrollable = true;
            c.enabled = true;
            c.accessibleName = std::wstring(deskLabels[i]) + L" taskbar mode";
            c.accessibleValue = (m_draft.normalStyle.mode == deskModes[i]) ? L"Selected" : L"";
            c.role = ROLE_SYSTEM_RADIOBUTTON;
            m_controls.push_back(c);
        }
        y += cardH + 8.0f;

        const bool normalIsAcrylic = (m_draft.normalStyle.mode == TaskbarMode::Acrylic);
        const bool normalGlass = normalIsAcrylic && (m_draft.normalStyle.noColor != 0);

        // Normal Transparency slider
        {
            ControlRect c{};
            c.id = kCtrlNormalOpacity;
            c.kind = ControlKind::Slider;
            c.rect = D2D1::RectF(contentX, y, contentX + contentW, y + 28.0f);
            c.scrollable = true;
            c.enabled = normalIsAcrylic;
            c.accessibleName = L"Transparency";
            c.accessibleValue = std::to_wstring(100 - ((static_cast<int>(m_draft.normalStyle.a) * 100 + 127) / 255)) + L"%";
            c.role = ROLE_SYSTEM_SLIDER;
            m_controls.push_back(c);
            y += 30.0f;
        }
        // Normal Blur slider
        {
            ControlRect c{};
            c.id = kCtrlNormalBlur;
            c.kind = ControlKind::Slider;
            c.rect = D2D1::RectF(contentX, y, contentX + contentW, y + 28.0f);
            c.scrollable = true;
            c.enabled = normalIsAcrylic;
            c.accessibleName = L"Blur";
            c.accessibleValue = PercentText(static_cast<uint8_t>(std::round(m_draft.normalStyle.blur * 255.0 / 100.0)));
            c.role = ROLE_SYSTEM_SLIDER;
            m_controls.push_back(c);
            y += 32.0f;
        }
        // Normal color picker + No color (Glass) toggle
        {
            ControlRect c{};
            c.id = kCtrlNormalColor;
            c.kind = ControlKind::ColorPicker;
            c.rect = D2D1::RectF(contentX, y, contentX + 338.0f, y + 34.0f);
            c.scrollable = true;
            c.enabled = normalIsAcrylic && !normalGlass;
            c.accessibleName = L"Color";
            c.accessibleValue = normalGlass ? L"Glass (No color)" : HexColorText(m_draft.normalStyle.r, m_draft.normalStyle.g, m_draft.normalStyle.b);
            c.role = ROLE_SYSTEM_PUSHBUTTON;
            m_controls.push_back(c);
        }
        {
            ControlRect c{};
            c.id = kCtrlNormalNoColor;
            c.kind = ControlKind::Button;
            c.rect = D2D1::RectF(contentX + 348.0f, y + 2.0f, contentX + 498.0f, y + 32.0f);
            c.scrollable = true;
            c.enabled = normalIsAcrylic;
            c.accessibleName = L"No color (Glass)";
            c.accessibleValue = normalGlass ? L"On" : L"Off";
            c.role = ROLE_SYSTEM_CHECKBUTTON;
            m_controls.push_back(c);
            y += 42.0f;
        }

        // Divider + Bottom section: When Maximized — Same as Desktop, Normal, Acrylic
        y += 10.0f; // divider gap
        y += 22.0f; // space for section heading
        const float maxCardW = (contentW - gap * 2.0f) / 3.0f;
        const MaximizedMode maxModes[3] = { MaximizedMode::UseSame, MaximizedMode::Normal, MaximizedMode::Acrylic };
        const ControlId maxIds[3] = { kCtrlMaxCardUseSame, kCtrlMaxCardNormal, kCtrlMaxCardAcrylic };
        const wchar_t* maxLabels[3] = { L"Same as Desktop", L"Normal", L"Acrylic" };
        for (int i = 0; i < 3; ++i) {
            ControlRect c{};
            c.id = maxIds[i];
            c.kind = ControlKind::ModeCard;
            const float cx = contentX + i * (maxCardW + gap);
            c.rect = D2D1::RectF(cx, y, cx + maxCardW, y + cardH);
            c.scrollable = true;
            c.enabled = true;
            c.accessibleName = std::wstring(maxLabels[i]) + L" maximized mode";
            c.accessibleValue = (m_draft.maximizedMode == maxModes[i]) ? L"Selected" : L"";
            c.role = ROLE_SYSTEM_RADIOBUTTON;
            m_controls.push_back(c);
        }
        y += cardH + 8.0f;

        const bool maxIsAcrylic = (m_draft.maximizedMode == MaximizedMode::Acrylic);
        const bool maxGlass = maxIsAcrylic && m_draft.maximizedNoColor;
        // Maximized Transparency slider
        {
            ControlRect c{};
            c.id = kCtrlMaxOpacity;
            c.kind = ControlKind::Slider;
            c.rect = D2D1::RectF(contentX, y, contentX + contentW, y + 28.0f);
            c.scrollable = true;
            c.enabled = maxIsAcrylic;
            c.accessibleName = L"Maximized Transparency";
            c.accessibleValue = std::to_wstring(100 - ((static_cast<int>(m_draft.maximizedOpacity) * 100 + 127) / 255)) + L"%";
            c.role = ROLE_SYSTEM_SLIDER;
            m_controls.push_back(c);
            y += 30.0f;
        }
        // Maximized Blur slider
        {
            ControlRect c{};
            c.id = kCtrlMaxBlur;
            c.kind = ControlKind::Slider;
            c.rect = D2D1::RectF(contentX, y, contentX + contentW, y + 28.0f);
            c.scrollable = true;
            c.enabled = maxIsAcrylic;
            c.accessibleName = L"Maximized Blur";
            c.accessibleValue = PercentText(static_cast<uint8_t>(std::round(m_draft.maximizedBlur * 255.0 / 100.0)));
            c.role = ROLE_SYSTEM_SLIDER;
            m_controls.push_back(c);
            y += 32.0f;
        }
        {
            ControlRect c{};
            c.id = kCtrlMaxColor;
            c.kind = ControlKind::ColorPicker;
            c.rect = D2D1::RectF(contentX, y, contentX + 338.0f, y + 34.0f);
            c.scrollable = true;
            c.enabled = maxIsAcrylic && !maxGlass;
            c.accessibleName = L"Maximized Color";
            c.accessibleValue = maxGlass ? L"Glass (No color)" : HexColorText(m_draft.maximizedColorR, m_draft.maximizedColorG, m_draft.maximizedColorB);
            c.role = ROLE_SYSTEM_PUSHBUTTON;
            m_controls.push_back(c);
        }
        {
            ControlRect c{};
            c.id = kCtrlMaxNoColor;
            c.kind = ControlKind::Button;
            c.rect = D2D1::RectF(contentX + 348.0f, y + 2.0f, contentX + 498.0f, y + 32.0f);
            c.scrollable = true;
            c.enabled = maxIsAcrylic;
            c.accessibleName = L"Maximized No color (Glass)";
            c.accessibleValue = maxGlass ? L"On" : L"Off";
            c.role = ROLE_SYSTEM_CHECKBUTTON;
            m_controls.push_back(c);
            y += 42.0f;
        }
    } else if (m_page == SettingsPage::Behavior) {
        {
            ControlRect c{};
            c.id = kCtrlStartWithWindows;
            c.kind = ControlKind::Toggle;
            c.rect = D2D1::RectF(contentX, y, contentX + contentW, y + 58.0f);
            c.scrollable = true;
            c.enabled = true;
            c.accessibleName = L"Start with Windows";
            c.accessibleValue = m_draft.startWithWindows ? L"On" : L"Off";
            c.role = ROLE_SYSTEM_CHECKBUTTON;
            m_controls.push_back(c);
            y += 68.0f;
        }
        {
            ControlRect c{};
            c.id = kCtrlEnableLogging;
            c.kind = ControlKind::Toggle;
            c.rect = D2D1::RectF(contentX, y, contentX + contentW, y + 58.0f);
            c.scrollable = true;
            c.enabled = true;
            c.accessibleName = L"Enable Logging";
            c.accessibleValue = m_draft.enableLogging ? L"On" : L"Off";
            c.role = ROLE_SYSTEM_CHECKBUTTON;
            m_controls.push_back(c);
            y += 74.0f;
        }
        {
            ControlRect c{};
            c.id = kCtrlResetCrashGuard;
            c.kind = ControlKind::Button;
            c.rect = D2D1::RectF(contentX, y + 34.0f, contentX + 190.0f, y + 72.0f);
            c.scrollable = true;
            c.enabled = m_draft.crashGuardTripped || m_draft.crashCount > 0;
            c.accessibleName = L"Reset Crash Guard";
            c.accessibleValue = m_draft.crashGuardTripped ? L"Tripped" : L"Healthy";
            c.role = ROLE_SYSTEM_PUSHBUTTON;
            m_controls.push_back(c);
            y += 92.0f;
        }
    } else if (m_page == SettingsPage::Extras) {
        {
            ControlRect c{};
            c.id = kCtrlVolumeControl;
            c.kind = ControlKind::Toggle;
            c.rect = D2D1::RectF(contentX, y, contentX + contentW, y + 56.0f);
            c.scrollable = true;
            c.enabled = true;
            c.accessibleName = L"Taskbar Volume Control";
            c.accessibleValue = m_draft.volumeControlEnabled ? L"On" : L"Off";
            c.role = ROLE_SYSTEM_CHECKBUTTON;
            m_controls.push_back(c);
            y += 64.0f;
        }
        {
            ControlRect c{};
            c.id = kCtrlDockAnimation;
            c.kind = ControlKind::Toggle;
            c.rect = D2D1::RectF(contentX, y, contentX + contentW, y + 56.0f);
            c.scrollable = true;
            c.enabled = true;
            c.accessibleName = L"Dock Hover Animation";
            c.accessibleValue = m_draft.dockAnimationEnabled ? L"On" : L"Off";
            c.role = ROLE_SYSTEM_CHECKBUTTON;
            m_controls.push_back(c);
            y += 70.0f;
        }
        {
            ControlRect c{};
            c.id = kCtrlDockScale;
            c.kind = ControlKind::Slider;
            c.rect = D2D1::RectF(contentX, y, contentX + contentW, y + 40.0f);
            c.scrollable = true;
            c.enabled = m_draft.dockAnimationEnabled;
            c.accessibleName = L"Hover Zoom";
            c.accessibleValue = DockScaleText(m_draft.dockHoverScalePct);
            c.role = ROLE_SYSTEM_SLIDER;
            m_controls.push_back(c);
            y += 52.0f;
        }
        {
            ControlRect c{};
            c.id = kCtrlShakeToFindCursor;
            c.kind = ControlKind::Toggle;
            c.rect = D2D1::RectF(contentX, y, contentX + contentW, y + 56.0f);
            c.scrollable = true;
            c.enabled = true;
            c.accessibleName = L"Shake to find cursor (Experimental)";
            c.accessibleValue = m_draft.shakeToFindCursor ? L"On" : L"Off";
            c.role = ROLE_SYSTEM_CHECKBUTTON;
            m_controls.push_back(c);
            y += 62.0f;
        }
        {
            ControlRect c{};
            c.id = kCtrlShakeBallSize;
            c.kind = ControlKind::Slider;
            c.rect = D2D1::RectF(contentX, y, contentX + contentW, y + 38.0f);
            c.scrollable = true;
            c.enabled = m_draft.shakeToFindCursor;
            c.accessibleName = L"Glow Ball Size";
            c.accessibleValue = std::to_wstring(m_draft.shakeBallSizePx) + L" px";
            c.role = ROLE_SYSTEM_SLIDER;
            m_controls.push_back(c);
            y += 44.0f;
        }
        {
            const uint8_t cr = static_cast<uint8_t>((m_draft.shakeBallColor >> 16) & 0xFFu);
            const uint8_t cg = static_cast<uint8_t>((m_draft.shakeBallColor >> 8) & 0xFFu);
            const uint8_t cb = static_cast<uint8_t>(m_draft.shakeBallColor & 0xFFu);
            ControlRect c{};
            c.id = kCtrlShakeBallColor;
            c.kind = ControlKind::ColorPicker;
            c.rect = D2D1::RectF(contentX, y, contentX + 338.0f, y + 38.0f);
            c.scrollable = true;
            c.enabled = m_draft.shakeToFindCursor;
            c.accessibleName = L"Glow Ball Color";
            c.accessibleValue = HexColorText(cr, cg, cb);
            c.role = ROLE_SYSTEM_PUSHBUTTON;
            m_controls.push_back(c);
            y += 44.0f;
        }
        {
            ControlRect c{};
            c.id = kCtrlShakeTriggerMs;
            c.kind = ControlKind::Slider;
            c.rect = D2D1::RectF(contentX, y, contentX + contentW, y + 38.0f);
            c.scrollable = true;
            c.enabled = m_draft.shakeToFindCursor;
            c.accessibleName = L"Shake time";
            c.accessibleValue = std::to_wstring(m_draft.shakeTriggerMs) + L" ms";
            c.role = ROLE_SYSTEM_SLIDER;
            m_controls.push_back(c);
            y += 44.0f;
        }
        {
            ControlRect c{};
            c.id = kCtrlShakeHoldMs;
            c.kind = ControlKind::Slider;
            c.rect = D2D1::RectF(contentX, y, contentX + contentW, y + 38.0f);
            c.scrollable = true;
            c.enabled = m_draft.shakeToFindCursor;
            c.accessibleName = L"Stay time";
            c.accessibleValue = std::to_wstring(m_draft.shakeHoldMs) + L" ms";
            c.role = ROLE_SYSTEM_SLIDER;
            m_controls.push_back(c);
            y += 48.0f;
        }
    } else if (m_page == SettingsPage::About) {
        y += 140.0f;
        {
            ControlRect c{};
            c.id = kCtrlOpenDataFolder;
            c.kind = ControlKind::LinkButton;
            c.rect = D2D1::RectF(contentX, y, contentX + 200.0f, y + 38.0f);
            c.scrollable = true;
            c.enabled = true;
            c.accessibleName = L"Open Settings Folder";
            c.role = ROLE_SYSTEM_PUSHBUTTON;
            m_controls.push_back(c);
        }
        {
            ControlRect c{};
            c.id = kCtrlOpenRepo;
            c.kind = ControlKind::LinkButton;
            c.rect = D2D1::RectF(contentX + 214.0f, y, contentX + 414.0f, y + 38.0f);
            c.scrollable = true;
            c.enabled = true;
            c.accessibleName = L"GitHub Repository";
            c.role = ROLE_SYSTEM_LINK;
            m_controls.push_back(c);
        }
        y += 58.0f;
        {
            ControlRect c{};
            c.id = kCtrlCheckForUpdates;
            c.kind = ControlKind::Toggle;
            c.rect = D2D1::RectF(contentX, y, contentX + contentW, y + 56.0f);
            c.scrollable = true;
            c.enabled = true;
            c.accessibleName = L"Check for updates weekly";
            c.accessibleValue = m_draft.checkForUpdates ? L"On" : L"Off";
            c.role = ROLE_SYSTEM_CHECKBUTTON;
            m_controls.push_back(c);
            y += 64.0f;
        }
    }

    m_contentHeight = y + 12.0f;
    ClampScroll();

    // Persistent footer buttons (always visible)
    const float footerTop = h - kFooterHeightDip;
    const float btnY = footerTop + 12.0f;
    const float btnH = 34.0f;
    const float cancelW = 104.0f;
    const float okW = 112.0f;
    const float rightEdge = w - 28.0f;

    {
        ControlRect ok{};
        ok.id = kCtrlOk;
        ok.kind = ControlKind::Button;
        ok.rect = D2D1::RectF(rightEdge - cancelW - 12.0f - okW, btnY, rightEdge - cancelW - 12.0f, btnY + btnH);
        ok.scrollable = false;
        ok.enabled = true;
        ok.accessibleName = L"OK";
        ok.role = ROLE_SYSTEM_PUSHBUTTON;
        m_controls.push_back(ok);
    }
    {
        ControlRect cancel{};
        cancel.id = kCtrlCancel;
        cancel.kind = ControlKind::Button;
        cancel.rect = D2D1::RectF(rightEdge - cancelW, btnY, rightEdge, btnY + btnH);
        cancel.scrollable = false;
        cancel.enabled = true;
        cancel.accessibleName = L"Cancel";
        cancel.role = ROLE_SYSTEM_PUSHBUTTON;
        m_controls.push_back(cancel);
    }
}

void SettingsWindow::ClampScroll() {
    if (!m_hwnd) return;
    RECT rc{};
    GetClientRect(m_hwnd, &rc);
    const float h = PxToDip(rc.bottom - rc.top);
    const float viewportH = std::max(80.0f, h - kHeaderHeightDip - kFooterHeightDip);
    const float maxScroll = std::max(0.0f, m_contentHeight - viewportH);
    m_scrollY = std::clamp(m_scrollY, 0.0f, maxScroll);
}

void SettingsWindow::EnsureFocusVisible() {
    if (!m_hwnd) return;
    RECT rc{};
    GetClientRect(m_hwnd, &rc);
    const float h = PxToDip(rc.bottom - rc.top);
    const float viewportH = std::max(80.0f, h - kHeaderHeightDip - kFooterHeightDip);

    for (const auto& c : m_controls) {
        if (c.id == m_focusId && c.scrollable) {
            if (c.rect.top < m_scrollY) {
                m_scrollY = c.rect.top - 8.0f;
            } else if (c.rect.bottom > m_scrollY + viewportH) {
                m_scrollY = c.rect.bottom - viewportH + 8.0f;
            }
            ClampScroll();
            break;
        }
    }
}

void SettingsWindow::Render() {
    if (!m_hwnd || m_closing) return;
    if (!CreateRenderTarget()) return;

    const D2D1_SIZE_F size = m_rt->GetSize();
    const float w = size.width;
    const float h = size.height;

    m_rt->BeginDraw();
    m_rt->Clear(kColBg);

    DrawSidebar(w, h);

    const float contentX = kSidebarWidthDip + 28.0f;
    const float contentW = std::max(320.0f, w - contentX - 28.0f);
    DrawHeader(contentX, contentW);

    const float contentY = kHeaderHeightDip;
    const float contentH = std::max(80.0f, h - kHeaderHeightDip - kFooterHeightDip);
    DrawContent(contentX, contentY, contentW, contentH);

    DrawFooter(w, h);

    if (m_dropdown.open) {
        DrawDropdownOverlay();
    }

    const HRESULT hr = m_rt->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        DiscardRenderTarget();
    }
}

void SettingsWindow::DrawSidebar(float /*width*/, float height) {
    m_brush->SetColor(kColSidebar);
    m_rt->FillRectangle(D2D1::RectF(0.0f, 0.0f, kSidebarWidthDip, height), m_brush);

    // Faint muted-cream mountains + pagoda at lower-left
    if (m_bmpMountainsLeft) {
        const D2D1_SIZE_F bs = m_bmpMountainsLeft->GetSize();
        const float targetW = kSidebarWidthDip;
        const float targetH = targetW * (bs.height / std::max(1.0f, bs.width));
        m_rt->DrawBitmap(
            m_bmpMountainsLeft,
            D2D1::RectF(0.0f, height - targetH, targetW, height),
            0.95f,
            D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }

    // Divider line
    m_brush->SetColor(kColBorder);
    m_rt->DrawLine(D2D1::Point2F(kSidebarWidthDip, 0.0f), D2D1::Point2F(kSidebarWidthDip, height), m_brush, 1.0f);

    // Header: real FixTB icon + title
    if (m_bmpLogo) {
        m_rt->DrawBitmap(m_bmpLogo, D2D1::RectF(20.0f, 22.0f, 46.0f, 48.0f), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }
    m_brush->SetColor(kColText);
    if (m_fmtSection) {
        m_rt->DrawText(L"FixTB", 5, m_fmtSection, D2D1::RectF(56.0f, 21.0f, kSidebarWidthDip - 16.0f, 49.0f), m_brush);
    }

    // Nav items
    const wchar_t* labels[4] = { L"Appearance", L"Behavior", L"Extras", L"About" };
    for (int i = 0; i < 4; ++i) {
        const ControlId id = static_cast<ControlId>(kCtrlNavAppearance + i);
        const D2D1_RECT_F r = D2D1::RectF(14.0f, 84.0f + i * 48.0f, kSidebarWidthDip - 14.0f, 84.0f + i * 48.0f + 42.0f);
        const bool active = (static_cast<int>(m_page) == i);
        const bool hover = (m_hoverId == id);
        const bool focused = m_showFocusRect && (m_focusId == id);

        if (active && m_bmpBrushSidebar) {
            m_rt->DrawBitmap(m_bmpBrushSidebar, r, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        } else if (hover) {
            m_brush->SetColor(kColCard);
            m_rt->FillRoundedRectangle(D2D1::RoundedRect(r, 8.0f, 8.0f), m_brush);
        }

        const D2D1_COLOR_F fg = active ? kColText : (hover ? kColText : kColMuted);
        DrawNavIcon(static_cast<SettingsPage>(i), r.left + 22.0f, (r.top + r.bottom) * 0.5f, active ? kColAccent : fg);

        m_brush->SetColor(fg);
        if (active ? m_fmtBodyBold : m_fmtBody) {
            m_rt->DrawText(labels[i], static_cast<UINT32>(wcslen(labels[i])), active ? m_fmtBodyBold : m_fmtBody,
                           D2D1::RectF(r.left + 44.0f, r.top, r.right - 8.0f, r.bottom), m_brush);
        }

        if (focused) {
            m_brush->SetColor(kColAccent);
            m_rt->DrawRoundedRectangle(D2D1::RoundedRect(r, 8.0f, 8.0f), m_brush, 1.5f);
        }
    }
}

void SettingsWindow::DrawNavIcon(SettingsPage page, float cx, float cy, const D2D1_COLOR_F& color) {
    m_brush->SetColor(color);
    switch (page) {
    case SettingsPage::Appearance:
        // Minimal brush/palette circle
        m_rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 7.5f, 7.5f), m_brush, 1.5f);
        m_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx - 2.5f, cy - 2.0f), 1.5f, 1.5f), m_brush);
        m_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + 2.5f, cy - 2.0f), 1.5f, 1.5f), m_brush);
        m_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx - 2.0f, cy + 2.5f), 1.5f, 1.5f), m_brush);
        break;
    case SettingsPage::Behavior:
        // Monitor line icon
        m_rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - 8.0f, cy - 6.0f, cx + 8.0f, cy + 4.0f), 1.5f, 1.5f), m_brush, 1.5f);
        m_rt->DrawLine(D2D1::Point2F(cx - 4.0f, cy + 7.5f), D2D1::Point2F(cx + 4.0f, cy + 7.5f), m_brush, 1.5f);
        m_rt->DrawLine(D2D1::Point2F(cx, cy + 4.0f), D2D1::Point2F(cx, cy + 7.5f), m_brush, 1.5f);
        break;
    case SettingsPage::Extras:
        // Four-square spark/grid icon
        m_rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - 7.0f, cy - 7.0f, cx - 1.0f, cy - 1.0f), 1.0f, 1.0f), m_brush, 1.4f);
        m_rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx + 1.0f, cy - 7.0f, cx + 7.0f, cy - 1.0f), 1.0f, 1.0f), m_brush, 1.4f);
        m_rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - 7.0f, cy + 1.0f, cx - 1.0f, cy + 7.0f), 1.0f, 1.0f), m_brush, 1.4f);
        m_rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx + 1.0f, cy + 1.0f, cx + 7.0f, cy + 7.0f), 1.0f, 1.0f), m_brush, 1.4f);
        break;
    case SettingsPage::About:
        // Info circle icon
        m_rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 7.5f, 7.5f), m_brush, 1.5f);
        m_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy - 3.2f), 1.2f, 1.2f), m_brush);
        m_rt->DrawLine(D2D1::Point2F(cx, cy - 0.5f), D2D1::Point2F(cx, cy + 4.0f), m_brush, 1.6f);
        break;
    }
}

void SettingsWindow::DrawHeader(float contentX, float contentW) {
    const D2D1_SIZE_F sz = m_rt->GetSize();

    // Faint muted-cream mountain silhouette top-right
    if (m_bmpMountainsRight) {
        const float imgW = 300.0f;
        const float imgH = 140.0f;
        m_rt->DrawBitmap(
            m_bmpMountainsRight,
            D2D1::RectF(sz.width - imgW, 0.0f, sz.width, imgH),
            0.95f,
            D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }

    const wchar_t* title = L"Appearance";
    switch (m_page) {
    case SettingsPage::Appearance: title = L"Appearance"; break;
    case SettingsPage::Behavior:   title = L"Behavior";   break;
    case SettingsPage::Extras:     title = L"Extras";     break;
    case SettingsPage::About:      title = L"About";      break;
    }

    m_brush->SetColor(kColText);
    if (m_fmtTitle) {
        m_rt->DrawText(title, static_cast<UINT32>(wcslen(title)), m_fmtTitle,
                       D2D1::RectF(contentX, 20.0f, contentX + contentW, 60.0f), m_brush);
    }

    if (m_bmpBrushTitle) {
        m_rt->DrawBitmap(m_bmpBrushTitle, D2D1::RectF(contentX - 4.0f, 56.0f, contentX + 216.0f, 71.0f),
                         1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }
}

void SettingsWindow::DrawContent(float contentX, float contentY, float contentW, float contentH) {
    const D2D1_RECT_F clip = D2D1::RectF(kSidebarWidthDip + 1.0f, contentY, contentX + contentW + 28.0f, contentY + contentH);
    m_rt->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    D2D1_MATRIX_3X2_F oldTransform{};
    m_rt->GetTransform(&oldTransform);
    m_rt->SetTransform(D2D1::Matrix3x2F::Translation(0.0f, contentY - m_scrollY) * oldTransform);

    auto findCtrl = [&](ControlId id) -> const ControlRect* {
        for (const auto& c : m_controls) {
            if (c.id == id) return &c;
        }
        return nullptr;
    };

    if (m_page == SettingsPage::Appearance) {
        // Top section header
        m_brush->SetColor(kColText);
        if (m_fmtBodyBold) {
            const wchar_t* topHdr = L"Desktop (No Maximized Window)";
            m_rt->DrawText(topHdr, static_cast<UINT32>(wcslen(topHdr)), m_fmtBodyBold,
                           D2D1::RectF(contentX, 2.0f, contentX + contentW, 22.0f), m_brush);
        }

        if (const auto* c = findCtrl(kCtrlCardNormal)) {
            DrawPreviewCard(*c, TaskbarMode::Normal, L"Normal",
                            m_draft.normalStyle.mode == TaskbarMode::Normal,
                            m_draft.normalStyle.r, m_draft.normalStyle.g, m_draft.normalStyle.b, m_draft.normalStyle.a,
                            m_draft.normalStyle.noColor != 0, false);
        }
        if (const auto* c = findCtrl(kCtrlCardAcrylic)) {
            DrawPreviewCard(*c, TaskbarMode::Acrylic, L"Acrylic",
                            m_draft.normalStyle.mode == TaskbarMode::Acrylic,
                            m_draft.normalStyle.r, m_draft.normalStyle.g, m_draft.normalStyle.b, m_draft.normalStyle.a,
                            m_draft.normalStyle.noColor != 0, false);
        }
        if (const auto* c = findCtrl(kCtrlNormalOpacity)) {
            DrawSliderRow(*c, L"Transparency", static_cast<uint8_t>(255 - m_draft.normalStyle.a), c->enabled, m_showFocusRect && m_focusId == c->id);
        }
        if (const auto* c = findCtrl(kCtrlNormalBlur)) {
            const uint8_t blurByte = static_cast<uint8_t>(std::round(m_draft.normalStyle.blur * 255.0 / 100.0));
            DrawSliderRow(*c, L"Blur", blurByte, c->enabled, m_showFocusRect && m_focusId == c->id);
        }
        if (const auto* c = findCtrl(kCtrlNormalColor)) {
            const bool normalGlass = (m_draft.normalStyle.mode == TaskbarMode::Acrylic && m_draft.normalStyle.noColor != 0);
            DrawColorRow(*c, L"Color", m_draft.normalStyle.r, m_draft.normalStyle.g, m_draft.normalStyle.b, normalGlass, c->enabled, m_showFocusRect && m_focusId == c->id);
        }
        if (const auto* c = findCtrl(kCtrlNormalNoColor)) {
            const bool normalGlass = (m_draft.normalStyle.mode == TaskbarMode::Acrylic && m_draft.normalStyle.noColor != 0);
            DrawButton(*c, L"No color (Glass)", normalGlass, c->enabled, m_showFocusRect && m_focusId == c->id);
        }

        // Section divider + Bottom section header
        if (const auto* c = findCtrl(kCtrlMaxCardUseSame)) {
            m_brush->SetColor(kColBorder);
            m_rt->DrawLine(D2D1::Point2F(contentX, c->rect.top - 29.0f), D2D1::Point2F(contentX + contentW, c->rect.top - 29.0f), m_brush, 1.0f);
            m_brush->SetColor(kColText);
            if (m_fmtBodyBold) {
                const wchar_t* maxHdr = L"When Maximized";
                m_rt->DrawText(maxHdr, static_cast<UINT32>(wcslen(maxHdr)), m_fmtBodyBold,
                               D2D1::RectF(contentX, c->rect.top - 22.0f, contentX + contentW, c->rect.top - 2.0f), m_brush);
            }
            DrawPreviewCard(*c, m_draft.normalStyle.mode, L"Same as Desktop",
                            m_draft.maximizedMode == MaximizedMode::UseSame,
                            m_draft.normalStyle.r, m_draft.normalStyle.g, m_draft.normalStyle.b, m_draft.normalStyle.a,
                            m_draft.normalStyle.noColor != 0, true);
        }
        if (const auto* c = findCtrl(kCtrlMaxCardNormal)) {
            DrawPreviewCard(*c, TaskbarMode::Normal, L"Normal",
                            m_draft.maximizedMode == MaximizedMode::Normal,
                            m_draft.maximizedColorR, m_draft.maximizedColorG, m_draft.maximizedColorB, m_draft.maximizedOpacity,
                            m_draft.maximizedNoColor, false);
        }
        if (const auto* c = findCtrl(kCtrlMaxCardAcrylic)) {
            DrawPreviewCard(*c, TaskbarMode::Acrylic, L"Acrylic",
                            m_draft.maximizedMode == MaximizedMode::Acrylic,
                            m_draft.maximizedColorR, m_draft.maximizedColorG, m_draft.maximizedColorB, m_draft.maximizedOpacity,
                            m_draft.maximizedNoColor, false);
        }
        if (const auto* c = findCtrl(kCtrlMaxOpacity)) {
            DrawSliderRow(*c, L"Transparency", static_cast<uint8_t>(255 - m_draft.maximizedOpacity), c->enabled, m_showFocusRect && m_focusId == c->id);
        }
        if (const auto* c = findCtrl(kCtrlMaxBlur)) {
            const uint8_t blurByte = static_cast<uint8_t>(std::round(m_draft.maximizedBlur * 255.0 / 100.0));
            DrawSliderRow(*c, L"Blur", blurByte, c->enabled, m_showFocusRect && m_focusId == c->id);
        }
        if (const auto* c = findCtrl(kCtrlMaxColor)) {
            const bool maxGlass = (m_draft.maximizedMode == MaximizedMode::Acrylic && m_draft.maximizedNoColor);
            DrawColorRow(*c, L"Color", m_draft.maximizedColorR, m_draft.maximizedColorG, m_draft.maximizedColorB, maxGlass, c->enabled, m_showFocusRect && m_focusId == c->id);
        }
        if (const auto* c = findCtrl(kCtrlMaxNoColor)) {
            const bool maxGlass = (m_draft.maximizedMode == MaximizedMode::Acrylic && m_draft.maximizedNoColor);
            DrawButton(*c, L"No color (Glass)", maxGlass, c->enabled, m_showFocusRect && m_focusId == c->id);
        }
    } else if (m_page == SettingsPage::Behavior) {
        if (const auto* c = findCtrl(kCtrlStartWithWindows)) {
            DrawToggleRow(*c, L"Start with Windows", L"Launch FixTB automatically when you sign in (HKCU Run, no admin rights).", m_draft.startWithWindows, true, m_showFocusRect && m_focusId == c->id);
        }
        if (const auto* c = findCtrl(kCtrlEnableLogging)) {
            DrawToggleRow(*c, L"Enable Logging", L"Writes bounded diagnostic logs (max 256 KB each) to %LOCALAPPDATA%\\FixTB.", m_draft.enableLogging, true, m_showFocusRect && m_focusId == c->id);
        }
        if (const auto* c = findCtrl(kCtrlResetCrashGuard)) {
            wchar_t status[160]{};
            if (m_draft.crashGuardTripped) {
                wcscpy_s(status, _countof(status), L"Crash Guard: Tripped — automatic styling is paused.");
            } else if (m_draft.crashCount > 0) {
                _snwprintf_s(status, _countof(status), _TRUNCATE, L"Crash Guard: Healthy (%u/%u recent Explorer restarts).", m_draft.crashCount, kMaxConsecutiveCrashes);
            } else {
                wcscpy_s(status, _countof(status), L"Crash Guard: Healthy (0/3 recent Explorer restarts).");
            }
            m_brush->SetColor(kColMuted);
            if (m_fmtBody) {
                m_rt->DrawText(status, static_cast<UINT32>(wcslen(status)), m_fmtBody,
                               D2D1::RectF(contentX, c->rect.top - 30.0f, contentX + contentW, c->rect.top - 4.0f), m_brush);
            }
            DrawButton(*c, L"Reset Crash Guard", false, c->enabled, m_showFocusRect && m_focusId == c->id);
        }
    } else if (m_page == SettingsPage::Extras) {
        if (const auto* c = findCtrl(kCtrlVolumeControl)) {
            DrawToggleRow(*c, L"Taskbar Volume Control", L"Scroll mouse wheel over the taskbar to adjust volume using native Windows keys.", m_draft.volumeControlEnabled, true, m_showFocusRect && m_focusId == c->id);
        }
        if (const auto* c = findCtrl(kCtrlDockAnimation)) {
            DrawToggleRow(*c, L"Dock Hover Animation", L"Smooth water-wave zoom ripple across taskbar icons on hover.", m_draft.dockAnimationEnabled, true, m_showFocusRect && m_focusId == c->id);
        }
        if (const auto* c = findCtrl(kCtrlDockScale)) {
            DrawSliderRow(*c, L"Hover Zoom", DockScaleToByte(m_draft.dockHoverScalePct), c->enabled, m_showFocusRect && m_focusId == c->id);
        }
        if (const auto* c = findCtrl(kCtrlShakeToFindCursor)) {
            DrawToggleRow(*c, L"Shake to find cursor (Experimental)", L"Show a soft glow ball when cursor is shaken", m_draft.shakeToFindCursor, true, m_showFocusRect && m_focusId == c->id);
        }
        if (const auto* c = findCtrl(kCtrlShakeBallSize)) {
            const float norm = (static_cast<float>(std::clamp<uint32_t>(m_draft.shakeBallSizePx, 48, 200)) - 48.0f) / (200.0f - 48.0f);
            DrawSliderRow(*c, L"Size", static_cast<uint8_t>(std::round(norm * 255.0f)), c->enabled, m_showFocusRect && m_focusId == c->id);
        }
        if (const auto* c = findCtrl(kCtrlShakeBallColor)) {
            const uint8_t cr = static_cast<uint8_t>((m_draft.shakeBallColor >> 16) & 0xFFu);
            const uint8_t cg = static_cast<uint8_t>((m_draft.shakeBallColor >> 8) & 0xFFu);
            const uint8_t cb = static_cast<uint8_t>(m_draft.shakeBallColor & 0xFFu);
            DrawColorRow(*c, L"Color", cr, cg, cb, false, c->enabled, m_showFocusRect && m_focusId == c->id);
        }
        if (const auto* c = findCtrl(kCtrlShakeTriggerMs)) {
            const float norm = (static_cast<float>(std::clamp<uint32_t>(m_draft.shakeTriggerMs, 150, 1000)) - 150.0f) / (1000.0f - 150.0f);
            DrawSliderRow(*c, L"Shake time", static_cast<uint8_t>(std::round(norm * 255.0f)), c->enabled, m_showFocusRect && m_focusId == c->id);
        }
        if (const auto* c = findCtrl(kCtrlShakeHoldMs)) {
            const float norm = (static_cast<float>(std::clamp<uint32_t>(m_draft.shakeHoldMs, 200, 3000)) - 200.0f) / (3000.0f - 200.0f);
            DrawSliderRow(*c, L"Stay time", static_cast<uint8_t>(std::round(norm * 255.0f)), c->enabled, m_showFocusRect && m_focusId == c->id);
        }
    } else if (m_page == SettingsPage::About) {
        if (m_bmpLogo) {
            m_rt->DrawBitmap(m_bmpLogo, D2D1::RectF(contentX, 18.0f, contentX + 58.0f, 76.0f), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        }
        m_brush->SetColor(kColText);
        if (m_fmtSection) {
            const wchar_t* ver = L"FixTB  v" FIXTB_VERSION_W;
            m_rt->DrawText(ver, static_cast<UINT32>(wcslen(ver)), m_fmtSection, D2D1::RectF(contentX + 74.0f, 22.0f, contentX + contentW, 48.0f), m_brush);
        }
        m_brush->SetColor(kColMuted);
        const std::wstring build = L"Lightweight Windows 11 taskbar styling app  •  MIT License\n" + GetWindowsBuildLabel();
        if (m_fmtBody) {
            m_rt->DrawText(build.c_str(), static_cast<UINT32>(build.size()), m_fmtBody,
                           D2D1::RectF(contentX + 74.0f, 44.0f, contentX + contentW, 108.0f), m_brush);
        }
        const wchar_t* privacy = L"Event-driven native C++20. Zero network access, telemetry, or admin rights required.";
        if (m_fmtSmall) {
            m_rt->DrawText(privacy, static_cast<UINT32>(wcslen(privacy)), m_fmtSmall,
                           D2D1::RectF(contentX, 106.0f, contentX + contentW, 134.0f), m_brush);
        }

        if (const auto* c = findCtrl(kCtrlOpenDataFolder)) {
            DrawButton(*c, L"Open Settings Folder", false, true, m_showFocusRect && m_focusId == c->id);
        }
        if (const auto* c = findCtrl(kCtrlOpenRepo)) {
            DrawButton(*c, L"GitHub Repository", false, true, m_showFocusRect && m_focusId == c->id);
        }
        if (const auto* c = findCtrl(kCtrlCheckForUpdates)) {
            DrawToggleRow(*c, L"Check for updates weekly", L"Check GitHub Releases once every 7 days", m_draft.checkForUpdates, true, m_showFocusRect && m_focusId == c->id);
        }
    }

    m_rt->SetTransform(oldTransform);
    m_rt->PopAxisAlignedClip();

    // Draw subtle scrollbar thumb when content exceeds viewport
    if (m_contentHeight > contentH + 1.0f) {
        const float trackX = m_rt->GetSize().width - 9.0f;
        const float thumbH = std::max(28.0f, contentH * (contentH / m_contentHeight));
        const float maxScroll = m_contentHeight - contentH;
        const float thumbY = contentY + (m_scrollY / std::max(1.0f, maxScroll)) * (contentH - thumbH);
        m_brush->SetColor(kColBorder);
        m_rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(trackX, thumbY, trackX + 4.5f, thumbY + thumbH), 2.5f, 2.5f), m_brush);
    }
}

void SettingsWindow::DrawPreviewCard(const ControlRect& ctrl, TaskbarMode mode, const wchar_t* label, bool selected,
                                     uint8_t r, uint8_t g, uint8_t b, uint8_t a, bool noColor, bool isUseSame) {
    const D2D1_RECT_F box = D2D1::RectF(ctrl.rect.left, ctrl.rect.top, ctrl.rect.right, ctrl.rect.bottom - 18.0f);
    const bool hover = (m_hoverId == ctrl.id);
    const bool focused = m_showFocusRect && (m_focusId == ctrl.id);

    // Card mini-wallpaper backdrop
    m_brush->SetColor(kColCard);
    m_rt->FillRoundedRectangle(D2D1::RoundedRect(box, 8.0f, 8.0f), m_brush);

    // Mini gradient-like sky/mountain silhouette inside preview
    D2D1_COLOR_F sky = D2D1::ColorF(0x3B / 255.0f, 0x35 / 255.0f, 0x2E / 255.0f, 1.0f);
    if (isUseSame) sky = D2D1::ColorF(0x2F / 255.0f, 0x2C / 255.0f, 0x27 / 255.0f, 1.0f);
    else if (mode == TaskbarMode::Acrylic) sky = D2D1::ColorF(0x43 / 255.0f, 0x4B / 255.0f, 0x5E / 255.0f, 1.0f);
    else if (mode == TaskbarMode::Solid)   sky = D2D1::ColorF(0x2B / 255.0f, 0x3A / 255.0f, 0x67 / 255.0f, 1.0f);
    m_brush->SetColor(sky);
    m_rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(box.left + 2.0f, box.top + 2.0f, box.right - 2.0f, box.bottom - 2.0f), 6.0f, 6.0f), m_brush);

    // Simulated taskbar bar inside card
    const D2D1_RECT_F bar = D2D1::RectF(box.left + 5.0f, box.bottom - 17.0f, box.right - 5.0f, box.bottom - 4.0f);
    switch (mode) {
    case TaskbarMode::Normal:
        m_brush->SetColor(D2D1::ColorF(0.14f, 0.14f, 0.15f, 0.92f));
        break;
    case TaskbarMode::Clear:
        m_brush->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
        break;
    case TaskbarMode::Acrylic:
        if (noColor) {
            m_brush->SetColor(D2D1::ColorF(0.10f, 0.10f, 0.10f, 0.40f));
        } else {
            m_brush->SetColor(D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, 0.55f));
        }
        break;
    case TaskbarMode::Solid:
        m_brush->SetColor(D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f));
        break;
    }
    m_rt->FillRoundedRectangle(D2D1::RoundedRect(bar, 3.0f, 3.0f), m_brush);
    if (mode == TaskbarMode::Clear) {
        m_brush->SetColor(D2D1::ColorF(0.95f, 0.92f, 0.87f, 0.22f));
        m_rt->DrawRoundedRectangle(D2D1::RoundedRect(bar, 3.0f, 3.0f), m_brush, 1.0f);
    }

    // Mini badge inside card for Same as Desktop
    if (isUseSame && m_fmtSmall) {
        m_brush->SetColor(kColMuted);
        m_fmtSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        m_rt->DrawText(L"=", 1, m_fmtSmall, D2D1::RectF(box.left + 2.0f, box.top + 2.0f, box.right - 2.0f, bar.top - 1.0f), m_brush);
        m_fmtSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    // Border & check badge
    m_brush->SetColor(selected ? kColAccent : (hover ? kColMuted : kColBorder));
    m_rt->DrawRoundedRectangle(D2D1::RoundedRect(box, 8.0f, 8.0f), m_brush, selected ? 2.0f : 1.0f);

    if (selected) {
        const float bx = box.right - 10.0f;
        const float by = box.top + 10.0f;
        m_brush->SetColor(kColAccent);
        m_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bx, by), 6.5f, 6.5f), m_brush);
        m_brush->SetColor(kColAccentInk);
        m_rt->DrawLine(D2D1::Point2F(bx - 2.8f, by + 0.1f), D2D1::Point2F(bx - 0.7f, by + 2.2f), m_brush, 1.5f);
        m_rt->DrawLine(D2D1::Point2F(bx - 0.7f, by + 2.2f), D2D1::Point2F(bx + 3.0f, by - 2.2f), m_brush, 1.5f);
    }

    // Label below card
    m_brush->SetColor(selected ? kColText : kColMuted);
    if (m_fmtSmall) {
        m_fmtSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        m_rt->DrawText(label, static_cast<UINT32>(wcslen(label)), m_fmtSmall,
                       D2D1::RectF(ctrl.rect.left - 3.0f, box.bottom + 2.0f, ctrl.rect.right + 3.0f, ctrl.rect.bottom), m_brush);
        m_fmtSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    if (focused) {
        m_brush->SetColor(kColAccent);
        m_rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(box.left - 2.5f, box.top - 2.5f, box.right + 2.5f, box.bottom + 2.5f), 10.0f, 10.0f), m_brush, 1.2f);
    }
}

void SettingsWindow::DrawSliderRow(const ControlRect& ctrl, const wchar_t* label, uint8_t value, bool enabled, bool focused) {
    const float labelW = 160.0f;
    const float pctW = 48.0f;
    const float trackL = ctrl.rect.left + labelW;
    const float trackR = ctrl.rect.right - pctW - 12.0f;
    const float cy = (ctrl.rect.top + ctrl.rect.bottom) * 0.5f;

    m_brush->SetColor(enabled ? kColText : kColDisabled);
    if (m_fmtBody) {
        m_rt->DrawText(label, static_cast<UINT32>(wcslen(label)), m_fmtBody,
                       D2D1::RectF(ctrl.rect.left, ctrl.rect.top, trackL - 10.0f, ctrl.rect.bottom), m_brush);
    }

    // Track
    m_brush->SetColor(kColBorder);
    m_rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(trackL, cy - 2.5f, trackR, cy + 2.5f), 2.5f, 2.5f), m_brush);

    const float frac = static_cast<float>(value) / 255.0f;
    const float knobX = trackL + frac * (trackR - trackL);

    m_brush->SetColor(enabled ? kColAccent : kColDisabled);
    m_rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(trackL, cy - 2.5f, knobX, cy + 2.5f), 2.5f, 2.5f), m_brush);
    m_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(knobX, cy), 8.0f, 8.0f), m_brush);

    std::wstring pct;
    if (ctrl.id == kCtrlDockScale) {
        pct = DockScaleText(m_draft.dockHoverScalePct);
    } else if (ctrl.id == kCtrlNormalOpacity) {
        const int displayPct = 100 - ((static_cast<int>(m_draft.normalStyle.a) * 100 + 127) / 255);
        pct = std::to_wstring(displayPct) + L"%";
    } else if (ctrl.id == kCtrlMaxOpacity) {
        const int displayPct = 100 - ((static_cast<int>(m_draft.maximizedOpacity) * 100 + 127) / 255);
        pct = std::to_wstring(displayPct) + L"%";
    } else if (ctrl.id == kCtrlNormalBlur) {
        pct = std::to_wstring(m_draft.normalStyle.blur) + L"%";
    } else if (ctrl.id == kCtrlMaxBlur) {
        pct = std::to_wstring(m_draft.maximizedBlur) + L"%";
    } else if (ctrl.id == kCtrlShakeBallSize) {
        pct = std::to_wstring(m_draft.shakeBallSizePx) + L" px";
    } else if (ctrl.id == kCtrlShakeTriggerMs) {
        pct = std::to_wstring(m_draft.shakeTriggerMs) + L" ms";
    } else if (ctrl.id == kCtrlShakeHoldMs) {
        if (m_draft.shakeHoldMs >= 1000) {
            wchar_t buf[32]{};
            _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%.1fs", static_cast<double>(m_draft.shakeHoldMs) / 1000.0);
            pct = buf;
        } else {
            pct = std::to_wstring(m_draft.shakeHoldMs) + L" ms";
        }
    } else {
        pct = PercentText(value);
    }
    m_brush->SetColor(enabled ? kColText : kColDisabled);
    if (m_fmtBody) {
        m_fmtBody->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        m_rt->DrawText(pct.c_str(), static_cast<UINT32>(pct.size()), m_fmtBody,
                       D2D1::RectF(trackR + 8.0f, ctrl.rect.top, ctrl.rect.right, ctrl.rect.bottom), m_brush);
        m_fmtBody->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    if (focused) {
        m_brush->SetColor(kColAccent);
        m_rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(trackL - 10.0f, cy - 13.0f, trackR + 10.0f, cy + 13.0f), 8.0f, 8.0f), m_brush, 1.3f);
    }
}

void SettingsWindow::DrawColorRow(const ControlRect& ctrl, const wchar_t* label, uint8_t r, uint8_t g, uint8_t b, bool noColor, bool enabled, bool focused) {
    const float labelW = 160.0f;
    m_brush->SetColor((enabled || noColor) ? kColText : kColDisabled);
    if (m_fmtBody) {
        m_rt->DrawText(label, static_cast<UINT32>(wcslen(label)), m_fmtBody,
                       D2D1::RectF(ctrl.rect.left, ctrl.rect.top, ctrl.rect.left + labelW, ctrl.rect.bottom), m_brush);
    }

    const D2D1_RECT_F btn = D2D1::RectF(ctrl.rect.left + labelW, ctrl.rect.top + 3.0f, ctrl.rect.left + labelW + 178.0f, ctrl.rect.bottom - 3.0f);
    const bool hover = enabled && (m_hoverId == ctrl.id);
    m_brush->SetColor(hover ? kColCardHot : kColCard);
    m_rt->FillRoundedRectangle(D2D1::RoundedRect(btn, 8.0f, 8.0f), m_brush);
    m_brush->SetColor(focused ? kColAccent : kColBorder);
    m_rt->DrawRoundedRectangle(D2D1::RoundedRect(btn, 8.0f, 8.0f), m_brush, focused ? 1.8f : 1.0f);

    // Color swatch
    const D2D1_RECT_F sw = D2D1::RectF(btn.left + 10.0f, btn.top + 7.0f, btn.left + 32.0f, btn.bottom - 7.0f);
    if (noColor) {
        m_brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f));
    } else {
        m_brush->SetColor(D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, enabled ? 1.0f : 0.35f));
    }
    m_rt->FillRoundedRectangle(D2D1::RoundedRect(sw, 4.0f, 4.0f), m_brush);
    m_brush->SetColor(kColBorder);
    m_rt->DrawRoundedRectangle(D2D1::RoundedRect(sw, 4.0f, 4.0f), m_brush, 1.0f);

    const std::wstring text = noColor ? L"Glass (No color)" : (HexColorText(r, g, b) + L"  •  Pick");
    m_brush->SetColor(enabled ? kColText : kColDisabled);
    if (m_fmtBody) {
        m_rt->DrawText(text.c_str(), static_cast<UINT32>(text.size()), m_fmtBody,
                       D2D1::RectF(sw.right + 10.0f, btn.top, btn.right - 8.0f, btn.bottom), m_brush);
    }
}

void SettingsWindow::DrawDropdownRow(const ControlRect& ctrl, const wchar_t* label, const std::wstring& valueText, bool enabled, bool focused) {
    const float labelW = 160.0f;
    m_brush->SetColor(enabled ? kColText : kColDisabled);
    if (m_fmtBody) {
        m_rt->DrawText(label, static_cast<UINT32>(wcslen(label)), m_fmtBody,
                       D2D1::RectF(ctrl.rect.left, ctrl.rect.top, ctrl.rect.left + labelW, ctrl.rect.bottom), m_brush);
    }

    const D2D1_RECT_F box = D2D1::RectF(ctrl.rect.left + labelW, ctrl.rect.top + 3.0f, ctrl.rect.right, ctrl.rect.bottom - 3.0f);
    const bool hover = enabled && (m_hoverId == ctrl.id);
    m_brush->SetColor(hover ? kColCardHot : kColCard);
    m_rt->FillRoundedRectangle(D2D1::RoundedRect(box, 8.0f, 8.0f), m_brush);
    m_brush->SetColor(focused ? kColAccent : kColBorder);
    m_rt->DrawRoundedRectangle(D2D1::RoundedRect(box, 8.0f, 8.0f), m_brush, focused ? 1.8f : 1.0f);

    m_brush->SetColor(enabled ? kColText : kColDisabled);
    if (m_fmtBody) {
        m_rt->DrawText(valueText.c_str(), static_cast<UINT32>(valueText.size()), m_fmtBody,
                       D2D1::RectF(box.left + 12.0f, box.top, box.right - 30.0f, box.bottom), m_brush);
    }

    // Chevron down
    const float cx = box.right - 16.0f;
    const float cy = (box.top + box.bottom) * 0.5f;
    m_brush->SetColor(enabled ? kColMuted : kColDisabled);
    m_rt->DrawLine(D2D1::Point2F(cx - 4.5f, cy - 2.0f), D2D1::Point2F(cx, cy + 2.5f), m_brush, 1.5f);
    m_rt->DrawLine(D2D1::Point2F(cx, cy + 2.5f), D2D1::Point2F(cx + 4.5f, cy - 2.0f), m_brush, 1.5f);
}

void SettingsWindow::DrawToggleRow(const ControlRect& ctrl, const wchar_t* label, const wchar_t* subtitle, bool on, bool enabled, bool focused) {
    const bool hover = enabled && (m_hoverId == ctrl.id);
    m_brush->SetColor(hover ? kColCardHot : kColCard);
    m_rt->FillRoundedRectangle(D2D1::RoundedRect(ctrl.rect, 10.0f, 10.0f), m_brush);
    m_brush->SetColor(focused ? kColAccent : kColBorder);
    m_rt->DrawRoundedRectangle(D2D1::RoundedRect(ctrl.rect, 10.0f, 10.0f), m_brush, focused ? 1.8f : 1.0f);

    // Checkbox / toggle pill
    const float pillW = 42.0f;
    const float pillH = 22.0f;
    const float pillR = ctrl.rect.right - 16.0f;
    const float pillL = pillR - pillW;
    const float pillT = (ctrl.rect.top + ctrl.rect.bottom - pillH) * 0.5f;

    m_brush->SetColor(on ? kColAccent : kColBorder);
    m_rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pillL, pillT, pillR, pillT + pillH), 11.0f, 11.0f), m_brush);

    const float knobX = on ? (pillR - 11.0f) : (pillL + 11.0f);
    m_brush->SetColor(on ? kColAccentInk : kColText);
    m_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(knobX, pillT + 11.0f), 7.5f, 7.5f), m_brush);

    // Label + subtitle
    const float textR = pillL - 14.0f;
    m_brush->SetColor(enabled ? kColText : kColDisabled);
    if (m_fmtBodyBold) {
        m_rt->DrawText(label, static_cast<UINT32>(wcslen(label)), m_fmtBodyBold,
                       D2D1::RectF(ctrl.rect.left + 16.0f, ctrl.rect.top + 6.0f, textR, ctrl.rect.top + 28.0f), m_brush);
    }
    m_brush->SetColor(kColMuted);
    if (m_fmtSmall) {
        m_rt->DrawText(subtitle, static_cast<UINT32>(wcslen(subtitle)), m_fmtSmall,
                       D2D1::RectF(ctrl.rect.left + 16.0f, ctrl.rect.top + 27.0f, textR, ctrl.rect.bottom - 6.0f), m_brush);
    }
}

void SettingsWindow::DrawButton(const ControlRect& ctrl, const wchar_t* label, bool accent, bool enabled, bool focused) {
    const bool hover = enabled && (m_hoverId == ctrl.id);
    if (accent) {
        if (m_bmpBrushOk) {
            m_rt->DrawBitmap(m_bmpBrushOk, D2D1::RectF(ctrl.rect.left - 4.0f, ctrl.rect.top - 4.0f, ctrl.rect.right + 4.0f, ctrl.rect.bottom + 4.0f),
                             hover ? 0.92f : 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        } else {
            m_brush->SetColor(kColAccent);
            m_rt->FillRoundedRectangle(D2D1::RoundedRect(ctrl.rect, 9.0f, 9.0f), m_brush);
        }
        m_brush->SetColor(kColAccentInk);
    } else {
        m_brush->SetColor(hover ? kColCardHot : kColCard);
        m_rt->FillRoundedRectangle(D2D1::RoundedRect(ctrl.rect, 8.0f, 8.0f), m_brush);
        m_brush->SetColor(focused ? kColAccent : kColBorder);
        m_rt->DrawRoundedRectangle(D2D1::RoundedRect(ctrl.rect, 8.0f, 8.0f), m_brush, focused ? 1.8f : 1.0f);
        m_brush->SetColor(enabled ? kColText : kColDisabled);
    }

    if (m_fmtButton) {
        m_rt->DrawText(label, static_cast<UINT32>(wcslen(label)), m_fmtButton, ctrl.rect, m_brush);
    }

    if (accent && focused) {
        m_brush->SetColor(kColText);
        m_rt->DrawRoundedRectangle(D2D1::RoundedRect(ctrl.rect, 10.0f, 10.0f), m_brush, 1.4f);
    }
}

void SettingsWindow::DrawFooter(float width, float height) {
    const float footerTop = height - kFooterHeightDip;
    m_brush->SetColor(kColBg);
    m_rt->FillRectangle(D2D1::RectF(kSidebarWidthDip + 1.0f, footerTop, width, height), m_brush);

    m_brush->SetColor(kColBorder);
    m_rt->DrawLine(D2D1::Point2F(kSidebarWidthDip + 1.0f, footerTop), D2D1::Point2F(width, footerTop), m_brush, 1.0f);

    for (const auto& c : m_controls) {
        if (c.id == kCtrlOk) {
            DrawButton(c, L"OK", true, true, m_showFocusRect && m_focusId == c.id);
        } else if (c.id == kCtrlCancel) {
            DrawButton(c, L"Cancel", false, true, m_showFocusRect && m_focusId == c.id);
        }
    }
}

void SettingsWindow::DrawDropdownOverlay() {
    const float itemH = 32.0f;
    const float popupH = itemH * static_cast<float>(m_dropdown.items.size()) + 8.0f;
    const D2D1_RECT_F a = m_dropdown.anchor;
    const float maxH = m_rt->GetSize().height - kFooterHeightDip - 6.0f;
    float top = a.bottom + 2.0f;
    if (top + popupH > maxH) {
        top = std::max(kHeaderHeightDip, a.top - popupH - 2.0f);
    }
    const D2D1_RECT_F popup = D2D1::RectF(a.left, top, a.right, top + popupH);

    m_brush->SetColor(kColCard);
    m_rt->FillRoundedRectangle(D2D1::RoundedRect(popup, 8.0f, 8.0f), m_brush);
    m_brush->SetColor(kColAccent);
    m_rt->DrawRoundedRectangle(D2D1::RoundedRect(popup, 8.0f, 8.0f), m_brush, 1.0f);

    for (size_t i = 0; i < m_dropdown.items.size(); ++i) {
        const D2D1_RECT_F row = D2D1::RectF(popup.left + 4.0f, popup.top + 4.0f + i * itemH, popup.right - 4.0f, popup.top + 4.0f + (i + 1) * itemH);
        const bool isHot = static_cast<int>(i) == m_dropdown.hoverIndex;
        const bool isSel = static_cast<int>(i) == m_dropdown.selectedIndex;
        if (isHot || isSel) {
            m_brush->SetColor(isHot ? kColCardHot : D2D1::ColorF(0x7B / 255.0f, 0x91 / 255.0f, 0xFF / 255.0f, 0.22f));
            m_rt->FillRoundedRectangle(D2D1::RoundedRect(row, 6.0f, 6.0f), m_brush);
        }
        m_brush->SetColor(isSel ? kColAccent : kColText);
        if (m_fmtBody) {
            m_rt->DrawText(m_dropdown.items[i].c_str(), static_cast<UINT32>(m_dropdown.items[i].size()), m_fmtBody,
                           D2D1::RectF(row.left + 10.0f, row.top, row.right - 8.0f, row.bottom), m_brush);
        }
    }
}

const SettingsWindow::ControlRect* SettingsWindow::HitTest(float dipX, float dipY) const {
    RECT rc{};
    GetClientRect(m_hwnd, &rc);
    const float h = PxToDip(rc.bottom - rc.top);
    const float contentTop = kHeaderHeightDip;
    const float contentBottom = h - kFooterHeightDip;

    for (const auto& c : m_controls) {
        if (!c.scrollable) {
            if (dipX >= c.rect.left && dipX <= c.rect.right && dipY >= c.rect.top && dipY <= c.rect.bottom) {
                return &c;
            }
        } else if (dipY >= contentTop && dipY <= contentBottom) {
            const float localY = dipY - contentTop + m_scrollY;
            if (dipX >= c.rect.left && dipX <= c.rect.right && localY >= c.rect.top && localY <= c.rect.bottom) {
                return &c;
            }
        }
    }
    return nullptr;
}

void SettingsWindow::OpenDropdown(const ControlRect& ctrl) {
    RECT rc{};
    GetClientRect(m_hwnd, &rc);
    const float labelW = 160.0f;
    const float screenTop = kHeaderHeightDip + ctrl.rect.top - m_scrollY + 3.0f;
    const float screenBot = kHeaderHeightDip + ctrl.rect.bottom - m_scrollY - 3.0f;

    m_dropdown = {};
    m_dropdown.open = true;
    m_dropdown.target = ctrl.id;
    m_dropdown.anchor = D2D1::RectF(ctrl.rect.left + labelW, screenTop, ctrl.rect.right, screenBot);

    if (ctrl.id == kCtrlMaxMode) {
        m_dropdown.items = { L"Use Same", L"Normal", L"Clear", L"Acrylic", L"Solid Color" };
        m_dropdown.selectedIndex = static_cast<int>(m_draft.maximizedMode);
    }
    m_dropdown.hoverIndex = m_dropdown.selectedIndex;
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void SettingsWindow::SelectDropdownItem(int index) {
    if (!m_dropdown.open || index < 0 || index >= static_cast<int>(m_dropdown.items.size())) {
        m_dropdown.open = false;
        return;
    }

    switch (m_dropdown.target) {
    case kCtrlMaxMode:
        m_draft.maximizedMode = static_cast<MaximizedMode>(index);
        break;
    default:
        break;
    }

    m_dropdown.open = false;
    RebuildLayout();
    EmitPreview();
    SaveImmediately();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void SettingsWindow::UpdateSliderFromX(ControlId id, float dipX) {
    const ControlRect* ctrl = nullptr;
    for (const auto& c : m_controls) {
        if (c.id == id) { ctrl = &c; break; }
    }
    if (!ctrl || !ctrl->enabled) return;

    const float trackL = ctrl->rect.left + 160.0f;
    const float trackR = ctrl->rect.right - 48.0f - 12.0f;
    const float frac = std::clamp((dipX - trackL) / std::max(1.0f, trackR - trackL), 0.0f, 1.0f);

    if (id == kCtrlNormalOpacity) {
        const int sliderPct = std::clamp(static_cast<int>(std::round(frac * 100.0f)), 0, 100);
        const uint8_t alpha = static_cast<uint8_t>(((100 - sliderPct) * 255 + 50) / 100);
        if (m_draft.normalStyle.a == alpha) return;
        m_draft.normalStyle.a = alpha;
    } else if (id == kCtrlNormalBlur) {
        const uint8_t pct = static_cast<uint8_t>(std::round(frac * 100.0f));
        if (m_draft.normalStyle.blur == pct) return;
        m_draft.normalStyle.blur = pct;
    } else if (id == kCtrlMaxOpacity) {
        const int sliderPct = std::clamp(static_cast<int>(std::round(frac * 100.0f)), 0, 100);
        const uint8_t alpha = static_cast<uint8_t>(((100 - sliderPct) * 255 + 50) / 100);
        if (m_draft.maximizedOpacity == alpha) return;
        m_draft.maximizedOpacity = alpha;
    } else if (id == kCtrlMaxBlur) {
        const uint8_t pct = static_cast<uint8_t>(std::round(frac * 100.0f));
        if (m_draft.maximizedBlur == pct) return;
        m_draft.maximizedBlur = pct;
    } else if (id == kCtrlDockScale) {
        const uint32_t pct = static_cast<uint32_t>(std::round(105.0f + frac * (160.0f - 105.0f)));
        if (m_draft.dockHoverScalePct == pct) return;
        m_draft.dockHoverScalePct = pct;
    } else if (id == kCtrlShakeBallSize) {
        const uint32_t px = static_cast<uint32_t>(std::clamp<int>(static_cast<int>(std::round(48.0f + frac * (200.0f - 48.0f))), 48, 200));
        if (m_draft.shakeBallSizePx == px) return;
        m_draft.shakeBallSizePx = px;
    } else if (id == kCtrlShakeTriggerMs) {
        const uint32_t ms = static_cast<uint32_t>(std::clamp<int>(static_cast<int>(std::round(150.0f + frac * (1000.0f - 150.0f))), 150, 1000));
        if (m_draft.shakeTriggerMs == ms) return;
        m_draft.shakeTriggerMs = ms;
    } else if (id == kCtrlShakeHoldMs) {
        const uint32_t ms = static_cast<uint32_t>(std::clamp<int>(static_cast<int>(std::round(200.0f + frac * (3000.0f - 200.0f))), 200, 3000));
        if (m_draft.shakeHoldMs == ms) return;
        m_draft.shakeHoldMs = ms;
    }

    RebuildLayout();
    EmitPreview();
    ScheduleDebouncedSave();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void SettingsWindow::ActivateControl(ControlId id) {
    const ControlRect* target = nullptr;
    for (const auto& c : m_controls) {
        if (c.id == id) { target = &c; break; }
    }
    if (!target || !target->enabled) return;

    switch (id) {
    case kCtrlNavAppearance: m_page = SettingsPage::Appearance; m_scrollY = 0.0f; m_dropdown.open = false; break;
    case kCtrlNavBehavior:   m_page = SettingsPage::Behavior;   m_scrollY = 0.0f; m_dropdown.open = false; break;
    case kCtrlNavExtras:     m_page = SettingsPage::Extras;     m_scrollY = 0.0f; m_dropdown.open = false; break;
    case kCtrlNavAbout:      m_page = SettingsPage::About;      m_scrollY = 0.0f; m_dropdown.open = false; break;

    case kCtrlCardNormal:  m_draft.normalStyle.mode = TaskbarMode::Normal;  EmitPreview(); SaveImmediately(); break;
    case kCtrlCardClear:   m_draft.normalStyle.mode = TaskbarMode::Clear;   EmitPreview(); SaveImmediately(); break;
    case kCtrlCardAcrylic: m_draft.normalStyle.mode = TaskbarMode::Acrylic; EmitPreview(); SaveImmediately(); break;
    case kCtrlCardSolid:   m_draft.normalStyle.mode = TaskbarMode::Solid;   EmitPreview(); SaveImmediately(); break;

    case kCtrlMaxCardUseSame: m_draft.maximizedMode = MaximizedMode::UseSame; EmitPreview(); SaveImmediately(); break;
    case kCtrlMaxCardNormal:  m_draft.maximizedMode = MaximizedMode::Normal;  EmitPreview(); SaveImmediately(); break;
    case kCtrlMaxCardClear:   m_draft.maximizedMode = MaximizedMode::Clear;   EmitPreview(); SaveImmediately(); break;
    case kCtrlMaxCardAcrylic: m_draft.maximizedMode = MaximizedMode::Acrylic; EmitPreview(); SaveImmediately(); break;
    case kCtrlMaxCardSolid:   m_draft.maximizedMode = MaximizedMode::Solid;   EmitPreview(); SaveImmediately(); break;

    case kCtrlNormalColor:
        if (TrayIcon::PickColor(m_hwnd, m_draft.normalStyle.r, m_draft.normalStyle.g, m_draft.normalStyle.b)) {
            m_draft.normalStyle.noColor = 0;
            EmitPreview();
            SaveImmediately();
        }
        break;
    case kCtrlNormalNoColor:
        m_draft.normalStyle.noColor = m_draft.normalStyle.noColor ? 0 : 1;
        EmitPreview();
        SaveImmediately();
        break;
    case kCtrlMaxColor:
        if (TrayIcon::PickColor(m_hwnd, m_draft.maximizedColorR, m_draft.maximizedColorG, m_draft.maximizedColorB)) {
            m_draft.maximizedNoColor = false;
            EmitPreview();
            SaveImmediately();
        }
        break;
    case kCtrlMaxNoColor:
        m_draft.maximizedNoColor = !m_draft.maximizedNoColor;
        EmitPreview();
        SaveImmediately();
        break;

    case kCtrlMaxMode:
        OpenDropdown(*target);
        return;

    case kCtrlStartWithWindows: m_draft.startWithWindows = !m_draft.startWithWindows; SaveImmediately(); break;
    case kCtrlEnableLogging:    m_draft.enableLogging = !m_draft.enableLogging; EmitPreview(); SaveImmediately(); break;
    case kCtrlCheckForUpdates:  m_draft.checkForUpdates = !m_draft.checkForUpdates; SaveImmediately(); break;
    case kCtrlVolumeControl:    m_draft.volumeControlEnabled = !m_draft.volumeControlEnabled; EmitPreview(); SaveImmediately(); break;
    case kCtrlDockAnimation:    m_draft.dockAnimationEnabled = !m_draft.dockAnimationEnabled; EmitPreview(); SaveImmediately(); break;
    case kCtrlShakeToFindCursor: m_draft.shakeToFindCursor = !m_draft.shakeToFindCursor; EmitPreview(); SaveImmediately(); break;
    case kCtrlShakeBallColor: {
        uint8_t r = static_cast<uint8_t>((m_draft.shakeBallColor >> 16) & 0xFFu);
        uint8_t g = static_cast<uint8_t>((m_draft.shakeBallColor >> 8) & 0xFFu);
        uint8_t b = static_cast<uint8_t>(m_draft.shakeBallColor & 0xFFu);
        if (TrayIcon::PickColor(m_hwnd, r, g, b)) {
            m_draft.shakeBallColor = (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
            EmitPreview();
            SaveImmediately();
        }
        break;
    }

    case kCtrlResetCrashGuard:
        if (MessageBoxW(
                m_hwnd,
                L"Reset the crash-loop guard and re-enable automatic taskbar styling?\n\n"
                L"This takes effect immediately and will not be undone if you press Cancel.",
                L"FixTB - Reset Crash Guard",
                MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2) == IDYES) {
            if (m_callbacks.onResetCrashGuard) {
                m_callbacks.onResetCrashGuard();
            }
            SyncCrashGuardReset();
        }
        return;

    case kCtrlOpenDataFolder: {
        const std::wstring dir = GetSettingsDirectory();
        if (!dir.empty()) {
            ShellExecuteW(m_hwnd, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        return;
    }
    case kCtrlOpenRepo:
        ShellExecuteW(m_hwnd, L"open", L"https://github.com/Zykrave/FixTB", nullptr, nullptr, SW_SHOWNORMAL);
        return;

    case kCtrlOk:
        DoCommitAndClose();
        return;
    case kCtrlCancel:
        DoCancelAndClose();
        return;

    default:
        return;
    }

    RebuildLayout();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void SettingsWindow::MoveFocus(int delta) {
    std::vector<ControlId> order;
    for (const auto& c : m_controls) {
        if (c.enabled) {
            order.push_back(c.id);
        }
    }
    if (order.empty()) return;

    int idx = 0;
    for (size_t i = 0; i < order.size(); ++i) {
        if (order[i] == m_focusId) {
            idx = static_cast<int>(i);
            break;
        }
    }
    const int next = (idx + delta + static_cast<int>(order.size())) % static_cast<int>(order.size());
    m_focusId = order[next];
    m_showFocusRect = true;
    EnsureFocusVisible();
    NotifyAccessibilityFocus();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void SettingsWindow::NotifyAccessibilityFocus() {
    if (m_hwnd) {
        NotifyWinEvent(EVENT_OBJECT_FOCUS, m_hwnd, OBJID_CLIENT, CHILDID_SELF);
    }
}

LRESULT SettingsWindow::HandleGetObject(WPARAM /*wParam*/, LPARAM lParam) {
    if (static_cast<DWORD>(lParam) != OBJID_CLIENT) {
        return DefWindowProcW(m_hwnd, WM_GETOBJECT, 0, lParam);
    }

    std::wstring name = L"FixTB Settings";
    std::wstring value;
    LONG role = ROLE_SYSTEM_WINDOW;
    LONG state = STATE_SYSTEM_FOCUSABLE;

    for (const auto& c : m_controls) {
        if (c.id == m_focusId) {
            name = c.accessibleName;
            value = c.accessibleValue;
            role = c.role;
            state = STATE_SYSTEM_FOCUSABLE | STATE_SYSTEM_FOCUSED;
            if (!c.enabled) state |= STATE_SYSTEM_UNAVAILABLE;
            if (value == L"On" || value == L"Selected") state |= STATE_SYSTEM_CHECKED;
            break;
        }
    }

    auto* acc = new SimpleControlAccessible(m_hwnd, std::move(name), std::move(value), role, state);
    const LRESULT lr = LresultFromObject(IID_IAccessible, 0, acc);
    acc->Release();
    return lr;
}

void SettingsWindow::EmitPreview() {
    if (m_callbacks.onPreview) {
        m_callbacks.onPreview(m_draft);
    }
}

void SettingsWindow::SaveImmediately() {
    if (m_hwnd) {
        KillTimer(m_hwnd, kSliderSaveTimerId);
    }
    m_savePending = false;
    m_snapshot = m_draft;
    if (m_callbacks.onSave) {
        m_callbacks.onSave(m_draft);
    }
}

void SettingsWindow::ScheduleDebouncedSave() {
    m_savePending = true;
    if (m_hwnd) {
        SetTimer(m_hwnd, kSliderSaveTimerId, kSliderSaveDebounceMs, nullptr);
    }
}

void SettingsWindow::FlushPendingSave() {
    if (!m_savePending) {
        return;
    }
    SaveImmediately();
}

void SettingsWindow::DoCommitAndClose() {
    FlushPendingSave();
    const AppSettings committed = m_draft;
    auto cb = m_callbacks.onCommit;
    CloseWithoutSaving();
    if (cb) {
        cb(committed);
    }
}

void SettingsWindow::DoCancelAndClose() {
    const AppSettings snapshot = m_snapshot;
    auto cb = m_callbacks.onRevert;
    CloseWithoutSaving();
    if (cb) {
        cb(snapshot);
    }
}

std::wstring SettingsWindow::GetWindowsBuildLabel() {
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    OSVERSIONINFOW osvi{};
    osvi.dwOSVersionInfoSize = sizeof(osvi);
    if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll")) {
        if (auto fn = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"))) {
            if (fn(&osvi) == 0) {
                wchar_t buf[64]{};
                _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"Windows 11 Build %lu", osvi.dwBuildNumber);
                return buf;
            }
        }
    }
    return L"Windows 11";
}

LRESULT CALLBACK SettingsWindow::WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SettingsWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<SettingsWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<SettingsWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self && !self->m_closing) {
        return self->HandleMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT SettingsWindow::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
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

    case WM_SIZE:
        if (m_rt) {
            m_rt->Resize(D2D1::SizeU(LOWORD(lParam), HIWORD(lParam)));
        }
        RebuildLayout();
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;

    case WM_GETMINMAXINFO: {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
        mmi->ptMinTrackSize.x = static_cast<LONG>(DipToPx(kMinWidthDip));
        mmi->ptMinTrackSize.y = static_cast<LONG>(DipToPx(kMinHeightDip));
        return 0;
    }

    case WM_DPICHANGED: {
        UpdateDpi(HIWORD(wParam));
        const auto* suggested = reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                     suggested->right - suggested->left, suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        RebuildLayout();
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_TIMER:
        if (wParam == kSliderSaveTimerId) {
            FlushPendingSave();
        }
        return 0;

    case WM_MOUSEWHEEL: {
        const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        if (m_dropdown.open) {
            m_dropdown.open = false;
        }
        m_scrollY -= static_cast<float>(delta) * 0.35f;
        ClampScroll();
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_MOUSEMOVE: {
        const float dipX = PxToDip(GET_X_LPARAM(lParam));
        const float dipY = PxToDip(GET_Y_LPARAM(lParam));

        if (m_draggingSlider != static_cast<ControlId>(0)) {
            UpdateSliderFromX(m_draggingSlider, dipX);
            return 0;
        }

        if (m_dropdown.open) {
            const float itemH = 32.0f;
            const float popupH = itemH * static_cast<float>(m_dropdown.items.size()) + 8.0f;
            const float maxH = PxToDip(0) + (m_rt ? m_rt->GetSize().height : kDefaultHeightDip) - kFooterHeightDip - 6.0f;
            float top = m_dropdown.anchor.bottom + 2.0f;
            if (top + popupH > maxH) top = std::max(kHeaderHeightDip, m_dropdown.anchor.top - popupH - 2.0f);
            if (dipX >= m_dropdown.anchor.left && dipX <= m_dropdown.anchor.right && dipY >= top + 4.0f && dipY <= top + popupH - 4.0f) {
                const int idx = static_cast<int>((dipY - (top + 4.0f)) / itemH);
                if (idx != m_dropdown.hoverIndex) {
                    m_dropdown.hoverIndex = idx;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;
        }

        const auto* hit = HitTest(dipX, dipY);
        const ControlId newHover = (hit && hit->enabled) ? hit->id : static_cast<ControlId>(0);
        if (newHover != m_hoverId) {
            m_hoverId = newHover;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }

    case WM_LBUTTONDOWN: {
        const float dipX = PxToDip(GET_X_LPARAM(lParam));
        const float dipY = PxToDip(GET_Y_LPARAM(lParam));
        m_showFocusRect = false;

        if (m_dropdown.open) {
            const float itemH = 32.0f;
            const float popupH = itemH * static_cast<float>(m_dropdown.items.size()) + 8.0f;
            const float maxH = (m_rt ? m_rt->GetSize().height : kDefaultHeightDip) - kFooterHeightDip - 6.0f;
            float top = m_dropdown.anchor.bottom + 2.0f;
            if (top + popupH > maxH) top = std::max(kHeaderHeightDip, m_dropdown.anchor.top - popupH - 2.0f);
            if (dipX >= m_dropdown.anchor.left && dipX <= m_dropdown.anchor.right && dipY >= top + 4.0f && dipY <= top + popupH - 4.0f) {
                const int idx = static_cast<int>((dipY - (top + 4.0f)) / itemH);
                SelectDropdownItem(idx);
            } else {
                m_dropdown.open = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }

        if (const auto* hit = HitTest(dipX, dipY); hit && hit->enabled) {
            m_focusId = hit->id;
            if (hit->kind == ControlKind::Slider) {
                m_draggingSlider = hit->id;
                SetCapture(hwnd);
                UpdateSliderFromX(hit->id, dipX);
            } else {
                ActivateControl(hit->id);
            }
        }
        return 0;
    }

    case WM_LBUTTONUP:
        if (m_draggingSlider != static_cast<ControlId>(0)) {
            m_draggingSlider = static_cast<ControlId>(0);
            ReleaseCapture();
        }
        return 0;

    case WM_KEYDOWN:
        if (m_dropdown.open) {
            if (wParam == VK_ESCAPE) {
                m_dropdown.open = false;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wParam == VK_UP) {
                m_dropdown.hoverIndex = std::max(0, m_dropdown.hoverIndex - 1);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wParam == VK_DOWN) {
                m_dropdown.hoverIndex = std::min(static_cast<int>(m_dropdown.items.size()) - 1, m_dropdown.hoverIndex + 1);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wParam == VK_RETURN || wParam == VK_SPACE) {
                SelectDropdownItem(m_dropdown.hoverIndex);
                return 0;
            }
        }

        if (wParam == VK_ESCAPE) {
            DoCancelAndClose();
            return 0;
        }
        if (wParam == VK_TAB) {
            const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            MoveFocus(shift ? -1 : 1);
            return 0;
        }
        if (wParam == VK_LEFT || wParam == VK_RIGHT) {
            if (m_focusId == kCtrlNormalOpacity) {
                const int curPct = 100 - ((static_cast<int>(m_draft.normalStyle.a) * 100 + 127) / 255);
                const int nextPct = std::clamp(curPct + ((wParam == VK_RIGHT) ? 5 : -5), 0, 100);
                m_draft.normalStyle.a = static_cast<uint8_t>(((100 - nextPct) * 255 + 50) / 100);
                RebuildLayout();
                EmitPreview();
                ScheduleDebouncedSave();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (m_focusId == kCtrlNormalBlur) {
                const int step = (wParam == VK_RIGHT) ? 5 : -5;
                m_draft.normalStyle.blur = static_cast<uint8_t>(std::clamp(static_cast<int>(m_draft.normalStyle.blur) + step, 0, 100));
                RebuildLayout();
                EmitPreview();
                ScheduleDebouncedSave();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (m_focusId == kCtrlMaxOpacity) {
                const int curPct = 100 - ((static_cast<int>(m_draft.maximizedOpacity) * 100 + 127) / 255);
                const int nextPct = std::clamp(curPct + ((wParam == VK_RIGHT) ? 5 : -5), 0, 100);
                m_draft.maximizedOpacity = static_cast<uint8_t>(((100 - nextPct) * 255 + 50) / 100);
                RebuildLayout();
                EmitPreview();
                ScheduleDebouncedSave();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (m_focusId == kCtrlMaxBlur) {
                const int step = (wParam == VK_RIGHT) ? 5 : -5;
                m_draft.maximizedBlur = static_cast<uint8_t>(std::clamp(static_cast<int>(m_draft.maximizedBlur) + step, 0, 100));
                RebuildLayout();
                EmitPreview();
                ScheduleDebouncedSave();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (m_focusId == kCtrlDockScale) {
                const int step = (wParam == VK_RIGHT) ? 5 : -5;
                m_draft.dockHoverScalePct = static_cast<uint32_t>(std::clamp(static_cast<int>(m_draft.dockHoverScalePct) + step, 105, 160));
                RebuildLayout();
                EmitPreview();
                ScheduleDebouncedSave();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (m_focusId == kCtrlShakeBallSize) {
                const int step = (wParam == VK_RIGHT) ? 8 : -8;
                m_draft.shakeBallSizePx = static_cast<uint32_t>(std::clamp(static_cast<int>(m_draft.shakeBallSizePx) + step, 48, 200));
                RebuildLayout();
                EmitPreview();
                ScheduleDebouncedSave();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (m_focusId == kCtrlShakeTriggerMs) {
                const int step = (wParam == VK_RIGHT) ? 50 : -50;
                m_draft.shakeTriggerMs = static_cast<uint32_t>(std::clamp(static_cast<int>(m_draft.shakeTriggerMs) + step, 150, 1000));
                RebuildLayout();
                EmitPreview();
                ScheduleDebouncedSave();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (m_focusId == kCtrlShakeHoldMs) {
                const int step = (wParam == VK_RIGHT) ? 100 : -100;
                m_draft.shakeHoldMs = static_cast<uint32_t>(std::clamp(static_cast<int>(m_draft.shakeHoldMs) + step, 200, 3000));
                RebuildLayout();
                EmitPreview();
                ScheduleDebouncedSave();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }
        if (wParam == VK_SPACE) {
            m_showFocusRect = true;
            ActivateControl(m_focusId);
            return 0;
        }
        if (wParam == VK_RETURN) {
            if (m_focusId == kCtrlCancel) {
                DoCancelAndClose();
            } else if (m_focusId >= kCtrlCardNormal && m_focusId <= kCtrlOpenRepo) {
                ActivateControl(m_focusId);
            } else {
                DoCommitAndClose();
            }
            return 0;
        }
        return 0;

    case WM_GETOBJECT:
        return HandleGetObject(wParam, lParam);

    case WM_CLOSE:
        DoCancelAndClose();
        return 0;

    case WM_DESTROY:
        ReleaseGraphicsResources();
        return 0;

    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

} // namespace fixtb
