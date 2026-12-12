#ifndef WIN11_PHONELINK_BROWSER_CONFIG_H
#define WIN11_PHONELINK_BROWSER_CONFIG_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdint.h>
#include <stdbool.h>

// ============================================================================
// Compile-time configuration flags
// Edit these constants before compiling, or pass overrides to build.ps1.
// ============================================================================

// Master switch (1 = intercept Phone Link app notifications, 0 = passthrough)
#ifndef DEFAULT_ENABLED
#define DEFAULT_ENABLED 1
#endif

// Browser launch mode:
//   0 (BROWSER_MODE_DEFAULT) : Launch https:// in the user's Windows default browser via ToastActivator_Protocol
//   1 (BROWSER_MODE_EDGE)    : Force Microsoft Edge (MSEdgeHTM); uses native ToastActivator_Protocol
//                              when https UserChoice is already MSEdgeHTM, otherwise launches msedge.exe.
#ifndef DEFAULT_BROWSER_MODE
#define DEFAULT_BROWSER_MODE 0
#endif

// Also redirect clicks on the app group header in Action Center (IsGroupActivation=true)
#ifndef DEFAULT_INTERCEPT_GROUP_CLICKS
#define DEFAULT_INTERCEPT_GROUP_CLICKS 1
#endif

// Fallback search URL template for unmapped Android apps. "{query}" is replaced with URL-encoded DisplayName.
#ifndef DEFAULT_FALLBACK_URL_TEMPLATE
#define DEFAULT_FALLBACK_URL_TEMPLATE L"https://www.google.com/search?q={query}"
#endif

// Subfolder under %LOCALAPPDATA% for mappings.json and service.log
#ifndef DEFAULT_DATA_SUBPATH
#define DEFAULT_DATA_SUBPATH L"Win11PhoneLinkBrowser"
#endif

// Allow runtime overrides via %LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json
// and HKCU\Software\Win11PhoneLinkBrowser (1 = yes, 0 = compile-time only)
#ifndef ALLOW_RUNTIME_CONFIG
#define ALLOW_RUNTIME_CONFIG 1
#endif

// Priority in HKLM\...\PushNotifications\ActivationPlugins (descending; built-in max is 1)
#ifndef DEFAULT_PLUGIN_PRIORITY
#define DEFAULT_PLUGIN_PRIORITY 100U
#endif

// Constants
#define BROWSER_MODE_DEFAULT         0U
#define BROWSER_MODE_EDGE            1U

#define ACTIVATABLE_CLASS_ID         L"Win11PhoneLinkBrowser.ToastActivator"
#define ACTIVATION_PLUGINS_REG_KEY   L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\PushNotifications\\ActivationPlugins"
#define ACTIVATION_PLUGIN_SUBKEY     L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\PushNotifications\\ActivationPlugins\\Win11PhoneLinkBrowser.ToastActivator"
#define WINRT_CLASS_REG_KEY          L"SOFTWARE\\Microsoft\\WindowsRuntime\\ActivatableClassId"
#define WINRT_CLASS_SUBKEY           L"SOFTWARE\\Microsoft\\WindowsRuntime\\ActivatableClassId\\Win11PhoneLinkBrowser.ToastActivator"

#define APP_HKCU_REG_KEY             L"Software\\Win11PhoneLinkBrowser"
#define APP_HKCU_MAPPINGS_SUBKEY     L"Software\\Win11PhoneLinkBrowser\\Mappings"

#define PHONELINK_NOTIF_PREFIX       L"Microsoft.YourPhone_8wekyb3d8bbwe!YourPhoneNotifications_"
#define PHONELINK_NOTIF_PREFIX_LEN   57U
#define PHONELINK_PARENT_AUMID       L"Microsoft.YourPhone_8wekyb3d8bbwe!App"

#define WPN_DB_REL_PATH              L"Microsoft\\Windows\\Notifications\\wpndatabase.db"

#define DEFAULT_MAPPINGS_FILENAME    L"default_mappings.json"

#define MAX_PLB_PATH                 1024
#define MAX_PLB_URL                  1024
#define MAX_PLB_PKG                  256
#define MAX_PLB_MAPPINGS             4096U

typedef struct MappingEntry {
    WCHAR packageName[MAX_PLB_PKG];
    WCHAR targetUrl[MAX_PLB_URL]; // "https://...", "fallback"/"search", or "passthrough" / ""
} MappingEntry;

typedef struct PlbConfig {
    bool          enabled;
    uint32_t      browserMode;
    bool          interceptGroupClicks;
    WCHAR         fallbackUrlTemplate[MAX_PLB_URL];
    WCHAR         defaultMappingsJsonPath[MAX_PLB_PATH];
    WCHAR         localAppDataDir[MAX_PLB_PATH];
    WCHAR         dataDir[MAX_PLB_PATH];
    WCHAR         mappingsJsonPath[MAX_PLB_PATH];
    WCHAR         logPath[MAX_PLB_PATH];
    WCHAR         wpnDbPath[MAX_PLB_PATH];
    uint32_t      mappingCount;
    uint32_t      mappingCapacity;
    MappingEntry *mappings;
} PlbConfig;

// Loads compile-time settings, external default_mappings.json (next to module),
// resolves %LOCALAPPDATA% dynamically, and merges user mappings.json and HKCU overrides.
// Caller must release dynamic mapping storage via Config_Free(cfg).
void Config_LoadEffective(PlbConfig *cfg);

// Releases dynamically allocated memory inside cfg.
void Config_Free(PlbConfig *cfg);

// Path helpers
bool Path_JoinW(WCHAR *dst, size_t dstChars, const WCHAR *base, const WCHAR *child);
bool Path_ParentDirW(WCHAR *dst, size_t dstChars, const WCHAR *path);
bool Dir_CreateRecursiveW(const WCHAR *path);

// Appends a timestamped UTF-8 line to cfg->logPath (auto-rotates at 64 KiB).
void Plb_Log(const PlbConfig *cfg, const char *fmt, ...);

// Writes a starter mappings.json if the file does not already exist.
bool Config_EnsureDefaultJsonFile(const PlbConfig *cfg);

#endif
