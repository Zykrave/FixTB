#include "blur_backdrop.hpp"

#include <dwmapi.h>
#include <wincodec.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>

namespace fixtb {
namespace {

constexpr wchar_t kBlurClassName[] = L"FixTB_BlurBackdrop";
constexpr DWORD kWdaExcludeFromCapture = 0x00000011u;
constexpr int kMaxBlurRadius = 16;
constexpr int kBlurPasses = 3;

void BoxBlurHorizontal(const uint32_t* src, uint32_t* dst, int w, int h, int radius) {
    const int winSize = radius * 2 + 1;
    for (int y = 0; y < h; ++y) {
        const uint32_t* rowSrc = src + static_cast<size_t>(y) * w;
        uint32_t* rowDst = dst + static_cast<size_t>(y) * w;

        int sumR = 0;
        int sumG = 0;
        int sumB = 0;

        for (int i = -radius; i <= radius; ++i) {
            const int sx = std::clamp(i, 0, w - 1);
            const uint32_t px = rowSrc[sx];
            sumB += static_cast<int>(px & 0xFFu);
            sumG += static_cast<int>((px >> 8) & 0xFFu);
            sumR += static_cast<int>((px >> 16) & 0xFFu);
        }

        for (int x = 0; x < w; ++x) {
            const uint32_t r = static_cast<uint32_t>(sumR / winSize);
            const uint32_t g = static_cast<uint32_t>(sumG / winSize);
            const uint32_t b = static_cast<uint32_t>(sumB / winSize);
            rowDst[x] = 0xFF000000u | (r << 16) | (g << 8) | b;

            const int outX = std::clamp(x - radius, 0, w - 1);
            const int inX  = std::clamp(x + radius + 1, 0, w - 1);
            const uint32_t pOut = rowSrc[outX];
            const uint32_t pIn  = rowSrc[inX];

            sumB += static_cast<int>(pIn & 0xFFu) - static_cast<int>(pOut & 0xFFu);
            sumG += static_cast<int>((pIn >> 8) & 0xFFu) - static_cast<int>((pOut >> 8) & 0xFFu);
            sumR += static_cast<int>((pIn >> 16) & 0xFFu) - static_cast<int>((pOut >> 16) & 0xFFu);
        }
    }
}

void BoxBlurVertical(const uint32_t* src, uint32_t* dst, int w, int h, int radius) {
    const int winSize = radius * 2 + 1;
    for (int x = 0; x < w; ++x) {
        int sumR = 0;
        int sumG = 0;
        int sumB = 0;

        for (int i = -radius; i <= radius; ++i) {
            const int sy = std::clamp(i, 0, h - 1);
            const uint32_t px = src[static_cast<size_t>(sy) * w + x];
            sumB += static_cast<int>(px & 0xFFu);
            sumG += static_cast<int>((px >> 8) & 0xFFu);
            sumR += static_cast<int>((px >> 16) & 0xFFu);
        }

        for (int y = 0; y < h; ++y) {
            const uint32_t r = static_cast<uint32_t>(sumR / winSize);
            const uint32_t g = static_cast<uint32_t>(sumG / winSize);
            const uint32_t b = static_cast<uint32_t>(sumB / winSize);
            dst[static_cast<size_t>(y) * w + x] = 0xFF000000u | (r << 16) | (g << 8) | b;

            const int outY = std::clamp(y - radius, 0, h - 1);
            const int inY  = std::clamp(y + radius + 1, 0, h - 1);
            const uint32_t pOut = src[static_cast<size_t>(outY) * w + x];
            const uint32_t pIn  = src[static_cast<size_t>(inY) * w + x];

            sumB += static_cast<int>(pIn & 0xFFu) - static_cast<int>(pOut & 0xFFu);
            sumG += static_cast<int>((pIn >> 8) & 0xFFu) - static_cast<int>((pOut >> 8) & 0xFFu);
            sumR += static_cast<int>((pIn >> 16) & 0xFFu) - static_cast<int>((pOut >> 16) & 0xFFu);
        }
    }
}

void Downscale2x(const uint32_t* src, int srcW, int srcH, uint32_t* dst, int dstW, int dstH) {
    for (int y = 0; y < dstH; ++y) {
        const int sy0 = std::min(y * 2, srcH - 1);
        const int sy1 = std::min(sy0 + 1, srcH - 1);
        const uint32_t* r0 = src + static_cast<size_t>(sy0) * srcW;
        const uint32_t* r1 = src + static_cast<size_t>(sy1) * srcW;
        uint32_t* out = dst + static_cast<size_t>(y) * dstW;
        for (int x = 0; x < dstW; ++x) {
            const int sx0 = std::min(x * 2, srcW - 1);
            const int sx1 = std::min(sx0 + 1, srcW - 1);
            const uint32_t p00 = r0[sx0];
            const uint32_t p10 = r0[sx1];
            const uint32_t p01 = r1[sx0];
            const uint32_t p11 = r1[sx1];

            const uint32_t b = ((p00 & 0xFFu) + (p10 & 0xFFu) + (p01 & 0xFFu) + (p11 & 0xFFu)) >> 2;
            const uint32_t g = (((p00 >> 8) & 0xFFu) + ((p10 >> 8) & 0xFFu) + ((p01 >> 8) & 0xFFu) + ((p11 >> 8) & 0xFFu)) >> 2;
            const uint32_t r = (((p00 >> 16) & 0xFFu) + ((p10 >> 16) & 0xFFu) + ((p01 >> 16) & 0xFFu) + ((p11 >> 16) & 0xFFu)) >> 2;
            out[x] = 0xFF000000u | (r << 16) | (g << 8) | b;
        }
    }
}

void UpscaleBilinear(const uint32_t* src, int srcW, int srcH, uint32_t* dst, int dstW, int dstH) {
    for (int y = 0; y < dstH; ++y) {
        const float fy = (dstH > 1) ? (static_cast<float>(y) * (srcH - 1) / static_cast<float>(dstH - 1)) : 0.0f;
        const int y0 = std::clamp(static_cast<int>(fy), 0, srcH - 1);
        const int y1 = std::min(y0 + 1, srcH - 1);
        const int wy = static_cast<int>((fy - static_cast<float>(y0)) * 256.0f);
        const int iwy = 256 - wy;

        const uint32_t* r0 = src + static_cast<size_t>(y0) * srcW;
        const uint32_t* r1 = src + static_cast<size_t>(y1) * srcW;
        uint32_t* out = dst + static_cast<size_t>(y) * dstW;

        for (int x = 0; x < dstW; ++x) {
            const float fx = (dstW > 1) ? (static_cast<float>(x) * (srcW - 1) / static_cast<float>(dstW - 1)) : 0.0f;
            const int x0 = std::clamp(static_cast<int>(fx), 0, srcW - 1);
            const int x1 = std::min(x0 + 1, srcW - 1);
            const int wx = static_cast<int>((fx - static_cast<float>(x0)) * 256.0f);
            const int iwx = 256 - wx;

            const uint32_t p00 = r0[x0];
            const uint32_t p10 = r0[x1];
            const uint32_t p01 = r1[x0];
            const uint32_t p11 = r1[x1];

            auto lerpChan = [&](int shift) -> uint32_t {
                const int c00 = static_cast<int>((p00 >> shift) & 0xFFu);
                const int c10 = static_cast<int>((p10 >> shift) & 0xFFu);
                const int c01 = static_cast<int>((p01 >> shift) & 0xFFu);
                const int c11 = static_cast<int>((p11 >> shift) & 0xFFu);
                const int top = c00 * iwx + c10 * wx;
                const int bot = c01 * iwx + c11 * wx;
                return static_cast<uint32_t>((top * iwy + bot * wy + 32768) >> 16);
            };

            const uint32_t b = lerpChan(0);
            const uint32_t g = lerpChan(8);
            const uint32_t r = lerpChan(16);
            out[x] = 0xFF000000u | (r << 16) | (g << 8) | b;
        }
    }
}

void ApplyTint(uint32_t* pixels, size_t count, const TaskbarStyle& style) {
    if (style.noColor != 0 || style.a == 0) {
        for (size_t i = 0; i < count; ++i) {
            pixels[i] |= 0xFF000000u;
        }
        return;
    }

    const int alpha = static_cast<int>(style.a);
    const int inv = 255 - alpha;
    const int tr = static_cast<int>(style.r) * alpha;
    const int tg = static_cast<int>(style.g) * alpha;
    const int tb = static_cast<int>(style.b) * alpha;

    for (size_t i = 0; i < count; ++i) {
        const uint32_t px = pixels[i];
        const int sb = static_cast<int>(px & 0xFFu);
        const int sg = static_cast<int>((px >> 8) & 0xFFu);
        const int sr = static_cast<int>((px >> 16) & 0xFFu);

        const uint32_t r = static_cast<uint32_t>((sr * inv + tr) / 255);
        const uint32_t g = static_cast<uint32_t>((sg * inv + tg) / 255);
        const uint32_t b = static_cast<uint32_t>((sb * inv + tb) / 255);
        pixels[i] = 0xFF000000u | (r << 16) | (g << 8) | b;
    }
}

} // namespace

TaskbarBlurBackdrop::~TaskbarBlurBackdrop() {
    DestroyAll();
}

void TaskbarBlurBackdrop::Initialize(HINSTANCE hInstance, HWND timerOwnerHwnd, BoundedLogger* logger) {
    m_hInstance = hInstance;
    m_timerOwnerHwnd = timerOwnerHwnd;
    m_logger = logger;
}

bool TaskbarBlurBackdrop::EnsureWindowClass() {
    if (m_classRegistered) {
        return true;
    }
    if (!m_hInstance) {
        m_hInstance = GetModuleHandleW(nullptr);
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = OverlayWndProc;
    wc.hInstance = m_hInstance;
    wc.lpszClassName = kBlurClassName;

    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }
    m_classRegistered = true;
    return true;
}

LRESULT CALLBACK TaskbarBlurBackdrop::OverlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCHITTEST) {
        return HTTRANSPARENT;
    }
    if (msg == WM_MOUSEACTIVATE) {
        return MA_NOACTIVATE;
    }
    if (msg == WM_ERASEBKGND) {
        return 1;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool TaskbarBlurBackdrop::EnsureOverlay(OverlayEntry& entry, HWND taskbarHwnd) {
    if (entry.overlayHwnd && IsWindow(entry.overlayHwnd)) {
        return true;
    }
    if (!EnsureWindowClass()) {
        return false;
    }

    entry.taskbarHwnd = taskbarHwnd;
    entry.overlayHwnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kBlurClassName,
        L"",
        WS_POPUP,
        0, 0, 1, 1,
        nullptr,
        nullptr,
        m_hInstance,
        nullptr);

    if (!entry.overlayHwnd) {
        return false;
    }

    // Extend frame for clean DWM composition on Windows 11 even with EnableTransparency = 0.
    const MARGINS margins{ -1, -1, -1, -1 };
    DwmExtendFrameIntoClientArea(entry.overlayHwnd, &margins);

    // Exclude the overlay from screen capture so BitBlt captures what is behind it.
    SetWindowDisplayAffinity(entry.overlayHwnd, kWdaExcludeFromCapture);
    return true;
}

bool TaskbarBlurBackdrop::EnsureSurface(OverlayEntry& entry, int width, int height) {
    if (width <= 0 || height <= 0) {
        return false;
    }
    if (entry.memDc && entry.dib && entry.pixels && entry.width == width && entry.height == height) {
        return true;
    }

    ReleaseSurface(entry);

    HDC screenDc = GetDC(nullptr);
    if (!screenDc) {
        return false;
    }

    entry.memDc = CreateCompatibleDC(screenDc);
    if (!entry.memDc) {
        ReleaseDC(nullptr, screenDc);
        return false;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height; // top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    entry.dib = CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screenDc);

    if (!entry.dib || !bits) {
        ReleaseSurface(entry);
        return false;
    }

    entry.oldBmp = SelectObject(entry.memDc, entry.dib);
    entry.pixels = static_cast<uint32_t*>(bits);
    entry.width = width;
    entry.height = height;
    entry.scratch.resize(static_cast<size_t>(width) * height);
    const int sw = std::max(1, (width + 1) / 2);
    const int sh = std::max(1, (height + 1) / 2);
    entry.smallBuf.resize(static_cast<size_t>(sw) * sh);
    entry.smallScratch.resize(static_cast<size_t>(sw) * sh);
    return true;
}

void TaskbarBlurBackdrop::ReleaseSurface(OverlayEntry& entry) {
    if (entry.memDc && entry.oldBmp) {
        SelectObject(entry.memDc, entry.oldBmp);
        entry.oldBmp = nullptr;
    }
    if (entry.dib) {
        DeleteObject(entry.dib);
        entry.dib = nullptr;
    }
    if (entry.memDc) {
        DeleteDC(entry.memDc);
        entry.memDc = nullptr;
    }
    entry.pixels = nullptr;
    entry.width = 0;
    entry.height = 0;
    entry.scratch.clear();
    entry.smallBuf.clear();
    entry.smallScratch.clear();
    entry.baseStrip.clear();
    entry.hasBaseStrip = false;
    entry.dirty = true;
}

bool TaskbarBlurBackdrop::LoadWallpaperCrop(
    HWND taskbarHwnd,
    const RECT& taskbarRc,
    int w,
    int h,
    std::vector<uint32_t>& outPixels) {
    outPixels.assign(static_cast<size_t>(w) * h, 0xFF181818u);

    wchar_t path[MAX_PATH * 2]{};
    if (!SystemParametersInfoW(SPI_GETDESKWALLPAPER, static_cast<UINT>(_countof(path)), path, 0) || path[0] == L'\0') {
        const COLORREF bg = GetSysColor(COLOR_DESKTOP);
        const uint32_t fill = 0xFF000000u |
            (static_cast<uint32_t>(GetRValue(bg)) << 16) |
            (static_cast<uint32_t>(GetGValue(bg)) << 8) |
            static_cast<uint32_t>(GetBValue(bg));
        std::fill(outPixels.begin(), outPixels.end(), fill);
        return false;
    }

    HMONITOR mon = MonitorFromWindow(taskbarHwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) {
        return false;
    }
    const int monW = std::max(1, static_cast<int>(mi.rcMonitor.right - mi.rcMonitor.left));
    const int monH = std::max(1, static_cast<int>(mi.rcMonitor.bottom - mi.rcMonitor.top));

    IWICImagingFactory* factory = nullptr;
    HRESULT hr = CoCreateInstance(
        CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (FAILED(hr) || !factory) {
        return false;
    }

    bool ok = false;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* conv = nullptr;
    IWICBitmapScaler* scaler = nullptr;

    if (SUCCEEDED(factory->CreateDecoderFromFilename(path, nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)) &&
        SUCCEEDED(decoder->GetFrame(0, &frame)) &&
        SUCCEEDED(factory->CreateFormatConverter(&conv)) &&
        SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        UINT srcW = 0;
        UINT srcH = 0;
        if (SUCCEEDED(conv->GetSize(&srcW, &srcH)) && srcW > 0 && srcH > 0) {
            // Cover-fit wallpaper to monitor dimensions.
            const double scaleX = static_cast<double>(monW) / static_cast<double>(srcW);
            const double scaleY = static_cast<double>(monH) / static_cast<double>(srcH);
            const double scale = std::max(scaleX, scaleY);
            const UINT scaledW = std::max<UINT>(static_cast<UINT>(monW), static_cast<UINT>(srcW * scale + 0.5));
            const UINT scaledH = std::max<UINT>(static_cast<UINT>(monH), static_cast<UINT>(srcH * scale + 0.5));

            if (SUCCEEDED(factory->CreateBitmapScaler(&scaler)) &&
                SUCCEEDED(scaler->Initialize(conv, scaledW, scaledH, WICBitmapInterpolationModeFant))) {
                const int offsetX = static_cast<int>((scaledW - static_cast<UINT>(monW)) / 2);
                const int offsetY = static_cast<int>((scaledH - static_cast<UINT>(monH)) / 2);

                int cropX = offsetX + static_cast<int>(taskbarRc.left - mi.rcMonitor.left);
                int cropY = offsetY + static_cast<int>(taskbarRc.top - mi.rcMonitor.top);
                cropX = std::clamp(cropX, 0, static_cast<int>(scaledW) - 1);
                cropY = std::clamp(cropY, 0, static_cast<int>(scaledH) - 1);
                const int copyW = std::min(w, static_cast<int>(scaledW) - cropX);
                const int copyH = std::min(h, static_cast<int>(scaledH) - cropY);

                if (copyW > 0 && copyH > 0) {
                    WICRect wrc{};
                    wrc.X = cropX;
                    wrc.Y = cropY;
                    wrc.Width = copyW;
                    wrc.Height = copyH;
                    const UINT stride = static_cast<UINT>(w) * 4;
                    if (SUCCEEDED(scaler->CopyPixels(&wrc, stride, stride * static_cast<UINT>(h), reinterpret_cast<BYTE*>(outPixels.data())))) {
                        ok = true;
                    }
                }
            }
        }
    }

    if (scaler) scaler->Release();
    if (conv) conv->Release();
    if (frame) frame->Release();
    if (decoder) decoder->Release();
    factory->Release();
    return ok;
}

void TaskbarBlurBackdrop::ReloadWallpaper() {
    for (auto& kv : m_entries) {
        kv.second.hasBaseStrip = false;
        kv.second.dirty = true;
    }
    Tick();
}

void TaskbarBlurBackdrop::DestroyEntry(OverlayEntry& entry) {
    if (entry.taskbarFrameExtended && entry.taskbarHwnd && IsWindow(entry.taskbarHwnd)) {
        const MARGINS resetMargins{ 0, 0, 0, 0 };
        DwmExtendFrameIntoClientArea(entry.taskbarHwnd, &resetMargins);
        entry.taskbarFrameExtended = false;
    }
    ReleaseSurface(entry);
    if (entry.overlayHwnd && IsWindow(entry.overlayHwnd)) {
        DestroyWindow(entry.overlayHwnd);
    }
    entry.overlayHwnd = nullptr;
    entry.taskbarHwnd = nullptr;
}

void TaskbarBlurBackdrop::RenderEntry(OverlayEntry& entry) {
    if (!entry.taskbarHwnd || !IsWindow(entry.taskbarHwnd)) {
        return;
    }
    if (!EnsureOverlay(entry, entry.taskbarHwnd)) {
        return;
    }

    if (!entry.taskbarFrameExtended) {
        const MARGINS glassMargins{ -1, -1, -1, -1 };
        const HRESULT hr = DwmExtendFrameIntoClientArea(entry.taskbarHwnd, &glassMargins);
        entry.taskbarFrameExtended = SUCCEEDED(hr);
        if (m_logger) {
            m_logger->Log(L"BlurBackdrop DwmExtendFrame taskbar=%p hr=0x%08X",
                          entry.taskbarHwnd, static_cast<unsigned int>(hr));
        }
    }

    RECT rc{};
    if (!GetWindowRect(entry.taskbarHwnd, &rc)) {
        return;
    }

    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) {
        ShowWindow(entry.overlayHwnd, SW_HIDE);
        return;
    }

    if (!EnsureSurface(entry, w, h)) {
        return;
    }

    const bool rectChanged = (rc.left != entry.lastRect.left || rc.top != entry.lastRect.top ||
                              rc.right != entry.lastRect.right || rc.bottom != entry.lastRect.bottom);
    if (rectChanged) {
        entry.hasBaseStrip = false;
        entry.dirty = true;
    }

    // Keep the overlay directly behind Shell_TrayWnd / Shell_SecondaryTrayWnd.
    SetWindowPos(
        entry.overlayHwnd,
        entry.taskbarHwnd,
        rc.left,
        rc.top,
        w,
        h,
        SWP_NOACTIVATE | SWP_SHOWWINDOW);
    entry.lastRect = rc;

    if (!entry.dirty && entry.hasBaseStrip) {
        return;
    }

    bool usedWda = false;
    bool usedWallpaper = false;
    BOOL captured = FALSE;
    DWORD bitBltErr = 0;

    // First try excluding Shell_TrayWnd from capture. Windows normally denies cross-process
    // SetWindowDisplayAffinity, in which case we cleanly crop the cached desktop wallpaper strip
    // (zero upside-down text, zero tooltip bleed, zero icon feedback loop, near-0% CPU).
    if (SetWindowDisplayAffinity(entry.taskbarHwnd, kWdaExcludeFromCapture)) {
        HDC screenDc = GetDC(nullptr);
        if (screenDc) {
            usedWda = true;
            captured = BitBlt(entry.memDc, 0, 0, w, h, screenDc, rc.left, rc.top, SRCCOPY);
            if (!captured) {
                bitBltErr = GetLastError();
            }
            ReleaseDC(nullptr, screenDc);
        }
        SetWindowDisplayAffinity(entry.taskbarHwnd, WDA_NONE);
    }

    if (!captured) {
        if (!entry.hasBaseStrip) {
            usedWallpaper = LoadWallpaperCrop(entry.taskbarHwnd, rc, w, h, entry.baseStrip);
            entry.hasBaseStrip = true;
        }
        std::memcpy(entry.pixels, entry.baseStrip.data(), static_cast<size_t>(w) * h * sizeof(uint32_t));
        captured = TRUE;
    }

    const size_t centerIdx = static_cast<size_t>(h / 2) * w + (w / 2);
    const uint32_t rawPx = entry.pixels[centerIdx];

    const int desiredRadius = (static_cast<int>(std::min<uint8_t>(entry.style.blur, 100)) * kMaxBlurRadius + 50) / 100;
    if (desiredRadius > 0) {
        const int sw = std::max(1, (w + 1) / 2);
        const int sh = std::max(1, (h + 1) / 2);
        const int halfRadius = std::clamp(std::min((desiredRadius + 1) / 2, std::min(sw, sh) / 2), 1, kMaxBlurRadius / 2);

        Downscale2x(entry.pixels, w, h, entry.smallBuf.data(), sw, sh);
        for (int pass = 0; pass < kBlurPasses; ++pass) {
            BoxBlurHorizontal(entry.smallBuf.data(), entry.smallScratch.data(), sw, sh, halfRadius);
            BoxBlurVertical(entry.smallScratch.data(), entry.smallBuf.data(), sw, sh, halfRadius);
        }
        UpscaleBilinear(entry.smallBuf.data(), sw, sh, entry.pixels, w, h);
    }

    ApplyTint(entry.pixels, static_cast<size_t>(w) * h, entry.style);
    const uint32_t outPx = entry.pixels[centerIdx];

    POINT ptDst{ rc.left, rc.top };
    SIZE sz{ w, h };
    POINT ptSrc{ 0, 0 };
    BLENDFUNCTION blend{};
    blend.BlendOp = AC_SRC_OVER;
    blend.BlendFlags = 0;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat = AC_SRC_ALPHA;

    BOOL ulwOk = FALSE;
    DWORD ulwErr = 0;
    HDC screenDc = GetDC(nullptr);
    if (screenDc) {
        ulwOk = UpdateLayeredWindow(entry.overlayHwnd, screenDc, &ptDst, &sz, entry.memDc, &ptSrc, 0, &blend, ULW_ALPHA);
        if (!ulwOk) {
            ulwErr = GetLastError();
        }
        ReleaseDC(nullptr, screenDc);
    }

    if (!usedWda) {
        entry.dirty = false;
    }

    if (!entry.loggedOnce && m_logger) {
        m_logger->Log(
            L"BlurBackdrop render overlay=%p taskbar=%p rect=(%ld,%ld,%ld,%ld) src=%s radius=%d ulw=%d err=%lu raw=(%u,%u,%u,%u) out=(%u,%u,%u,%u)",
            entry.overlayHwnd, entry.taskbarHwnd,
            rc.left, rc.top, rc.right, rc.bottom,
            usedWda ? L"wda" : (usedWallpaper ? L"wallpaper" : L"fallback-color"),
            desiredRadius, ulwOk ? 1 : 0, ulwErr,
            (rawPx >> 16) & 0xFFu, (rawPx >> 8) & 0xFFu, rawPx & 0xFFu, (rawPx >> 24) & 0xFFu,
            (outPx >> 16) & 0xFFu, (outPx >> 8) & 0xFFu, outPx & 0xFFu, (outPx >> 24) & 0xFFu);
        entry.loggedOnce = true;
    }
}

void TaskbarBlurBackdrop::UpdateTargets(const std::vector<BlurTarget>& targets) {
    // Remove entries no longer in Acrylic targets.
    for (auto it = m_entries.begin(); it != m_entries.end();) {
        bool keep = false;
        for (const auto& t : targets) {
            if (t.taskbarHwnd == it->first) {
                keep = true;
                break;
            }
        }
        if (!keep) {
            DestroyEntry(it->second);
            it = m_entries.erase(it);
        } else {
            ++it;
        }
    }

    for (const auto& t : targets) {
        if (!t.taskbarHwnd || !IsWindow(t.taskbarHwnd)) {
            continue;
        }
        OverlayEntry& entry = m_entries[t.taskbarHwnd];
        const bool styleChanged = (entry.style != t.style);
        entry.taskbarHwnd = t.taskbarHwnd;
        entry.style = t.style;
        if (styleChanged) {
            entry.dirty = true;
            entry.loggedOnce = false;
        }
        RenderEntry(entry);
    }

    SyncTimer();
}

void TaskbarBlurBackdrop::Tick() {
    for (auto it = m_entries.begin(); it != m_entries.end();) {
        if (!it->first || !IsWindow(it->first)) {
            DestroyEntry(it->second);
            it = m_entries.erase(it);
            continue;
        }
        RenderEntry(it->second);
        ++it;
    }
    SyncTimer();
}

void TaskbarBlurBackdrop::SyncTimer() {
    if (!m_timerOwnerHwnd || !IsWindow(m_timerOwnerHwnd)) {
        m_timerActive = false;
        return;
    }

    if (!m_entries.empty() && !m_timerActive) {
        if (SetTimer(m_timerOwnerHwnd, kTimerId, kRefreshMs, nullptr) != 0) {
            m_timerActive = true;
        }
    } else if (m_entries.empty() && m_timerActive) {
        KillTimer(m_timerOwnerHwnd, kTimerId);
        m_timerActive = false;
    }
}

void TaskbarBlurBackdrop::DestroyAll() {
    if (m_timerActive && m_timerOwnerHwnd && IsWindow(m_timerOwnerHwnd)) {
        KillTimer(m_timerOwnerHwnd, kTimerId);
    }
    m_timerActive = false;

    for (auto& kv : m_entries) {
        DestroyEntry(kv.second);
    }
    m_entries.clear();
}

} // namespace fixtb
