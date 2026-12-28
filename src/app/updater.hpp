#pragma once

#include <windows.h>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>

namespace fixtb {

class BoundedLogger;

struct SemVer {
    int major = 0;
    int minor = 0;
    int patch = 0;
    bool valid = false;
};

struct UpdateManifest {
    std::wstring version;
    std::wstring installerFile;
    std::wstring installerSha256;
    std::wstring portableExeFile;
    std::wstring portableExeSha256;
};

struct PendingUpdate {
    bool ready = false;
    bool isInstalled = false;
    std::wstring newVersion;
    std::wstring downloadedPath;
    std::wstring targetExePath;
};

// Pure crypto / validation helpers (directly unit-tested in tests/updater_test.cpp)
SemVer ParseSemVer(const std::wstring& text);
bool IsNewerVersion(const std::wstring& candidate, const std::wstring& current);

bool ParseUpdateManifest(const std::string& json, UpdateManifest& out);
bool ComputeSha256Hex(const void* data, size_t size, std::wstring& outHex);
bool ComputeFileSha256Hex(const std::wstring& filePath, std::wstring& outHex);
bool ConstantTimeEqualsIgnoreCase(const std::wstring& a, const std::wstring& b);

bool VerifyEcdsaP256Signature(
    const void* message,
    size_t messageSize,
    const uint8_t* rawSig64,
    size_t sigSize,
    const uint8_t* publicKeyXY64);

bool IsInstalledMode(const std::wstring& exePath);

// Update helper mode: waits for old PID, backs up old exe, applies update (installed
// or portable), starts new exe, waits for health event, rolls back on crash/timeout.
struct HelperParams {
    DWORD oldPid = 0;
    bool isInstalled = false;
    std::wstring targetExe;
    std::wstring payloadPath;
    std::wstring oldVersion;
    std::wstring newVersion;
    std::wstring settingsIniPath;
    DWORD healthTimeoutMs = 10000;
};

bool ExecuteUpdateHelper(const HelperParams& params);
int RunUpdateHelperFromCommandLine(const wchar_t* cmdLine);

class AutoUpdater {
public:
    using StatusCallback = std::function<void(const std::wstring& statusText)>;
    using ApplyReadyCallback = std::function<void()>;

    static constexpr UINT_PTR kInitialCheckTimerId = 101;
    static constexpr UINT_PTR kDailyCheckTimerId   = 102;
    static constexpr UINT kInitialCheckDelayMs     = 15000;        // 15 s after startup
    static constexpr UINT kDailyCheckIntervalMs    = 24 * 60 * 60 * 1000; // 24 h

    AutoUpdater() = default;
    ~AutoUpdater();

    void StartSchedule(HWND ownerHwnd, bool autoEnabled, BoundedLogger* logger);
    void SetAutoEnabled(bool autoEnabled);
    void HandleTimer(UINT_PTR timerId);

    void CheckNow(
        bool manual,
        const std::wstring& failedVersion,
        StatusCallback onStatus,
        ApplyReadyCallback onReadyToApply);

    bool HasPendingUpdate() const;
    bool TryLaunchPendingUpdate(DWORD currentPid, const std::wstring& settingsIniPath);
    std::wstring GetLastStatus() const;

private:
    void SetStatus(const std::wstring& text, const StatusCallback& cb);
    void PerformCheck(
        bool manual,
        std::wstring failedVersion,
        StatusCallback onStatus,
        ApplyReadyCallback onReadyToApply);

    HWND m_ownerHwnd = nullptr;
    BoundedLogger* m_logger = nullptr;
    bool m_autoEnabled = true;

    mutable std::mutex m_mutex;
    bool m_checking = false;
    std::wstring m_lastStatus = L"Idle";
    PendingUpdate m_pending{};
};

} // namespace fixtb
