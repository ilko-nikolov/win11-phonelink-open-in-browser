# Win11 Phone Link Browser Redirect (Български)

[English README](../README.md) | [Default mappings](../default_mappings.json) | [Agent guide](../AGENTS.md)

Нативен Windows 11 плъгин на чист C11 за активиране на toast нотификации, който пренасочва кликовете върху мобилни нотификации от Microsoft Phone Link (банери и Action Center) към конфигурирани сайтове или уеб търсене в Microsoft Edge (`MSEdgeHTM`) или браузъра по подразбиране, без отделен фонов процес, tray икона, `ServiceDll` прокси или промяна на файлове в `C:\Windows\System32` и `C:\Program Files\WindowsApps`.

## Защо Phone Link спря да отваря нотификациите в браузъра

1. При Android телефони с поддръжка на Phone Screen / Apps (като OnePlus, Samsung и други Link to Windows устройства) Microsoft Phone Link скрива опцията "Allow my notifications to launch my default browser" в Settings -> Features -> Notifications и при клик отваря `ms-phone:remoting` ("We need your permission to open ..."), дори когато Apps е изключено.
2. Phone Link изпраща нотификациите на всяко Android приложение под Windows Toast Collection AppUserModelId с формат `Microsoft.YourPhone_8wekyb3d8bbwe!YourPhoneNotifications_<android.package.name>` (например `..._com.google.android.youtube`, `..._com.facebook.orca`, `..._com.openai.chatgpt`).
3. Пачването на `PhoneExperienceHost.dll` (NativeAOT файл в `WindowsApps`) в RAM би изисквало отделен фонов процес за инжектиране и би се чупело при ъпдейт от Microsoft Store.

## Как работи решението

- Вграден механизъм на Windows 11 (`ActivationPlugins`): `C:\Windows\System32\wpnclient.dll` (`CToastActivatorSwitch::RuntimeClassInitialize`) зарежда приоритетно подредени WinRT плъгини (`IWpnToastActivator`) от `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\PushNotifications\ActivationPlugins` директно в съществуващата потребителска услуга `WpnUserService_<LUID>` (`svchost.exe -k UnistackSvcGroup`). Вградените `RoutingActivator` и `ToastActivator_Collection` са с `priority = 1`, а останалите са с `0`.
- Чиста C11 WinRT DLL (`phonelink_toast_activator.dll`): регистрирана като `Win11PhoneLinkBrowser.ToastActivator` с `priority = 100`. Няма пачване на код в `.text`, няма IAT hook-ове, няма RWX памет и не се подменя `ServiceDll`. Съвместима е с ACG, CFG и CET User Shadow Stack.
- Селективно прихващане:
  - Прихваща кликове върху тялото (и по избор заглавието на групата в Action Center) за `Microsoft.YourPhone_8wekyb3d8bbwe!YourPhoneNotifications_*`.
  - Оставя SMS (`YourPhoneMessages*`), обаждания (`YourPhoneCalling`), системни нотификации на Phone Link, други Windows приложения, бързи отговори/бутони (`activationType = "background"`, непразен `userInput` или `notificationInlineActionIndex=`) и `dismiss`/`snooze` (`activationType = "system"`) изцяло на Windows и Phone Link, като връща `E_NOTIMPL`.
- Външни JSON файлове с мапинги + автоматично търсене:
  - Приложенията не са хардкоднати в C кода. При всеки клик плъгинът обединява три слоя по ред:
    1. `%ProgramFiles%\Win11PhoneLinkBrowser\default_mappings.json` (общ каталог с над 140 популярни глобални приложения, обновява се при преинсталация).
    2. `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json` (лични настройки и регионални/потребителски правила, никога не се презаписва при ъпдейт).
    3. `HKCU\Software\Win11PhoneLinkBrowser` (по избор, с най-висок приоритет чрез регистъра или `set-map`).
  - За приложения без директен мапинг (или зададени като `"fallback"` / `"bing"`) чете само за четене `%LOCALAPPDATA%\Microsoft\Windows\Notifications\wpndatabase.db` през вградения в Windows `System32\winsqlite3.dll`, взима `DisplayName` от `HandlerAssets` и отваря `fallbackUrlTemplate` (по подразбиране `https://www.bing.com/search?q={query}`, може да се смени на Google, DuckDuckGo или друг шаблон).
  - Стартира URL адреса през системния `Windows.Internal.Notifications.ToastActivator_Protocol`, когато `https` вече сочи към `MSEdgeHTM`, или директно през `msedge.exe` от `HKCR\MSEdgeHTM\shell\open\command`, ако `browserMode` е `"edge"` и друг браузър е избран по подразбиране.
- Промени без прекомпилация и рестарт: редакции в `default_mappings.json`, `mappings.json` или `HKCU` действат веднага при следващия клик. Планирана задача `Win11PhoneLinkBrowser-SelfHeal` проверява регистрацията при стартиране/влизане и я възстановява, ако Windows Feature Update я изтрие.

## Конфигурация без прекомпилация

Редактирай `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json` (създава се автоматично при инсталация и се запазва при обновяване). Понеже над 140 популярни глобални приложения вече се зареждат от [default_mappings.json](../default_mappings.json), в твоя личен файл трябват само настройките ти и локалните или специфични приложения:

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

Специални стойности в `mappings`:
- `"https://..."` / `"http://..."`: отваря директно зададения сайт.
- `"fallback"` или `"bing"`: принуждава търсене по `DisplayName` чрез `fallbackUrlTemplate`.
- `"passthrough"` или `""`: връща конкретното приложение към стандартното поведение на Phone Link.

## Автоматично попълване на лични мапинги с AI асистент

Ако имаш AI асистент на компютъра (Claude Code, Codex, Antigravity, Cursor, Gemini CLI, Copilot и др.), не е нужно да въвеждаш локалните приложения на ръка.

### Вариант А: Без USB кабел и ADB (от историята на Windows нотификациите)

Пусни `phonelink_browser_ctl.exe list-apps --unmapped --json` или подай следния prompt на AI асистента:

```text
Изпълни `"C:\Program Files\Win11PhoneLinkBrowser\phonelink_browser_ctl.exe" list-apps --unmapped --json`, за да видиш неразпознатите ми Phone Link Android приложения. За всяко приложение с официален публичен уеб портал (банки, куриери, магазини, локални услуги) провери официалния HTTPS адрес и го добави в `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json` под `"mappings"`, като запазиш съществуващите настройки и правила. Пропусни чисто телефонни инструменти, системни услуги и вътрешни фирмени приложения. Не пипай `default_mappings.json` и не качвай личния файл в git.
```

### Вариант Б: С вързан телефон през ADB (сканира всички инсталирани приложения)

Вържи телефона с включен USB debugging и подай следния prompt на AI асистента:

```text
Изпълни `adb shell pm list packages -3` (и провери `adb shell dumpsys package <pkg>` за `org.chromium.webapk.*` PWA приложения), за да видиш инсталираните програми на телефона ми. Сравни ги с `C:\Program Files\Win11PhoneLinkBrowser\default_mappings.json`. За липсващите приложения, които имат официален публичен сайт, добави правилата в локалния ми `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json` под `"mappings"`, като запазиш сегашните настройки и записи. Пропусни чисто телефонни приложения и вътрешни фирмени приложения. Редактирай само `%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json`.
```

## Компилиране, инсталация и управление

Изисква Windows 11 x64 и Zig (`build.ps1` инсталира `zig.zig` през `winget`, ако липсва). Изпълни `install.ps1` в PowerShell като Администратор:

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1
powershell -ExecutionPolicy Bypass -File .\install.ps1
```

CLI инструментът `C:\Program Files\Win11PhoneLinkBrowser\phonelink_browser_ctl.exe` поддържа следните команди, а логовете се пишат в `%LOCALAPPDATA%\Win11PhoneLinkBrowser\service.log` (до `64 KiB`):

```powershell
phonelink_browser_ctl.exe status                                         # Проверка на регистрацията, WpnUserService и настройките
phonelink_browser_ctl.exe list-apps                                      # Списък на всички Phone Link приложения от wpndatabase.db
phonelink_browser_ctl.exe list-apps --unmapped                           # Само приложения без директен мапинг
phonelink_browser_ctl.exe list-apps --unmapped --json                    # JSON изход (удобен за скриптове и AI асистенти)
phonelink_browser_ctl.exe resolve com.openai.chatgpt                     # Тест на URL резолюцията без отваряне на браузър
phonelink_browser_ctl.exe set-map com.example.app https://example.com
phonelink_browser_ctl.exe del-map com.example.app
phonelink_browser_ctl.exe test-activate com.openai.chatgpt --via-switch
phonelink_browser_ctl.exe restart-service                                # Рестарт на WpnUserService_<LUID>
phonelink_browser_ctl.exe self-heal                                      # Проверка/поправка след Windows Update
```

Деинсталация (в PowerShell като Администратор; запазва `%LOCALAPPDATA%\Win11PhoneLinkBrowser`, освен с `-PurgeConfig`):

```powershell
powershell -ExecutionPolicy Bypass -File .\uninstall.ps1
```

## Чести проблеми с липсващи Windows банери

- Приложението се появява във feed-а на Phone Link, но не излиза Windows банер (често при Gmail и други Android канали): Windows Phone Link изисква Android приоритет `importance >= 4` (`IMPORTANCE_HIGH`). Включи "Banner" (Банер / плаващи известия) за съответната категория в Android Settings -> Apps -> [Приложение] -> Notifications -> [Категория].
- Нотификациите от Reddit (`com.reddit.frontpage`) изобщо не стигат до Phone Link: Reddit слага `FLAG_GROUP_SUMMARY` на единичните нотификации и Link to Windows на телефона ги игнорира. Използвай допълнителния Morphe пакет [morphe-reddit-phonelink-patches](https://github.com/ilko-nikolov/morphe-reddit-phonelink-patches), който оправя флаговете на Reddit.
