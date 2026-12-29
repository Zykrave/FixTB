#include "updater.hpp"

#include <windows.h>
#include <winhttp.h>
#include <shellapi.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>
#include <thread>
#include <tuple>

#ifndef FIXTB_VERSION
#define FIXTB_VERSION "0.0.0"
#endif

namespace fixtb {
namespace {

constexpr wchar_t kApiHost[] = L"api.github.com";
constexpr wchar_t kApiPath[] = L"/repos/Zykrave/FixTB/releases/latest";
constexpr wchar_t kUserAgent[] = L"FixTB";

std::tuple<int, int, int> ParseVersionTuple(std::string v) {
    if (!v.empty() && (v[0] == 'v' || v[0] == 'V')) {
        v.erase(v.begin());
    }
    int major = 0;
    int minor = 0;
    int patch = 0;
    sscanf_s(v.c_str(), "%d.%d.%d", &major, &minor, &patch);
    return { major, minor, patch };
}

bool ExtractJsonStringField(const std::string& json, const char* key, std::string& outValue) {
    const std::string token = std::string("\"") + key + "\"";
    size_t pos = json.find(token);
    if (pos == std::string::npos) {
        return false;
    }
    pos = json.find(':', pos + token.size());
    if (pos == std::string::npos) {
        return false;
    }
    pos = json.find('"', pos + 1);
    if (pos == std::string::npos) {
        return false;
    }
    ++pos;

    std::string result;
    while (pos < json.size()) {
        const char ch = json[pos++];
        if (ch == '\\' && pos < json.size()) {
            const char next = json[pos++];
            if (next == '"' || next == '\\' || next == '/') {
                result.push_back(next);
            } else {
                result.push_back(next);
            }
            continue;
        }
        if (ch == '"') {
            outValue = std::move(result);
            return true;
        }
        result.push_back(ch);
    }
    return false;
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

void PersistLastCheckTimestamp(uint64_t nowUnix) {
    const std::wstring path = GetSettingsFilePath();
    wchar_t buf[64]{};
    _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%llu", static_cast<unsigned long long>(nowUnix));
    WritePrivateProfileStringW(L"FixTB", L"LastUpdateCheckUnix", buf, path.c_str());
}

bool FetchLatestReleaseJson(std::string& outJson) {
    HINTERNET hSession = WinHttpOpen(
        kUserAgent,
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0);
    if (!hSession) {
        return false;
    }

    WinHttpSetTimeouts(hSession, 4000, 4000, 5000, 5000);

    bool ok = false;
    HINTERNET hConnect = WinHttpConnect(hSession, kApiHost, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (hConnect) {
        HINTERNET hRequest = WinHttpOpenRequest(
            hConnect,
            L"GET",
            kApiPath,
            nullptr,
            WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES,
            WINHTTP_FLAG_SECURE);
        if (hRequest) {
            const wchar_t* headers = L"Accept: application/vnd.github+json\r\n";
            if (WinHttpSendRequest(hRequest, headers, static_cast<DWORD>(-1L), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(hRequest, nullptr)) {
                DWORD statusCode = 0;
                DWORD statusSize = sizeof(statusCode);
                if (WinHttpQueryHeaders(
                        hRequest,
                        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX,
                        &statusCode,
                        &statusSize,
                        WINHTTP_NO_HEADER_INDEX) &&
                    statusCode == 200) {
                    outJson.clear();
                    DWORD avail = 0;
                    while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
                        const size_t chunk = std::min<size_t>(avail, 16384);
                        const size_t oldSize = outJson.size();
                        outJson.resize(oldSize + chunk);
                        DWORD read = 0;
                        if (!WinHttpReadData(hRequest, outJson.data() + oldSize, static_cast<DWORD>(chunk), &read)) {
                            outJson.resize(oldSize);
                            break;
                        }
                        outJson.resize(oldSize + read);
                        if (outJson.size() > 256 * 1024) {
                            break;
                        }
                    }
                    ok = !outJson.empty();
                }
            }
            WinHttpCloseHandle(hRequest);
        }
        WinHttpCloseHandle(hConnect);
    }

    WinHttpCloseHandle(hSession);
    return ok;
}

} // namespace

void StartWeeklyUpdateCheckAsync(const AppSettings& settingsSnapshot, BoundedLogger* logger) {
    if (!settingsSnapshot.checkForUpdates) {
        return;
    }

    const uint64_t nowUnix = CurrentEpochSeconds();
    if (settingsSnapshot.lastUpdateCheckUnix > 0 &&
        nowUnix >= settingsSnapshot.lastUpdateCheckUnix &&
        (nowUnix - settingsSnapshot.lastUpdateCheckUnix) < kUpdateCheckIntervalSeconds) {
        return;
    }

    std::thread([nowUnix, logger]() {
        std::string json;
        if (!FetchLatestReleaseJson(json)) {
            if (logger) {
                logger->Log(L"Weekly update check skipped/failed (no 200 response).");
            }
            return;
        }

        PersistLastCheckTimestamp(nowUnix);

        std::string tagName;
        std::string htmlUrl;
        if (!ExtractJsonStringField(json, "tag_name", tagName) ||
            !ExtractJsonStringField(json, "html_url", htmlUrl)) {
            return;
        }

        const auto remoteVer = ParseVersionTuple(tagName);
        const auto localVer = ParseVersionTuple(FIXTB_VERSION);
        if (remoteVer > localVer) {
            const std::wstring wTag = Utf8ToWide(tagName);
            const std::wstring wUrl = Utf8ToWide(htmlUrl);
            if (logger) {
                logger->Log(L"Update available: %s (current: %hs)", wTag.c_str(), FIXTB_VERSION);
            }

            const std::wstring msg =
                L"A new version of FixTB is available (" + wTag + L").\n\n"
                L"Would you like to open the release page in your browser?";
            if (MessageBoxW(nullptr, msg.c_str(), L"FixTB - Update Available", MB_ICONINFORMATION | MB_YESNO | MB_DEFBUTTON1) == IDYES) {
                ShellExecuteW(nullptr, L"open", wUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
        }
    }).detach();
}

} // namespace fixtb
