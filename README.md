<div align="center">
  <img src="Icon/fixtb_color.svg" alt="FixTB Icon" width="128" height="128" />
  <h1>FixTB</h1>
  <p>A lightweight, event-driven Windows 11 (x64) taskbar styling app written in original C++20.</p>
  <p>
    <img src="https://img.shields.io/badge/C%2B%2B-20-00599C?style=flat-square&logo=cplusplus&logoColor=white" alt="C++20" />
    <img src="https://img.shields.io/badge/Platform-Windows%2011%20x64-0078D6?style=flat-square&logo=windows11&logoColor=white" alt="Windows 11 x64" />
    <img src="https://img.shields.io/badge/UI-Win32%20%2B%20Direct2D-7B91FF?style=flat-square" alt="Win32 + Direct2D" />
    <img src="https://img.shields.io/badge/XAML-C%2B%2B%2FWinRT-512BD4?style=flat-square" alt="C++/WinRT" />
    <img src="https://img.shields.io/badge/Build-CMake%20%2B%20MSVC-064F8C?style=flat-square&logo=cmake&logoColor=white" alt="CMake + MSVC" />
    <img src="https://img.shields.io/badge/Installer-Inno%20Setup-2C3E50?style=flat-square" alt="Inno Setup" />
    <img src="https://img.shields.io/badge/CI-GitHub%20Actions-2088FF?style=flat-square&logo=githubactions&logoColor=white" alt="GitHub Actions" />
    <img src="https://img.shields.io/badge/License-MIT-F2EBDD?style=flat-square&labelColor=1F1C18" alt="MIT License" />
  </p>
</div>

---

## How It Was Made
FixTB was built from scratch in **original C++20** under the **MIT license**, inspired by taskbar customization behavior and written solely from documented Microsoft APIs — with **no** GPLv3 code copied, ported, or adapted.

To stay fast and tiny without heavy frameworks (no Electron, .NET, Qt, or WebView):
- **`FixTB.exe`** uses plain **Win32** for the app lifecycle, hidden top-level broadcast window, tray icon, and event hooks, plus **Direct2D / DirectWrite / WIC** for the on-demand **dark cream** Settings and Welcome windows (all graphics resources are created only when opened and freed on close).
- **`FixTB.ExplorerTap.dll`** is a small **C++/WinRT** COM tap using Microsoft's **XAML Diagnostics API** (`InitializeXamlDiagnosticsEx` / `IVisualTreeServiceCallback2`) to style the Windows 11 taskbar in-place without a custom render loop.
- The tap DLL and 2x+ original SVG-to-PNG ink artwork are **embedded directly inside `FixTB.exe`**, with the C++ runtime statically linked (`/MT`) so no redistributable is required.
- At runtime, the tap DLL is auto-extracted under `%LOCALAPPDATA%\FixTB\tap\` using a content-hashed filename so updates never collide with a DLL mapped inside `explorer.exe`.
- Everything is compiled on **GitHub Actions** (`windows-latest`, Release x64) into both a single portable EXE zip and a per-user Inno Setup installer.

## Features
- **Taskbar Modes:** `Normal`, `Clear`, `Acrylic`, and `Solid Color` with adjustable opacity and color picker.
- **Maximized / Fullscreen Rules:** Separate appearance (mode, color, and opacity) when a window is maximized or borderless fullscreen on that monitor — handles minimize, close, `Win+D`, hidden/cloaked windows, and virtual desktop switching.
- **Multi-Monitor Support:** Tracks each monitor's taskbar independently via `Shell_TrayWnd` / `Shell_SecondaryTrayWnd`.
- **Dark Cream Settings Window:** Native Direct2D/DirectWrite UI with live preview, tray menu sync, fixed OK/Cancel footer, scrollable content, 100%–200% DPI scaling, keyboard navigation, and screen reader labels.
- **Extras:**
  - **Taskbar Volume Control:** Scroll the mouse wheel over the taskbar to adjust volume using native Windows `VK_VOLUME_UP` / `VK_VOLUME_DOWN` keys.
  - **Dock Hover Animation:** Smooth Gaussian water-wave ripple across taskbar icons on hover with a **Hover Zoom** slider (`105%`–`160%`), driven by native XAML `Storyboard` animations.
- **System Tray Menu:** Quick mode switching, opacity, color picker, **When Maximized**, **Extras**, **Settings**, and **Exit**.
- **First-Run Welcome:** Dark cream welcome shown once on first manual launch explaining tray behavior and syncing the **Start with Windows** option.
- **Start with Windows:** Off by default; uses `HKCU\Software\Microsoft\Windows\CurrentVersion\Run\FixTB` with `--startup` (silent tray launch, no admin rights).
- **Local Settings & Optional Logging:** Settings saved in `%LOCALAPPDATA%\FixTB\settings.ini`. Optional bounded logs (`fixtb.log` and `fixtb-tap.log`, off by default, max 256 KB each, no window titles or personal data).
- **Privacy First:** **Zero network access, zero auto-updater, zero telemetry, zero admin rights.**

## Tech Stack
| Layer | Technology |
| --- | --- |
| Language | C++20 (MSVC, static `/MT` runtime) |
| App & Hooks | Win32 API (`SetWinEventHook`, `WH_MOUSE_LL`, `Shell_NotifyIconW`, `SendInput`) |
| Settings & Welcome UI | Direct2D, DirectWrite, WIC, DWM dark title bar, MSAA (`IAccessible`) |
| Taskbar Styling | C++/WinRT & XAML Diagnostics (`xamlOM.h`) |
| Icons & Artwork | Original SVGs rendered to `.ico` / 2x+ `.png` via `@resvg/resvg-js` |
| Build & Packaging | CMake, Inno Setup 6 (per-user installer), GitHub Actions (`windows-latest`) |

## Safety & Crash-Loop Guard
- **Clean exit / crash / kill recovery:** `FixTB.ExplorerTap.dll` waits directly on the `FixTB.exe` process handle (`RegisterWaitForSingleObject`, no polling). If `FixTB.exe` exits, crashes, or is killed, the DLL restores the original taskbar styling.
- **Explorer restart recovery:** Uses a hidden top-level window (not `HWND_MESSAGE`) to receive `TaskbarCreated`, `WM_DISPLAYCHANGE`, and `WM_SETTINGCHANGE`. Non-restart `TaskbarCreated` broadcasts with the same Explorer PID are ignored.
- **Crash-loop guard:** Tracks consecutive `explorer.exe` restarts within **30 seconds** of attach (`CrashCount`, `LastAttachEpochSec`, `CrashGuardTripped` in `settings.ini`). At **3 crashes**, automatic injection stops until reset via **Settings → Behavior → Reset Crash Guard**, tray menu, or `FixTB.exe --reset-crash-guard`.

## Windows 11 Build Support
FixTB checks for Windows 11 (`build >= 22000`) and exits safely with a message on unsupported builds.
- **Tested on:** Windows 11 26H2 (`Build 26300.10253`)
- **Other Windows 11 builds (`>= 22000`):** Untested — internal taskbar XAML element names may vary across feature updates.

## Downloads & Installation
GitHub Actions uploads two x64 artifacts on every push:
1. **Installer (`FixTB-Setup-x64.exe`, Inno Setup)** — Installs per-user with **no admin rights** to `%LOCALAPPDATA%\Programs\FixTB` (custom folder allowed), adds a Start Menu shortcut and Windows Installed apps entry, offers optional **Start with Windows** (unchecked) and **Desktop shortcut** (unchecked), and launches FixTB after install (checked). Upgrading cleanly closes FixTB and keeps your settings.
2. **Portable (`FixTB-win-x64.zip`)** — Single standalone `FixTB.exe` (embedded helper DLL, icons, artwork, and static `/MT` CRT) plus `LICENSE`. Extract once and run from any folder.

## Launch Behavior
- Opening **FixTB** manually opens **Settings** (on the very first manual launch only, a small welcome window appears first).
- Opening FixTB while it is already running brings the existing **Settings** window to the front instead of starting a second copy.
- When started with Windows (`--startup`), FixTB runs silently in the tray with no window.
- Closing **Settings** keeps FixTB running in the tray. Choose **Exit** in the tray menu to restore the taskbar and quit.

## Uninstalling
The uninstaller closes FixTB cleanly (restoring the normal taskbar first), removes program files, shortcuts, the `HKCU` startup entry, and extracted helper DLLs in `%LOCALAPPDATA%\FixTB\tap`. It asks whether to also delete settings and logs (**No / keep** by default).

> **Note on locked DLL cleanup without admin rights:** Scheduling a locked file for deletion on next reboot (`MOVEFILE_DELAY_UNTIL_REBOOT`) requires administrator privileges in Windows. Because FixTB's uninstaller runs without admin rights, if `explorer.exe` still has an extracted DLL loaded, the uninstaller asks whether to restart **Windows Explorer** to remove it immediately — or leave it in `%LOCALAPPDATA%\FixTB\tap` until your next sign-out or restart.

## Project Status
FixTB is a **personal project** with **no official releases** and **no network access, auto-updater, or telemetry**.

## License
MIT — see [LICENSE](LICENSE).

---

<div align="center">
  <strong>This project supports Palestine 🇵🇸</strong>
</div>
