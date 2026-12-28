#pragma once

#include "ipc_protocol.hpp"
#include "logger.hpp"
#include "visual_tree.hpp"

#include <windows.h>
#include <ocidl.h>
#include <xamlom.h>
#include <atomic>

namespace fixtb {

class TapSite final : public IObjectWithSite, public IVisualTreeServiceCallback2 {
public:
    TapSite();
    ~TapSite();

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;

    // IObjectWithSite
    HRESULT STDMETHODCALLTYPE SetSite(IUnknown* pUnkSite) override;
    HRESULT STDMETHODCALLTYPE GetSite(REFIID riid, void** ppvSite) override;

    // IVisualTreeServiceCallback
    HRESULT STDMETHODCALLTYPE OnVisualTreeChange(
        ParentChildRelation relation,
        VisualElement element,
        VisualMutationType mutationType) override;

    // IVisualTreeServiceCallback2
    HRESULT STDMETHODCALLTYPE OnElementStateChanged(
        InstanceHandle element,
        VisualElementState elementState,
        LPCWSTR context) override;

private:
    static VOID CALLBACK OnConfigEventCallback(PVOID context, BOOLEAN timerOrWaitFired);
    static VOID CALLBACK OnHostExitCallback(PVOID context, BOOLEAN timerOrWaitFired);

    bool ConnectSharedIpc();
    void DisconnectSharedIpc();
    void RegisterWaits();
    void UnregisterWaits();

    void HandleConfigUpdate();
    void HandleHostExitedOrShutdown(bool signalRestoreDone);
    void ReadStateSnapshot(SharedState& out) const;

    std::atomic<ULONG> m_refCount{ 1 };
    IUnknown* m_site = nullptr;
    IXamlDiagnostics* m_diagnostics = nullptr;
    IVisualTreeService3* m_visualTreeService = nullptr;

    HANDLE m_sharedMap = nullptr;
    SharedState* m_sharedState = nullptr;
    HANDLE m_configEvent = nullptr;
    HANDLE m_restoreDoneEvent = nullptr;
    HANDLE m_hostProcess = nullptr;

    HANDLE m_configWait = nullptr;
    HANDLE m_hostWait = nullptr;
    std::atomic<bool> m_restored{ false };

    BoundedLogger m_logger{ L"fixtb-tap.log" };
    VisualTreeManager m_tree;
};

} // namespace fixtb
