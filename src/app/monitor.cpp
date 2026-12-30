#include "monitor.hpp"

#include <dwmapi.h>
#include <algorithm>
#include <cstdlib>
#include <unordered_map>
#include <unordered_set>
#include <utility>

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

bool IsIgnoredShellWindow(HWND hwnd) {
    wchar_t cls[64]{};
    if (GetClassNameW(hwnd, cls, _countof(cls)) <= 0) {
        return false;
    }
    if (wcscmp(cls, L"Progman") == 0 ||
        wcscmp(cls, L"WorkerW") == 0 ||
        wcscmp(cls, L"Shell_TrayWnd") == 0 ||
        wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0 ||
        wcscmp(cls, L"Windows.UI.Core.CoreWindow") == 0) {
        return true;
    }
    return false;
}

bool IsFullscreenOnMonitor(HWND hwnd, HMONITOR mon, const RECT& rc) {
    if (!mon) {
        return false;
    }
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) {
        return false;
    }
    return rc.left <= mi.rcMonitor.left &&
           rc.top <= mi.rcMonitor.top &&
           rc.right >= mi.rcMonitor.right &&
           rc.bottom >= mi.rcMonitor.bottom;
}

struct EnumMaxContext {
    std::unordered_map<HMONITOR, const wchar_t*> maxReasons;
    std::unordered_map<HMONITOR, std::vector<std::pair<LONG, LONG>>> snappedIntervals;
    HWND excludeHwnd = nullptr;
    DWORD ownPid = 0;
};

bool HasSnappedFullWidthCoverage(
    HMONITOR mon,
    std::vector<std::pair<LONG, LONG>>& intervals) {
    if (!mon || intervals.empty()) {
        return false;
    }

    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) {
        return false;
    }
    const LONG workW = mi.rcWork.right - mi.rcWork.left;
    if (workW <= 0) {
        return false;
    }

    std::sort(intervals.begin(), intervals.end(),
              [](const auto& a, const auto& b) {
                  return a.first < b.first || (a.first == b.first && a.second < b.second);
              });

    LONG mergedStart = intervals[0].first;
    LONG mergedEnd = intervals[0].second;
    LONGLONG covered = 0;

    for (size_t i = 1; i < intervals.size(); ++i) {
        if (intervals[i].first <= mergedEnd) {
            if (intervals[i].second > mergedEnd) {
                mergedEnd = intervals[i].second;
            }
        } else {
            covered += (mergedEnd - mergedStart);
            mergedStart = intervals[i].first;
            mergedEnd = intervals[i].second;
        }
    }
    covered += (mergedEnd - mergedStart);

    return (covered * 100) >= (static_cast<LONGLONG>(workW) * 88);
}

BOOL CALLBACK EnumWindowsForMaxProc(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<EnumMaxContext*>(lParam);
    if (ctx->excludeHwnd && hwnd == ctx->excludeHwnd) {
        return TRUE;
    }
    if (ctx->ownPid != 0) {
        DWORD winPid = 0;
        GetWindowThreadProcessId(hwnd, &winPid);
        if (winPid == ctx->ownPid) {
            return TRUE;
        }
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

    if (IsIgnoredShellWindow(hwnd)) {
        return TRUE;
    }

    if (IsWindowCloaked(hwnd)) {
        return TRUE;
    }

    RECT rc{};
    if (!GetWindowRect(hwnd, &rc) || (rc.right - rc.left) <= 0 || (rc.bottom - rc.top) <= 0) {
        return TRUE;
    }

    const HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    if (!mon) {
        return TRUE;
    }

    if (IsZoomed(hwnd)) {
        ctx->maxReasons[mon] = L"zoomed";
        return TRUE;
    }
    if (IsFullscreenOnMonitor(hwnd, mon, rc)) {
        ctx->maxReasons[mon] = L"fullscreen";
        return TRUE;
    }

    // Collect tall windows whose bottom reaches near the taskbar/work-area edge for side-by-side snap coverage.
    if (ctx->maxReasons.find(mon) == ctx->maxReasons.end()) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(mon, &mi)) {
            RECT frameRc = rc;
            RECT dwmRc{};
            if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &dwmRc, sizeof(dwmRc))) &&
                (dwmRc.right - dwmRc.left) > 0 && (dwmRc.bottom - dwmRc.top) > 0) {
                frameRc = dwmRc;
            }

            const LONG workH = mi.rcWork.bottom - mi.rcWork.top;
            const LONG winH = frameRc.bottom - frameRc.top;
            if (workH > 0 && winH > 0 &&
                std::abs(frameRc.bottom - mi.rcWork.bottom) <= 32 &&
                (static_cast<LONGLONG>(winH) * 100) >= (static_cast<LONGLONG>(workH) * 75)) {
                const LONG left = std::max(frameRc.left, mi.rcWork.left);
                const LONG right = std::min(frameRc.right, mi.rcWork.right);
                if (right > left) {
                    ctx->snappedIntervals[mon].emplace_back(left, right);
                }
            }
        }
    }
    return TRUE;
}

} // namespace

MonitorTracker::~MonitorTracker() {
    Stop();
}

bool MonitorTracker::Start(HWND ownerHwnd, StateChangedCallback onChanged) {
    Stop();
    m_ownerHwnd = ownerHwnd;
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

    // Foreground, minimize/restore, move/size end (snap layouts / drag to edge)
    installHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND);
    installHook(EVENT_SYSTEM_MOVESIZEEND, EVENT_SYSTEM_MOVESIZEEND);
    installHook(EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND);

    // Destroy, show, hide, location changes (maximize/unmaximize)
    installHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_HIDE);
    installHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE);

    // Virtual desktop switching and cloaked UWP/system windows
    installHook(EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED);

    return !m_hooks.empty();
}

void MonitorTracker::Stop() {
    if (m_ownerHwnd) {
        KillTimer(m_ownerHwnd, kSettleTimerId);
    }
    for (HWINEVENTHOOK h : m_hooks) {
        UnhookWinEvent(h);
    }
    m_hooks.clear();
    if (s_instance == this) {
        s_instance = nullptr;
    }
}

void MonitorTracker::ScheduleSettleCheck() {
    // Single one-shot timer (not a polling loop) so animations that finish
    // after the initial WinEvent always settle to the exact right state.
    if (m_ownerHwnd) {
        SetTimer(m_ownerHwnd, kSettleTimerId, 120, nullptr);
    }
}

void MonitorTracker::HandleSettleTimer() {
    if (m_ownerHwnd) {
        KillTimer(m_ownerHwnd, kSettleTimerId);
    }
    RecalculateMaximizedState(false, nullptr);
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
    ctx.ownPid = GetCurrentProcessId();
    EnumWindows(EnumWindowsForMaxProc, reinterpret_cast<LPARAM>(&ctx));

    for (auto& kv : ctx.snappedIntervals) {
        if (ctx.maxReasons.find(kv.first) == ctx.maxReasons.end() &&
            HasSnappedFullWidthCoverage(kv.first, kv.second)) {
            ctx.maxReasons[kv.first] = L"snapped";
        }
    }

    bool changed = forceCallback;
    for (auto& info : m_monitors) {
        const auto it = (info.monitor != nullptr) ? ctx.maxReasons.find(info.monitor) : ctx.maxReasons.end();
        const bool nowMax = (it != ctx.maxReasons.end());
        const wchar_t* newReason = nowMax ? it->second : L"none";
        if (info.isMaximized != nowMax) {
            info.isMaximized = nowMax;
            info.maxReason = newReason;
            changed = true;
        } else {
            info.maxReason = newReason;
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

    // Never drop foreground/destroy/minimize/cloak transitions even for tool/shell windows
    // (e.g., pressing Win+D or switching focus to the desktop/taskbar).
    if (event == EVENT_OBJECT_DESTROY ||
        event == EVENT_SYSTEM_MINIMIZESTART ||
        event == EVENT_OBJECT_HIDE ||
        event == EVENT_OBJECT_CLOAKED) {
        RecalculateMaximizedState(false, hwnd);
        ScheduleSettleCheck();
        return;
    }

    if (event == EVENT_SYSTEM_FOREGROUND ||
        event == EVENT_SYSTEM_MOVESIZEEND ||
        event == EVENT_SYSTEM_MINIMIZEEND ||
        event == EVENT_OBJECT_UNCLOAKED ||
        event == EVENT_OBJECT_SHOW) {
        RecalculateMaximizedState(false, nullptr);
        ScheduleSettleCheck();
        return;
    }

    if (!IsRelevantMaximizedWindow(hwnd)) {
        return;
    }

    if (event == EVENT_OBJECT_LOCATIONCHANGE) {
        if (!IsWindowVisible(hwnd) && !IsIconic(hwnd)) {
            return;
        }
    }

    RecalculateMaximizedState(false, nullptr);
    ScheduleSettleCheck();
}

} // namespace fixtb
