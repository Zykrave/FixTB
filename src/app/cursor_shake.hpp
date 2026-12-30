#pragma once

#include "logger.hpp"

#include <windows.h>
#include <cstdint>
#include <vector>

namespace fixtb {

class CursorShakeFinder {
public:
    static constexpr UINT_PTR kTimerId = 0x46544243u; // "FTBC"
    static constexpr UINT kAnimIntervalMs = 16u;      // ~60 fps during active grow/shrink only

    CursorShakeFinder() = default;
    ~CursorShakeFinder();

    CursorShakeFinder(const CursorShakeFinder&) = delete;
    CursorShakeFinder& operator=(const CursorShakeFinder&) = delete;

    void Initialize(HINSTANCE hInstance, HWND timerOwnerHwnd, BoundedLogger* logger = nullptr);
    void SetAppearance(uint32_t sizePx, uint32_t colorRgb, uint32_t triggerMs = 350, uint32_t holdMs = 500);
    void SetEnabled(bool enabled);
    void EnsureHook();
    bool IsEnabled() const { return m_enabled; }
    void Tick();
    void Shutdown();

private:
    enum class AnimState : uint8_t {
        Idle = 0,
        Growing,
        Holding,
        Shrinking
    };

    struct Sample {
        int x = 0;
        int y = 0;
        DWORD timeMs = 0;
    };

    static LRESULT CALLBACK LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK OverlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    void HandleMouseMove(int x, int y, DWORD timeMs);
    bool EnsureWindowClass();
    bool EnsureOverlay();
    void EnsureBaseBall();
    void RenderAtScale(double scale, int cursorX, int cursorY);
    void StartTimer();
    void StopTimer();
    void HideOverlay();

    HINSTANCE m_hInstance = nullptr;
    HWND m_timerOwnerHwnd = nullptr;
    BoundedLogger* m_logger = nullptr;

    HHOOK m_hook = nullptr;
    HWND m_overlayHwnd = nullptr;
    bool m_classRegistered = false;
    bool m_enabled = false;
    bool m_timerActive = false;

    // Shake detection state
    std::vector<Sample> m_samples;
    DWORD m_shakeStartMs = 0;
    bool m_shakingActive = false;

    // Animation state
    AnimState m_state = AnimState::Idle;
    DWORD m_phaseStartMs = 0;
    DWORD m_lastShakeMs = 0;
    double m_currentScale = 0.0;
    int m_lastCursorX = 0;
    int m_lastCursorY = 0;

    // Pre-rendered fluffy glow ball DIB (premultiplied BGRA)
    uint32_t m_ballSizePx = 96;
    uint32_t m_ballColorRgb = 0x00FF3B30;
    uint32_t m_triggerMs = 350;
    uint32_t m_holdMs = 500;
    int m_allocatedSize = 0;
    HDC m_srcDc = nullptr;
    HBITMAP m_srcBmp = nullptr;
    HGDIOBJ m_srcOldBmp = nullptr;
    bool m_hasBaseBall = false;

    // Present layered surface (premultiplied BGRA)
    HDC m_dstDc = nullptr;
    HBITMAP m_dstBmp = nullptr;
    HGDIOBJ m_dstOldBmp = nullptr;
    void* m_dstBits = nullptr;

    static CursorShakeFinder* s_instance;
};

} // namespace fixtb
