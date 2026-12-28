#include "app.hpp"
#include "ipc_protocol.hpp"
#include "updater.hpp"

#include <windows.h>
#include <objbase.h>
#include <cstdio>
#include <cwchar>

namespace {

using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);

bool GetWindowsVersion(OSVERSIONINFOW& osvi) {
    osvi = {};
    osvi.dwOSVersionInfoSize = sizeof(osvi);

    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) {
        return false;
    }
    auto fn = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"));
    if (!fn) {
        return false;
    }
    return fn(&osvi) == 0;
}

bool HasFlag(const wchar_t* cmdLine, const wchar_t* flag) {
    if (!cmdLine || !flag) {
        return false;
    }
    return wcsstr(cmdLine, flag) != nullptr;
}

std::wstring GetArgVal(const wchar_t* cmdLine, const wchar_t* key) {
    if (!cmdLine || !key) return {};
    const wchar_t* found = wcsstr(cmdLine, key);
    if (!found) return {};
    const wchar_t* start = found + wcslen(key);
    if (*start == L'"') {
        ++start;
        const wchar_t* end = wcschr(start, L'"');
        return end ? std::wstring(start, end - start) : std::wstring(start);
    }
    const wchar_t* end = start;
    while (*end != L'\0' && *end != L' ') ++end;
    return std::wstring(start, end - start);
}

void WaitForExistingExit() {
    HWND existing = FindWindowW(fixtb::kHiddenWindowClass, nullptr);
    if (!existing) {
        return;
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(existing, &pid);
    HANDLE proc = (pid != 0) ? OpenProcess(SYNCHRONIZE, FALSE, pid) : nullptr;

    const UINT exitMsg = RegisterWindowMessageW(fixtb::kRequestExitMsgName);
    PostMessageW(existing, exitMsg, 0, 0);

    if (proc) {
        WaitForSingleObject(proc, 3000);
        CloseHandle(proc);
    }
}

} // namespace

int WINAPI wWinMain(
    _In_ HINSTANCE hInstance,
    _In_opt_ HINSTANCE /*hPrevInstance*/,
    _In_ LPWSTR lpCmdLine,
    _In_ int /*nCmdShow*/) {
    // Use per-monitor DPI awareness so WH_MOUSE_LL coordinates, WindowFromPoint,
    // GetWindowRect, and SetWindowPos all share physical screen coordinates.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    if (HasFlag(lpCmdLine, L"--apply-update-helper")) {
        return fixtb::RunUpdateHelperFromCommandLine(lpCmdLine);
    }

    if (HasFlag(lpCmdLine, L"--exit")) {
        WaitForExistingExit();
        return 0;
    }

    OSVERSIONINFOW osvi{};
    if (!GetWindowsVersion(osvi) || osvi.dwMajorVersion < 10 || osvi.dwBuildNumber < fixtb::kMinWin11Build) {
        wchar_t msg[256]{};
        _snwprintf_s(
            msg,
            _countof(msg),
            _TRUNCATE,
            L"FixTB requires Windows 11 (build %u or later).\n"
            L"Detected OS version: %lu.%lu (build %lu).\n\n"
            L"No changes were made.",
            fixtb::kMinWin11Build,
            osvi.dwMajorVersion,
            osvi.dwMinorVersion,
            osvi.dwBuildNumber);
        MessageBoxW(nullptr, msg, L"FixTB - Unsupported Windows Build", MB_ICONWARNING | MB_OK);
        return 0;
    }

    const bool isStartupLaunch = HasFlag(lpCmdLine, L"--startup");

    HANDLE singleInstanceMutex = CreateMutexW(nullptr, TRUE, fixtb::kSingleInstanceMutex);
    if (!singleInstanceMutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (!isStartupLaunch) {
            if (HWND existing = FindWindowW(fixtb::kHiddenWindowClass, nullptr)) {
                const UINT showMsg = RegisterWindowMessageW(fixtb::kShowSettingsMsgName);
                PostMessageW(existing, showMsg, 0, 0);
            }
        }
        if (singleInstanceMutex) {
            CloseHandle(singleInstanceMutex);
        }
        return 0;
    }

    const HRESULT coHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool forceLogging = HasFlag(lpCmdLine, L"--log");
    const bool resetCrashGuard = HasFlag(lpCmdLine, L"--reset-crash-guard");
    const std::wstring updatedFrom = GetArgVal(lpCmdLine, L"--updated-from=");
    const std::wstring healthEventName = GetArgVal(lpCmdLine, L"--health-event=");

    int exitCode = 0;
    {
        fixtb::FixTBApp app;
        exitCode = app.Run(hInstance, forceLogging, resetCrashGuard, isStartupLaunch, updatedFrom, healthEventName);
    }

    if (SUCCEEDED(coHr)) {
        CoUninitialize();
    }
    ReleaseMutex(singleInstanceMutex);
    CloseHandle(singleInstanceMutex);
    return exitCode;
}
