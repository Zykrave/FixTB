#pragma once

#include <windows.h>
#include <shlobj.h>
#include <cstdio>
#include <cstdarg>
#include <cwchar>
#include <string>

namespace fixtb {

class BoundedLogger {
public:
    static constexpr DWORD kMaxLogBytes = 256 * 1024; // 256 KB cap per log file

    explicit BoundedLogger(const wchar_t* fileName)
        : m_fileName(fileName) {}

    void SetEnabled(bool enabled) {
        InterlockedExchange(&m_enabled, enabled ? 1 : 0);
    }

    bool IsEnabled() const {
        return InterlockedCompareExchange(const_cast<volatile LONG*>(&m_enabled), 0, 0) != 0;
    }

    void Log(const wchar_t* fmt, ...) {
        if (!IsEnabled()) {
            return;
        }

        wchar_t msg[1024]{};
        va_list args;
        va_start(args, fmt);
        _vsnwprintf_s(msg, _countof(msg), _TRUNCATE, fmt, args);
        va_end(args);

        SYSTEMTIME st{};
        GetLocalTime(&st);

        wchar_t line[1200]{};
        const int chars = _snwprintf_s(
            line,
            _countof(line),
            _TRUNCATE,
            L"%04u-%02u-%02u %02u:%02u:%02u.%03u [pid:%lu] %s\r\n",
            st.wYear, st.wMonth, st.wDay,
            st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
            GetCurrentProcessId(),
            msg);
        if (chars <= 0) {
            return;
        }

        char utf8[2400]{};
        const int bytes = WideCharToMultiByte(
            CP_UTF8, 0, line, chars, utf8, static_cast<int>(sizeof(utf8)), nullptr, nullptr);
        if (bytes <= 0) {
            return;
        }

        AcquireSRWLockExclusive(&m_lock);
        WriteLocked(utf8, static_cast<DWORD>(bytes));
        ReleaseSRWLockExclusive(&m_lock);
    }

private:
    std::wstring GetLogDir() {
        wchar_t* localAppData = nullptr;
        std::wstring dir;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) && localAppData) {
            dir = localAppData;
            dir += L"\\FixTB";
            CoTaskMemFree(localAppData);
            CreateDirectoryW(dir.c_str(), nullptr);
        }
        return dir;
    }

    void EnsurePath() {
        if (!m_logPath.empty()) {
            return;
        }
        const std::wstring dir = GetLogDir();
        if (!dir.empty()) {
            m_logPath = dir + L"\\" + m_fileName;
            m_oldPath = m_logPath + L".old";
        }
    }

    void WriteLocked(const char* data, DWORD length) {
        EnsurePath();
        if (m_logPath.empty()) {
            return;
        }

        WIN32_FILE_ATTRIBUTE_DATA fad{};
        if (GetFileAttributesExW(m_logPath.c_str(), GetFileExInfoStandard, &fad)) {
            const ULONGLONG fileSize =
                (static_cast<ULONGLONG>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
            if (fileSize + length > kMaxLogBytes) {
                MoveFileExW(m_logPath.c_str(), m_oldPath.c_str(), MOVEFILE_REPLACE_EXISTING);
            }
        }

        HANDLE hFile = CreateFileW(
            m_logPath.c_str(),
            FILE_APPEND_DATA,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr,
            OPEN_ALWAYS,
            FILE_ATTRIBUTE_NORMAL,
            nullptr);
        if (hFile == INVALID_HANDLE_VALUE) {
            return;
        }

        DWORD written = 0;
        WriteFile(hFile, data, length, &written, nullptr);
        CloseHandle(hFile);
    }

    const wchar_t* m_fileName;
    std::wstring m_logPath;
    std::wstring m_oldPath;
    volatile LONG m_enabled = 0;
    SRWLOCK m_lock = SRWLOCK_INIT;
};

} // namespace fixtb
