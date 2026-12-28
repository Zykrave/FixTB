#pragma once

#include <windows.h>
#include <string>

namespace fixtb {

class BoundedLogger;

class ExplorerInjector {
public:
    static std::wstring GetTapDllPath();
    static DWORD FindExplorerPid();
    static HRESULT Inject(DWORD explorerPid, const std::wstring& tapDllPath, BoundedLogger& logger);
};

} // namespace fixtb
