# FixTB

Lightweight Windows 11 (x64) taskbar styling app written in original C++20 under the MIT license.

## Features (v1)
- Taskbar modes: **Normal**, **Clear**, **Acrylic**, and **Solid Color** with adjustable opacity
- System tray menu to switch modes, pick a color, adjust opacity, and exit
- Separate appearance when a window is maximized (handles minimize, close, hide/show, cloaked windows, and virtual desktop switching)
- Multi-monitor support
- Start with Windows (off by default, `HKCU\...\Run`, no admin rights)
- Local settings file (`%LOCALAPPDATA%\FixTB\settings.ini`)
- Optional bounded log files (off by default, max 256 KB each, no window titles or personal data)
- Statically linked C++ runtime (`/MT`) — no Visual C++ Redistributable required
- Event-driven design (hidden top-level window + `SetWinEventHook` + process handle wait) — no polling loops or custom render loop

## Windows 11 Build Support
FixTB checks for Windows 11 (`build >= 22000`) and exits safely with a message on unsupported builds.

- **Tested builds:** *None verified yet — awaiting user test report with exact Windows 11 build number.*
- **Other Windows 11 builds (`>= 22000`):** Untested. Because Windows 11 can rename internal taskbar XAML elements across feature updates, visual styling may need adjustments for untested builds.

## Safety & Crash-Loop Guard
- **Clean exit / crash / kill recovery:** `FixTB.ExplorerTap.dll` waits directly on the `FixTB.exe` process handle (`RegisterWaitForSingleObject`, no polling). If `FixTB.exe` exits, crashes, or is killed, the DLL restores the original taskbar styling.
- **Explorer restart recovery:** `FixTB.exe` uses a hidden top-level window to receive `TaskbarCreated`, `WM_DISPLAYCHANGE`, and `WM_SETTINGCHANGE`.
- **Crash-loop guard:**
  - Tracks consecutive `explorer.exe` restarts (`TaskbarCreated`) occurring within **30 seconds** of attaching.
  - Threshold: **3 crashes** within 30 seconds of attach.
  - Persistence: `CrashCount`, `LastAttachEpochSec`, and `CrashGuardTripped` are saved in `%LOCALAPPDATA%\FixTB\settings.ini`, so the count survives restarts.
  - When tripped, FixTB stops injecting automatically and shows a message.
  - **How to reset:** click **Reset Crash Guard** in the tray menu, launch `FixTB.exe --reset-crash-guard`, or remove the crash-guard keys from `%LOCALAPPDATA%\FixTB\settings.ini`.

## DLL Locking & Safely Replacing With a New Build
`InitializeXamlDiagnosticsEx` loads `FixTB.ExplorerTap.dll` inside `explorer.exe`. When you exit `FixTB.exe`:
- Original taskbar visuals are restored immediately and FixTB releases its COM references.
- However, Windows/COM may keep `FixTB.ExplorerTap.dll` mapped inside `explorer.exe` until Explorer unloads it or restarts, so Windows may report the DLL file as locked when overwriting it.

To safely replace `FixTB.exe` and `FixTB.ExplorerTap.dll` with a new build:
1. Exit FixTB from the tray menu.
2. Copy the new `FixTB.exe` and `FixTB.ExplorerTap.dll` into the folder.
3. If Windows reports `FixTB.ExplorerTap.dll` is in use, restart **Windows Explorer** from Task Manager (or sign out and back in), then overwrite the files.
4. Launch the new `FixTB.exe`.

## Optional Logging
Logging is **off by default**. Enable it via:
- Tray menu -> **Enable Logging**
- Command line: `FixTB.exe --log`
- Settings file: `EnableLogging=1` in `%LOCALAPPDATA%\FixTB\settings.ini`

Log locations (capped at **256 KB** each, rotating to `.old` once full):
- `%LOCALAPPDATA%\FixTB\fixtb.log`
- `%LOCALAPPDATA%\FixTB\fixtb-tap.log`

Logs contain timestamps, PIDs, HRESULTs, mode/state transitions, and XAML element metadata only — never window titles or personal data.

## Building
All builds run in GitHub Actions (`.github/workflows/build.yml`) on `windows-latest` (Release x64). Each push uploads a zip artifact containing `FixTB.exe`, `FixTB.ExplorerTap.dll`, and `LICENSE`.

## Performance Targets (Unverified Until Measured on Target PC)
- Idle CPU: target ~0% (not yet measured on target PC)
- Private memory (`FixTB.exe`): target < 10 MB (not yet measured on target PC)
- Memory added to `explorer.exe`: minimal (not yet measured on target PC)

## License
MIT — see [LICENSE](LICENSE).
