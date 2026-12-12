# Agent Instructions (AGENTS.md)

This document defines the architecture, reverse-engineered Windows 11 notification internals, invariants, and modification rules for AI coding agents working on `win11-phonelink-open-in-browser`.

## Project goal and design constraints

Redirect clicks on Microsoft Phone Link mobile app toast notifications (`Microsoft.YourPhone_8wekyb3d8bbwe!YourPhoneNotifications_*`) to configured websites or a Google fallback search (`https://www.google.com/search?q={query}`) in the user's Windows default browser (with optional explicit Microsoft Edge mode), while keeping SMS (`YourPhoneMessages*`), calls (`YourPhoneCalling`), inline quick-reply/background actions, and all other Windows notifications untouched:
1. No persistent external daemon `.exe`, tray icon, background script, or `ServiceDll` proxy. Runtime code executes in-process inside Windows' existing `WpnUserService_<LUID>` (`svchost.exe -k UnistackSvcGroup`) via Windows' built-in WinRT `PushNotifications\ActivationPlugins` architecture.
2. Never modify files in `C:\Windows\System32` or `C:\Program Files\WindowsApps` on disk (`sfc /scannow`, Windows Update, and Microsoft Store update safe).
3. Zero code patching, zero IAT hooks, and zero RWX allocations. Must stay 100% compatible with ACG (`DynamicCodePolicy`), CFG (`ControlFlowGuard`), and CET (`UserShadowStack`).
4. Zero hardcoded usernames or user-specific paths. Resolve all user storage paths dynamically via `%LOCALAPPDATA%` (`GetEnvironmentVariableW` with `SHGetFolderPathW(CSIDL_LOCAL_APPDATA)` fallback).
5. Pure C11 compiled with `zig cc` (`-target x86_64-windows-gnu -std=c11 -O2 -s -Wall -Wextra -Werror`) linking only standard Windows system DLLs (`kernel32`, `advapi32`, `shell32`, `ole32`, and Windows UCRT API sets `api-ms-win-crt-*`).

## Reverse-engineered Windows internals (Build 26100 / 26300)

Verified directly against `WpnUserService.dll`, `wpncore.dll`, `NotificationController.dll`, and `wpnclient.dll` with Microsoft public PDBs (`WpnUserService.pdb`, `wpncore.pdb`, `NotificationController.pdb`, `WpnClient.pdb`):

- Host process (`WpnUserService_<LUID>`, `svchost.exe -k UnistackSvcGroup`):
  - Dedicated per-user `svchost.exe` instance running under the logged-in user's token (NOT shared with `LocalSystem` services in `WpnService`).
  - Loads `NotificationController.dll`, `wpncore.dll`, `wpnclient.dll`, `wpnapps.dll`, and `winsqlite3.dll`.
  - Mitigations: `Signature = 0x0`, `ImageLoad = 0x0`, `ControlFlowGuard = 0x1`, `UserShadowStack = 0x2`.
- Toast click activation path:
  - `ShellExperienceHost.exe` (`Windows.UI.ActionCenter.dll`) calls over COM (`NotificationControllerPS.dll`) into `NotificationController.dll` inside `WpnUserService_<LUID>`.
  - `MainControllerImpl::ActivateNotificationInternal` -> `NotificationItem::Activate` -> `AgnosticActivator::ActivateInternal` -> `AgnosticActivator::ActivateInternalNow`.
  - `AgnosticActivator::CreateSwitchIfNecessary` calls `CreateWpnToastActivatorSwitch`, which activates `Windows.Internal.Notifications.ToastActivatorSwitch` in `wpnclient.dll`.
- Built-in plugin loader (`wpnclient.dll!CToastActivatorSwitch::RuntimeClassInitialize`):
  - Enumerates subkeys of `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\PushNotifications\ActivationPlugins`.
  - Each subkey name is a WinRT ActivatableClassId activated via `RoActivateInstance` and queried for `IID_IWpnToastActivator` (`{6152E266-8805-4B1E-9FC9-4DF263E44E8B}`).
  - Reads optional DWORD `priority` (default `0`) and sorts plugins in descending unsigned order (`std::_Insertion_sort_unchecked` at `0x202e8`: moves larger `priority` to front). Built-in `RoutingActivator` and `ToastActivator_Collection` have `priority = 1`; `Protocol`/`Foreground`/`Background`/`AppLaunch` default to `0`.
  - Failed `RoActivateInstance` or `QueryInterface` entries are skipped safely without breaking other plugins.
  - `CToastActivatorSwitch::Activate` iterates plugins in sorted order, calling vtable slot 7 (`+0x38`). The first plugin returning `SUCCEEDED(hr)` stops the loop; returning `E_NOTIMPL` (`0x80004001`) passes control to the next plugin.
  - `CToastActivatorSwitch::CanActivate` iterates plugins calling vtable slot 8 (`+0x40`) until one sets `*canActivate = TRUE`.
- Exact `IWpnToastActivator` vtable (`IID = {6152E266-8805-4B1E-9FC9-4DF263E44E8B}`):
  - `[0..2]` `IUnknown` (`QueryInterface`, `AddRef`, `Release`)
  - `[3..5]` `IInspectable` (`GetIids`, `GetRuntimeClassName`, `GetTrustLevel`)
  - `[6]` (`+0x30`) `put_Context(uint32_t contextType, IUser *user, IPropertySet *properties)`
  - `[7]` (`+0x38`) `Activate(HSTRING aumid, HSTRING arguments, HSTRING activationType, IPropertySet *hints, IPropertySet *userInput)`
  - `[8]` (`+0x40`) `CanActivate(HSTRING aumid, HSTRING activationType, IPropertySet *hints, BOOLEAN *canActivate)`
- Phone Link notification schema (verified in `wpndatabase.db` and `PhoneExperienceHost.dll`):
  - Mobile app notifications use Toast Collection AUMID `Microsoft.YourPhone_8wekyb3d8bbwe!YourPhoneNotifications_<android.package.name>` with `ParentId = Microsoft.YourPhone_8wekyb3d8bbwe!App`.
  - Human-readable Android app names are stored in `wpndatabase.db` table `HandlerAssets` (`AssetKey = 'DisplayName'`, joined on `NotificationHandler.PrimaryId`).
  - SMS (`YourPhoneMessages*`), calls (`YourPhoneCalling`), setup (`YourPhoneSetup`), and device status (`YourPhoneDeviceStatus`) do not match the `YourPhoneNotifications_` prefix.
  - Inline notification actions (Quick Reply, Mute, Context Menu, AppProxy) use `activationType = "background"` (`NotificationsToastActivationBackgroundHandler`), dismiss/snooze use `activationType = "system"`, and protocol-type inline action buttons include `notificationInlineActionIndex=` in `arguments` (all passed through via `E_NOTIMPL`).
  - Notification body clicks use `activationType = "protocol"` with `launch = "ms-phone:phonenotifications?deviceid=...&notificationId=...&packagename=...&toastId=..."` (verified in `PhoneExperienceHost.dll` at `0x1a5b19a..0x1a5b3b2`).
- Why Option B (`PhoneExperienceHost.dll` / `YourPhone.Exp.WinRT.dll`) was rejected (and why clicks inside the Phone Link app window are intentionally out of scope):
  - `PhoneExperienceHost.dll` is a 124 MB NativeAOT Store binary (`DynamicCodePolicy = 0x1`, `UserShadowStack = 0x1`, `ImageLoadPolicy = 0x3`) updated frequently by Microsoft Store.
  - Clicking a notification inside the Phone Link UI routes `ms-phone:remoting?notificationId=...` entirely in-process (`0x1ad125e -> 0x05fbd10 -> 0x062a300`, `NotificationNavigationApplicationService` -> `TryActivate` / `TryOpen`) without touching `WpnUserService` or external shell protocol activation. Intercepting it would require runtime RAM hooking/injection or a background watcher process, violating core constraints.

## Repository layout

- `default_mappings.json`: External shared catalog of popular global Android package-to-URL mappings (installed next to the DLL/EXE in `%ProgramFiles%\Win11PhoneLinkBrowser\default_mappings.json`, never hardcoded in C).
- `src/config.h`, `src/config.c`: Compile-time defaults (`#ifndef` macros overridable via `build.ps1`), dynamic heap-allocated mapping list (`Config_Free`), external `default_mappings.json` loader (resolved relative to the current module path), dynamic `%LOCALAPPDATA%` resolution, pure C11 UTF-8 JSON parser for `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json`, `HKCU\Software\Win11PhoneLinkBrowser` override loader, and 64 KiB rotating UTF-8 logger (`service.log`).
- `src/resolver.h`, `src/resolver.c`: Phone Link AUMID prefix matcher, read-only `wpndatabase.db` `DisplayName` query via dynamically loaded `C:\Windows\System32\winsqlite3.dll`, RFC 3986 URL encoder, Google fallback template substitution (`RESOLVE_SEARCH_FALLBACK`), and default `https` ProgId / optional `MSEdgeHTM` detection.
- `src/winrt_defs.h`: Pure C ABI definitions for `HSTRING`, `IInspectable`, `IActivationFactory`, `IWpnToastActivator`, `IMap<HSTRING, IInspectable*>`, `IPropertyValue`, and dynamic `combase.dll` WinRT function pointers.
- `src/toast_activator.c`, `src/phonelink_toast_activator.def`: WinRT in-process server DLL exporting `DllCanUnloadNow` and `DllGetActivationFactory`, implementing `IActivationFactory`, `IWpnToastActivator`, `IAgileObject`, and aggregated `IMarshal` (via `CoCreateFreeThreadedMarshaler`). Delegates launches to `Windows.Internal.Notifications.ToastActivator_Protocol` (with direct `msedge.exe` / `ShellExecuteExW` fallbacks).
- `src/phonelink_browser_ctl.c`: Management CLI (`status`, `list-apps [--unmapped] [--json]`, `resolve`, `test-activate`, `set-map`, `del-map`, `init-config`, `restart-service`, `self-heal`, `unregister`).
- `build.ps1`, `install.ps1`, `uninstall.ps1`: `zig cc` C11 build, `%ProgramFiles%\Win11PhoneLinkBrowser` deployment (binaries + `default_mappings.json`), `Win11PhoneLinkBrowser-SelfHeal` scheduled task registration, and clean rollback.

## Strict safety rules when editing

1. Never activate `Windows.Internal.Notifications.ToastActivatorSwitch` from inside `phonelink_toast_activator.dll`: doing so would cause infinite recursion during switch initialization or activation. Only activate `Windows.Internal.Notifications.ToastActivator_Protocol` directly.
2. Always keep `Activator_CanActivate` delegating (`*canActivate = FALSE; return S_OK;`) so Windows' built-in `ToastActivator_Collection` and `RoutingActivator` perform standard toast validation and hint assembly.
3. Keep the fast-path rejection in `Activator_Activate` allocation-free and I/O-free: any AUMID not starting with `Microsoft.YourPhone_8wekyb3d8bbwe!YourPhoneNotifications_` must immediately return `E_NOTIMPL`.
4. Always skip `background`, `system`, `dismiss`, `snooze` activation types and non-empty `userInput` property sets so inline reply and notification actions continue working in Phone Link.
5. Never call `LoadLibrary`, `CoCreateFreeThreadedMarshaler`, or allocate locks inside `DllMain`. Use `InitOnceExecuteOnce` outside Loader Lock.
6. Never allocate `PlbConfig` (or other large structs) on the stack, and always call `Config_Free(cfg)` before freeing `cfg`: `WpnUserService` threadpool worker threads have small stacks (256-512 KiB), so always `calloc`/`free` `PlbConfig` and `ResolveResult` on the heap and keep `cfg->mappings` dynamically allocated.
7. When modifying `HKLM\...\ActivationPlugins` or `HKLM\...\ActivatableClassId`, always restore `NT SERVICE\TrustedInstaller` as owner of the parent Microsoft keys and grant `BUILTIN\Administrators` / `NT AUTHORITY\SYSTEM` full access only on our own `Win11PhoneLinkBrowser.ToastActivator` subkeys so `uninstall.ps1` and `self-heal` always work cleanly.
8. Keep `self-heal` token-context aware: when invoked by Task Scheduler as `NT AUTHORITY\SYSTEM`, do not write user-profile logs or config files under `systemprofile`.
9. Synchronize `README.md`, `docs/README.bg.md`, and `AGENTS.md` whenever behavior, flags, CLI commands, or registry keys change.

## Verification workflow

1. Build cleanly: `powershell -ExecutionPolicy Bypass -File .\build.ps1` (must pass `-Wall -Wextra -Werror`).
2. Verify PE imports/exports: confirm `dist\phonelink_toast_activator.dll` exports `DllCanUnloadNow` and `DllGetActivationFactory` and imports only `KERNEL32.dll`, `ADVAPI32.dll`, `SHELL32.dll`, `ole32.dll`, and Windows UCRT API sets `api-ms-win-crt-*` (never `libgcc` or `libwinpthread`).
3. Install and verify: run elevated `install.ps1` and check `phonelink_browser_ctl.exe status` reports `ActivationPlugin : REGISTERED (priority=100)`, `ActivatableClassId : REGISTERED`, `WinRT Self-Test : OK (hr=0x00000000)`.
4. Verify live service load: trigger a silent WinRT toast and confirm `phonelink_browser_ctl.exe status` reports `Plugin Loaded InSvc : YES (phonelink_toast_activator.dll)` inside `WpnUserService_<LUID>`.
5. Functional verification:
   - Verify `YourPhoneMessages*`, `YourPhoneCalling`, `App`, `background`, and `system` return `E_NOTIMPL` (`0x80004001`).
   - Verify `test-activate app.morphe.android.youtube --via-switch` returns `S_OK` (`0x00000000`), launches `https://www.youtube.com` in the Windows default browser via `toast_protocol`, and logs to `%LOCALAPPDATA%\Win11PhoneLinkBrowser\service.log`.
   - Verify `uninstall.ps1` cleanly removes both registry subkeys, the scheduled task, and `%ProgramFiles%\Win11PhoneLinkBrowser`, keeping `NT SERVICE\TrustedInstaller` as parent key owner.
