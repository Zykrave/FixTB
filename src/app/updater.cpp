#include "updater.hpp"
#include "updater_key.hpp"
#include "logger.hpp"
#include "settings.hpp"

#include <bcrypt.h>
#include <winhttp.h>
#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <cwctype>
#include <thread>
#include <vector>

namespace fixtb {
namespace {

constexpr wchar_t kGitHubHost[]      = L"api.github.com";
constexpr wchar_t kLatestRelease[]   = L"/repos/Zykrave/FixTB/releases/latest";
constexpr wchar_t kUserAgent[]       = L"FixTB/" FIXTB_VERSION_W;
constexpr wchar_t kManifestName[]    = L"update-manifest.json";
constexpr wchar_t kManifestSigName[] = L"update-manifest.json.sig";

std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), needed);
    return out;
}

std::wstring GetCurrentExePath() {
    wchar_t buf[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(nullptr, buf, _countof(buf));
    return std::wstring(buf, len);
}

std::wstring GetDirectoryOf(const std::wstring& path) {
    const size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) return {};
    return path.substr(0, pos);
}

std::string ExtractJsonString(const std::string& json, const char* key) {
    const std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return {};
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return {};
    pos = json.find('"', pos + 1);
    if (pos == std::string::npos) return {};
    size_t end = pos + 1;
    while (end < json.size()) {
        if (json[end] == '\\') {
            end += 2;
            continue;
        }
        if (json[end] == '"') {
            break;
        }
        ++end;
    }
    if (end >= json.size()) return {};
    return json.substr(pos + 1, end - pos - 1);
}

std::string FindAssetUrl(const std::string& releaseJson, const std::string& assetName) {
    const std::string nameNeedle = "\"name\": \"" + assetName + "\"";
    size_t pos = releaseJson.find(nameNeedle);
    if (pos == std::string::npos) {
        const std::string compact = "\"name\":\"" + assetName + "\"";
        pos = releaseJson.find(compact);
    }
    if (pos == std::string::npos) {
        return {};
    }
    const std::string urlKey = "\"browser_download_url\"";
    size_t urlPos = releaseJson.find(urlKey, pos);
    if (urlPos == std::string::npos || urlPos - pos > 1200) {
        return {};
    }
    urlPos = releaseJson.find(':', urlPos + urlKey.size());
    if (urlPos == std::string::npos) return {};
    urlPos = releaseJson.find('"', urlPos + 1);
    if (urlPos == std::string::npos) return {};
    const size_t urlEnd = releaseJson.find('"', urlPos + 1);
    if (urlEnd == std::string::npos) return {};
    return releaseJson.substr(urlPos + 1, urlEnd - urlPos - 1);
}

bool HttpsGet(const std::wstring& fullUrl, std::vector<uint8_t>& outBody, size_t maxBytes) {
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{};
    wchar_t path[2048]{};
    uc.lpszHostName = host;
    uc.dwHostNameLength = _countof(host);
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = _countof(path);

    if (!WinHttpCrackUrl(fullUrl.c_str(), static_cast<DWORD>(fullUrl.size()), 0, &uc)) {
        return false;
    }
    if (uc.nScheme != INTERNET_SCHEME_HTTPS) {
        return false;
    }

    HINTERNET session = WinHttpOpen(kUserAgent, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return false;

    DWORD secureProtocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
    WinHttpSetOption(session, WINHTTP_OPTION_SECURE_PROTOCOLS, &secureProtocols, sizeof(secureProtocols));
    WinHttpSetTimeouts(session, 10000, 10000, 15000, 30000);

    HINTERNET connect = WinHttpConnect(session, host, uc.nPort ? uc.nPort : INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!connect) {
        WinHttpCloseHandle(session);
        return false;
    }

    HINTERNET request = WinHttpOpenRequest(connect, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!request) {
        WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        return false;
    }

    bool ok = false;
    if (WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(request, nullptr)) {
        DWORD status = 0;
        DWORD statusSize = sizeof(status);
        if (WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX) &&
            status == 200) {
            outBody.clear();
            DWORD avail = 0;
            while (WinHttpQueryDataAvailable(request, &avail) && avail > 0) {
                if (outBody.size() + avail > maxBytes) {
                    outBody.clear();
                    break;
                }
                const size_t offset = outBody.size();
                outBody.resize(offset + avail);
                DWORD read = 0;
                if (!WinHttpReadData(request, outBody.data() + offset, avail, &read)) {
                    outBody.clear();
                    break;
                }
                outBody.resize(offset + read);
            }
            ok = !outBody.empty();
        }
    }

    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    return ok;
}

bool WriteAllBytes(const std::wstring& path, const std::vector<uint8_t>& data) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const BOOL ok = WriteFile(f, data.data(), static_cast<DWORD>(data.size()), &written, nullptr);
    CloseHandle(f);
    return ok && written == data.size();
}

std::wstring GetArgValue(const wchar_t* cmdLine, const wchar_t* key) {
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

void RecordFailedVersion(const std::wstring& iniPath, const std::wstring& version) {
    if (!iniPath.empty() && !version.empty()) {
        WritePrivateProfileStringW(L"FixTB", L"FailedUpdateVersion", version.c_str(), iniPath.c_str());
    }
}

void LaunchProcessDetached(const std::wstring& exePath, const std::wstring& args) {
    std::wstring cmd = L"\"" + exePath + L"\"";
    if (!args.empty()) {
        cmd += L" " + args;
    }
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, GetDirectoryOf(exePath).c_str(), &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

bool ComputeRawSha256(const void* data, size_t size, uint8_t outHash[32]) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) {
        return false;
    }
    const NTSTATUS st = BCryptHash(alg, nullptr, 0,
                                   static_cast<PUCHAR>(const_cast<void*>(data)),
                                   static_cast<ULONG>(size),
                                   outHash, 32);
    BCryptCloseAlgorithmProvider(alg, 0);
    return st >= 0;
}

} // namespace

SemVer ParseSemVer(const std::wstring& text) {
    SemVer v{};
    if (text.empty()) return v;
    const wchar_t* s = text.c_str();
    if (*s == L'v' || *s == L'V') ++s;
    if (swscanf_s(s, L"%d.%d.%d", &v.major, &v.minor, &v.patch) == 3 &&
        v.major >= 0 && v.minor >= 0 && v.patch >= 0) {
        v.valid = true;
    }
    return v;
}

bool IsNewerVersion(const std::wstring& candidate, const std::wstring& current) {
    const SemVer c = ParseSemVer(candidate);
    const SemVer cur = ParseSemVer(current);
    if (!c.valid || !cur.valid) return false;
    if (c.major != cur.major) return c.major > cur.major;
    if (c.minor != cur.minor) return c.minor > cur.minor;
    return c.patch > cur.patch;
}

bool ParseUpdateManifest(const std::string& json, UpdateManifest& out) {
    out = {};
    out.version           = Utf8ToWide(ExtractJsonString(json, "version"));
    out.installerFile     = Utf8ToWide(ExtractJsonString(json, "installerFile"));
    out.installerSha256   = Utf8ToWide(ExtractJsonString(json, "installerSha256"));
    out.portableExeFile   = Utf8ToWide(ExtractJsonString(json, "portableExeFile"));
    out.portableExeSha256 = Utf8ToWide(ExtractJsonString(json, "portableExeSha256"));
    return ParseSemVer(out.version).valid &&
           !out.installerFile.empty() && out.installerSha256.size() == 64 &&
           !out.portableExeFile.empty() && out.portableExeSha256.size() == 64;
}

bool ComputeSha256Hex(const void* data, size_t size, std::wstring& outHex) {
    uint8_t digest[32]{};
    if (!ComputeRawSha256(data, size, digest)) return false;
    wchar_t hex[65]{};
    for (int i = 0; i < 32; ++i) {
        _snwprintf_s(hex + i * 2, 3, _TRUNCATE, L"%02x", digest[i]);
    }
    outHex.assign(hex, 64);
    return true;
}

bool ComputeFileSha256Hex(const std::wstring& filePath, std::wstring& outHex) {
    HANDLE f = CreateFileW(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(f, &sz) || sz.QuadPart <= 0 || sz.QuadPart > 64 * 1024 * 1024) {
        CloseHandle(f);
        return false;
    }
    std::vector<uint8_t> buf(static_cast<size_t>(sz.QuadPart));
    DWORD read = 0;
    const BOOL ok = ReadFile(f, buf.data(), static_cast<DWORD>(buf.size()), &read, nullptr);
    CloseHandle(f);
    if (!ok || read != buf.size()) return false;
    return ComputeSha256Hex(buf.data(), buf.size(), outHex);
}

bool ConstantTimeEqualsIgnoreCase(const std::wstring& a, const std::wstring& b) {
    if (a.size() != b.size()) return false;
    unsigned int diff = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        diff |= static_cast<unsigned int>(std::towlower(a[i]) ^ std::towlower(b[i]));
    }
    return diff == 0;
}

bool VerifyEcdsaP256Signature(
    const void* message,
    size_t messageSize,
    const uint8_t* rawSig64,
    size_t sigSize,
    const uint8_t* publicKeyXY64) {
    if (!message || messageSize == 0 || !rawSig64 || sigSize != 64 || !publicKeyXY64) {
        return false;
    }

    uint8_t digest[32]{};
    if (!ComputeRawSha256(message, messageSize, digest)) {
        return false;
    }

    // Build BCRYPT_ECCPUBLIC_BLOB (header + 32-byte X + 32-byte Y)
    uint8_t blob[sizeof(BCRYPT_ECCKEY_BLOB) + 64]{};
    auto* hdr = reinterpret_cast<BCRYPT_ECCKEY_BLOB*>(blob);
    hdr->dwMagic = BCRYPT_ECDSA_PUBLIC_P256_MAGIC;
    hdr->cbKey = 32;
    std::memcpy(blob + sizeof(BCRYPT_ECCKEY_BLOB), publicKeyXY64, 64);

    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE key = nullptr;
    bool valid = false;

    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0) >= 0) {
        if (BCryptImportKeyPair(alg, nullptr, BCRYPT_ECCPUBLIC_BLOB, &key, blob, sizeof(blob), 0) >= 0) {
            const NTSTATUS st = BCryptVerifySignature(
                key,
                nullptr,
                digest,
                sizeof(digest),
                const_cast<PUCHAR>(rawSig64),
                static_cast<ULONG>(sigSize),
                0);
            valid = (st >= 0);
            BCryptDestroyKey(key);
        }
        BCryptCloseAlgorithmProvider(alg, 0);
    }
    return valid;
}

bool IsInstalledMode(const std::wstring& exePath) {
    const std::wstring dir = GetDirectoryOf(exePath);
    if (dir.empty()) return false;
    const std::wstring unins = dir + L"\\unins000.exe";
    return GetFileAttributesW(unins.c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool ExecuteUpdateHelper(const HelperParams& params) {
    if (params.targetExe.empty() || params.payloadPath.empty() || params.newVersion.empty()) {
        return false;
    }

    // 1. Wait for old FixTB.exe to exit cleanly.
    if (params.oldPid != 0) {
        if (HANDLE oldProc = OpenProcess(SYNCHRONIZE, FALSE, params.oldPid)) {
            WaitForSingleObject(oldProc, 5000);
            CloseHandle(oldProc);
        }
    }

    // 2. Back up old FixTB.exe so rollback works for BOTH installed and portable.
    const std::wstring backupExe = params.targetExe + L".bak";
    CopyFileW(params.targetExe.c_str(), backupExe.c_str(), FALSE);

    // 3. Create named "started successfully" health event.
    const std::wstring healthEventName = L"Local\\FixTB_UpdateHealthy_" + params.newVersion;
    HANDLE healthEvent = CreateEventW(nullptr, TRUE, FALSE, healthEventName.c_str());
    if (!healthEvent) {
        return false;
    }

    // 4. Apply update (never restarts explorer.exe or changes user settings on silent upgrade).
    bool applied = false;
    if (params.isInstalled) {
        std::wstring cmd = L"\"" + params.payloadPath +
            L"\" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /NOCANCEL /SILENTUPDATE=1";
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
            WaitForSingleObject(pi.hProcess, 60000);
            DWORD exitCode = 1;
            GetExitCodeProcess(pi.hProcess, &exitCode);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            applied = (exitCode == 0);
        }
    } else {
        applied = CopyFileW(params.payloadPath.c_str(), params.targetExe.c_str(), FALSE) != FALSE;
    }

    // 5. Start new version and wait for health signal.
    bool healthy = false;
    if (applied) {
        std::wstring launchCmd = L"\"" + params.targetExe + L"\" --startup --updated-from=\"" +
            params.oldVersion + L"\" --health-event=\"" + healthEventName + L"\"";
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(nullptr, launchCmd.data(), nullptr, nullptr, FALSE, 0, nullptr,
                           GetDirectoryOf(params.targetExe).c_str(), &si, &pi)) {
            HANDLE waits[2] = { healthEvent, pi.hProcess };
            const DWORD res = WaitForMultipleObjects(2, waits, FALSE, params.healthTimeoutMs);
            if (res == WAIT_OBJECT_0) {
                healthy = true;
            } else {
                // New version exited/crashed early or timed out without signaling healthy.
                if (res == WAIT_TIMEOUT) {
                    TerminateProcess(pi.hProcess, 1);
                    WaitForSingleObject(pi.hProcess, 2000);
                }
            }
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }

    CloseHandle(healthEvent);

    if (healthy) {
        DeleteFileW(params.payloadPath.c_str());
        return true;
    }

    // 6. Rollback to old FixTB.exe and permanently skip the failed version.
    CopyFileW(backupExe.c_str(), params.targetExe.c_str(), FALSE);
    RecordFailedVersion(params.settingsIniPath, params.newVersion);
    LaunchProcessDetached(params.targetExe, L"--startup");
    return false;
}

int RunUpdateHelperFromCommandLine(const wchar_t* cmdLine) {
    HelperParams p{};
    const std::wstring pidStr = GetArgValue(cmdLine, L"--old-pid=");
    p.oldPid = pidStr.empty() ? 0 : static_cast<DWORD>(_wcstoui64(pidStr.c_str(), nullptr, 10));
    p.isInstalled = (GetArgValue(cmdLine, L"--mode=") == L"installed");
    p.targetExe = GetArgValue(cmdLine, L"--target=");
    p.payloadPath = GetArgValue(cmdLine, L"--payload=");
    p.oldVersion = GetArgValue(cmdLine, L"--old-ver=");
    p.newVersion = GetArgValue(cmdLine, L"--new-ver=");
    p.settingsIniPath = GetArgValue(cmdLine, L"--ini=");
    return ExecuteUpdateHelper(p) ? 0 : 1;
}

AutoUpdater::~AutoUpdater() {
    if (m_ownerHwnd) {
        KillTimer(m_ownerHwnd, kInitialCheckTimerId);
        KillTimer(m_ownerHwnd, kDailyCheckTimerId);
    }
}

void AutoUpdater::StartSchedule(HWND ownerHwnd, bool autoEnabled, BoundedLogger* logger) {
    m_ownerHwnd = ownerHwnd;
    m_logger = logger;
    SetAutoEnabled(autoEnabled);
}

void AutoUpdater::SetAutoEnabled(bool autoEnabled) {
    m_autoEnabled = autoEnabled;
    if (!m_ownerHwnd) return;

    KillTimer(m_ownerHwnd, kInitialCheckTimerId);
    KillTimer(m_ownerHwnd, kDailyCheckTimerId);

    if (m_autoEnabled) {
        SetTimer(m_ownerHwnd, kInitialCheckTimerId, kInitialCheckDelayMs, nullptr);
        SetTimer(m_ownerHwnd, kDailyCheckTimerId, kDailyCheckIntervalMs, nullptr);
    }
}

void AutoUpdater::HandleTimer(UINT_PTR timerId) {
    if (timerId == kInitialCheckTimerId && m_ownerHwnd) {
        KillTimer(m_ownerHwnd, kInitialCheckTimerId);
    }
}

std::wstring AutoUpdater::GetLastStatus() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_lastStatus;
}

void AutoUpdater::SetStatus(const std::wstring& text, const StatusCallback& cb) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_lastStatus = text;
    }
    if (cb) cb(text);
}

bool AutoUpdater::HasPendingUpdate() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_pending.ready;
}

void AutoUpdater::CheckNow(
    bool manual,
    const std::wstring& failedVersion,
    StatusCallback onStatus,
    ApplyReadyCallback onReadyToApply) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_checking) return;
        m_checking = true;
    }

    std::thread([this, manual, failedVersion, onStatus = std::move(onStatus), onReadyToApply = std::move(onReadyToApply)]() mutable {
        PerformCheck(manual, std::move(failedVersion), onStatus, onReadyToApply);
        std::lock_guard<std::mutex> lock(m_mutex);
        m_checking = false;
    }).detach();
}

void AutoUpdater::PerformCheck(
    bool manual,
    std::wstring failedVersion,
    StatusCallback onStatus,
    ApplyReadyCallback onReadyToApply) {
    if (!kUpdatePublicKeyConfigured) {
        if (manual) SetStatus(L"Update signing key not configured.", onStatus);
        if (m_logger) m_logger->Log(L"Updater skipped: public signing key not configured.");
        return;
    }

    if (manual) SetStatus(L"Checking for updates...", onStatus);

    const std::wstring apiUrl = std::wstring(L"https://") + kGitHubHost + kLatestRelease;
    std::vector<uint8_t> releaseBytes;
    if (!HttpsGet(apiUrl, releaseBytes, 2 * 1024 * 1024)) {
        if (manual) SetStatus(L"Could not reach update server.", onStatus);
        return;
    }

    const std::string releaseJson(releaseBytes.begin(), releaseBytes.end());
    const std::string manifestUrlA = FindAssetUrl(releaseJson, "update-manifest.json");
    const std::string sigUrlA      = FindAssetUrl(releaseJson, "update-manifest.json.sig");
    if (manifestUrlA.empty() || sigUrlA.empty()) {
        if (manual) SetStatus(L"No signed update found.", onStatus);
        return;
    }

    std::vector<uint8_t> manifestBytes;
    std::vector<uint8_t> sigBytes;
    if (!HttpsGet(Utf8ToWide(manifestUrlA), manifestBytes, 64 * 1024) ||
        !HttpsGet(Utf8ToWide(sigUrlA), sigBytes, 1024)) {
        if (manual) SetStatus(L"Failed to download update info.", onStatus);
        return;
    }

    if (!VerifyEcdsaP256Signature(manifestBytes.data(), manifestBytes.size(), sigBytes.data(), sigBytes.size(), kUpdatePublicKeyXY)) {
        if (manual) SetStatus(L"Update signature invalid — rejected.", onStatus);
        if (m_logger) m_logger->Log(L"Updater rejected manifest: invalid ECDSA P-256 signature.");
        return;
    }

    UpdateManifest manifest{};
    if (!ParseUpdateManifest(std::string(manifestBytes.begin(), manifestBytes.end()), manifest)) {
        if (manual) SetStatus(L"Update manifest invalid.", onStatus);
        return;
    }

    if (!IsNewerVersion(manifest.version, FIXTB_VERSION_W)) {
        if (manual) SetStatus(L"FixTB is up to date (v" FIXTB_VERSION_W L").", onStatus);
        return;
    }

    if (!failedVersion.empty() && manifest.version == failedVersion) {
        if (manual) SetStatus(L"Skipped failed update v" + manifest.version, onStatus);
        if (m_logger) m_logger->Log(L"Updater skipping previously failed version %s", manifest.version.c_str());
        return;
    }

    const std::wstring currentExe = GetCurrentExePath();
    const bool installed = IsInstalledMode(currentExe);
    const std::wstring targetFile = installed ? manifest.installerFile : manifest.portableExeFile;
    const std::wstring expectedHash = installed ? manifest.installerSha256 : manifest.portableExeSha256;

    std::string targetFileUtf8;
    for (wchar_t ch : targetFile) targetFileUtf8.push_back(static_cast<char>(ch));
    const std::string assetUrlA = FindAssetUrl(releaseJson, targetFileUtf8);
    if (assetUrlA.empty()) {
        if (manual) SetStatus(L"Update file missing from release.", onStatus);
        return;
    }

    if (manual) SetStatus(L"Downloading v" + manifest.version + L"...", onStatus);
    std::vector<uint8_t> payload;
    if (!HttpsGet(Utf8ToWide(assetUrlA), payload, 32 * 1024 * 1024)) {
        if (manual) SetStatus(L"Download failed. Will retry later.", onStatus);
        return;
    }

    std::wstring actualHash;
    if (!ComputeSha256Hex(payload.data(), payload.size(), actualHash) ||
        !ConstantTimeEqualsIgnoreCase(actualHash, expectedHash)) {
        if (manual) SetStatus(L"Update hash mismatch — rejected.", onStatus);
        if (m_logger) m_logger->Log(L"Updater rejected payload: SHA-256 mismatch.");
        return;
    }

    const std::wstring updateDir = GetSettingsDirectory() + L"\\update";
    CreateDirectoryW(updateDir.c_str(), nullptr);
    const std::wstring payloadPath = updateDir + L"\\" + targetFile;
    if (!WriteAllBytes(payloadPath, payload)) {
        if (manual) SetStatus(L"Failed to save update file.", onStatus);
        return;
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_pending.ready = true;
        m_pending.isInstalled = installed;
        m_pending.newVersion = manifest.version;
        m_pending.downloadedPath = payloadPath;
        m_pending.targetExePath = currentExe;
    }

    SetStatus(L"Update v" + manifest.version + L" ready.", onStatus);
    if (onReadyToApply) onReadyToApply();
}

bool AutoUpdater::TryLaunchPendingUpdate(DWORD currentPid, const std::wstring& settingsIniPath) {
    PendingUpdate p{};
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_pending.ready) return false;
        p = m_pending;
        m_pending.ready = false;
    }

    const std::wstring updateDir = GetSettingsDirectory() + L"\\update";
    CreateDirectoryW(updateDir.c_str(), nullptr);
    const std::wstring helperExe = updateDir + L"\\FixTB.UpdateHelper.exe";
    if (!CopyFileW(p.targetExePath.c_str(), helperExe.c_str(), FALSE)) {
        return false;
    }

    wchar_t args[2048]{};
    _snwprintf_s(
        args,
        _countof(args),
        _TRUNCATE,
        L"--apply-update-helper --old-pid=%lu --mode=%s --target=\"%s\" --payload=\"%s\" --old-ver=\"%s\" --new-ver=\"%s\" --ini=\"%s\"",
        currentPid,
        p.isInstalled ? L"installed" : L"portable",
        p.targetExePath.c_str(),
        p.downloadedPath.c_str(),
        FIXTB_VERSION_W,
        p.newVersion.c_str(),
        settingsIniPath.c_str());

    LaunchProcessDetached(helperExe, args);
    return true;
}

} // namespace fixtb
