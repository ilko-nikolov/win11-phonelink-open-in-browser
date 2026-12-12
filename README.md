# Win11 Phone Link Open in Browser

[![Windows 11 x64](https://img.shields.io/badge/Windows%2011-x64-0078D4?style=flat-square)](https://github.com/ilko-nikolov/win11-phonelink-open-in-browser)
[![Language](https://img.shields.io/badge/C11-Zig%20cc-F7A41D?style=flat-square)](https://ziglang.org/)
[![Background apps](https://img.shields.io/badge/extra%20processes-0-2EA043?style=flat-square)](#how-it-works-under-the-hood)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue?style=flat-square)](LICENSE)

[Българска версия](docs/README.bg.md) | [Technical & agent guide](AGENTS.md)

Open Android app notifications from Microsoft Phone Link directly in your Windows default browser instead of triggering Phone Screen remote app streaming.

This native WinRT plugin runs inside Windows' existing Push Notifications service (`WpnUserService`). It adds no background `.exe`, no tray icon, no `ServiceDll` proxy, and no modifications to `System32` or `WindowsApps`. When you click a Phone Link toast banner or an alert in Windows Notification Center (`Win + N`), it opens the app's website (from a 147-app catalog plus your own custom rules) or a Google search for that app in your default browser (Chrome, Firefox, Brave, Edge, Vivaldi, etc.).

> [!NOTE]
> AI-written codebase: this project (reverse engineering, C implementation, PowerShell scripts, and documentation) was written by AI, built and refined with Gemini 4 Neon (Extra High), under human direction and verified on a live Windows 11 machine.

## What problem this solves

On Android phones that advertise Phone Screen / Apps support, Microsoft Phone Link hides the option to open notifications in your browser. Even if you turn off Apps in Phone Link Settings, clicking a Windows notification banner from YouTube, ChatGPT, Messenger, Reddit, Gmail, or other mobile apps opens a remote streaming prompt ("We need your permission to open <App>") instead of opening the website on your PC.

| Behavior | Stock Windows 11 Phone Link | With Win11 Phone Link Open in Browser |
| :--- | :--- | :--- |
| Click Android app banner or `Win + N` alert | Prompts for Phone Screen remote streaming ("We need your permission...") | Opens the app's website in your Windows default browser |
| Unmapped Android app notification | Prompts for Phone Screen remote streaming | Opens a Google search (`google.com/search?q=<AppName>`) in your default browser |
| SMS (`YourPhoneMessages*`) and calls (`YourPhoneCalling`) | Handled in Phone Link | Untouched, stays in Phone Link |
| Inline quick-reply, mark as read, dismiss, snooze | Handled in Phone Link | Untouched, stays in Phone Link |
| Extra background apps, tray icons, or RAM hooks | None | None |

> [!IMPORTANT]
> Scope limitation (banners and `Win + N` only): this plugin only intercepts Windows toast banners and notifications clicked in Windows Notification Center (`Win + N`). Clicking a notification inside the Phone Link app window itself still triggers Phone Link's remote connection prompt.
>
> Why: clicks inside the Phone Link window are handled internally inside `PhoneExperienceHost.exe` (`NotificationNavigationApplicationService` -> `ms-phone:remoting`) and never pass through Windows' `WpnUserService` (`ActivationPlugins`) or shell protocol activation. Intercepting in-app clicks would require injecting/patching a 124 MiB NativeAOT Microsoft Store app (protected by ACG/CET and auto-updated by Microsoft Store) or running a separate background watcher process, which contradicts the zero-daemon, update-safe design of this project. For missed notifications, open Windows Notification Center (`Win + N`) and click them there so they open directly in your browser.

## Safety by design

- `C:\Windows\System32` and `C:\Program Files\WindowsApps` are never modified on disk, so `sfc /scannow`, Windows Updates, and Microsoft Store updates to Phone Link stay unaffected.
- Zero runtime code patching, zero IAT hooks, and zero RWX allocations (fully compatible with ACG, CFG, and CET).
- Pure C11 compiled with `zig cc` (`-Wall -Wextra -Werror`) linking only standard Windows DLLs (`kernel32`, `advapi32`, `shell32`, `ole32`, and UCRT API sets).
- Non-Phone-Link notifications and SMS/Calling/inline actions immediately return `E_NOTIMPL` on an allocation-free fast path so Windows handles them normally.
- A lightweight one-shot scheduled task (`Win11PhoneLinkBrowser-SelfHeal`) restores the WinRT plugin registration if a Windows Feature Update ever clears it.
- Everything installs to `C:\Program Files\Win11PhoneLinkBrowser` and rolls back cleanly with `uninstall.ps1`.

## Quick start

Requirements: Windows 11 (x64) and an Administrator PowerShell prompt for installation. If Zig is not installed, `build.ps1` installs `zig.zig` automatically via `winget`.

```powershell
# 1. Build dist\phonelink_toast_activator.dll, dist\phonelink_browser_ctl.exe, and copy default_mappings.json
.\build.ps1

# 2. Install and restart WpnUserService (Administrator PowerShell)
.\install.ps1
```

> [!NOTE]
> If PowerShell blocks local scripts with its default execution policy, run them via `powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1` (and the same for `install.ps1` / `uninstall.ps1`).

Verify the registration and active settings at any time:

```powershell
& "C:\Program Files\Win11PhoneLinkBrowser\phonelink_browser_ctl.exe" status
```

## Uninstall

Run in an Administrator PowerShell prompt:

```powershell
.\uninstall.ps1
```

This removes the `ActivationPlugins` and `ActivatableClassId` subkeys, deletes the scheduled task and `%ProgramFiles%\Win11PhoneLinkBrowser`, restores parent registry key ownership to `NT SERVICE\TrustedInstaller`, and restarts `WpnUserService_<LUID>`. Your personal config at `%LOCALAPPDATA%\Win11PhoneLinkBrowser` is preserved unless you pass `-PurgeConfig`.

---

## Customization and mappings

<details>
<summary>Mapping layers, default_mappings.json, and per-user mappings.json</summary>

No Android package mappings are hardcoded in C. Rules are loaded dynamically in three layers (later layers override earlier ones):

1. Shared catalog: `C:\Program Files\Win11PhoneLinkBrowser\default_mappings.json` (ships with 147 popular global apps: YouTube/ReVanced/Morphe, Gmail, Messenger, WhatsApp, Discord, Telegram, Signal, Slack, Teams, ChatGPT, Claude, Perplexity, Reddit, X, Instagram, TikTok, Spotify, Steam, GitHub, banks/payments, streaming, cloud drives, and more).
2. Per-user config: `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json` (created automatically on first install; edit anytime without recompiling or restarting the service):

```json
{
  "enabled": true,
  "browserMode": "default",
  "interceptGroupClicks": true,
  "fallbackUrlTemplate": "https://www.google.com/search?q={query}",
  "mappings": {
    "com.example.localbank": "https://online.examplebank.com",
    "com.example.keepinphonelink": "passthrough"
  }
}
```

3. Registry overrides: `HKCU\Software\Win11PhoneLinkBrowser` (`Enabled`, `InterceptGroupClicks`, `BrowserMode`, `FallbackUrlTemplate`) and `HKCU\Software\Win11PhoneLinkBrowser\Mappings\<android.package>`.

Supported settings and mapping values:
- `"browserMode"`: `"default"` (default; opens in your Windows default browser via native `ToastActivator_Protocol`) or `"edge"` (forces Microsoft Edge via `MSEdgeHTM` / `msedge.exe` even if another browser is default).
- `"fallbackUrlTemplate"`: search URL for unmapped apps (`{query}` is replaced with the URL-encoded Android app display name). Defaults to `https://www.google.com/search?q={query}`; you can change it to DuckDuckGo, Kagi, or any search URL.
- `"https://..."` / `"http://..."`: open this exact URL directly.
- `"fallback"` or `"search"`: force the `fallbackUrlTemplate` search even if `default_mappings.json` has a direct URL.
- `"passthrough"` or `""`: let stock Phone Link handle clicks for that package.

Compile-time overrides are also supported via `build.ps1`:

```powershell
.\build.ps1 -BrowserMode edge -FallbackUrlTemplate "https://duckduckgo.com/?q={query}"
```

`install.ps1` also accepts `-Rebuild` and `-InstallDir <path>`.

</details>

<details>
<summary>Auto-generate personal mappings with an AI assistant</summary>

If you use regional banks, couriers, local stores, or Android PWAs not covered by `default_mappings.json`, you can have a local AI coding assistant (Codex, Claude Code, Antigravity, Cursor, Copilot, etc.) populate your personal `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json` automatically.

Option A: Without ADB (uses apps Phone Link has already synced to Windows)

```text
Run `"C:\Program Files\Win11PhoneLinkBrowser\phonelink_browser_ctl.exe" list-apps --unmapped --json` to see my unmapped Phone Link Android apps. For each app that has a legitimate official public web portal (banks, couriers, stores, regional services), look up its official HTTPS website and merge it into `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json` under `"mappings"`, preserving all existing settings and entries. Skip phone-only utilities, system services, and private/internal company apps. Do not modify `default_mappings.json` or commit my personal mappings file to git.
```

Option B: With ADB connected (scans every user-installed app on your phone)

Connect your phone with USB debugging enabled and paste:

```text
Run `adb shell pm list packages -3` (and check `adb shell dumpsys package <pkg>` for any `org.chromium.webapk.*` PWAs) to see what apps are installed on my phone. Compare them against `C:\Program Files\Win11PhoneLinkBrowser\default_mappings.json`. For any missing apps that have a real official public web portal, merge them into my local `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json` under `"mappings"`, preserving my existing settings and rules. Skip phone-only utilities, hardware companion apps, and any private/internal company apps. Edit only `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json`.
```

</details>

<details>
<summary>CLI commands and log file (phonelink_browser_ctl.exe)</summary>

Installed at `C:\Program Files\Win11PhoneLinkBrowser\phonelink_browser_ctl.exe`. Runtime activity logs to `%LOCALAPPDATA%\Win11PhoneLinkBrowser\service.log` (auto-rotates at `64 KiB`):

```powershell
phonelink_browser_ctl.exe status                         # Inspect registration, WpnUserService, browser mode, and config
phonelink_browser_ctl.exe list-apps                      # List all Phone Link apps seen in wpndatabase.db
phonelink_browser_ctl.exe list-apps --unmapped           # Show only apps falling back to Google search
phonelink_browser_ctl.exe list-apps --unmapped --json    # JSON output for scripts and AI assistants
phonelink_browser_ctl.exe resolve com.openai.chatgpt     # Test URL resolution without launching a browser
phonelink_browser_ctl.exe set-map com.example.app https://example.com
phonelink_browser_ctl.exe del-map com.example.app
phonelink_browser_ctl.exe test-activate com.openai.chatgpt --via-switch
phonelink_browser_ctl.exe restart-service                # Restart WpnUserService_<LUID>
phonelink_browser_ctl.exe self-heal                      # Verify/repair WinRT registration after Windows Updates
```

</details>

## Troubleshooting missing Windows banners

- App appears in Phone Link's feed, but no Windows toast banner pops up (common with Gmail and other Android apps): Windows Phone Link (`PhoneExperienceHost.dll`) requires Android notification importance `>= 4` (`IMPORTANCE_HIGH`). Open Android Settings -> Apps -> [App] -> Notifications -> [Category] and turn on "Banner" / "Pop on screen" (High importance).
- Reddit (`com.reddit.frontpage`) notifications never arrive in Phone Link: Reddit sets `FLAG_GROUP_SUMMARY` on individual notifications, so Android's Link to Windows drops them before sending to Windows. Use the companion Morphe patch bundle [morphe-reddit-phonelink-patches](https://github.com/ilko-nikolov/morphe-reddit-phonelink-patches) to fix Reddit's notification flags.

## How it works under the hood

<details>
<summary>Technical details and architecture diagram</summary>

```mermaid
flowchart LR
    Shell["ShellExperienceHost (Banner / Win + N)"] -->|"COM"| Wpn["WpnUserService (ToastActivatorSwitch)"]
    Wpn -->|"priority=100"| Plugin["phonelink_toast_activator.dll"]
    Plugin -->|"Non-app / SMS / Calls / Inline actions -> E_NOTIMPL"| Stock["Stock Windows Activators"]
    Plugin -->|"YourPhoneNotifications_<pkg>"| Maps["default_mappings.json + mappings.json + wpndatabase.db"]
    Maps -->|"URL or Google fallback"| Proto["ToastActivator_Protocol -> Default Browser"]
```

- Windows' `wpnclient.dll!CToastActivatorSwitch` loads registered WinRT classes from `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\PushNotifications\ActivationPlugins` sorted by `priority` (descending). Built-in handlers use `priority = 0..1`; `Win11PhoneLinkBrowser.ToastActivator` registers with `priority = 100`.
- On any toast click, `Activate` checks whether the AUMID starts with `Microsoft.YourPhone_8wekyb3d8bbwe!YourPhoneNotifications_` and whether the click is a normal body/group click (passing through `background`, `system`, `dismiss`, `snooze`, non-empty `userInput`, and `notificationInlineActionIndex=` inline buttons via `E_NOTIMPL`).
- For matching notifications, the plugin resolves the Android package name against `default_mappings.json`, `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json`, and `HKCU\Software\Win11PhoneLinkBrowser\Mappings`.
- For unmapped packages, it reads `%LOCALAPPDATA%\Microsoft\Windows\Notifications\wpndatabase.db` read-only via Windows' built-in `System32\winsqlite3.dll`, extracts the app's `DisplayName` from `HandlerAssets`, and formats `fallbackUrlTemplate` (Google Search by default).
- Finally, it launches the resolved URL through Windows' native `Windows.Internal.Notifications.ToastActivator_Protocol` (which transfers foreground focus cleanly to your default browser), falling back to `ShellExecuteExW("open", url)` if needed.

See [AGENTS.md](AGENTS.md) for reverse-engineered internals, vtable layout, and safety invariants.

</details>

## License

[MIT](LICENSE)
