#include "tap_site.hpp"

#include <intrin.h>
#include <cstring>

namespace fixtb {
namespace {

// Read-only load safe for PAGE_READONLY mapped views (unlike InterlockedCompareExchange,
// which issues a LOCK CMPXCHG write and triggers 0xC0000005 on read-only pages).
inline LONG AtomicReadLong(const volatile LONG* ptr) {
    const LONG val = *ptr;
    _ReadBarrier();
    return val;
}

} // namespace

extern std::atomic<LONG> g_objectCount;

TapSite::TapSite()
    : m_tree(m_logger) {
    g_objectCount.fetch_add(1, std::memory_order_relaxed);
}

TapSite::~TapSite() {
    UnregisterWaits();
    if (m_visualTreeService) {
        m_visualTreeService->UnadviseVisualTreeChange(this);
        m_visualTreeService->Release();
        m_visualTreeService = nullptr;
    }
    if (m_diagnostics) {
        m_diagnostics->Release();
        m_diagnostics = nullptr;
    }
    if (m_site) {
        m_site->Release();
        m_site = nullptr;
    }
    DisconnectSharedIpc();
    g_objectCount.fetch_sub(1, std::memory_order_relaxed);
}

HRESULT STDMETHODCALLTYPE TapSite::QueryInterface(REFIID riid, void** ppvObject) {
    if (!ppvObject) {
        return E_POINTER;
    }
    *ppvObject = nullptr;

    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IObjectWithSite)) {
        *ppvObject = static_cast<IObjectWithSite*>(this);
        AddRef();
        return S_OK;
    }
    if (IsEqualIID(riid, __uuidof(IVisualTreeServiceCallback)) ||
        IsEqualIID(riid, __uuidof(IVisualTreeServiceCallback2))) {
        *ppvObject = static_cast<IVisualTreeServiceCallback2*>(this);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE TapSite::AddRef() {
    return m_refCount.fetch_add(1, std::memory_order_relaxed) + 1;
}

ULONG STDMETHODCALLTYPE TapSite::Release() {
    const ULONG count = m_refCount.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (count == 0) {
        delete this;
    }
    return count;
}

HRESULT STDMETHODCALLTYPE TapSite::SetSite(IUnknown* pUnkSite) {
    UnregisterWaits();

    if (m_visualTreeService) {
        m_visualTreeService->UnadviseVisualTreeChange(this);
        m_visualTreeService->Release();
        m_visualTreeService = nullptr;
    }
    if (m_diagnostics) {
        m_diagnostics->Release();
        m_diagnostics = nullptr;
    }
    if (m_site) {
        m_site->Release();
        m_site = nullptr;
    }

    if (!pUnkSite) {
        m_tree.RestoreAll();
        DisconnectSharedIpc();
        return S_OK;
    }

    m_site = pUnkSite;
    m_site->AddRef();

    ConnectSharedIpc();
    m_logger.Log(L"TapSite::SetSite attached inside explorer.exe.");

    pUnkSite->QueryInterface(__uuidof(IXamlDiagnostics), reinterpret_cast<void**>(&m_diagnostics));
    const HRESULT vtsHr = pUnkSite->QueryInterface(__uuidof(IVisualTreeService3), reinterpret_cast<void**>(&m_visualTreeService));
    if (SUCCEEDED(vtsHr) && m_visualTreeService) {
        const HRESULT advHr = m_visualTreeService->AdviseVisualTreeChange(this);
        m_logger.Log(L"AdviseVisualTreeChange returned 0x%08X", static_cast<unsigned int>(advHr));
    } else {
        m_logger.Log(L"QI(IVisualTreeService3) failed: 0x%08X", static_cast<unsigned int>(vtsHr));
    }

    m_restored.store(false, std::memory_order_release);
    RegisterWaits();
    return S_OK;
}

HRESULT STDMETHODCALLTYPE TapSite::GetSite(REFIID riid, void** ppvSite) {
    if (!ppvSite) {
        return E_POINTER;
    }
    *ppvSite = nullptr;
    if (!m_site) {
        return E_FAIL;
    }
    return m_site->QueryInterface(riid, ppvSite);
}

HRESULT STDMETHODCALLTYPE TapSite::OnVisualTreeChange(
    ParentChildRelation /*relation*/,
    VisualElement element,
    VisualMutationType mutationType) {
    if (m_restored.load(std::memory_order_acquire)) {
        return S_OK;
    }

    if (mutationType == Add) {
        SharedState snapshot{};
        ReadStateSnapshot(snapshot);
        m_tree.RegisterCandidate(element.Handle, element.Name, element.Type, m_diagnostics, &snapshot);
    } else if (mutationType == Remove) {
        m_tree.Unregister(element.Handle);
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE TapSite::OnElementStateChanged(
    InstanceHandle /*element*/,
    VisualElementState /*elementState*/,
    LPCWSTR /*context*/) {
    return S_OK;
}

bool TapSite::ConnectSharedIpc() {
    DisconnectSharedIpc();

    m_sharedMap = OpenFileMappingW(FILE_MAP_READ, FALSE, kSharedMemoryName);
    if (m_sharedMap) {
        m_sharedState = static_cast<SharedState*>(
            MapViewOfFile(m_sharedMap, FILE_MAP_READ, 0, 0, sizeof(SharedState)));
    }

    if (m_sharedState && m_sharedState->magic == kSharedMagic) {
        m_logger.SetEnabled(AtomicReadLong(&m_sharedState->enableLogging) != 0);
        if (m_sharedState->hostPid != 0) {
            const DWORD hostPid = m_sharedState->hostPid;
            wchar_t cfgName[96]{};
            wchar_t rstName[96]{};
            _snwprintf_s(cfgName, _countof(cfgName), _TRUNCATE, L"%s%lu", kConfigEventPrefix, hostPid);
            _snwprintf_s(rstName, _countof(rstName), _TRUNCATE, L"%s%lu", kRestoreDonePrefix, hostPid);

            m_configEvent = OpenEventW(SYNCHRONIZE, FALSE, cfgName);
            m_restoreDoneEvent = OpenEventW(EVENT_MODIFY_STATE, FALSE, rstName);
            m_hostProcess = OpenProcess(SYNCHRONIZE, FALSE, hostPid);
            m_logger.Log(L"Opened host IPC for FixTB pid=%lu (proc=%s cfg=%s rst=%s)",
                         hostPid,
                         m_hostProcess ? L"ok" : L"failed",
                         m_configEvent ? L"ok" : L"failed",
                         m_restoreDoneEvent ? L"ok" : L"failed");
        }
    }

    return m_sharedState != nullptr;
}

void TapSite::DisconnectSharedIpc() {
    if (m_hostProcess) {
        CloseHandle(m_hostProcess);
        m_hostProcess = nullptr;
    }
    if (m_restoreDoneEvent) {
        CloseHandle(m_restoreDoneEvent);
        m_restoreDoneEvent = nullptr;
    }
    if (m_configEvent) {
        CloseHandle(m_configEvent);
        m_configEvent = nullptr;
    }
    if (m_sharedState) {
        UnmapViewOfFile(m_sharedState);
        m_sharedState = nullptr;
    }
    if (m_sharedMap) {
        CloseHandle(m_sharedMap);
        m_sharedMap = nullptr;
    }
}

void TapSite::RegisterWaits() {
    if (m_configEvent && !m_configWait) {
        RegisterWaitForSingleObject(
            &m_configWait,
            m_configEvent,
            &TapSite::OnConfigEventCallback,
            this,
            INFINITE,
            WT_EXECUTEDEFAULT);
    }

    if (m_hostProcess && !m_hostWait) {
        RegisterWaitForSingleObject(
            &m_hostWait,
            m_hostProcess,
            &TapSite::OnHostExitCallback,
            this,
            INFINITE,
            WT_EXECUTEONLYONCE);
    }
}

void TapSite::UnregisterWaits() {
    if (m_configWait) {
        UnregisterWaitEx(m_configWait, INVALID_HANDLE_VALUE);
        m_configWait = nullptr;
    }
    if (m_hostWait) {
        UnregisterWaitEx(m_hostWait, INVALID_HANDLE_VALUE);
        m_hostWait = nullptr;
    }
}

void TapSite::ReadStateSnapshot(SharedState& out) const {
    if (!m_sharedState || m_sharedState->magic != kSharedMagic) {
        return;
    }

    // Retry if FixTB.exe updated SharedState concurrently
    for (int attempt = 0; attempt < 4; ++attempt) {
        const LONG seqBefore = AtomicReadLong(&m_sharedState->sequence);
        std::memcpy(&out, m_sharedState, sizeof(SharedState));
        const LONG seqAfter = AtomicReadLong(&m_sharedState->sequence);
        if (seqBefore == seqAfter) {
            return;
        }
    }
}

void TapSite::HandleConfigUpdate() {
    if (m_restored.load(std::memory_order_acquire)) {
        return;
    }

    SharedState snapshot{};
    ReadStateSnapshot(snapshot);
    if (snapshot.magic != kSharedMagic) {
        return;
    }

    m_logger.SetEnabled(snapshot.enableLogging != 0);

    if (snapshot.shutdownRequested != 0) {
        m_logger.Log(L"Shutdown requested by FixTB.exe; restoring taskbar.");
        HandleHostExitedOrShutdown(true);
        return;
    }

    m_logger.Log(L"Config update: seq=%ld monitors=%u defaultMode=%s",
                 snapshot.sequence,
                 snapshot.monitorCount,
                 ModeToString(snapshot.defaultStyle.mode));
    m_tree.ApplyState(snapshot);
}

void TapSite::HandleHostExitedOrShutdown(bool signalRestoreDone) {
    bool expected = false;
    if (!m_restored.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        return;
    }

    // Stop listening on this host's config event immediately (non-blocking).
    if (m_configWait) {
        UnregisterWaitEx(m_configWait, nullptr);
        m_configWait = nullptr;
    }

    if (signalRestoreDone && m_restoreDoneEvent) {
        HANDLE restoreEvent = nullptr;
        if (!DuplicateHandle(
                GetCurrentProcess(), m_restoreDoneEvent,
                GetCurrentProcess(), &restoreEvent,
                0, FALSE, DUPLICATE_SAME_ACCESS)) {
            restoreEvent = nullptr;
        }
        if (restoreEvent) {
            try {
                m_tree.RestoreAll([restoreEvent]() {
                    SetEvent(restoreEvent);
                    CloseHandle(restoreEvent);
                });
            } catch (...) {
                SetEvent(restoreEvent);
                CloseHandle(restoreEvent);
            }
            return;
        }
    }

    m_tree.RestoreAll();
    if (signalRestoreDone && m_restoreDoneEvent) {
        SetEvent(m_restoreDoneEvent);
    }
}

VOID CALLBACK TapSite::OnConfigEventCallback(PVOID context, BOOLEAN /*timerOrWaitFired*/) {
    auto* self = static_cast<TapSite*>(context);
    if (self) {
        self->HandleConfigUpdate();
    }
}

VOID CALLBACK TapSite::OnHostExitCallback(PVOID context, BOOLEAN /*timerOrWaitFired*/) {
    auto* self = static_cast<TapSite*>(context);
    if (self) {
        self->m_logger.Log(L"FixTB.exe process handle signaled (exited/crashed/killed); restoring taskbar.");
        self->HandleHostExitedOrShutdown(false);
    }
}

} // namespace fixtb
