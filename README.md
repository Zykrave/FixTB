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

- **Target build under test:** Windows 11 26H2 (Build `26300.10253`) — verification in progress.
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

## Downloads & Installation
GitHub Actions builds two x64 packages on every push (no GitHub Release is published unless requested):
1. **Installer (`FixTB-Setup-x64.exe`, Inno Setup)** — Recommended for most users. Installs **per-user** with **no admin rights** to `%LOCALAPPDATA%\Programs\FixTB` (custom folder allowed), adds a Start Menu shortcut and Windows Installed apps entry, offers optional **Start with Windows** (unchecked) and **Desktop shortcut** (unchecked), and launches FixTB after install (checked). Upgrading cleanly closes any running FixTB instance and preserves your settings.
2. **Portable (`FixTB-win-x64.zip`)** — Single standalone `FixTB.exe` (embeds the helper DLL, icons, artwork, and static `/MT` CRT) plus `LICENSE`. Extract once and run `FixTB.exe` from any folder.

## Launch Behavior
- Opening **FixTB** manually opens the **Settings** window (on the very first manual launch only, a small welcome window explains that FixTB lives in the system tray and reflects your Start with Windows choice).
- If FixTB is already running, opening it again brings the existing **Settings** window to the front instead of starting a second copy.
- When started with Windows (`--startup` flag in `HKCU\Software\Microsoft\Windows\CurrentVersion\Run\FixTB`), FixTB runs silently in the tray with no window. Any existing startup entry is automatically updated to include `--startup`.
- Closing the Settings window keeps FixTB running in the tray. Choose **Exit** in the tray menu to restore the taskbar and quit.

## Uninstalling
The uninstaller closes FixTB cleanly (restoring the normal taskbar first), removes the program files, shortcuts, `HKCU` startup entry, and extracted helper DLLs in `%LOCALAPPDATA%\FixTB\tap`. It asks whether to also delete settings and logs (keeping them by default).

> **Note on locked DLL cleanup without admin rights:** Scheduling a locked file for deletion on next reboot (`MOVEFILE_DELAY_UNTIL_REBOOT`) requires administrator privileges in Windows. Because FixTB's uninstaller runs without admin rights, if `explorer.exe` still has the extracted DLL loaded, the uninstaller asks whether to restart **Windows Explorer** to remove it immediately — or leave it in `%LOCALAPPDATA%\FixTB\tap` until your next sign-out/restart.

## Automatic Updates
FixTB includes a silent, signed auto-updater (enabled by default; toggle in **Settings → Behavior** or during install). This is the **only** network access in FixTB — no telemetry or personal data is sent.
- Checks `https://api.github.com/repos/Zykrave/FixTB/releases/latest` over HTTPS (WinHTTP, TLS 1.2+) shortly after startup and once every 24 hours.
- Verifies a detached **ECDSA P-256** signature (`update-manifest.json.sig`) using Windows CNG (`bcrypt`) against the embedded public key, plus the **SHA-256** hash of the exact downloaded file (`FixTB-Setup-x64.exe` for installed, `FixTB.exe` for portable).
- Unsigned, tampered, hash-mismatched, or older versions are rejected.
- Waits if the Settings window is open. A separate update helper backs up the old `FixTB.exe`, starts the new build, waits for a health signal, and automatically rolls back (and permanently skips the broken version) if it crashes or times out.
- Never restarts `explorer.exe` or the PC, and silent upgrades never overwrite your existing user settings (such as **Start with Windows** or **Automatic updates**).

## Building
All builds run in GitHub Actions (`.github/workflows/build.yml`) on `windows-latest` (Release x64). Pushing a version tag (`vX.Y.Z` matching `CMakeLists.txt` and `installer/FixTB.iss`) runs `.github/workflows/release.yml` to build, sign, and upload a **draft** GitHub Release.

## Performance Targets (Unverified Until Measured on Target PC)
- Idle CPU: target ~0% (not yet measured on target PC)
- Private memory (`FixTB.exe`): target < 10 MB (not yet measured on target PC)
- Memory added to `explorer.exe`: minimal (not yet measured on target PC)

## License
MIT — see [LICENSE](LICENSE).
