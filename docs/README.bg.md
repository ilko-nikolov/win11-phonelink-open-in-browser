# Win11 Phone Link Open in Browser (Български)

[![Windows 11 x64](https://img.shields.io/badge/Windows%2011-x64-0078D4?style=flat-square)](https://github.com/ilko-nikolov/win11-phonelink-open-in-browser)
[![Language](https://img.shields.io/badge/C11-Zig%20cc-F7A41D?style=flat-square)](https://ziglang.org/)
[![Background apps](https://img.shields.io/badge/extra%20processes-0-2EA043?style=flat-square)](#как-работи-под-капака)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue?style=flat-square)](../LICENSE)

[English README](../README.md) | [Техническа документация (AGENTS.md)](../AGENTS.md)

Отваря Android нотификациите от Microsoft Phone Link директно в браузъра по подразбиране на Windows, вместо да пуска дистанционния екран на телефона (Phone Screen).

Този нативен WinRT плъгин работи директно вътре в системната услуга за нотификации на Windows (`WpnUserService`). Не добавя фонов `.exe` процес, няма tray икона, не ползва `ServiceDll` прокси и не променя файлове в `System32` или `WindowsApps`. Когато кликнеш върху банер от Phone Link или върху известие в Windows Notification Center (`Win + N`), плъгинът отваря директно сайта на приложението (от вградения каталог от 147 популярни приложения + твоите лични правила) или Google търсене в браузъра ти по подразбиране (Chrome, Firefox, Brave, Edge, Vivaldi и др.).

> [!NOTE]
> Код, написан от ИИ: този проект (reverse engineering, C кодът, PowerShell скриптовете и документацията) е написан от изкуствен интелект, разработен и доработен с Gemini 4 Neon (Extra High), под човешко насочване и проверен на реален Windows 11 компютър.

## Какъв проблем решава

При Android телефони, които поддържат Phone Screen / Apps, Microsoft Phone Link скрива настройката за отваряне на нотификациите в браузър. Дори да изключиш Apps в настройките на Phone Link, кликът върху Windows банер от YouTube, ChatGPT, Messenger, Reddit, Gmail или друго мобилно приложение вади прозорец за дистанционно свързване ("We need your permission to open <App>"), вместо да отвори сайта на компютъра.

| Поведение | Стандартен Windows 11 Phone Link | С Win11 Phone Link Open in Browser |
| :--- | :--- | :--- |
| Клик върху банер или известие в `Win + N` | Иска дистанционна връзка с телефона ("We need your permission...") | Отваря сайта на приложението в браузъра по подразбиране |
| Непознато Android приложение | Иска дистанционна връзка с телефона | Отваря Google търсене (`google.com/search?q=<AppName>`) в браузъра по подразбиране |
| SMS (`YourPhoneMessages*`) и обаждания (`YourPhoneCalling`) | Обработват се в Phone Link | Непроменени, остават в Phone Link |
| Бърз отговор (inline reply), маркиране като прочетено, dismiss, snooze | Обработват се в Phone Link | Непроменени, остават в Phone Link |
| Допълнителни фонови процеси, tray икони или RAM пачове | Няма | Няма |

> [!IMPORTANT]
> Ограничение на обхвата (само банери и `Win + N`): този плъгин работи само за Windows toast банерите и известията в Windows Notification Center (`Win + N`). Ако кликнеш върху нотификация вътре в прозореца на самото приложение Phone Link, пак ще се отвори прозорецът за дистанционна връзка.
>
> Причина: кликовете вътре в прозореца на Phone Link се обработват изцяло вътрешно в процеса `PhoneExperienceHost.exe` (`NotificationNavigationApplicationService` -> `ms-phone:remoting`) и изобщо не минават през системната услуга `WpnUserService` (`ActivationPlugins`), нито през протоколна активация на Windows. Прехващането им би изисквало инжектиране/пачване на 124 MiB NativeAOT Microsoft Store приложение (с включени ACG/CET и чести Store ъпдейти) или отделен фонов процес, което противоречи на архитектурата без фонови процеси и без крехки пачове. За пропуснати нотификации ползвай Windows Notification Center (`Win + N`), където кликовете се отварят директно в браузъра.

## Защита и безопасност

- Файловете в `C:\Windows\System32` и `C:\Program Files\WindowsApps` никога не се променят на диска (`sfc /scannow`, Windows Update и Microsoft Store ъпдейтите на Phone Link минават чисто).
- Без пачване на код в RAM, без IAT hooks и без RWX памет (100% съвместимост с ACG, CFG и CET).
- Чист C11, компилиран с `zig cc` (`-Wall -Wextra -Werror`) със зависимости само към стандартни Windows DLL-и (`kernel32`, `advapi32`, `shell32`, `ole32` и UCRT API sets).
- Всички останали Windows нотификации, SMS, обаждания и бутони в нотификациите връщат `E_NOTIMPL` веднага по бърза пътека без алокации, така че Windows си ги обработва стандартно.
- Планирана задача `Win11PhoneLinkBrowser-SelfHeal` възстановява WinRT регистрацията, ако голям Windows Update я занули.
- Всичко се инсталира в `C:\Program Files\Win11PhoneLinkBrowser` и се премахва чисто с `uninstall.ps1`.

## Бърз старт

Изисквания: Windows 11 (x64) и PowerShell като Администратор за инсталацията. Ако Zig не е инсталиран, `build.ps1` инсталира `zig.zig` автоматично през `winget`.

```powershell
# 1. Компилиране на dist\phonelink_toast_activator.dll, dist\phonelink_browser_ctl.exe и копиране на default_mappings.json
.\build.ps1

# 2. Инсталация и рестарт на WpnUserService (PowerShell като Администратор)
.\install.ps1
```

> [!NOTE]
> Ако PowerShell блокира локални `.ps1` скриптове заради политиката по подразбиране, стартирай ги с `powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1` (същото важи за `install.ps1` и `uninstall.ps1`).

По всяко време можеш да провериш състоянието и активните настройки:

```powershell
& "C:\Program Files\Win11PhoneLinkBrowser\phonelink_browser_ctl.exe" status
```

## Деинсталация

Стартирай в PowerShell като Администратор:

```powershell
.\uninstall.ps1
```

Скриптът маха ключовете `ActivationPlugins` и `ActivatableClassId`, изтрива планираната задача и `%ProgramFiles%\Win11PhoneLinkBrowser`, връща собствеността на родителските системни ключове на `NT SERVICE\TrustedInstaller` и рестартира `WpnUserService_<LUID>`. Личната конфигурация в `%LOCALAPPDATA%\Win11PhoneLinkBrowser` се запазва, освен ако не подадеш `-PurgeConfig`.

---

## Настройки и мапинги

<details>
<summary>Слоеве на конфигурацията, default_mappings.json и личен mappings.json</summary>

В C кода няма хардкоднати мапинги за приложения. Правилата се зареждат динамично на три слоя (всеки следващ има приоритет над предишния):

1. Споделен каталог: `C:\Program Files\Win11PhoneLinkBrowser\default_mappings.json` (включва 147 популярни глобални приложения: YouTube/ReVanced/Morphe, Gmail, Messenger, WhatsApp, Discord, Telegram, Signal, Slack, Teams, ChatGPT, Claude, Perplexity, Reddit, X, Instagram, TikTok, Spotify, Steam, GitHub, облачни услуги и др.).
2. Личен конфиг: `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json` (създава се автоматично при инсталация; промените важат веднага без прекомпилиране и без рестарт на услугата):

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

3. Overwrite през регистъра: `HKCU\Software\Win11PhoneLinkBrowser` (`Enabled`, `InterceptGroupClicks`, `BrowserMode`, `FallbackUrlTemplate`) и `HKCU\Software\Win11PhoneLinkBrowser\Mappings\<android.package>`.

Поддържани настройки и стойности на мапингите:
- `"browserMode"`: `"default"` (по подразбиране; отваря в браузъра по подразбиране на Windows през системния `ToastActivator_Protocol`) или `"edge"` (принудително отваря Microsoft Edge през `MSEdgeHTM` / `msedge.exe`, дори друг браузър да е избран по подразбиране).
- `"fallbackUrlTemplate"`: шаблон за търсене при непознати приложения (`{query}` се замества с URL-енкоднатото име на приложението). По подразбиране е `https://www.google.com/search?q={query}`; може да се смени на DuckDuckGo, Kagi или друг адрес.
- `"https://..."` / `"http://..."`: отваря директно този адрес.
- `"fallback"` или `"search"`: използва `fallbackUrlTemplate` дори ако `default_mappings.json` има директен URL.
- `"passthrough"` или `""`: оставя стандартното поведение на Phone Link за конкретния пакет.

Стойности по подразбиране могат да се задават и при компилация чрез `build.ps1`:

```powershell
.\build.ps1 -BrowserMode edge -FallbackUrlTemplate "https://duckduckgo.com/?q={query}"
```

`install.ps1` приема също `-Rebuild` и `-InstallDir <път>`.

</details>

<details>
<summary>Автоматично добавяне на лични приложения чрез AI асистент</summary>

Ако ползваш български банки, куриери, локални магазини или Android PWA приложения, които ги няма в `default_mappings.json`, можеш да накараш локален AI асистент (Codex, Claude Code, Antigravity, Cursor, Copilot и др.) да попълни автоматично личния ти `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json`.

Вариант А: Без ADB (ползва приложенията, които Phone Link вече е синхронизирал в Windows)

```text
Изпълни `"C:\Program Files\Win11PhoneLinkBrowser\phonelink_browser_ctl.exe" list-apps --unmapped --json`, за да видиш неразпознатите ми Phone Link Android приложения. За всяко приложение с официален публичен уеб портал (банки, куриери, магазини, локални услуги) провери официалния HTTPS адрес и го добави в `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json` под `"mappings"`, като запазиш съществуващите настройки и правила. Пропусни чисто телефонни инструменти, системни услуги и вътрешни фирмени приложения. Не пипай `default_mappings.json` и не качвай личния файл в git.
```

Вариант Б: С вързан телефон през ADB (сканира всички инсталирани приложения)

Вържи телефона с включен USB debugging и подай:

```text
Изпълни `adb shell pm list packages -3` (и провери `adb shell dumpsys package <pkg>` за `org.chromium.webapk.*` PWA приложения), за да видиш инсталираните програми на телефона ми. Сравни ги с `C:\Program Files\Win11PhoneLinkBrowser\default_mappings.json`. За липсващите приложения, които имат официален публичен сайт, добави правилата в локалния ми `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json` под `"mappings"`, като запазиш сегашните настройки и записи. Пропусни чисто телефонни приложения и вътрешни фирмени приложения. Редактирай само `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json`.
```

</details>

<details>
<summary>CLI команди и лог файл (phonelink_browser_ctl.exe)</summary>

Инсталиран в `C:\Program Files\Win11PhoneLinkBrowser\phonelink_browser_ctl.exe`. Активността се записва в `%LOCALAPPDATA%\Win11PhoneLinkBrowser\service.log` (ротира се автоматично на `64 KiB`):

```powershell
phonelink_browser_ctl.exe status                         # Проверка на регистрацията, WpnUserService, браузъра и конфига
phonelink_browser_ctl.exe list-apps                      # Списък на всички Phone Link приложения от wpndatabase.db
phonelink_browser_ctl.exe list-apps --unmapped           # Само приложения без директен мапинг
phonelink_browser_ctl.exe list-apps --unmapped --json    # JSON изход за скриптове и AI асистенти
phonelink_browser_ctl.exe resolve com.openai.chatgpt     # Тест на URL резолюцията без отваряне на браузър
phonelink_browser_ctl.exe set-map com.example.app https://example.com
phonelink_browser_ctl.exe del-map com.example.app
phonelink_browser_ctl.exe test-activate com.openai.chatgpt --via-switch
phonelink_browser_ctl.exe restart-service                # Рестарт на WpnUserService_<LUID>
phonelink_browser_ctl.exe self-heal                      # Проверка/поправка след Windows Update
```

</details>

## Чести проблеми с липсващи Windows банери

- Приложението се появява във feed-а на Phone Link, но не излиза Windows банер (често при Gmail и други Android канали): Windows Phone Link (`PhoneExperienceHost.dll`) изисква Android приоритет `importance >= 4` (`IMPORTANCE_HIGH`). Включи "Banner" (Банер / плаващи известия) за съответната категория в Android Settings -> Apps -> [Приложение] -> Notifications -> [Категория].
- Нотификациите от Reddit (`com.reddit.frontpage`) изобщо не стигат до Phone Link: Reddit слага `FLAG_GROUP_SUMMARY` на единичните нотификации и Link to Windows на телефона ги игнорира. Използвай допълнителния Morphe пакет [morphe-reddit-phonelink-patches](https://github.com/ilko-nikolov/morphe-reddit-phonelink-patches), който оправя флаговете на Reddit.

## Как работи под капака

<details>
<summary>Технически детайли и схема на архитектурата</summary>

```mermaid
flowchart LR
    Shell["ShellExperienceHost (Банер / Win + N)"] -->|"COM"| Wpn["WpnUserService (ToastActivatorSwitch)"]
    Wpn -->|"priority=100"| Plugin["phonelink_toast_activator.dll"]
    Plugin -->|"Други / SMS / Обаждания / Бутони -> E_NOTIMPL"| Stock["Стандартни Windows активатори"]
    Plugin -->|"YourPhoneNotifications_<pkg>"| Maps["default_mappings.json + mappings.json + wpndatabase.db"]
    Maps -->|"URL или Google търсене"| Proto["ToastActivator_Protocol -> Браузър по подразбиране"]
```

- Системният `wpnclient.dll!CToastActivatorSwitch` зарежда регистрираните WinRT класове от `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\PushNotifications\ActivationPlugins`, подредени низходящо по `priority`. Вградените активатори са с `priority = 0..1`; `Win11PhoneLinkBrowser.ToastActivator` се регистрира с `priority = 100`.
- При клик върху toast нотификация `Activate` проверява дали AUMID започва с `Microsoft.YourPhone_8wekyb3d8bbwe!YourPhoneNotifications_` и дали кликът е стандартен (всички `background`, `system`, `dismiss`, `snooze`, попълнен `userInput` и inline бутони `notificationInlineActionIndex=` се пропускат веднага с `E_NOTIMPL`).
- За съответстващите нотификации плъгинът търси Android пакета в `default_mappings.json`, `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json` и `HKCU\Software\Win11PhoneLinkBrowser\Mappings`.
- За непознати пакети чете само за четене `%LOCALAPPDATA%\Microsoft\Windows\Notifications\wpndatabase.db` през вградения `System32\winsqlite3.dll`, взима `DisplayName` от `HandlerAssets` и попълва `fallbackUrlTemplate` (по подразбиране Google търсене).
- Отваря крайния URL през системния `Windows.Internal.Notifications.ToastActivator_Protocol` (което прехвърля фокуса чисто към браузъра по подразбиране), с резервен вариант `ShellExecuteExW("open", url)`.

Виж [AGENTS.md](../AGENTS.md) за точните WinRT интерфейси, vtable структурата и правилата за разработка.

</details>

## Лиценз

[MIT](../LICENSE)
