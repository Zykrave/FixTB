#pragma once

#include <windows.h>

namespace fixtb {

class BoundedLogger;

class TaskbarVolumeControl {
public:
    TaskbarVolumeControl() = default;
    ~TaskbarVolumeControl();

    bool SetEnabled(bool enabled, BoundedLogger* logger);
    bool IsEnabled() const { return m_hook != nullptr; }

private:
    static LRESULT CALLBACK MouseProc(int nCode, WPARAM wParam, LPARAM lParam);
    static bool IsPointOverTaskbar(POINT pt);
    static void AdjustMasterVolume(int wheelDelta);

    static HHOOK s_hook;
    static BoundedLogger* s_logger;

    HHOOK m_hook = nullptr;
};

} // namespace fixtb
