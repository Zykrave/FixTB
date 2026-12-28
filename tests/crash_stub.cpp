#include <windows.h>

// Deliberate startup-crash test stub: exits immediately without signaling any
// health event so rollback logic can be verified against both portable and installed layouts.
int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR lpCmdLine, int) {
    if (lpCmdLine && wcsstr(lpCmdLine, L"--health-event=")) {
        // Pretend to crash on startup before signaling healthy.
        return 1;
    }
    return 0;
}
