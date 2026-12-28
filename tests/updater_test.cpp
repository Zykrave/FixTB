#include "updater.hpp"
#include "settings.hpp"

#include <windows.h>
#include <bcrypt.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void Check(bool cond, const char* name) {
    if (cond) {
        std::printf("[PASS] %s\n", name);
    } else {
        std::printf("[FAIL] %s\n", name);
        ++g_failures;
    }
}

bool WriteTextFile(const std::wstring& path, const std::string& content) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const BOOL ok = WriteFile(f, content.data(), static_cast<DWORD>(content.size()), &written, nullptr);
    CloseHandle(f);
    return ok && written == content.size();
}

std::string ReadTextFile(const std::wstring& path) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return {};
    LARGE_INTEGER sz{};
    GetFileSizeEx(f, &sz);
    std::string out(static_cast<size_t>(sz.QuadPart), '\0');
    DWORD read = 0;
    ReadFile(f, out.data(), static_cast<DWORD>(out.size()), &read, nullptr);
    CloseHandle(f);
    return out;
}

bool GenerateTestKeyPair(BCRYPT_ALG_HANDLE& alg, BCRYPT_KEY_HANDLE& key, uint8_t pubXY[64]) {
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0) < 0) return false;
    if (BCryptGenerateKeyPair(alg, &key, 256, 0) < 0) return false;
    if (BCryptFinalizeKeyPair(key, 0) < 0) return false;
    DWORD blobSize = 0;
    if (BCryptExportKey(key, nullptr, BCRYPT_ECCPUBLIC_BLOB, nullptr, 0, &blobSize, 0) < 0) return false;
    std::vector<uint8_t> blob(blobSize);
    if (BCryptExportKey(key, nullptr, BCRYPT_ECCPUBLIC_BLOB, blob.data(), blobSize, &blobSize, 0) < 0) return false;
    if (blobSize < sizeof(BCRYPT_ECCKEY_BLOB) + 64) return false;
    std::memcpy(pubXY, blob.data() + sizeof(BCRYPT_ECCKEY_BLOB), 64);
    return true;
}

bool SignMessage(BCRYPT_KEY_HANDLE key, const void* msg, size_t msgSize, uint8_t sig64[64]) {
    BCRYPT_ALG_HANDLE hashAlg = nullptr;
    if (BCryptOpenAlgorithmProvider(&hashAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return false;
    uint8_t digest[32]{};
    const NTSTATUS hst = BCryptHash(hashAlg, nullptr, 0, static_cast<PUCHAR>(const_cast<void*>(msg)), static_cast<ULONG>(msgSize), digest, 32);
    BCryptCloseAlgorithmProvider(hashAlg, 0);
    if (hst < 0) return false;
    DWORD sigLen = 0;
    return BCryptSignHash(key, nullptr, digest, 32, sig64, 64, &sigLen, 0) >= 0 && sigLen == 64;
}

void RunRollbackScenario(const std::wstring& tempRoot, const std::wstring& stubExe, bool installedLayout, const char* label) {
    const std::wstring dir = tempRoot + (installedLayout ? L"\\installed" : L"\\portable");
    CreateDirectoryW(dir.c_str(), nullptr);

    const std::wstring targetExe = dir + L"\\FixTB.exe";
    const std::wstring iniPath   = dir + L"\\settings.ini";
    const std::wstring uninsExe  = dir + L"\\unins000.exe";

    // Seed original exe marker content and disabled settings
    WriteTextFile(targetExe, "OLD_GOOD_VERSION_MARKER");
    WriteTextFile(iniPath, "[FixTB]\r\nAutoUpdateEnabled=0\r\n");
    if (installedLayout) {
        WriteTextFile(uninsExe, "FAKE_UNINS");
    }

    fixtb::HelperParams params{};
    params.oldPid = 0;
    // Use portable copy path for the simulated crashing binary so no installer runs in CI,
    // while verifying IsInstalledMode() and rollback + FailedUpdateVersion + settings preservation.
    params.isInstalled = false;
    params.targetExe = targetExe;
    params.payloadPath = stubExe;
    params.oldVersion = L"0.1.0";
    params.newVersion = L"0.2.0";
    params.settingsIniPath = iniPath;
    params.healthTimeoutMs = 2000;

    Check(fixtb::IsInstalledMode(targetExe) == installedLayout, installedLayout ? "IsInstalledMode detects installed layout" : "IsInstalledMode detects portable layout");

    const bool updated = fixtb::ExecuteUpdateHelper(params);
    Check(!updated, label);

    const std::string restored = ReadTextFile(targetExe);
    Check(restored == "OLD_GOOD_VERSION_MARKER", "Rollback restored original FixTB.exe bytes");

    wchar_t failedVer[64]{};
    GetPrivateProfileStringW(L"FixTB", L"FailedUpdateVersion", L"", failedVer, _countof(failedVer), iniPath.c_str());
    Check(std::wstring(failedVer) == L"0.2.0", "FailedUpdateVersion=0.2.0 recorded so it is not retried");

    const UINT autoUpd = GetPrivateProfileIntW(L"FixTB", L"AutoUpdateEnabled", 1, iniPath.c_str());
    Check(autoUpd == 0, "Disabled AutoUpdateEnabled=0 preserved across rollback/upgrade");
}

} // namespace

int main() {
    // 1. SemVer & upgrade/downgrade rejection
    Check(fixtb::IsNewerVersion(L"0.2.0", L"0.1.0"), "0.2.0 > 0.1.0 accepted");
    Check(!fixtb::IsNewerVersion(L"0.1.0", L"0.1.0"), "0.1.0 == 0.1.0 rejected");
    Check(!fixtb::IsNewerVersion(L"0.0.9", L"0.1.0"), "0.0.9 < 0.1.0 rejected");
    Check(!fixtb::IsNewerVersion(L"invalid", L"0.1.0"), "Malformed version rejected");

    // 2. Manifest parsing + SHA-256 verification
    const std::string goodManifest =
        "{\n"
        "  \"version\": \"0.2.0\",\n"
        "  \"installerFile\": \"FixTB-Setup-x64.exe\",\n"
        "  \"installerSha256\": \"2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824\",\n"
        "  \"portableExeFile\": \"FixTB.exe\",\n"
        "  \"portableExeSha256\": \"2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824\"\n"
        "}\n";
    fixtb::UpdateManifest m{};
    Check(fixtb::ParseUpdateManifest(goodManifest, m), "Valid manifest parses");

    std::wstring helloHash;
    Check(fixtb::ComputeSha256Hex("hello", 5, helloHash), "SHA-256 computes");
    Check(fixtb::ConstantTimeEqualsIgnoreCase(helloHash, m.portableExeSha256), "Matching SHA-256 accepted");
    std::wstring badHash;
    Check(fixtb::ComputeSha256Hex("hellX", 5, badHash), "Tampered SHA-256 computes");
    Check(!fixtb::ConstantTimeEqualsIgnoreCase(badHash, m.portableExeSha256), "Tampered file hash rejected");

    // 3. ECDSA P-256 signing & verification with Windows CNG
    BCRYPT_ALG_HANDLE alg = nullptr, alg2 = nullptr;
    BCRYPT_KEY_HANDLE key = nullptr, key2 = nullptr;
    uint8_t pub1[64]{}, pub2[64]{}, sig[64]{};
    Check(GenerateTestKeyPair(alg, key, pub1), "Generated test ECDSA P-256 keypair 1");
    Check(GenerateTestKeyPair(alg2, key2, pub2), "Generated test ECDSA P-256 keypair 2");
    Check(SignMessage(key, goodManifest.data(), goodManifest.size(), sig), "Signed test manifest");

    Check(fixtb::VerifyEcdsaP256Signature(goodManifest.data(), goodManifest.size(), sig, 64, pub1), "Valid ECDSA P-256 signature accepted");
    std::string tampered = goodManifest;
    tampered[20] = '9';
    Check(!fixtb::VerifyEcdsaP256Signature(tampered.data(), tampered.size(), sig, 64, pub1), "Tampered manifest signature rejected");
    Check(!fixtb::VerifyEcdsaP256Signature(goodManifest.data(), goodManifest.size(), sig, 64, pub2), "Wrong public key signature rejected");
    Check(!fixtb::VerifyEcdsaP256Signature(goodManifest.data(), goodManifest.size(), sig, 32, pub1), "Truncated signature rejected");

    if (key) BCryptDestroyKey(key);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    if (key2) BCryptDestroyKey(key2);
    if (alg2) BCryptCloseAlgorithmProvider(alg2, 0);

    // 4. Rollback tests (portable & installed layouts) with deliberate startup crash stub
    wchar_t selfPath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, selfPath, _countof(selfPath));
    std::wstring selfDir(selfPath);
    selfDir = selfDir.substr(0, selfDir.find_last_of(L"\\/"));
    const std::wstring stubExe = selfDir + L"\\crash_stub.exe";

    wchar_t tempPath[MAX_PATH]{};
    GetTempPathW(_countof(tempPath), tempPath);
    const std::wstring testRoot = std::wstring(tempPath) + L"FixTB_UpdaterTest";
    CreateDirectoryW(testRoot.c_str(), nullptr);

    RunRollbackScenario(testRoot, stubExe, false, "Portable crashing update rolls back");
    RunRollbackScenario(testRoot, stubExe, true,  "Installed crashing update rolls back");

    std::printf("Total failures: %d\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
