#include "blur_backdrop.hpp"

#include <dwmapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wincodec.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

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
    entry.baseStripIsWallpaper = false;
    entry.hasWallpaperStamp = false;
    entry.wallpaperFileSize = 0;
    entry.dirty = true;
}

std::wstring QueryDesktopWallpaperCom(HMONITOR targetMon);

bool TaskbarBlurBackdrop::ReadWallpaperStamp(std::wstring& outPath, FILETIME& outWriteTime, ULONGLONG& outFileSize) const {
    outPath.clear();
    outWriteTime = {};
    outFileSize = 0;

    auto readFileMeta = [](const wchar_t* path, FILETIME& ft, ULONGLONG& sz) -> bool {
        if (!path || path[0] == L'\0') {
            return false;
        }
        WIN32_FILE_ATTRIBUTE_DATA fad{};
        if (!GetFileAttributesExW(path, GetFileExInfoStandard, &fad)) {
            return false;
        }
        ft = fad.ftLastWriteTime;
        sz = (static_cast<ULONGLONG>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
        return sz > 0;
    };

    // Source 1: IDesktopWallpaper::GetWallpaper (accurate per-monitor active wallpaper on Windows 11,
    // including across virtual desktops with different wallpapers).
    HWND firstTaskbar = m_entries.empty() ? nullptr : m_entries.begin()->first;
    HMONITOR mon = firstTaskbar ? MonitorFromWindow(firstTaskbar, MONITOR_DEFAULTTONEAREST) : nullptr;
    const std::wstring comPath = QueryDesktopWallpaperCom(mon);
    FILETIME comTime{};
    ULONGLONG comSize = 0;
    const bool hasCom = !comPath.empty() && readFileMeta(comPath.c_str(), comTime, comSize);

    // Source 2: SPI_GETDESKWALLPAPER
    wchar_t spiPath[MAX_PATH * 2]{};
    FILETIME spiTime{};
    ULONGLONG spiSize = 0;
    const bool hasSpi = SystemParametersInfoW(SPI_GETDESKWALLPAPER, static_cast<UINT>(_countof(spiPath)), spiPath, 0) &&
                        readFileMeta(spiPath, spiTime, spiSize);

    // Source 3: %APPDATA%\Microsoft\Windows\Themes\TranscodedWallpaper
    std::wstring transcodedPath;
    FILETIME tcTime{};
    ULONGLONG tcSize = 0;
    bool hasTc = false;
    PWSTR roaming = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &roaming)) && roaming) {
        transcodedPath = roaming;
        transcodedPath += L"\\Microsoft\\Windows\\Themes\\TranscodedWallpaper";
        CoTaskMemFree(roaming);
        hasTc = readFileMeta(transcodedPath.c_str(), tcTime, tcSize);
    }

    // Prefer the authoritative active wallpaper from IDesktopWallpaper::GetWallpaper first;
    // then SPI_GETDESKWALLPAPER; then TranscodedWallpaper (slideshow / Spotlight / extensionless).
    if (hasCom) {
        outPath = comPath;
        outWriteTime = comTime;
        outFileSize = comSize;
        return true;
    }
    if (hasSpi) {
        outPath = spiPath;
        outWriteTime = spiTime;
        outFileSize = spiSize;
        return true;
    }
    if (hasTc) {
        outPath = std::move(transcodedPath);
        outWriteTime = tcTime;
        outFileSize = tcSize;
        return true;
    }
    if (spiPath[0] != L'\0') {
        outPath = spiPath;
    }
    return false;
}

bool ReadRegistryWallpaperFraming(int& outStyle, bool& outTile) {
    outStyle = 10; // Fill (Windows 11 default)
    outTile = false;

    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS) {
        return false;
    }

    wchar_t buf[32]{};
    DWORD type = 0;
    DWORD bytes = sizeof(buf);
    if (RegQueryValueExW(hKey, L"WallpaperStyle", nullptr, &type, reinterpret_cast<BYTE*>(buf), &bytes) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_EXPAND_SZ)) {
        outStyle = _wtoi(buf);
    }

    bytes = sizeof(buf);
    if (RegQueryValueExW(hKey, L"TileWallpaper", nullptr, &type, reinterpret_cast<BYTE*>(buf), &bytes) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_EXPAND_SZ)) {
        outTile = (_wtoi(buf) != 0);
    }

    RegCloseKey(hKey);
    return true;
}

std::wstring QueryDesktopWallpaperCom(HMONITOR targetMon) {
    std::wstring result;
    IDesktopWallpaper* dw = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(DesktopWallpaper), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dw))) || !dw) {
        return result;
    }

    UINT count = 0;
    if (SUCCEEDED(dw->GetMonitorDevicePathCount(&count))) {
        for (UINT i = 0; i < count; ++i) {
            LPWSTR devId = nullptr;
            if (SUCCEEDED(dw->GetMonitorDevicePathAt(i, &devId)) && devId) {
                RECT monRc{};
                if (SUCCEEDED(dw->GetMonitorRECT(devId, &monRc))) {
                    HMONITOR hMon = MonitorFromRect(&monRc, MONITOR_DEFAULTTONULL);
                    if (hMon == targetMon || count == 1) {
                        LPWSTR wp = nullptr;
                        if (SUCCEEDED(dw->GetWallpaper(devId, &wp)) && wp) {
                            if (wp[0] != L'\0') {
                                result = wp;
                            }
                            CoTaskMemFree(wp);
                        }
                    }
                }
                CoTaskMemFree(devId);
                if (!result.empty()) {
                    break;
                }
            }
        }
    }

    if (result.empty()) {
        LPWSTR wp = nullptr;
        if (SUCCEEDED(dw->GetWallpaper(nullptr, &wp)) && wp) {
            if (wp[0] != L'\0') {
                result = wp;
            }
            CoTaskMemFree(wp);
        }
    }

    dw->Release();
    return result;
}

bool ReadFileBytes(const wchar_t* path, std::vector<uint8_t>& outBytes) {
    outBytes.clear();
    if (!path || path[0] == L'\0') {
        return false;
    }

    HANDLE hFile = CreateFileW(
        path,
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        return false;
    }

    LARGE_INTEGER li{};
    if (!GetFileSizeEx(hFile, &li) || li.QuadPart <= 0 || li.QuadPart > 64LL * 1024LL * 1024LL) {
        CloseHandle(hFile);
        return false;
    }

    outBytes.resize(static_cast<size_t>(li.QuadPart));
    DWORD totalRead = 0;
    while (totalRead < outBytes.size()) {
        DWORD chunkRead = 0;
        const DWORD want = static_cast<DWORD>(std::min<size_t>(outBytes.size() - totalRead, 4 * 1024 * 1024));
        if (!ReadFile(hFile, outBytes.data() + totalRead, want, &chunkRead, nullptr) || chunkRead == 0) {
            CloseHandle(hFile);
            outBytes.clear();
            return false;
        }
        totalRead += chunkRead;
    }

    CloseHandle(hFile);
    return true;
}

bool TaskbarBlurBackdrop::LoadWallpaperCrop(
    HWND taskbarHwnd,
    const RECT& taskbarRc,
    int w,
    int h,
    const std::wstring& preferredPath,
    std::vector<uint32_t>& outPixels) {
    const COLORREF deskBg = GetSysColor(COLOR_DESKTOP);
    const uint32_t bgFill = 0xFF000000u |
        (static_cast<uint32_t>(GetRValue(deskBg)) << 16) |
        (static_cast<uint32_t>(GetGValue(deskBg)) << 8) |
        static_cast<uint32_t>(GetBValue(deskBg));
    outPixels.assign(static_cast<size_t>(w) * h, bgFill);

    HMONITOR mon = MonitorFromWindow(taskbarHwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) {
        return false;
    }
    const int monW = std::max(1, static_cast<int>(mi.rcMonitor.right - mi.rcMonitor.left));
    const int monH = std::max(1, static_cast<int>(mi.rcMonitor.bottom - mi.rcMonitor.top));

    // Candidate paths in priority order: preferred (TranscodedWallpaper if newer), SPI, IDesktopWallpaper.
    std::vector<std::wstring> candidates;
    if (!preferredPath.empty()) {
        candidates.push_back(preferredPath);
    }
    wchar_t spiBuf[MAX_PATH * 2]{};
    if (SystemParametersInfoW(SPI_GETDESKWALLPAPER, static_cast<UINT>(_countof(spiBuf)), spiBuf, 0) && spiBuf[0] != L'\0') {
        if (std::find(candidates.begin(), candidates.end(), spiBuf) == candidates.end()) {
            candidates.push_back(spiBuf);
        }
    }
    const std::wstring comWp = QueryDesktopWallpaperCom(mon);
    if (!comWp.empty() && std::find(candidates.begin(), candidates.end(), comWp) == candidates.end()) {
        candidates.push_back(comWp);
    }

    if (candidates.empty()) {
        if (m_logger) {
            m_logger->Log(L"BlurBackdrop LoadWallpaperCrop: no wallpaper path available; using COLOR_DESKTOP.");
        }
        return false;
    }

    IWICImagingFactory* factory = nullptr;
    HRESULT hr = CoCreateInstance(
        CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (FAILED(hr) || !factory) {
        return false;
    }

    int wpStyle = 10;
    bool wpTile = false;
    ReadRegistryWallpaperFraming(wpStyle, wpTile);

    bool ok = false;
    for (const auto& candidate : candidates) {
        std::vector<uint8_t> bytes;
        if (!ReadFileBytes(candidate.c_str(), bytes)) {
            continue;
        }

        IWICStream* stream = nullptr;
        IWICBitmapDecoder* decoder = nullptr;
        IWICBitmapFrameDecode* frame = nullptr;
        IWICFormatConverter* conv = nullptr;
        IWICBitmapScaler* scaler = nullptr;

        if (SUCCEEDED(factory->CreateStream(&stream)) &&
            SUCCEEDED(stream->InitializeFromMemory(bytes.data(), static_cast<DWORD>(bytes.size()))) &&
            SUCCEEDED(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnLoad, &decoder)) &&
            SUCCEEDED(decoder->GetFrame(0, &frame)) &&
            SUCCEEDED(factory->CreateFormatConverter(&conv)) &&
            SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
            UINT srcW = 0;
            UINT srcH = 0;
            if (SUCCEEDED(conv->GetSize(&srcW, &srcH)) && srcW > 0 && srcH > 0) {
                UINT scaledW = srcW;
                UINT scaledH = srcH;
                int offsetX = 0;
                int offsetY = 0;
                bool useScaler = true;

                if (wpTile) {
                    // Tile uses native 1:1 dimensions.
                    useScaler = false;
                } else if (wpStyle == 2) {
                    // Stretch: non-uniform fit to monitor.
                    scaledW = static_cast<UINT>(monW);
                    scaledH = static_cast<UINT>(monH);
                } else if (wpStyle == 6) {
                    // Fit: contain inside monitor centered over COLOR_DESKTOP.
                    const double scale = std::min(static_cast<double>(monW) / srcW, static_cast<double>(monH) / srcH);
                    scaledW = std::max<UINT>(1, static_cast<UINT>(srcW * scale + 0.5));
                    scaledH = std::max<UINT>(1, static_cast<UINT>(srcH * scale + 0.5));
                    offsetX = (monW - static_cast<int>(scaledW)) / 2;
                    offsetY = (monH - static_cast<int>(scaledH)) / 2;
                } else if (wpStyle == 0) {
                    // Center: native 1:1 centered over COLOR_DESKTOP.
                    useScaler = false;
                    offsetX = (monW - static_cast<int>(srcW)) / 2;
                    offsetY = (monH - static_cast<int>(srcH)) / 2;
                } else {
                    // Fill (10) / Span (22) / default: cover-fit centered on monitor.
                    const double scale = std::max(static_cast<double>(monW) / srcW, static_cast<double>(monH) / srcH);
                    scaledW = std::max<UINT>(static_cast<UINT>(monW), static_cast<UINT>(srcW * scale + 0.5));
                    scaledH = std::max<UINT>(static_cast<UINT>(monH), static_cast<UINT>(srcH * scale + 0.5));
                    offsetX = (monW - static_cast<int>(scaledW)) / 2;
                    offsetY = (monH - static_cast<int>(scaledH)) / 2;
                }

                IWICBitmapSource* source = conv;
                if (useScaler) {
                    if (SUCCEEDED(factory->CreateBitmapScaler(&scaler)) &&
                        SUCCEEDED(scaler->Initialize(conv, scaledW, scaledH, WICBitmapInterpolationModeFant))) {
                        source = scaler;
                    } else {
                        source = nullptr;
                    }
                }

                if (source) {
                    const int cropLeft = static_cast<int>(taskbarRc.left - mi.rcMonitor.left);
                    const int cropTop = static_cast<int>(taskbarRc.top - mi.rcMonitor.top);

                    if (wpTile) {
                        std::vector<uint32_t> full(static_cast<size_t>(srcW) * srcH);
                        WICRect all{ 0, 0, static_cast<INT>(srcW), static_cast<INT>(srcH) };
                        const UINT stride = srcW * 4;
                        if (SUCCEEDED(source->CopyPixels(&all, stride, stride * srcH, reinterpret_cast<BYTE*>(full.data())))) {
                            for (int y = 0; y < h; ++y) {
                                const int sy = ((cropTop + y) % static_cast<int>(srcH) + static_cast<int>(srcH)) % static_cast<int>(srcH);
                                for (int x = 0; x < w; ++x) {
                                    const int sx = ((cropLeft + x) % static_cast<int>(srcW) + static_cast<int>(srcW)) % static_cast<int>(srcW);
                                    outPixels[static_cast<size_t>(y) * w + x] = full[static_cast<size_t>(sy) * srcW + sx];
                                }
                            }
                            ok = true;
                        }
                    } else {
                        // Compute intersection of taskbar rect (in monitor coords) with scaled image placed at (offsetX, offsetY).
                        const int srcX0 = cropLeft - offsetX;
                        const int srcY0 = cropTop - offsetY;
                        const int srcX1 = srcX0 + w;
                        const int srcY1 = srcY0 + h;

                        const int interX0 = std::max(0, srcX0);
                        const int interY0 = std::max(0, srcY0);
                        const int interX1 = std::min(static_cast<int>(scaledW), srcX1);
                        const int interY1 = std::min(static_cast<int>(scaledH), srcY1);

                        if (interX1 > interX0 && interY1 > interY0) {
                            const int copyW = interX1 - interX0;
                            const int copyH = interY1 - interY0;
                            const int dstX = interX0 - srcX0;
                            const int dstY = interY0 - srcY0;

                            WICRect wrc{ interX0, interY0, copyW, copyH };
                            const UINT stride = static_cast<UINT>(w) * 4;
                            BYTE* dstPtr = reinterpret_cast<BYTE*>(outPixels.data() + static_cast<size_t>(dstY) * w + dstX);
                            if (SUCCEEDED(source->CopyPixels(&wrc, stride, stride * static_cast<UINT>(copyH), dstPtr))) {
                                ok = true;
                            }
                        }
                    }

                    if (ok && m_logger) {
                        const uint32_t samplePx = outPixels[static_cast<size_t>(h / 2) * w + (w / 2)];
                        m_logger->Log(
                            L"BlurBackdrop decoded src='%s' img=%ux%u scaled=%ux%u mon=%dx%d style=%d tile=%d crop=(%d,%d,%d,%d) sample=(%u,%u,%u)",
                            candidate.c_str(), srcW, srcH, scaledW, scaledH, monW, monH,
                            wpStyle, wpTile ? 1 : 0, cropLeft, cropTop, w, h,
                            (samplePx >> 16) & 0xFFu, (samplePx >> 8) & 0xFFu, samplePx & 0xFFu);
                    }
                }
            }
        }

        if (scaler) scaler->Release();
        if (conv) conv->Release();
        if (frame) frame->Release();
        if (decoder) decoder->Release();
        if (stream) stream->Release();
        if (ok) {
            break;
        }
    }

    factory->Release();
    return ok;
}

void TaskbarBlurBackdrop::ReloadWallpaper(bool force) {
    std::wstring curPath;
    FILETIME curWriteTime{};
    ULONGLONG curSize = 0;
    const bool hasStamp = ReadWallpaperStamp(curPath, curWriteTime, curSize);

    bool anyReloaded = false;
    for (auto& kv : m_entries) {
        OverlayEntry& entry = kv.second;
        const bool pathChanged = (curPath != entry.wallpaperPath);
        const bool sizeChanged = (curSize != entry.wallpaperFileSize);
        const bool timeChanged = (hasStamp != entry.hasWallpaperStamp) ||
            (CompareFileTime(&curWriteTime, &entry.wallpaperWriteTime) != 0);

        if (force || pathChanged || sizeChanged || timeChanged || !entry.hasBaseStrip) {
            entry.wallpaperPath = curPath;
            entry.wallpaperWriteTime = curWriteTime;
            entry.wallpaperFileSize = curSize;
            entry.hasWallpaperStamp = hasStamp;
            entry.baseStrip.clear();
            entry.hasBaseStrip = false;
            entry.dirty = true;
            entry.loggedOnce = false;
            anyReloaded = true;
        }
    }

    if (anyReloaded && m_logger) {
        m_logger->Log(L"BlurBackdrop ReloadWallpaper (force=%d path='%s' size=%llu hasStamp=%d entries=%zu)",
                      force ? 1 : 0, curPath.c_str(),
                      static_cast<unsigned long long>(curSize), hasStamp ? 1 : 0, m_entries.size());
    }

    if (anyReloaded || force) {
        Tick();
    }
}

bool TaskbarBlurBackdrop::CheckWallpaperChanged() {
    if (m_entries.empty()) {
        return false;
    }
    std::wstring curPath;
    FILETIME curWriteTime{};
    ULONGLONG curSize = 0;
    const bool hasStamp = ReadWallpaperStamp(curPath, curWriteTime, curSize);

    for (const auto& kv : m_entries) {
        const OverlayEntry& entry = kv.second;
        const bool changed = (curPath != entry.wallpaperPath) ||
                             (curSize != entry.wallpaperFileSize) ||
                             (hasStamp != entry.hasWallpaperStamp) ||
                             (CompareFileTime(&curWriteTime, &entry.wallpaperWriteTime) != 0);
        if (changed) {
            ReloadWallpaper(true);
            return true;
        }
    }
    return false;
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
            entry.hasWallpaperStamp = ReadWallpaperStamp(entry.wallpaperPath, entry.wallpaperWriteTime, entry.wallpaperFileSize);
            entry.baseStripIsWallpaper = LoadWallpaperCrop(entry.taskbarHwnd, rc, w, h, entry.wallpaperPath, entry.baseStrip);
            entry.hasBaseStrip = true;
            usedWallpaper = entry.baseStripIsWallpaper;
        } else {
            usedWallpaper = entry.baseStripIsWallpaper;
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
