#include "cursor_shake.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace fixtb {
namespace {

constexpr wchar_t kCursorOverlayClass[] = L"FixTB_CursorShakeOverlay";
constexpr DWORD kShakeWindowMs = 500u;
constexpr int kMinDirectionReversals = 3;
constexpr int kMinCumulativeDistPx = 280;
constexpr int kMinSegmentPx = 18;

constexpr int kMinBallSize = 48;
constexpr int kMaxBallSize = 200;
constexpr DWORD kGrowDurationMs = 120u;
constexpr DWORD kHoldDurationMs = 500u;
constexpr DWORD kShrinkDurationMs = 250u;

double EaseOutCubic(double t) {
    t = std::clamp(t, 0.0, 1.0);
    const double u = 1.0 - t;
    return 1.0 - u * u * u;
}

double EaseInCubic(double t) {
    t = std::clamp(t, 0.0, 1.0);
    return t * t * t;
}

} // namespace

CursorShakeFinder* CursorShakeFinder::s_instance = nullptr;

CursorShakeFinder::~CursorShakeFinder() {
    Shutdown();
}

void CursorShakeFinder::Initialize(HINSTANCE hInstance, HWND timerOwnerHwnd, BoundedLogger* logger) {
    m_hInstance = hInstance;
    m_timerOwnerHwnd = timerOwnerHwnd;
    m_logger = logger;
}

void CursorShakeFinder::SetAppearance(uint32_t sizePx, uint32_t colorRgb, uint32_t triggerMs, uint32_t holdMs) {
    m_triggerMs = std::clamp<uint32_t>(triggerMs, 150, 1000);
    m_holdMs = std::clamp<uint32_t>(holdMs, 200, 3000);

    const uint32_t clampedSize = std::clamp<uint32_t>(sizePx, kMinBallSize, kMaxBallSize);
    const uint32_t maskedColor = colorRgb & 0x00FFFFFFu;
    if (clampedSize == m_ballSizePx && maskedColor == m_ballColorRgb) {
        return;
    }

    m_ballSizePx = clampedSize;
    m_ballColorRgb = maskedColor;
    m_hasBaseBall = false;

    if (m_state != AnimState::Idle) {
        EnsureBaseBall();
        RenderAtScale(m_currentScale, m_lastCursorX, m_lastCursorY);
    }
}

void CursorShakeFinder::SetEnabled(bool enabled) {
    if (enabled == m_enabled) {
        return;
    }

    if (enabled) {
        s_instance = this;
        m_samples.clear();
        m_hook = SetWindowsHookExW(WH_MOUSE_LL, LowLevelMouseProc, GetModuleHandleW(nullptr), 0);
        if (m_hook) {
            m_enabled = true;
            if (m_logger) {
                m_logger->Log(L"CursorShakeFinder enabled (hook ok)");
            }
        } else {
            if (m_logger) {
                m_logger->Log(L"CursorShakeFinder SetWindowsHookExW failed (err=%lu)", GetLastError());
            }
            s_instance = nullptr;
        }
    } else {
        Shutdown();
    }
}

void CursorShakeFinder::EnsureHook() {
    if (!m_enabled) {
        return;
    }
    if (m_hook) {
        return;
    }
    s_instance = this;
    m_hook = SetWindowsHookExW(WH_MOUSE_LL, LowLevelMouseProc, GetModuleHandleW(nullptr), 0);
    if (m_logger) {
        m_logger->Log(L"CursorShakeFinder re-installed hook (ok=%d err=%lu)",
                      m_hook ? 1 : 0, m_hook ? 0UL : GetLastError());
    }
}

void CursorShakeFinder::Shutdown() {
    StopTimer();
    HideOverlay();

    if (m_hook) {
        UnhookWindowsHookEx(m_hook);
        m_hook = nullptr;
    }
    if (s_instance == this) {
        s_instance = nullptr;
    }

    if (m_srcDc && m_srcOldBmp) {
        SelectObject(m_srcDc, m_srcOldBmp);
        m_srcOldBmp = nullptr;
    }
    if (m_srcBmp) {
        DeleteObject(m_srcBmp);
        m_srcBmp = nullptr;
    }
    if (m_srcDc) {
        DeleteDC(m_srcDc);
        m_srcDc = nullptr;
    }
    m_hasBaseBall = false;

    if (m_dstDc && m_dstOldBmp) {
        SelectObject(m_dstDc, m_dstOldBmp);
        m_dstOldBmp = nullptr;
    }
    if (m_dstBmp) {
        DeleteObject(m_dstBmp);
        m_dstBmp = nullptr;
    }
    if (m_dstDc) {
        DeleteDC(m_dstDc);
        m_dstDc = nullptr;
    }
    m_dstBits = nullptr;
    m_allocatedSize = 0;

    if (m_overlayHwnd && IsWindow(m_overlayHwnd)) {
        DestroyWindow(m_overlayHwnd);
    }
    m_overlayHwnd = nullptr;

    m_samples.clear();
    m_shakingActive = false;
    m_shakeStartMs = 0;
    m_state = AnimState::Idle;
    m_currentScale = 0.0;

    if (m_enabled && m_logger) {
        m_logger->Log(L"CursorShakeFinder disabled");
    }
    m_enabled = false;
}

LRESULT CALLBACK CursorShakeFinder::LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && wParam == WM_MOUSEMOVE && s_instance) {
        const auto* ms = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
        s_instance->HandleMouseMove(ms->pt.x, ms->pt.y, ms->time);
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

LRESULT CALLBACK CursorShakeFinder::OverlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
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

void CursorShakeFinder::HandleMouseMove(int x, int y, DWORD timeMs) {
    m_lastCursorX = x;
    m_lastCursorY = y;

    m_samples.push_back(Sample{ x, y, timeMs });
    while (!m_samples.empty() && (timeMs - m_samples.front().timeMs) > kShakeWindowMs) {
        m_samples.erase(m_samples.begin());
    }

    if (m_samples.size() < 4) {
        return;
    }

    int reversals = 0;
    int totalDist = 0;
    int prevDir = 0;
    int anchorX = m_samples.front().x;

    for (size_t i = 1; i < m_samples.size(); ++i) {
        const int dx = m_samples[i].x - m_samples[i - 1].x;
        const int dy = m_samples[i].y - m_samples[i - 1].y;
        totalDist += std::abs(dx) + std::abs(dy);

        const int segDx = m_samples[i].x - anchorX;
        if (std::abs(segDx) >= kMinSegmentPx) {
            const int dir = (segDx > 0) ? 1 : -1;
            if (prevDir != 0 && dir != prevDir) {
                ++reversals;
            }
            prevDir = dir;
            anchorX = m_samples[i].x;
        }
    }

    if (reversals >= kMinDirectionReversals && totalDist >= kMinCumulativeDistPx) {
        if (!m_shakingActive) {
            m_shakingActive = true;
            m_shakeStartMs = timeMs;
        }
        m_lastShakeMs = timeMs;

        const bool heldLongEnough = (timeMs - m_shakeStartMs) >= m_triggerMs;
        if (m_state == AnimState::Idle) {
            if (heldLongEnough) {
                EnsureBaseBall();
                m_state = AnimState::Growing;
                m_phaseStartMs = timeMs;
                m_currentScale = 0.05;
                StartTimer();
                RenderAtScale(m_currentScale, x, y);
            }
        } else if (m_state == AnimState::Shrinking) {
            m_state = AnimState::Growing;
            m_phaseStartMs = timeMs;
        }
    } else if (m_shakingActive && (timeMs - m_lastShakeMs) > kShakeWindowMs) {
        m_shakingActive = false;
    }
}

bool CursorShakeFinder::EnsureWindowClass() {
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
    wc.lpszClassName = kCursorOverlayClass;

    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }
    m_classRegistered = true;
    return true;
}

bool CursorShakeFinder::EnsureOverlay() {
    if (m_overlayHwnd && IsWindow(m_overlayHwnd)) {
        return true;
    }
    if (!EnsureWindowClass()) {
        return false;
    }

    const int ballSize = static_cast<int>(m_ballSizePx);
    m_overlayHwnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kCursorOverlayClass,
        L"",
        WS_POPUP,
        0, 0, ballSize, ballSize,
        nullptr,
        nullptr,
        m_hInstance,
        nullptr);
    return m_overlayHwnd != nullptr;
}

void CursorShakeFinder::EnsureBaseBall() {
    const int ballSize = static_cast<int>(m_ballSizePx);
    if (m_hasBaseBall && m_allocatedSize == ballSize && m_srcDc && m_srcBmp && m_dstDc && m_dstBmp) {
        return;
    }

    if (m_allocatedSize != ballSize) {
        if (m_srcDc && m_srcOldBmp) { SelectObject(m_srcDc, m_srcOldBmp); m_srcOldBmp = nullptr; }
        if (m_srcBmp) { DeleteObject(m_srcBmp); m_srcBmp = nullptr; }
        if (m_srcDc) { DeleteDC(m_srcDc); m_srcDc = nullptr; }
        if (m_dstDc && m_dstOldBmp) { SelectObject(m_dstDc, m_dstOldBmp); m_dstOldBmp = nullptr; }
        if (m_dstBmp) { DeleteObject(m_dstBmp); m_dstBmp = nullptr; }
        if (m_dstDc) { DeleteDC(m_dstDc); m_dstDc = nullptr; }
        m_dstBits = nullptr;
        m_allocatedSize = 0;
    }

    HDC screenDc = GetDC(nullptr);
    if (!screenDc) {
        return;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = ballSize;
    bmi.bmiHeader.biHeight = -ballSize; // top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* srcBits = nullptr;
    if (!m_srcDc || !m_srcBmp) {
        m_srcDc = CreateCompatibleDC(screenDc);
        m_srcBmp = m_srcDc ? CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &srcBits, nullptr, 0) : nullptr;
        if (m_srcDc && m_srcBmp) {
            m_srcOldBmp = SelectObject(m_srcDc, m_srcBmp);
        }
    } else {
        BITMAP bm{};
        if (GetObjectW(m_srcBmp, sizeof(bm), &bm)) {
            srcBits = bm.bmBits;
        }
    }

    if (srcBits) {
        auto* px = static_cast<uint32_t*>(srcBits);
        const double cx = (ballSize - 1) * 0.5;
        const double cy = (ballSize - 1) * 0.5;
        const double radius = ballSize * 0.5;

        const double baseR = static_cast<double>((m_ballColorRgb >> 16) & 0xFFu);
        const double baseG = static_cast<double>((m_ballColorRgb >> 8) & 0xFFu);
        const double baseB = static_cast<double>(m_ballColorRgb & 0xFFu);

        for (int y = 0; y < ballSize; ++y) {
            for (int x = 0; x < ballSize; ++x) {
                const double d = std::hypot(static_cast<double>(x) - cx, static_cast<double>(y) - cy) / radius;
                if (d >= 1.0) {
                    px[static_cast<size_t>(y) * ballSize + x] = 0;
                    continue;
                }

                const double falloff = std::clamp(1.0 - d, 0.0, 1.0);
                const double alphaD = std::pow(falloff, 2.2) * 230.0;
                const uint32_t a = static_cast<uint32_t>(std::clamp(static_cast<int>(std::round(alphaD)), 0, 255));

                // Brighten the core slightly toward white: lerp(color, 255, 0.35 * (1 - d)).
                const double mix = 0.35 * falloff;
                const double rCol = baseR + (255.0 - baseR) * mix;
                const double gCol = baseG + (255.0 - baseG) * mix;
                const double bCol = baseB + (255.0 - baseB) * mix;

                const double aNorm = static_cast<double>(a) / 255.0;
                const uint32_t r = static_cast<uint32_t>(std::clamp(static_cast<int>(std::round(rCol * aNorm)), 0, static_cast<int>(a)));
                const uint32_t g = static_cast<uint32_t>(std::clamp(static_cast<int>(std::round(gCol * aNorm)), 0, static_cast<int>(a)));
                const uint32_t b = static_cast<uint32_t>(std::clamp(static_cast<int>(std::round(bCol * aNorm)), 0, static_cast<int>(a)));

                px[static_cast<size_t>(y) * ballSize + x] = (a << 24) | (r << 16) | (g << 8) | b;
            }
        }
    }

    if (!m_dstDc || !m_dstBmp) {
        m_dstDc = CreateCompatibleDC(screenDc);
        m_dstBmp = m_dstDc ? CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &m_dstBits, nullptr, 0) : nullptr;
        if (m_dstDc && m_dstBmp) {
            m_dstOldBmp = SelectObject(m_dstDc, m_dstBmp);
        }
    }

    ReleaseDC(nullptr, screenDc);
    m_allocatedSize = (m_srcDc && m_srcBmp && m_dstDc && m_dstBmp && m_dstBits) ? ballSize : 0;
    m_hasBaseBall = (m_allocatedSize == ballSize);
}

void CursorShakeFinder::RenderAtScale(double scale, int cursorX, int cursorY) {
    if (!EnsureOverlay()) {
        return;
    }
    EnsureBaseBall();
    if (!m_hasBaseBall) {
        return;
    }

    const int ballSize = m_allocatedSize;
    const int drawSize = std::clamp(static_cast<int>(std::round(ballSize * scale)), 1, ballSize);
    const int offset = (ballSize - drawSize) / 2;

    ZeroMemory(m_dstBits, static_cast<size_t>(ballSize) * ballSize * 4);

    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.BlendFlags = 0;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;

    SetStretchBltMode(m_dstDc, HALFTONE);
    SetBrushOrgEx(m_dstDc, 0, 0, nullptr);
    AlphaBlend(m_dstDc, offset, offset, drawSize, drawSize, m_srcDc, 0, 0, ballSize, ballSize, bf);

    POINT ptDst{ cursorX - ballSize / 2, cursorY - ballSize / 2 };
    SIZE sz{ ballSize, ballSize };
    POINT ptSrc{ 0, 0 };

    HDC screenDc = GetDC(nullptr);
    if (screenDc) {
        UpdateLayeredWindow(m_overlayHwnd, screenDc, &ptDst, &sz, m_dstDc, &ptSrc, 0, &bf, ULW_ALPHA);
        ReleaseDC(nullptr, screenDc);
    }

    SetWindowPos(m_overlayHwnd, HWND_TOPMOST, ptDst.x, ptDst.y, ballSize, ballSize,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void CursorShakeFinder::Tick() {
    if (m_state == AnimState::Idle) {
        StopTimer();
        HideOverlay();
        return;
    }

    const DWORD now = GetTickCount();
    switch (m_state) {
    case AnimState::Growing: {
        const double t = static_cast<double>(now - m_phaseStartMs) / static_cast<double>(kGrowDurationMs);
        if (t >= 1.0) {
            m_currentScale = 1.0;
            m_state = AnimState::Holding;
        } else {
            m_currentScale = EaseOutCubic(t);
        }
        RenderAtScale(m_currentScale, m_lastCursorX, m_lastCursorY);
        break;
    }
    case AnimState::Holding: {
        m_currentScale = 1.0;
        RenderAtScale(m_currentScale, m_lastCursorX, m_lastCursorY);
        if ((now - m_lastShakeMs) >= m_holdMs) {
            m_state = AnimState::Shrinking;
            m_phaseStartMs = now;
        }
        break;
    }
    case AnimState::Shrinking: {
        const double t = static_cast<double>(now - m_phaseStartMs) / static_cast<double>(kShrinkDurationMs);
        if (t >= 1.0) {
            m_currentScale = 0.0;
            m_state = AnimState::Idle;
            StopTimer();
            HideOverlay();
        } else {
            m_currentScale = 1.0 - EaseInCubic(t);
            RenderAtScale(m_currentScale, m_lastCursorX, m_lastCursorY);
        }
        break;
    }
    case AnimState::Idle:
    default:
        StopTimer();
        HideOverlay();
        break;
    }
}

void CursorShakeFinder::StartTimer() {
    if (!m_timerActive && m_timerOwnerHwnd && IsWindow(m_timerOwnerHwnd)) {
        if (SetTimer(m_timerOwnerHwnd, kTimerId, kAnimIntervalMs, nullptr) != 0) {
            m_timerActive = true;
        }
    }
}

void CursorShakeFinder::StopTimer() {
    if (m_timerActive && m_timerOwnerHwnd && IsWindow(m_timerOwnerHwnd)) {
        KillTimer(m_timerOwnerHwnd, kTimerId);
    }
    m_timerActive = false;
}

void CursorShakeFinder::HideOverlay() {
    if (m_overlayHwnd && IsWindow(m_overlayHwnd)) {
        ShowWindow(m_overlayHwnd, SW_HIDE);
    }
}

} // namespace fixtb
