#pragma once

#include <windows.h>
#include <cstdint>
#include <functional>
#include <vector>

namespace fixtb {

struct TaskbarMonitorInfo {
    HWND taskbarHwnd = nullptr;
    HMONITOR monitor = nullptr;
    bool isPrimary = false;
    bool isMaximized = false;
    const wchar_t* maxReason = L"none";
    float widthDip = 0.0f;
    float heightDip = 0.0f;
};

class MonitorTracker {
public:
    using StateChangedCallback = std::function<void(const std::vector<TaskbarMonitorInfo>&)>;

    MonitorTracker() = default;
    ~MonitorTracker();

    bool Start(HWND ownerHwnd, StateChangedCallback onChanged);
    void Stop();

    void RefreshMonitors();
    void RecalculateMaximizedState(bool forceCallback = false, HWND excludeHwnd = nullptr);
    void HandleSettleTimer();

    static constexpr UINT_PTR kSettleTimerId = 42;

    const std::vector<TaskbarMonitorInfo>& GetMonitors() const { return m_monitors; }

private:
    static void CALLBACK WinEventProc(
        HWINEVENTHOOK hook,
        DWORD event,
        HWND hwnd,
        LONG idObject,
        LONG idChild,
        DWORD eventThread,
        DWORD eventTime);

    void HandleWinEvent(DWORD event, HWND hwnd, LONG idObject, LONG idChild);
    void ScheduleSettleCheck();
    static bool IsRelevantMaximizedWindow(HWND hwnd);

    static MonitorTracker* s_instance;

    HWND m_ownerHwnd = nullptr;
    StateChangedCallback m_callback;
    std::vector<TaskbarMonitorInfo> m_monitors;
    std::vector<HWINEVENTHOOK> m_hooks;
};

} // namespace fixtb
