#include "injector.hpp"

#include "ipc_protocol.hpp"
#include "logger.hpp"

namespace fixtb {
namespace {

using InitializeXamlDiagnosticsExFn = HRESULT(WINAPI*)(
    LPCWSTR endPointName,
    DWORD pid,
    LPCWSTR wszDllXamlDiagnostics,
    LPCWSTR wszTapDllName,
    CLSID tapClsid,
    LPCWSTR wszInitializationData);

} // namespace

std::wstring ExplorerInjector::GetTapDllPath() {
    wchar_t exePath[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(nullptr, exePath, _countof(exePath));
    std::wstring path(exePath, len);
    const size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        path.resize(slash + 1);
    } else {
        path.clear();
    }
    path += L"FixTB.ExplorerTap.dll";
    return path;
}

DWORD ExplorerInjector::FindExplorerPid() {
    HWND taskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!taskbar) {
        return 0;
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(taskbar, &pid);
    return pid;
}

HRESULT ExplorerInjector::Inject(DWORD explorerPid, const std::wstring& tapDllPath, BoundedLogger& logger) {
    if (explorerPid == 0) {
        return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    }

    if (GetFileAttributesW(tapDllPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        logger.Log(L"Tap DLL not found at %s", tapDllPath.c_str());
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    }

    HMODULE xamlModule = LoadLibraryW(L"Windows.UI.Xaml.dll");
    if (!xamlModule) {
        const DWORD err = GetLastError();
        logger.Log(L"LoadLibraryW(Windows.UI.Xaml.dll) failed: %lu", err);
        return HRESULT_FROM_WIN32(err);
    }

    auto initFn = reinterpret_cast<InitializeXamlDiagnosticsExFn>(
        GetProcAddress(xamlModule, "InitializeXamlDiagnosticsEx"));
    if (!initFn) {
        const DWORD err = GetLastError();
        logger.Log(L"GetProcAddress(InitializeXamlDiagnosticsEx) failed: %lu", err);
        FreeLibrary(xamlModule);
        return HRESULT_FROM_WIN32(err);
    }

    logger.Log(L"Calling InitializeXamlDiagnosticsEx for explorer pid=%lu", explorerPid);
    const HRESULT hr = initFn(
        L"VisualDiagConnection1",
        explorerPid,
        nullptr,
        tapDllPath.c_str(),
        kTapClsid,
        nullptr);

    FreeLibrary(xamlModule);
    logger.Log(L"InitializeXamlDiagnosticsEx returned 0x%08X", static_cast<unsigned int>(hr));
    return hr;
}

} // namespace fixtb
