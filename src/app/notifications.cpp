#include "notifications.hpp"
#include "logger.hpp"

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
    if (!m_showHook) {
        m_showHook = SetWinEventHook(
            EVENT_OBJECT_SHOW,
            EVENT_OBJECT_SHOW,
            nullptr,
            &NotificationPlacer::WinEventProc,
            0, 0,
            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
    if (!m_moveHook) {
        m_moveHook = SetWinEventHook(
            EVENT_OBJECT_LOCATIONCHANGE,
            EVENT_OBJECT_LOCATIONCHANGE,
            nullptr,
            &NotificationPlacer::WinEventProc,
            0, 0,
            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
}

void NotificationPlacer::Stop() {
    if (m_showHook) {
        UnhookWinEvent(m_showHook);
        m_showHook = nullptr;
    }
    if (m_moveHook) {
        UnhookWinEvent(m_moveHook);
        m_moveHook = nullptr;
    }
    if (s_instance == this) {
        s_instance = nullptr;
    }
}

bool NotificationPlacer::IsToastWindow(HWND hwnd) {
    if (!hwnd || !IsWindowVisible(hwnd) || IsZoomed(hwnd) || IsIconic(hwnd)) {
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
    if (!IsToastWindow(hwnd)) {
        return;
    }

    if (event == EVENT_OBJECT_LOCATIONCHANGE && hwnd == m_lastAnimatedHwnd) {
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
    const int margin = (dpi > 0) ? MulDiv(12, static_cast<int>(dpi), 96) : 12;

    int x = mi.rcWork.right - w - margin;
    int y = mi.rcWork.bottom - h - margin;

    switch (m_corner) {
    case NotifyCorner::TopLeft:
        x = mi.rcWork.left + margin;
        y = mi.rcWork.top + margin;
        break;
    case NotifyCorner::TopRight:
        x = mi.rcWork.right - w - margin;
        y = mi.rcWork.top + margin;
        break;
    case NotifyCorner::BottomLeft:
        x = mi.rcWork.left + margin;
        y = mi.rcWork.bottom - h - margin;
        break;
    case NotifyCorner::BottomRight:
        x = mi.rcWork.right - w - margin;
        y = mi.rcWork.bottom - h - margin;
        break;
    case NotifyCorner::Default:
    default:
        return;
    }

    if (rc.left == x && rc.top == y) {
        return;
    }

    NotifyAnimation effective = m_animation;
    if (effective == NotifyAnimation::Auto) {
        effective = (m_corner == NotifyCorner::TopLeft || m_corner == NotifyCorner::BottomLeft)
            ? NotifyAnimation::FromLeft
            : NotifyAnimation::FromRight;
    }

    if (event == EVENT_OBJECT_SHOW && effective != NotifyAnimation::None) {
        int startX = x;
        int startY = y;
        const int offscreenPad = (dpi > 0) ? MulDiv(16, static_cast<int>(dpi), 96) : 16;

        switch (effective) {
        case NotifyAnimation::FromLeft:   startX = mi.rcWork.left - w - offscreenPad; break;
        case NotifyAnimation::FromRight:  startX = mi.rcWork.right + offscreenPad;    break;
        case NotifyAnimation::FromTop:    startY = mi.rcWork.top - h - offscreenPad;  break;
        case NotifyAnimation::FromBottom: startY = mi.rcWork.bottom + offscreenPad;   break;
        default: break;
        }

        m_lastAnimatedHwnd = hwnd;
        m_repositioning = true;
        SetWindowPos(hwnd, nullptr, startX, startY, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        m_repositioning = false;

        // One-shot smooth ease-out slide thread (exits after ~180 ms; zero idle overhead).
        std::thread([hwnd, startX, startY, x, y]() {
            constexpr int kSteps = 12;
            constexpr DWORD kFrameMs = 15;
            for (int i = 1; i <= kSteps; ++i) {
                if (!IsWindow(hwnd) || !IsWindowVisible(hwnd)) {
                    return;
                }
                const float t = static_cast<float>(i) / static_cast<float>(kSteps);
                const float inv = 1.0f - t;
                const float eased = 1.0f - inv * inv * inv; // cubic ease-out
                const int cx = startX + static_cast<int>(std::round((x - startX) * eased));
                const int cy = startY + static_cast<int>(std::round((y - startY) * eased));
                SetWindowPos(hwnd, nullptr, cx, cy, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                if (i < kSteps) {
                    Sleep(kFrameMs);
                }
            }
        }).detach();
    } else {
        m_repositioning = true;
        SetWindowPos(hwnd, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        m_repositioning = false;
    }

    if (m_logger) {
        m_logger->Log(L"Repositioned toast notification to (%d, %d) corner=%u anim=%u",
                      x, y,
                      static_cast<unsigned int>(m_corner),
                      static_cast<unsigned int>(effective));
    }
}

} // namespace fixtb
