#ifndef WIN11_PHONELINK_BROWSER_RESOLVER_H
#define WIN11_PHONELINK_BROWSER_RESOLVER_H

#include "config.h"

typedef enum ResolveOutcome {
    RESOLVE_PASSTHROUGH = 0, // Not a Phone Link mobile app notification, or explicitly opted out
    RESOLVE_MAPPED_URL  = 1, // Matched an explicit mapping entry
    RESOLVE_SEARCH_FALLBACK = 2 // Unmapped app (or mapped to "fallback"/"search") -> search URL
} ResolveOutcome;

typedef struct ResolveResult {
    ResolveOutcome outcome;
    WCHAR          packageName[MAX_PLB_PKG];
    WCHAR          displayName[256];
    WCHAR          targetUrl[MAX_PLB_URL];
} ResolveResult;

// Checks if aumid starts with Microsoft.YourPhone_8wekyb3d8bbwe!YourPhoneNotifications_
// and extracts the Android package suffix into outPkg.
bool Resolver_ExtractAndroidPackage(const WCHAR *aumid, WCHAR *outPkg, size_t outChars);

// Queries %LOCALAPPDATA%\Microsoft\Windows\Notifications\wpndatabase.db read-only
// via System32\winsqlite3.dll for HandlerAssets DisplayName of primaryId.
bool Resolver_LookupDisplayNameFromWpnDb(const PlbConfig *cfg, const WCHAR *primaryId, WCHAR *outName, size_t outChars);

// Resolves a Phone Link notification AUMID (or bare Android package if allowBarePackage is true)
// into a target browser URL or passthrough decision.
void Resolver_ResolveTargetUrl(
    const PlbConfig *cfg,
    const WCHAR *aumidOrPkg,
    bool allowBarePackage,
    ResolveResult *out
);

// Enumerates all YourPhoneNotifications_* handlers from wpndatabase.db.
typedef void (*PFN_AppEnumCallback)(const WCHAR *primaryId, const WCHAR *displayName, void *ctx);
bool Resolver_EnumWpnPhoneLinkApps(const PlbConfig *cfg, PFN_AppEnumCallback cb, void *ctx);

// Reads the current user's default https browser ProgId (e.g. ChromeHTML, FirefoxURL-..., MSEdgeHTM).
bool Resolver_GetHttpsDefaultProgId(WCHAR *outProgId, size_t outChars);

// Returns true if the current user's https URL association is MSEdgeHTM.
bool Resolver_IsHttpsDefaultEdge(void);

// Resolves the msedge.exe executable path from HKCR\MSEdgeHTM\shell\open\command.
bool Resolver_GetEdgeExePath(WCHAR *outPath, size_t outChars);

#endif
