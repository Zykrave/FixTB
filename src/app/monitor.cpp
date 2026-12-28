#include "monitor.hpp"

#include <dwmapi.h>
#include <unordered_set>

namespace fixtb {

MonitorTracker* MonitorTracker::s_instance = nullptr;

namespace {

bool IsWindowCloaked(HWND hwnd) {
    DWORD cloaked = 0;
    const HRESULT hr = DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    return SUCCEEDED(hr) && cloaked != 0;
}

float GetScaleForWindow(HWND hwnd) {
    const UINT dpi = GetDpiForWindow(hwnd);
    if (dpi == 0) {
        return 1.0f;
    }
    return static_cast<float>(dpi) / 96.0f;
}

void AddTaskbarWindow(HWND hwnd, bool isPrimary, std::vector<TaskbarMonitorInfo>& out) {
    if (!IsWindow(hwnd)) {
        return;
    }
    RECT rc{};
    if (!GetWindowRect(hwnd, &rc)) {
        return;
    }
    const float scale = GetScaleForWindow(hwnd);
    TaskbarMonitorInfo info{};
    info.taskbarHwnd = hwnd;
    info.monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    info.isPrimary = isPrimary;
    info.widthDip = static_cast<float>(rc.right - rc.left) / scale;
    info.heightDip = static_cast<float>(rc.bottom - rc.top) / scale;
    out.push_back(info);
}

BOOL CALLBACK EnumSecondaryTaskbarProc(HWND hwnd, LPARAM lParam) {
    wchar_t cls[64]{};
    if (GetClassNameW(hwnd, cls, _countof(cls)) > 0) {
        if (wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0) {
            auto* out = reinterpret_cast<std::vector<TaskbarMonitorInfo>*>(lParam);
            AddTaskbarWindow(hwnd, false, *out);
        }
    }
    return TRUE;
}

struct EnumMaxContext {
    std::unordered_set<HMONITOR> maximizedMonitors;
    HWND excludeHwnd = nullptr;
};

BOOL CALLBACK EnumWindowsForMaxProc(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<EnumMaxContext*>(lParam);
    if (ctx->excludeHwnd && hwnd == ctx->excludeHwnd) {
        return TRUE;
    }
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) {
        return TRUE;
    }
    if (GetAncestor(hwnd, GA_ROOT) != hwnd) {
        return TRUE;
    }

    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((exStyle & WS_EX_TOOLWINDOW) != 0) {
        return TRUE;
    }

    if (!IsZoomed(hwnd)) {
        return TRUE;
    }

    if (IsWindowCloaked(hwnd)) {
        return TRUE;
    }

    RECT rc{};
    if (!GetWindowRect(hwnd, &rc) || (rc.right - rc.left) <= 0 || (rc.bottom - rc.top) <= 0) {
        return TRUE;
    }

    // Ignore shell desktop windows if any ever report zoomed
    wchar_t cls[64]{};
    if (GetClassNameW(hwnd, cls, _countof(cls)) > 0) {
        if (wcscmp(cls, L"Progman") == 0 ||
            wcscmp(cls, L"WorkerW") == 0 ||
            wcscmp(cls, L"Shell_TrayWnd") == 0 ||
            wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0) {
            return TRUE;
        }
    }

    const HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    if (mon) {
        ctx->maximizedMonitors.insert(mon);
    }
    return TRUE;
}

} // namespace

MonitorTracker::~MonitorTracker() {
    Stop();
}

bool MonitorTracker::Start(StateChangedCallback onChanged) {
    Stop();
    m_callback = std::move(onChanged);
    s_instance = this;

    RefreshMonitors();

    const DWORD flags = WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS;

    auto installHook = [&](DWORD eventMin, DWORD eventMax) {
        HWINEVENTHOOK h = SetWinEventHook(eventMin, eventMax, nullptr, &MonitorTracker::WinEventProc, 0, 0, flags);
        if (h) {
            m_hooks.push_back(h);
        }
    };

    // Foreground, minimize/restore
    installHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND);
    installHook(EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND);

    // Destroy, show, hide, location changes (maximize/unmaximize)
    installHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_HIDE);
    installHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE);

    // Virtual desktop switching and cloaked UWP/system windows
    installHook(EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED);

    return !m_hooks.empty();
}

void MonitorTracker::Stop() {
    for (HWINEVENTHOOK h : m_hooks) {
        UnhookWinEvent(h);
    }
    m_hooks.clear();
    if (s_instance == this) {
        s_instance = nullptr;
    }
}

void MonitorTracker::RefreshMonitors() {
    std::vector<TaskbarMonitorInfo> found;
    if (HWND primary = FindWindowW(L"Shell_TrayWnd", nullptr)) {
        AddTaskbarWindow(primary, true, found);
    }
    EnumWindows(EnumSecondaryTaskbarProc, reinterpret_cast<LPARAM>(&found));

    m_monitors = std::move(found);
    RecalculateMaximizedState(true);
}

void MonitorTracker::RecalculateMaximizedState(bool forceCallback, HWND excludeHwnd) {
    EnumMaxContext ctx;
    ctx.excludeHwnd = excludeHwnd;
    EnumWindows(EnumWindowsForMaxProc, reinterpret_cast<LPARAM>(&ctx));

    bool changed = forceCallback;
    for (auto& info : m_monitors) {
        const bool nowMax = (info.monitor != nullptr) &&
                            (ctx.maximizedMonitors.find(info.monitor) != ctx.maximizedMonitors.end());
        if (info.isMaximized != nowMax) {
            info.isMaximized = nowMax;
            changed = true;
        }
    }

    if (changed && m_callback) {
        m_callback(m_monitors);
    }
}

bool MonitorTracker::IsRelevantMaximizedWindow(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) {
        return false;
    }
    if (GetAncestor(hwnd, GA_ROOT) != hwnd) {
        return false;
    }
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    if ((style & WS_CHILD) != 0) {
        return false;
    }
    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((exStyle & WS_EX_TOOLWINDOW) != 0) {
        return false;
    }
    return true;
}

void CALLBACK MonitorTracker::WinEventProc(
    HWINEVENTHOOK /*hook*/,
    DWORD event,
    HWND hwnd,
    LONG idObject,
    LONG idChild,
    DWORD /*eventThread*/,
    DWORD /*eventTime*/) {
    if (s_instance) {
        s_instance->HandleWinEvent(event, hwnd, idObject, idChild);
    }
}

void MonitorTracker::HandleWinEvent(DWORD event, HWND hwnd, LONG idObject, LONG idChild) {
    if (idObject != OBJID_WINDOW || idChild != CHILDID_SELF) {
        return;
    }

    if (event == EVENT_OBJECT_DESTROY) {
        RecalculateMaximizedState(false, hwnd);
        return;
    }

    if (!IsRelevantMaximizedWindow(hwnd)) {
        return;
    }

    if (event == EVENT_SYSTEM_MINIMIZESTART ||
        event == EVENT_OBJECT_HIDE ||
        event == EVENT_OBJECT_CLOAKED) {
        // Windows may fire these before updating IsIconic/IsWindowVisible/DWMWA_CLOAKED,
        // so exclude the transitioning window immediately.
        RecalculateMaximizedState(false, hwnd);
        return;
    }

    if (event == EVENT_OBJECT_LOCATIONCHANGE) {
        // Quick guard: ignore invisible/minimized location updates
        if (!IsWindowVisible(hwnd) && !IsIconic(hwnd)) {
            return;
        }
    }

    RecalculateMaximizedState(false, nullptr);
}

} // namespace fixtb
