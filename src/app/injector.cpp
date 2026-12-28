#include "injector.hpp"

#include "ipc_protocol.hpp"
#include "logger.hpp"
#include "resource.h"
#include "settings.hpp"

#include <cstdint>
#include <cstdio>

namespace fixtb {
namespace {

using InitializeXamlDiagnosticsExFn = HRESULT(WINAPI*)(
    LPCWSTR endPointName,
    DWORD pid,
    LPCWSTR wszDllXamlDiagnostics,
    LPCWSTR wszTapDllName,
    CLSID tapClsid,
    LPCWSTR wszInitializationData);

uint64_t Fnv1a64(const void* data, size_t size) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    uint64_t hash = 14695981039346656037ULL;
    for (size_t i = 0; i < size; ++i) {
        hash ^= bytes[i];
        hash *= 1099511628211ULL;
    }
    return hash;
}

std::wstring ExtractEmbeddedTapDll() {
    HMODULE self = GetModuleHandleW(nullptr);
    HRSRC res = FindResourceW(self, MAKEINTRESOURCEW(IDR_TAP_DLL), RT_RCDATA);
    if (!res) {
        return {};
    }
    HGLOBAL loaded = LoadResource(self, res);
    if (!loaded) {
        return {};
    }
    const DWORD size = SizeofResource(self, res);
    const void* data = LockResource(loaded);
    if (!data || size == 0) {
        return {};
    }

    const std::wstring baseDir = GetSettingsDirectory();
    if (baseDir.empty()) {
        return {};
    }
    const std::wstring tapDir = baseDir + L"\\tap";
    CreateDirectoryW(tapDir.c_str(), nullptr);

    const uint64_t hash = Fnv1a64(data, size);
    wchar_t fileName[64]{};
    _snwprintf_s(fileName, _countof(fileName), _TRUNCATE, L"FixTB.ExplorerTap.%016llx.dll",
                 static_cast<unsigned long long>(hash));

    const std::wstring outPath = tapDir + L"\\" + fileName;

    // Skip rewriting if this exact build's DLL is already extracted
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (GetFileAttributesExW(outPath.c_str(), GetFileExInfoStandard, &fad)) {
        const ULONGLONG existingSize =
            (static_cast<ULONGLONG>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
        if (existingSize == size) {
            return outPath;
        }
    }

    HANDLE hFile = CreateFileW(
        outPath.c_str(),
        GENERIC_WRITE,
        FILE_SHARE_READ,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        return {};
    }

    DWORD written = 0;
    const BOOL ok = WriteFile(hFile, data, size, &written, nullptr);
    CloseHandle(hFile);
    if (!ok || written != size) {
        return {};
    }

    return outPath;
}

} // namespace

std::wstring ExplorerInjector::GetTapDllPath() {
    // Prefer the embedded single-exe DLL (versioned by content hash so updates
    // never collide with a DLL mapped inside a running explorer.exe).
    std::wstring extracted = ExtractEmbeddedTapDll();
    if (!extracted.empty()) {
        return extracted;
    }

    // Fallback: side-by-side DLL next to FixTB.exe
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
