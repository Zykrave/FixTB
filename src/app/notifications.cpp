#include "notifications.hpp"
#include "logger.hpp"

#include <dwmapi.h>
#include <cmath>
#include <cwchar>
#include <thread>
#include <vector>

namespace fixtb {

NotificationPlacer* NotificationPlacer::s_instance = nullptr;

namespace {

BOOL CALLBACK CollectMonitorsProc(HMONITOR hMon, HDC /*hdc*/, LPRECT /*rc*/, LPARAM lParam) {
    auto* list = reinterpret_cast<std::vector<HMONITOR>*>(lParam);
    list->push_back(hMon);
    return TRUE;
}

bool IsShellExperienceHostProcess(HWND hwnd) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0) {
        return false;
    }

    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) {
        return false;
    }

    wchar_t path[MAX_PATH]{};
    DWORD len = _countof(path);
    const bool ok = QueryFullProcessImageNameW(proc, 0, path, &len) != FALSE;
    CloseHandle(proc);
    if (!ok) {
        return false;
    }

    const wchar_t* base = wcsrchr(path, L'\\');
    base = base ? base + 1 : path;
    return _wcsicmp(base, L"ShellExperienceHost.exe") == 0;
}

} // namespace

NotificationPlacer::~NotificationPlacer() {
    Stop();
}

void NotificationPlacer::Configure(NotifyCorner corner, NotifyMonitor monitor, NotifyAnimation animation, BoundedLogger* logger) {
    m_corner = corner;
    m_monitor = monitor;
    m_animation = animation;
    m_logger = logger;

    if (corner == NotifyCorner::Default) {
        Stop();
        return;
    }

    s_instance = this;
    const DWORD flags = WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS;
    if (!m_createHook) {
        m_createHook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_CREATE, nullptr, &NotificationPlacer::WinEventProc, 0, 0, flags);
    }
    if (!m_showHook) {
        m_showHook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr, &NotificationPlacer::WinEventProc, 0, 0, flags);
    }
    if (!m_hideHook) {
        m_hideHook = SetWinEventHook(EVENT_OBJECT_HIDE, EVENT_OBJECT_HIDE, nullptr, &NotificationPlacer::WinEventProc, 0, 0, flags);
    }
    if (!m_moveHook) {
        m_moveHook = SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, &NotificationPlacer::WinEventProc, 0, 0, flags);
    }
}

void NotificationPlacer::Stop() {
    if (m_createHook) { UnhookWinEvent(m_createHook); m_createHook = nullptr; }
    if (m_showHook)   { UnhookWinEvent(m_showHook);   m_showHook = nullptr; }
    if (m_hideHook)   { UnhookWinEvent(m_hideHook);   m_hideHook = nullptr; }
    if (m_moveHook)   { UnhookWinEvent(m_moveHook);   m_moveHook = nullptr; }
    {
        std::lock_guard<std::mutex> lock(m_animMutex);
        m_toasts.clear();
    }
    if (s_instance == this) {
        s_instance = nullptr;
    }
}

void NotificationPlacer::DisableDwmTransitions(HWND hwnd) {
    const BOOL disabled = TRUE;
    DwmSetWindowAttribute(hwnd, DWMWA_TRANSITIONS_FORCEDISABLED, &disabled, sizeof(disabled));
}

bool NotificationPlacer::IsToastWindow(HWND hwnd, bool requireVisible) {
    if (!hwnd || !IsWindow(hwnd) || IsZoomed(hwnd) || IsIconic(hwnd)) {
        return false;
    }
    if (requireVisible && !IsWindowVisible(hwnd)) {
        return false;
    }
    if (GetAncestor(hwnd, GA_ROOT) != hwnd) {
        return false;
    }

    wchar_t cls[64]{};
    if (GetClassNameW(hwnd, cls, _countof(cls)) <= 0) {
        return false;
    }
    if (wcscmp(cls, L"Windows.UI.Core.CoreWindow") != 0) {
        return false;
    }

    RECT rc{};
    if (!GetWindowRect(hwnd, &rc)) {
        return false;
    }
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    // Windows 11 toast notification bounds (avoid moving Action Center / full flyouts)
    if (w < 240 || w > 520 || h < 60 || h > 420) {
        return false;
    }

    return IsShellExperienceHostProcess(hwnd);
}

HMONITOR NotificationPlacer::ResolveTargetMonitor(NotifyMonitor target) {
    if (target == NotifyMonitor::Cursor) {
        POINT pt{};
        if (GetCursorPos(&pt)) {
            if (HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST)) {
                return mon;
            }
        }
    }

    if (target == NotifyMonitor::Secondary) {
        std::vector<HMONITOR> monitors;
        EnumDisplayMonitors(nullptr, nullptr, CollectMonitorsProc, reinterpret_cast<LPARAM>(&monitors));
        for (HMONITOR m : monitors) {
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(m, &mi) && (mi.dwFlags & MONITORINFOF_PRIMARY) == 0) {
                return m;
            }
        }
    }

    POINT origin{ 0, 0 };
    return MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
}

void NotificationPlacer::ComputePositions(
    const MONITORINFO& mi,
    int w,
    int h,
    int marginX,
    int marginY,
    NotifyAnimation effective,
    int& startX,
    int& startY,
    int& endX,
    int& endY) const {
    // Resting (end) position anchored strictly to the selected monitor's rcWork edges.
    switch (m_corner) {
    case NotifyCorner::TopLeft:
        endX = mi.rcWork.left + marginX;
        endY = mi.rcWork.top + marginY;
        break;
    case NotifyCorner::TopRight:
        endX = mi.rcWork.right - w - marginX;
        endY = mi.rcWork.top + marginY;
        break;
    case NotifyCorner::BottomLeft:
        endX = mi.rcWork.left + marginX;
        endY = mi.rcWork.bottom - h - marginY;
        break;
    case NotifyCorner::BottomRight:
    default:
        endX = mi.rcWork.right - w - marginX;
        endY = mi.rcWork.bottom - h - marginY;
        break;
    }

    // Hidden starting coordinate anchored completely off-screen outside the outer edge.
    startX = endX;
    startY = endY;
    switch (effective) {
    case NotifyAnimation::FromLeft:
        startX = mi.rcWork.left - w;
        break;
    case NotifyAnimation::FromRight:
        startX = mi.rcWork.right;
        break;
    case NotifyAnimation::FromTop:
        startY = mi.rcWork.top - h;
        break;
    case NotifyAnimation::FromBottom:
        startY = mi.rcWork.bottom;
        break;
    case NotifyAnimation::None:
    default:
        break;
    }
}

void NotificationPlacer::StartSlide(HWND hwnd, int fromX, int fromY, int toX, int toY, uint64_t gen, bool isDismiss) {
    std::thread([this, hwnd, fromX, fromY, toX, toY, gen, isDismiss]() {
        constexpr int kSteps = 14;
        constexpr DWORD kFrameMs = 13;
        for (int i = 1; i <= kSteps; ++i) {
            if (!IsWindow(hwnd)) {
                return;
            }
            if (!isDismiss) {
                std::lock_guard<std::mutex> lock(m_animMutex);
                auto it = m_toasts.find(hwnd);
                if (it == m_toasts.end() || it->second.generation != gen) {
                    return;
                }
            }

            const float t = static_cast<float>(i) / static_cast<float>(kSteps);
            const float inv = 1.0f - t;
            // Ease-out cubic for entrance; ease-in cubic for dismiss reverse slide.
            const float eased = isDismiss ? (t * t * t) : (1.0f - inv * inv * inv);
            const int cx = fromX + static_cast<int>(std::round((toX - fromX) * eased));
            const int cy = fromY + static_cast<int>(std::round((toY - fromY) * eased));
            SetWindowPos(hwnd, nullptr, cx, cy, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
            if (i < kSteps) {
                Sleep(kFrameMs);
            }
        }
    }).detach();
}

void CALLBACK NotificationPlacer::WinEventProc(
    HWINEVENTHOOK /*hook*/,
    DWORD event,
    HWND hwnd,
    LONG idObject,
    LONG idChild,
    DWORD /*eventThread*/,
    DWORD /*eventTime*/) {
    if (!s_instance || idObject != OBJID_WINDOW || idChild != CHILDID_SELF) {
        return;
    }
    s_instance->HandleWindowEvent(event, hwnd);
}

void NotificationPlacer::HandleWindowEvent(DWORD event, HWND hwnd) {
    if (m_repositioning || m_corner == NotifyCorner::Default) {
        return;
    }

    // Reverse slide on dismiss back toward Start X/Y.
    if (event == EVENT_OBJECT_HIDE) {
        ToastAnimRecord rec{};
        {
            std::lock_guard<std::mutex> lock(m_animMutex);
            auto it = m_toasts.find(hwnd);
            if (it == m_toasts.end() || it->second.dismissing) {
                return;
            }
            it->second.dismissing = true;
            it->second.generation = m_nextGen.fetch_add(1, std::memory_order_relaxed);
            rec = it->second;
            m_toasts.erase(it);
        }
        if (rec.startX != rec.endX || rec.startY != rec.endY) {
            StartSlide(hwnd, rec.endX, rec.endY, rec.startX, rec.startY, rec.generation, true);
        }
        return;
    }

    const bool isCreate = (event == EVENT_OBJECT_CREATE);
    if (!IsToastWindow(hwnd, !isCreate)) {
        return;
    }

    HMONITOR targetMon = ResolveTargetMonitor(m_monitor);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(targetMon, &mi)) {
        return;
    }

    RECT rc{};
    if (!GetWindowRect(hwnd, &rc)) {
        return;
    }
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;

    const UINT dpi = GetDpiForWindow(hwnd);
    const int marginX = (dpi > 0) ? MulDiv(12, static_cast<int>(dpi), 96) : 12;
    const int marginY = (dpi > 0) ? MulDiv(12, static_cast<int>(dpi), 96) : 12;

    NotifyAnimation effective = m_animation;
    if (effective == NotifyAnimation::Auto) {
        effective = (m_corner == NotifyCorner::TopLeft || m_corner == NotifyCorner::BottomLeft)
            ? NotifyAnimation::FromLeft
            : NotifyAnimation::FromRight;
    }

    int startX = 0, startY = 0, endX = 0, endY = 0;
    ComputePositions(mi, w, h, marginX, marginY, effective, startX, startY, endX, endY);

    // Pre-position before first frame & disable Windows' built-in toast transition
    // so it never flashes or slides in from the opposite edge.
    if (isCreate) {
        DisableDwmTransitions(hwnd);
        m_repositioning = true;
        SetWindowPos(hwnd, nullptr, startX, startY, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
        m_repositioning = false;
        return;
    }

    if (event == EVENT_OBJECT_LOCATIONCHANGE) {
        std::lock_guard<std::mutex> lock(m_animMutex);
        if (m_toasts.find(hwnd) != m_toasts.end()) {
            // Already tracking/animating this toast; ignore location noise.
            return;
        }
    }

    // Show event (or untracked toast) -> anchor off-screen at Start X/Y and slide to End X/Y.
    DisableDwmTransitions(hwnd);

    if (effective == NotifyAnimation::None) {
        m_repositioning = true;
        SetWindowPos(hwnd, nullptr, endX, endY, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
        m_repositioning = false;
        return;
    }

    const uint64_t gen = m_nextGen.fetch_add(1, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(m_animMutex);
        m_toasts[hwnd] = ToastAnimRecord{ startX, startY, endX, endY, gen, false };
    }

    m_repositioning = true;
    SetWindowPos(hwnd, nullptr, startX, startY, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
    m_repositioning = false;

    StartSlide(hwnd, startX, startY, endX, endY, gen, false);

    if (m_logger) {
        m_logger->Log(L"Toast slide (%d,%d)->(%d,%d) corner=%u anim=%u rcWork=(%ld,%ld-%ld,%ld)",
                      startX, startY, endX, endY,
                      static_cast<unsigned int>(m_corner),
                      static_cast<unsigned int>(effective),
                      mi.rcWork.left, mi.rcWork.top, mi.rcWork.right, mi.rcWork.bottom);
    }
}

} // namespace fixtb
