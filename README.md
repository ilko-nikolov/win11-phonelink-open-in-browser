# Win11 Phone Link Browser Redirect

[Bulgarian documentation](docs/README.bg.md) | [Default mappings](default_mappings.json) | [Agent guide](AGENTS.md)

Native Windows 11 toast activation plugin in C11 that redirects clicks on Microsoft Phone Link mobile app notifications (banners and Action Center) to configured websites or a web search fallback in Microsoft Edge (`MSEdgeHTM`) or your default browser, with no background daemon, no tray icon, no `ServiceDll` proxy, and no modified files in `C:\Windows\System32` or `C:\Program Files\WindowsApps`.

## Why Phone Link stopped opening notifications in the browser

1. On Android phones that advertise Phone Screen / Apps support (such as OnePlus, Samsung, and other Link to Windows devices), Microsoft Phone Link hides the "Allow my notifications to launch my default browser" toggle in Settings -> Features -> Notifications and routes notification clicks into `ms-phone:remoting` ("We need your permission to open ..."), even when Apps is disabled.
2. Phone Link posts each mirrored Android app's notifications under a Windows Toast Collection AppUserModelId of the form `Microsoft.YourPhone_8wekyb3d8bbwe!YourPhoneNotifications_<android.package.name>` (for example `..._com.google.android.youtube`, `..._com.facebook.orca`, `..._com.openai.chatgpt`).
3. Patching `PhoneExperienceHost.dll` (NativeAOT binary inside `WindowsApps`) in RAM would require an external background injector and would break on Microsoft Store updates.

## How this project solves it

- Native Windows 11 `ActivationPlugins` extension: `C:\Windows\System32\wpnclient.dll` (`CToastActivatorSwitch::RuntimeClassInitialize`) loads priority-ordered WinRT `IWpnToastActivator` plugins from `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\PushNotifications\ActivationPlugins` inside the per-user `WpnUserService_<LUID>` host (`svchost.exe -k UnistackSvcGroup`). Built-in `RoutingActivator` and `ToastActivator_Collection` use `priority = 1`, while `Protocol`/`Foreground`/`Background`/`AppLaunch` default to `0`.
- Pure C11 WinRT DLL (`phonelink_toast_activator.dll`): registered as `Win11PhoneLinkBrowser.ToastActivator` with `priority = 100`. No code patching, no IAT hooks, no RWX memory, and no `ServiceDll` replacement. Compatible with ACG, CFG, and CET User Shadow Stack.
- Selective interception:
  - Intercepts notification body clicks (and optional Action Center group header clicks) on `Microsoft.YourPhone_8wekyb3d8bbwe!YourPhoneNotifications_<android.package.name>`.
  - Leaves SMS (`YourPhoneMessages*`), calls (`YourPhoneCalling`), setup/status toasts, other Windows apps, inline reply / mark-as-read / mute actions (`activationType = "background"`, non-empty `userInput`, or `notificationInlineActionIndex=`), and dismiss/snooze (`activationType = "system"`) untouched by returning `E_NOTIMPL`.
- External mapping files + automatic search fallback:
  - Mappings are not hardcoded in C. On every notification click, the plugin merges three layers in order:
    1. `%ProgramFiles%\Win11PhoneLinkBrowser\default_mappings.json` (shared catalog of 140+ global apps, updated automatically when you pull and reinstall).
    2. `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json` (your personal settings and custom/regional/override rules, preserved across updates).
    3. `HKCU\Software\Win11PhoneLinkBrowser` (optional registry overrides and `set-map` entries).
  - For unmapped Android packages (or entries set to `"fallback"` / `"bing"`), queries `%LOCALAPPDATA%\Microsoft\Windows\Notifications\wpndatabase.db` read-only via Windows' built-in `System32\winsqlite3.dll` for the app's `HandlerAssets` `DisplayName` and expands `fallbackUrlTemplate` (default `https://www.bing.com/search?q={query}`, customizable to Google, DuckDuckGo, or any URL template).
  - Launches URLs through Windows' own `Windows.Internal.Notifications.ToastActivator_Protocol` when `https` is bound to `MSEdgeHTM` (preserving shell foreground focus transfer), or directly via `msedge.exe` resolved from `HKCR\MSEdgeHTM\shell\open\command` if `browserMode` is `"edge"` and another default browser is active.
- Hot reload and update self-heal: edits to `default_mappings.json`, `mappings.json`, or `HKCU` take effect on the very next notification click with no recompile and no service restart. A one-shot scheduled task (`Win11PhoneLinkBrowser-SelfHeal`) runs `phonelink_browser_ctl.exe self-heal` at startup/logon to restore registration if a Windows Feature Update resets it.

## Default mappings ([default_mappings.json](default_mappings.json))

Over 140 popular global Android apps are included out of the box in [default_mappings.json](default_mappings.json) (PRs adding well-known global apps are welcome without touching C code):

| Category | Included apps |
| :--- | :--- |
| Messaging & social | Messenger (+ Lite), Facebook (+ Lite), WhatsApp (+ Business), Telegram (+ Web APK, Telegram X), Discord, Instagram, Threads, X / Twitter, Reddit, Bluesky, LinkedIn, Snapchat, Pinterest, Tumblr, Quora, Substack, Medium, Patreon, Goodreads, Letterboxd, Strava, Element, Zoom, Google Chat, TikTok (+ Lite, Trill) |
| Video, music & gaming | YouTube (official, ReVanced, Morphe), YouTube Music, YouTube Studio, Spotify, SoundCloud, Deezer, Tidal, Apple Music, Twitch, Kick, Netflix, Prime Video, Disney+, Max / HBO Max, Crunchyroll, Plex, Steam, PlayStation, Xbox, Roblox, Chess.com, Lichess |
| AI assistants | ChatGPT, Claude, Google Gemini, Perplexity, Microsoft Copilot, Grok, DeepSeek, Mistral Le Chat, Poe |
| Email, cloud & productivity | Gmail, Outlook, Proton Mail, Tuta Mail, Fastmail, Yahoo Mail, Slack, Microsoft Teams, GitHub, Notion, Todoist, TickTick, Trello, Asana, Evernote, Canva, Figma, Bitwarden, 1Password, OneDrive, Microsoft To Do, OneNote, Dropbox, MEGA, Proton Drive, Proton Calendar |
| Google services | Calendar, Keep, Tasks, Drive, Docs, Sheets, Slides, Photos, Maps, Translate, Meet, Wallet, Voice, Classroom, News, Find My Device, Contacts |
| Shopping, travel, delivery & finance | Amazon, Kindle, Audible, Temu, AliExpress, eBay, Etsy, SHEIN, IKEA, Vinted, Revolut, Wise, PayPal, Coinbase, Binance, Trading 212, TradingView, Booking.com, Airbnb, Uber, Uber Eats, DoorDash, Bolt, Wolt, Glovo, 17TRACK, Flightradar24, Tripadvisor, Skyscanner, Ryanair, Wizz Air, Duolingo, Coursera, Udemy, Waze, Shazam, Speedtest |
| Any other mirrored app | Opens `fallbackUrlTemplate` with the app's `DisplayName` from `wpndatabase.db` |

## Runtime configuration (no recompile or restart needed)

Edit `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json` (created automatically on install and never overwritten on update). Because all 140+ defaults already load from `default_mappings.json`, your personal file only needs your preferences and local/regional overrides:

```json
{
  "enabled": true,
  "browserMode": "edge",
  "interceptGroupClicks": true,
  "fallbackUrlTemplate": "https://www.google.com/search?q={query}",
  "mappings": {
    "com.amazon.mShop.android.shopping": "https://www.amazon.de",
    "com.example.localbank": "https://online.localbank.example",
    "com.example.phoneonly": "passthrough"
  }
}
```

Special mapping values in `mappings.json` or `HKCU`:
- `"https://..."` / `"http://..."`: open this URL directly.
- `"fallback"` or `"bing"`: force the fallback search URL even for an app mapped in `default_mappings.json`.
- `"passthrough"` or `""`: let Phone Link handle that specific app normally.

Registry overrides under `HKCU\Software\Win11PhoneLinkBrowser` (highest priority):
- `Enabled` (`REG_DWORD`, `0` or `1`)
- `BrowserMode` (`REG_SZ`, `"edge"` or `"default"`)
- `InterceptGroupClicks` (`REG_DWORD`, `0` or `1`)
- `FallbackUrlTemplate` (`REG_SZ`, default `"https://www.bing.com/search?q={query}"`)
- `HKCU\Software\Win11PhoneLinkBrowser\Mappings\<android.package.name>` (`REG_SZ`, URL / `"fallback"` / `"passthrough"`)

Compile-time defaults in `src/config.h` can also be overridden via `build.ps1`:
- `-BrowserMode <edge|default>`
- `-DisableGroupClicks`
- `-FallbackUrlTemplate "<url with {query}>"`
- `-Priority <int>` (default `100`)
- `-NoRuntimeConfig`

## Auto-generate your personal mappings with an AI assistant

If you have a local AI coding assistant on your PC (Claude Code, Codex, Antigravity, Cursor, Gemini CLI, Copilot, etc.), you do not need to write regional or local app mappings by hand.

### Option A: No USB cable or ADB required (from Windows notification history)

Run `phonelink_browser_ctl.exe list-apps --unmapped --json`, or paste this prompt into your AI assistant:

```text
Run `"C:\Program Files\Win11PhoneLinkBrowser\phonelink_browser_ctl.exe" list-apps --unmapped --json` to list my unmapped Phone Link Android apps. For each app that has an official public web app or portal (local banks, couriers, stores, regional services), verify the official HTTPS URL and merge it into `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json` under `"mappings"`, preserving all existing settings and entries. Skip phone-only utilities, system services, and any internal/work apps. Do not edit `default_mappings.json` or commit personal mappings to git.
```

### Option B: With ADB connected (scans every installed app on your phone)

Connect your phone with USB debugging enabled and paste this prompt into your AI assistant:

```text
Run `adb shell pm list packages -3` (and check `adb shell dumpsys package <pkg>` for any `org.chromium.webapk.*` PWAs) to see what apps are installed on my phone. Compare them against `C:\Program Files\Win11PhoneLinkBrowser\default_mappings.json`. For any missing apps that have a real official public web portal, merge them into my local `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json` under `"mappings"`, preserving my existing settings and rules. Skip phone-only utilities, hardware companion apps, and any private/internal company apps. Edit only `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json`.
```

## Build and install

Requirements: Windows 11 x64, Zig (`build.ps1` installs `zig.zig` via `winget` if absent), Administrator PowerShell for installation.

```powershell
# Build dist\phonelink_toast_activator.dll, dist\phonelink_browser_ctl.exe, and copy default_mappings.json
powershell -ExecutionPolicy Bypass -File .\build.ps1

# Install in an elevated (Administrator) PowerShell terminal (supports -Rebuild and -InstallDir)
powershell -ExecutionPolicy Bypass -File .\install.ps1
```

## Management commands (`phonelink_browser_ctl.exe`)

Installed at `C:\Program Files\Win11PhoneLinkBrowser\phonelink_browser_ctl.exe`. Runtime activity logs to `%LOCALAPPDATA%\Win11PhoneLinkBrowser\service.log` (rotates at `64 KiB`):

```powershell
phonelink_browser_ctl.exe status
phonelink_browser_ctl.exe list-apps
phonelink_browser_ctl.exe list-apps --unmapped
phonelink_browser_ctl.exe list-apps --unmapped --json
phonelink_browser_ctl.exe resolve com.openai.chatgpt
phonelink_browser_ctl.exe set-map com.example.app https://example.com
phonelink_browser_ctl.exe del-map com.example.app
phonelink_browser_ctl.exe test-activate com.openai.chatgpt --via-switch
phonelink_browser_ctl.exe restart-service
phonelink_browser_ctl.exe self-heal
```

## Troubleshooting missing Windows banners

- App appears in Phone Link's feed, but no Windows toast banner pops up (common with Gmail and some Android channels): Windows Phone Link requires Android notification importance `>= 4` (`IMPORTANCE_HIGH`). Open Android Settings -> Apps -> [App] -> Notifications -> [Category] and turn on "Banner" / "Pop on screen" (High importance).
- Reddit (`com.reddit.frontpage`) notifications never arrive in Phone Link: Reddit sets `FLAG_GROUP_SUMMARY` on single notifications, so Android's Link to Windows drops them before sending. Use the companion Morphe patch bundle [morphe-reddit-phonelink-patches](https://github.com/ilko-nikolov/morphe-reddit-phonelink-patches) to fix Reddit's notification flags.

## Uninstall

Run in an Administrator PowerShell terminal:

```powershell
powershell -ExecutionPolicy Bypass -File .\uninstall.ps1
```

This removes the `ActivationPlugins` and `ActivatableClassId` subkeys, deletes the scheduled task and `%ProgramFiles%\Win11PhoneLinkBrowser`, restores parent registry key permissions, and restarts `WpnUserService_<LUID>`. Your config at `%LOCALAPPDATA%\Win11PhoneLinkBrowser` is preserved unless you pass `-PurgeConfig`.

## License

[MIT](LICENSE)
