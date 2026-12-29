#pragma once

#include "ipc_protocol.hpp"
#include "logger.hpp"

#include <windows.h>
#include <unordered_map>
#include <vector>

namespace fixtb {

struct BlurTarget {
    HWND taskbarHwnd = nullptr;
    TaskbarStyle style{};
};

class TaskbarBlurBackdrop {
public:
    static constexpr UINT_PTR kTimerId = 0x46544242u; // "FTBB"
    static constexpr UINT kRefreshMs = 66u;           // ~15 fps when Acrylic is active

    TaskbarBlurBackdrop() = default;
    ~TaskbarBlurBackdrop();

    TaskbarBlurBackdrop(const TaskbarBlurBackdrop&) = delete;
    TaskbarBlurBackdrop& operator=(const TaskbarBlurBackdrop&) = delete;

    void Initialize(HINSTANCE hInstance, HWND timerOwnerHwnd, BoundedLogger* logger = nullptr);
    void UpdateTargets(const std::vector<BlurTarget>& targets);
    void ReloadWallpaper();
    void Tick();
    void DestroyAll();

private:
    struct OverlayEntry {
        HWND taskbarHwnd = nullptr;
        HWND overlayHwnd = nullptr;
        TaskbarStyle style{};
        RECT lastRect{};
        int width = 0;
        int height = 0;
        HDC memDc = nullptr;
        HBITMAP dib = nullptr;
        HGDIOBJ oldBmp = nullptr;
        uint32_t* pixels = nullptr;
        std::vector<uint32_t> scratch;
        std::vector<uint32_t> smallBuf;
        std::vector<uint32_t> smallScratch;
        std::vector<uint32_t> baseStrip;
        bool hasBaseStrip = false;
        bool dirty = true;
        bool taskbarFrameExtended = false;
        bool loggedOnce = false;
    };

    bool LoadWallpaperCrop(HWND taskbarHwnd, const RECT& taskbarRc, int w, int h, std::vector<uint32_t>& outPixels);

    bool EnsureWindowClass();
    bool EnsureOverlay(OverlayEntry& entry, HWND taskbarHwnd);
    bool EnsureSurface(OverlayEntry& entry, int width, int height);
    void ReleaseSurface(OverlayEntry& entry);
    void DestroyEntry(OverlayEntry& entry);
    void RenderEntry(OverlayEntry& entry);
    void SyncTimer();

    static LRESULT CALLBACK OverlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HINSTANCE m_hInstance = nullptr;
    HWND m_timerOwnerHwnd = nullptr;
    BoundedLogger* m_logger = nullptr;
    bool m_classRegistered = false;
    bool m_timerActive = false;
    std::unordered_map<HWND, OverlayEntry> m_entries;
};

} // namespace fixtb
