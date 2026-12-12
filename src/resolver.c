#include "resolver.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

// Dynamic winsqlite3.dll bindings (built-in Windows 11 System32 DLL, zero external deps)
#define SQLITE_OK             0
#define SQLITE_ROW            100
#define SQLITE_OPEN_READONLY  0x00000001
#define SQLITE_OPEN_URI       0x00000040

typedef struct sqlite3 sqlite3;
typedef struct sqlite3_stmt sqlite3_stmt;

typedef int  (WINAPI *PFN_sqlite3_open_v2)(const char *filename, sqlite3 **ppDb, int flags, const char *zVfs);
typedef int  (WINAPI *PFN_sqlite3_close)(sqlite3 *db);
typedef int  (WINAPI *PFN_sqlite3_busy_timeout)(sqlite3 *db, int ms);
typedef int  (WINAPI *PFN_sqlite3_prepare_v2)(sqlite3 *db, const char *zSql, int nByte, sqlite3_stmt **ppStmt, const char **pzTail);
typedef int  (WINAPI *PFN_sqlite3_bind_text16)(sqlite3_stmt *stmt, int idx, const void *val, int nBytes, void (*destructor)(void *));
typedef int  (WINAPI *PFN_sqlite3_step)(sqlite3_stmt *stmt);
typedef const void *(WINAPI *PFN_sqlite3_column_text16)(sqlite3_stmt *stmt, int iCol);
typedef int  (WINAPI *PFN_sqlite3_finalize)(sqlite3_stmt *stmt);

typedef struct WinSqliteApi {
    HMODULE                   hMod;
    PFN_sqlite3_open_v2       open_v2;
    PFN_sqlite3_close         close;
    PFN_sqlite3_busy_timeout  busy_timeout;
    PFN_sqlite3_prepare_v2    prepare_v2;
    PFN_sqlite3_bind_text16   bind_text16;
    PFN_sqlite3_step          step;
    PFN_sqlite3_column_text16 column_text16;
    PFN_sqlite3_finalize      finalize;
    bool                      loaded;
} WinSqliteApi;

static INIT_ONCE    g_sqlInitOnce = INIT_ONCE_STATIC_INIT;
static WinSqliteApi g_sql         = {0};

static BOOL CALLBACK InitWinSqliteOnce(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once; (void)param; (void)ctx;
    HMODULE h = GetModuleHandleW(L"winsqlite3.dll");
    if (!h) {
        WCHAR sysDir[MAX_PATH];
        WCHAR fullPath[MAX_PLB_PATH];
        UINT n = GetSystemDirectoryW(sysDir, MAX_PATH);
        if (n > 0 && n < MAX_PATH && Path_JoinW(fullPath, MAX_PLB_PATH, sysDir, L"winsqlite3.dll")) {
            h = LoadLibraryExW(fullPath, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (!h) h = LoadLibraryW(fullPath);
        }
    }
    if (!h) return TRUE;

    g_sql.hMod          = h;
    g_sql.open_v2       = (PFN_sqlite3_open_v2)(void *)GetProcAddress(h, "sqlite3_open_v2");
    g_sql.close         = (PFN_sqlite3_close)(void *)GetProcAddress(h, "sqlite3_close");
    g_sql.busy_timeout  = (PFN_sqlite3_busy_timeout)(void *)GetProcAddress(h, "sqlite3_busy_timeout");
    g_sql.prepare_v2    = (PFN_sqlite3_prepare_v2)(void *)GetProcAddress(h, "sqlite3_prepare_v2");
    g_sql.bind_text16   = (PFN_sqlite3_bind_text16)(void *)GetProcAddress(h, "sqlite3_bind_text16");
    g_sql.step          = (PFN_sqlite3_step)(void *)GetProcAddress(h, "sqlite3_step");
    g_sql.column_text16 = (PFN_sqlite3_column_text16)(void *)GetProcAddress(h, "sqlite3_column_text16");
    g_sql.finalize      = (PFN_sqlite3_finalize)(void *)GetProcAddress(h, "sqlite3_finalize");

    g_sql.loaded = (g_sql.open_v2 && g_sql.close && g_sql.prepare_v2 &&
                    g_sql.bind_text16 && g_sql.step && g_sql.column_text16 && g_sql.finalize);
    return TRUE;
}

static bool EnsureWinSqlite(void) {
    PVOID ctx = NULL;
    InitOnceExecuteOnce(&g_sqlInitOnce, InitWinSqliteOnce, NULL, &ctx);
    return g_sql.loaded;
}

static bool OpenWpnDbReadOnly(const PlbConfig *cfg, sqlite3 **outDb) {
    if (!cfg || !cfg->wpnDbPath[0] || !outDb) return false;
    *outDb = NULL;
    if (!EnsureWinSqlite()) return false;

    char utf8Path[MAX_PLB_PATH * 3];
    int n = WideCharToMultiByte(CP_UTF8, 0, cfg->wpnDbPath, -1, utf8Path, (int)sizeof(utf8Path), NULL, NULL);
    if (n <= 0) return false;

    if (g_sql.open_v2(utf8Path, outDb, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK || !*outDb) {
        if (*outDb) {
            g_sql.close(*outDb);
            *outDb = NULL;
        }
        return false;
    }
    if (g_sql.busy_timeout) {
        g_sql.busy_timeout(*outDb, 250);
    }
    return true;
}

bool Resolver_ExtractAndroidPackage(const WCHAR *aumid, WCHAR *outPkg, size_t outChars) {
    if (!aumid || !outPkg || outChars == 0) return false;
    outPkg[0] = L'\0';
    if (_wcsnicmp(aumid, PHONELINK_NOTIF_PREFIX, PHONELINK_NOTIF_PREFIX_LEN) != 0) {
        return false;
    }
    const WCHAR *pkg = aumid + PHONELINK_NOTIF_PREFIX_LEN;
    if (!pkg[0]) return false;
    wcsncpy(outPkg, pkg, outChars - 1U);
    outPkg[outChars - 1U] = L'\0';
    return true;
}

bool Resolver_LookupDisplayNameFromWpnDb(const PlbConfig *cfg, const WCHAR *primaryId, WCHAR *outName, size_t outChars) {
    if (!cfg || !primaryId || !primaryId[0] || !outName || outChars == 0) return false;
    outName[0] = L'\0';

    sqlite3 *db = NULL;
    if (!OpenWpnDbReadOnly(cfg, &db)) return false;

    static const char kSql[] =
        "SELECT a.AssetValue "
        "FROM HandlerAssets a "
        "JOIN NotificationHandler h ON a.HandlerId = h.RecordId "
        "WHERE h.PrimaryId = ?1 COLLATE NOCASE AND a.AssetKey = 'DisplayName' "
        "LIMIT 1;";

    sqlite3_stmt *stmt = NULL;
    bool found = false;
    if (g_sql.prepare_v2(db, kSql, -1, &stmt, NULL) == SQLITE_OK && stmt) {
        g_sql.bind_text16(stmt, 1, primaryId, -1, NULL);
        if (g_sql.step(stmt) == SQLITE_ROW) {
            const WCHAR *val = (const WCHAR *)g_sql.column_text16(stmt, 0);
            if (val && val[0]) {
                wcsncpy(outName, val, outChars - 1U);
                outName[outChars - 1U] = L'\0';
                found = true;
            }
        }
        g_sql.finalize(stmt);
    }

    g_sql.close(db);
    return found;
}

bool Resolver_EnumWpnPhoneLinkApps(const PlbConfig *cfg, PFN_AppEnumCallback cb, void *ctx) {
    if (!cfg || !cb) return false;
    sqlite3 *db = NULL;
    if (!OpenWpnDbReadOnly(cfg, &db)) return false;

    static const char kSql[] =
        "SELECT h.PrimaryId, "
        "       COALESCE((SELECT a.AssetValue FROM HandlerAssets a "
        "                 WHERE a.HandlerId = h.RecordId AND a.AssetKey = 'DisplayName' LIMIT 1), '') "
        "FROM NotificationHandler h "
        "WHERE h.PrimaryId LIKE 'Microsoft.YourPhone_8wekyb3d8bbwe!YourPhoneNotifications_%' "
        "ORDER BY h.RecordId DESC;";

    sqlite3_stmt *stmt = NULL;
    bool ok = false;
    if (g_sql.prepare_v2(db, kSql, -1, &stmt, NULL) == SQLITE_OK && stmt) {
        ok = true;
        while (g_sql.step(stmt) == SQLITE_ROW) {
            const WCHAR *pid = (const WCHAR *)g_sql.column_text16(stmt, 0);
            const WCHAR *dn  = (const WCHAR *)g_sql.column_text16(stmt, 1);
            if (pid && pid[0]) {
                cb(pid, dn ? dn : L"", ctx);
            }
        }
        g_sql.finalize(stmt);
    }

    g_sql.close(db);
    return ok;
}

static bool IsUnreservedUriByte(unsigned char b) {
    return (b >= 'A' && b <= 'Z') ||
           (b >= 'a' && b <= 'z') ||
           (b >= '0' && b <= '9') ||
           b == '-' || b == '_' || b == '.' || b == '~';
}

static void UrlEncodeQueryW(const WCHAR *input, WCHAR *outBuf, size_t outChars) {
    if (!outBuf || outChars == 0) return;
    outBuf[0] = L'\0';
    if (!input || !input[0]) return;

    char utf8[1024];
    int n = WideCharToMultiByte(CP_UTF8, 0, input, -1, utf8, (int)sizeof(utf8), NULL, NULL);
    if (n <= 1) return;

    static const WCHAR kHex[] = L"0123456789ABCDEF";
    size_t pos = 0;
    for (int i = 0; i < n - 1; i++) {
        unsigned char b = (unsigned char)utf8[i];
        if (IsUnreservedUriByte(b)) {
            if (pos + 2U > outChars) break;
            outBuf[pos++] = (WCHAR)b;
        } else {
            if (pos + 4U > outChars) break;
            outBuf[pos++] = L'%';
            outBuf[pos++] = kHex[(b >> 4) & 0x0F];
            outBuf[pos++] = kHex[b & 0x0F];
        }
    }
    outBuf[pos] = L'\0';
}

static void BuildFallbackUrl(const WCHAR *tmpl, const WCHAR *queryText, WCHAR *outUrl, size_t outChars) {
    WCHAR encoded[1024];
    UrlEncodeQueryW(queryText, encoded, 1024);

    const WCHAR *useTmpl = (tmpl && tmpl[0]) ? tmpl : DEFAULT_FALLBACK_URL_TEMPLATE;
    const WCHAR *placeholder = wcsstr(useTmpl, L"{query}");
    if (!placeholder) {
        placeholder = wcsstr(useTmpl, L"{0}");
    }

    if (placeholder) {
        size_t phLen = (placeholder[1] == L'q') ? 7U : 3U;
        size_t prefixLen = (size_t)(placeholder - useTmpl);
        size_t encLen = wcslen(encoded);
        const WCHAR *suffix = placeholder + phLen;
        size_t suffixLen = wcslen(suffix);
        if (prefixLen + encLen + suffixLen + 1U <= outChars) {
            wmemcpy(outUrl, useTmpl, prefixLen);
            wmemcpy(outUrl + prefixLen, encoded, encLen);
            wmemcpy(outUrl + prefixLen + encLen, suffix, suffixLen + 1U);
            return;
        }
    }
    _snwprintf(outUrl, outChars, L"https://www.google.com/search?q=%ls", encoded);
    outUrl[outChars - 1U] = L'\0';
}

static void DeriveFallbackNameFromPkg(const WCHAR *pkg, WCHAR *outName, size_t outChars) {
    if (!pkg || !outName || outChars == 0) return;
    const WCHAR *lastDot = wcsrchr(pkg, L'.');
    const WCHAR *part = (lastDot && lastDot[1]) ? (lastDot + 1) : pkg;
    wcsncpy(outName, part, outChars - 1U);
    outName[outChars - 1U] = L'\0';
}

void Resolver_ResolveTargetUrl(
    const PlbConfig *cfg,
    const WCHAR *aumidOrPkg,
    bool allowBarePackage,
    ResolveResult *out
) {
    if (!out) return;
    ZeroMemory(out, sizeof(*out));
    out->outcome = RESOLVE_PASSTHROUGH;
    if (!cfg || !aumidOrPkg || !aumidOrPkg[0]) return;

    WCHAR fullPrimaryId[MAX_PLB_PATH] = {0};
    if (Resolver_ExtractAndroidPackage(aumidOrPkg, out->packageName, MAX_PLB_PKG)) {
        wcsncpy(fullPrimaryId, aumidOrPkg, MAX_PLB_PATH - 1U);
    } else if (allowBarePackage && wcschr(aumidOrPkg, L'!') == NULL) {
        wcsncpy(out->packageName, aumidOrPkg, MAX_PLB_PKG - 1U);
        _snwprintf(fullPrimaryId, MAX_PLB_PATH, L"%ls%ls", PHONELINK_NOTIF_PREFIX, out->packageName);
        fullPrimaryId[MAX_PLB_PATH - 1U] = L'\0';
    } else {
        return;
    }

    // Best-effort DisplayName lookup (for logs, CLI display, and fallback search)
    if (!Resolver_LookupDisplayNameFromWpnDb(cfg, fullPrimaryId, out->displayName, 256)) {
        DeriveFallbackNameFromPkg(out->packageName, out->displayName, 256);
    }

    // Check explicit mappings (exact package name match, case-insensitive)
    for (uint32_t i = 0; i < cfg->mappingCount; i++) {
        if (_wcsicmp(cfg->mappings[i].packageName, out->packageName) == 0) {
            const WCHAR *target = cfg->mappings[i].targetUrl;
            if (!target[0] || _wcsicmp(target, L"passthrough") == 0 || _wcsicmp(target, L"none") == 0) {
                out->outcome = RESOLVE_PASSTHROUGH;
                out->targetUrl[0] = L'\0';
                return;
            }
            if (_wcsicmp(target, L"fallback") == 0 || _wcsicmp(target, L"search") == 0) {
                BuildFallbackUrl(cfg->fallbackUrlTemplate, out->displayName, out->targetUrl, MAX_PLB_URL);
                out->outcome = RESOLVE_SEARCH_FALLBACK;
                return;
            }
            // Validate URI scheme (only allow http://, https://, or microsoft-edge:)
            if (_wcsnicmp(target, L"https://", 8) == 0 ||
                _wcsnicmp(target, L"http://", 7) == 0 ||
                _wcsnicmp(target, L"microsoft-edge:", 15) == 0) {
                wcsncpy(out->targetUrl, target, MAX_PLB_URL - 1U);
                out->targetUrl[MAX_PLB_URL - 1U] = L'\0';
                out->outcome = RESOLVE_MAPPED_URL;
                return;
            }
            // Treat unknown non-URL string as custom search query on fallback template
            BuildFallbackUrl(cfg->fallbackUrlTemplate, target, out->targetUrl, MAX_PLB_URL);
            out->outcome = RESOLVE_SEARCH_FALLBACK;
            return;
        }
    }

    // Unmapped Phone Link Android app -> Google fallback search using DisplayName
    BuildFallbackUrl(cfg->fallbackUrlTemplate, out->displayName, out->targetUrl, MAX_PLB_URL);
    out->outcome = RESOLVE_SEARCH_FALLBACK;
}

bool Resolver_GetHttpsDefaultProgId(WCHAR *outProgId, size_t outChars) {
    if (!outProgId || outChars == 0) return false;
    outProgId[0] = L'\0';
    static const WCHAR *kPaths[] = {
        L"Software\\Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\https\\UserChoiceLatest\\ProgId",
        L"Software\\Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\https\\UserChoice"
    };
    for (size_t i = 0; i < 2; i++) {
        HKEY hKey = NULL;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kPaths[i], 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
            DWORD type = 0;
            DWORD sz = (DWORD)(outChars * sizeof(WCHAR));
            LSTATUS st = RegQueryValueExW(hKey, L"ProgId", NULL, &type, (LPBYTE)outProgId, &sz);
            RegCloseKey(hKey);
            if (st == ERROR_SUCCESS && type == REG_SZ && outProgId[0]) {
                outProgId[outChars - 1U] = L'\0';
                return true;
            }
        }
    }
    return false;
}

bool Resolver_IsHttpsDefaultEdge(void) {
    WCHAR progId[128] = {0};
    if (!Resolver_GetHttpsDefaultProgId(progId, 128)) {
        return false;
    }
    return (_wcsicmp(progId, L"MSEdgeHTM") == 0);
}

bool Resolver_GetEdgeExePath(WCHAR *outPath, size_t outChars) {
    if (!outPath || outChars == 0) return false;
    outPath[0] = L'\0';

    HKEY hKey = NULL;
    if (RegOpenKeyExW(HKEY_CLASSES_ROOT, L"MSEdgeHTM\\shell\\open\\command", 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    WCHAR cmd[MAX_PLB_PATH] = {0};
    DWORD type = 0;
    DWORD sz = sizeof(cmd);
    LSTATUS st = RegQueryValueExW(hKey, NULL, NULL, &type, (LPBYTE)cmd, &sz);
    RegCloseKey(hKey);
    if (st != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) {
        return false;
    }
    cmd[MAX_PLB_PATH - 1U] = L'\0';

    const WCHAR *p = cmd;
    while (*p == L' ' || *p == L'\t') p++;
    if (*p == L'"') {
        p++;
        const WCHAR *end = wcschr(p, L'"');
        if (!end) return false;
        size_t len = (size_t)(end - p);
        if (len == 0 || len + 1U > outChars) return false;
        wmemcpy(outPath, p, len);
        outPath[len] = L'\0';
        return (GetFileAttributesW(outPath) != INVALID_FILE_ATTRIBUTES);
    }

    const WCHAR *end = p;
    while (*end && *end != L' ' && *end != L'\t') end++;
    size_t len = (size_t)(end - p);
    if (len == 0 || len + 1U > outChars) return false;
    wmemcpy(outPath, p, len);
    outPath[len] = L'\0';
    return (GetFileAttributesW(outPath) != INVALID_FILE_ATTRIBUTES);
}
