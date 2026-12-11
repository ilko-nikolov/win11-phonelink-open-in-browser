#include "config.h"
#include <shlobj.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

// Default app mappings live in external default_mappings.json next to the installed module
// (never hardcoded in C), and user customizations live in %LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json.

bool Path_JoinW(WCHAR *dst, size_t dstChars, const WCHAR *base, const WCHAR *child) {
    if (!dst || dstChars == 0 || !base || !child) return false;
    size_t blen = wcslen(base);
    while (blen > 0 && (base[blen - 1] == L'\\' || base[blen - 1] == L'/')) {
        if (blen == 3 && base[1] == L':') break;
        blen--;
    }
    while (*child == L'\\' || *child == L'/') child++;
    size_t clen = wcslen(child);
    bool needSep = (blen > 0 && base[blen - 1] != L'\\' && base[blen - 1] != L'/');
    size_t total = blen + (needSep ? 1U : 0U) + clen;
    if (total + 1U > dstChars) return false;

    wmemcpy(dst, base, blen);
    size_t pos = blen;
    if (needSep) dst[pos++] = L'\\';
    wmemcpy(dst + pos, child, clen);
    dst[pos + clen] = L'\0';
    return true;
}

bool Path_ParentDirW(WCHAR *dst, size_t dstChars, const WCHAR *path) {
    if (!dst || dstChars == 0 || !path) return false;
    size_t len = wcslen(path);
    while (len > 0 && (path[len - 1] == L'\\' || path[len - 1] == L'/')) len--;
    while (len > 0 && path[len - 1] != L'\\' && path[len - 1] != L'/') len--;
    if (len == 0) return false;
    if (len > 1 && !(len == 3 && path[1] == L':')) len--;
    if (len + 1U > dstChars) return false;
    wmemcpy(dst, path, len);
    dst[len] = L'\0';
    return true;
}

bool Dir_CreateRecursiveW(const WCHAR *path) {
    if (!path || !path[0]) return false;
    DWORD attr = GetFileAttributesW(path);
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
        return true;
    }

    WCHAR tmp[MAX_PLB_PATH];
    size_t len = wcslen(path);
    if (len >= MAX_PLB_PATH) return false;
    wmemcpy(tmp, path, len + 1U);

    for (size_t i = 0; i < len; i++) {
        if (tmp[i] == L'\\' || tmp[i] == L'/') {
            if (i == 0 || (i == 2 && tmp[1] == L':')) continue;
            WCHAR saved = tmp[i];
            tmp[i] = L'\0';
            CreateDirectoryW(tmp, NULL);
            tmp[i] = saved;
        }
    }
    if (CreateDirectoryW(tmp, NULL)) return true;
    DWORD err = GetLastError();
    if (err == ERROR_ALREADY_EXISTS) {
        attr = GetFileAttributesW(tmp);
        return (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0);
    }
    return false;
}

static bool ResolveLocalAppDataW(WCHAR *outDir, size_t outChars) {
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", outDir, (DWORD)outChars);
    if (n > 0 && n < outChars) {
        return true;
    }
    WCHAR shPath[MAX_PATH] = {0};
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, SHGFP_TYPE_CURRENT, shPath)) && shPath[0]) {
        if (wcslen(shPath) + 1U <= outChars) {
            wcscpy(outDir, shPath);
            return true;
        }
    }
    return false;
}

static bool ResolveCurrentModuleDirW(WCHAR *outDir, size_t outChars) {
    if (!outDir || outChars == 0) return false;
    outDir[0] = L'\0';
    HMODULE hMod = NULL;
    if (!GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            (LPCWSTR)(const void *)&Config_LoadEffective,
            &hMod)) {
        return false;
    }
    WCHAR modPath[MAX_PLB_PATH];
    DWORD n = GetModuleFileNameW(hMod, modPath, MAX_PLB_PATH);
    if (n == 0 || n >= MAX_PLB_PATH) return false;
    return Path_ParentDirW(outDir, outChars, modPath);
}

static bool ResolveDefaultMappingsPathW(WCHAR *outPath, size_t outChars) {
    if (!outPath || outChars == 0) return false;
    outPath[0] = L'\0';
    WCHAR modDir[MAX_PLB_PATH];
    if (!ResolveCurrentModuleDirW(modDir, MAX_PLB_PATH)) return false;

    WCHAR candidate[MAX_PLB_PATH];
    if (Path_JoinW(candidate, MAX_PLB_PATH, modDir, DEFAULT_MAPPINGS_FILENAME)) {
        wcsncpy(outPath, candidate, outChars - 1U);
        outPath[outChars - 1U] = L'\0';
        if (GetFileAttributesW(candidate) != INVALID_FILE_ATTRIBUTES) {
            return true;
        }
    }

    // Development fallback: if running directly from dist\, check the parent repo root
    WCHAR parentDir[MAX_PLB_PATH];
    if (Path_ParentDirW(parentDir, MAX_PLB_PATH, modDir) &&
        Path_JoinW(candidate, MAX_PLB_PATH, parentDir, DEFAULT_MAPPINGS_FILENAME) &&
        GetFileAttributesW(candidate) != INVALID_FILE_ATTRIBUTES) {
        wcsncpy(outPath, candidate, outChars - 1U);
        outPath[outChars - 1U] = L'\0';
        return true;
    }
    return (outPath[0] != L'\0');
}

static void UpsertMapping(PlbConfig *cfg, const WCHAR *pkg, const WCHAR *url) {
    if (!cfg || !pkg || !pkg[0] || !url) return;
    for (uint32_t i = 0; i < cfg->mappingCount; i++) {
        if (_wcsicmp(cfg->mappings[i].packageName, pkg) == 0) {
            wcsncpy(cfg->mappings[i].targetUrl, url, MAX_PLB_URL - 1);
            cfg->mappings[i].targetUrl[MAX_PLB_URL - 1] = L'\0';
            return;
        }
    }
    if (cfg->mappingCount >= MAX_PLB_MAPPINGS) return;
    if (cfg->mappingCount >= cfg->mappingCapacity) {
        uint32_t nextCap = (cfg->mappingCapacity == 0U) ? 64U : (cfg->mappingCapacity * 2U);
        if (nextCap > MAX_PLB_MAPPINGS) nextCap = MAX_PLB_MAPPINGS;
        MappingEntry *grown = (MappingEntry *)realloc(cfg->mappings, (size_t)nextCap * sizeof(MappingEntry));
        if (!grown) return;
        cfg->mappings = grown;
        cfg->mappingCapacity = nextCap;
    }
    MappingEntry *e = &cfg->mappings[cfg->mappingCount++];
    ZeroMemory(e, sizeof(*e));
    wcsncpy(e->packageName, pkg, MAX_PLB_PKG - 1);
    e->packageName[MAX_PLB_PKG - 1] = L'\0';
    wcsncpy(e->targetUrl, url, MAX_PLB_URL - 1);
    e->targetUrl[MAX_PLB_URL - 1] = L'\0';
}

// ============================================================================
// Minimal, strict UTF-8 JSON parser for default_mappings.json & mappings.json
// ============================================================================
typedef struct JsonCursor {
    const char *p;
    const char *end;
} JsonCursor;

static void Json_SkipWs(JsonCursor *c) {
    while (c->p < c->end) {
        unsigned char ch = (unsigned char)*c->p;
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
            c->p++;
        } else {
            break;
        }
    }
}

static bool Json_ConsumeChar(JsonCursor *c, char expected) {
    Json_SkipWs(c);
    if (c->p < c->end && *c->p == expected) {
        c->p++;
        return true;
    }
    return false;
}

static int HexVal(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return 10 + (ch - 'a');
    if (ch >= 'A' && ch <= 'F') return 10 + (ch - 'A');
    return -1;
}

static bool Json_ParseStringUtf8(JsonCursor *c, char *out, size_t outCap) {
    Json_SkipWs(c);
    if (c->p >= c->end || *c->p != '"') return false;
    c->p++;

    size_t len = 0;
    while (c->p < c->end) {
        char ch = *c->p++;
        if (ch == '"') {
            if (out && outCap > 0) out[len] = '\0';
            return true;
        }
        if (ch == '\\') {
            if (c->p >= c->end) return false;
            char esc = *c->p++;
            char decoded = 0;
            switch (esc) {
                case '"':  decoded = '"'; break;
                case '\\': decoded = '\\'; break;
                case '/':  decoded = '/'; break;
                case 'b':  decoded = '\b'; break;
                case 'f':  decoded = '\f'; break;
                case 'n':  decoded = '\n'; break;
                case 'r':  decoded = '\r'; break;
                case 't':  decoded = '\t'; break;
                case 'u': {
                    if (c->end - c->p < 4) return false;
                    int h0 = HexVal(c->p[0]), h1 = HexVal(c->p[1]), h2 = HexVal(c->p[2]), h3 = HexVal(c->p[3]);
                    if (h0 < 0 || h1 < 0 || h2 < 0 || h3 < 0) return false;
                    c->p += 4;
                    uint32_t cp = (uint32_t)((h0 << 12) | (h1 << 8) | (h2 << 4) | h3);
                    if (cp < 0x80U) {
                        if (out && len + 1U < outCap) out[len++] = (char)cp;
                    } else if (cp < 0x800U) {
                        if (out && len + 2U < outCap) {
                            out[len++] = (char)(0xC0U | (cp >> 6));
                            out[len++] = (char)(0x80U | (cp & 0x3FU));
                        }
                    } else {
                        if (out && len + 3U < outCap) {
                            out[len++] = (char)(0xE0U | (cp >> 12));
                            out[len++] = (char)(0x80U | ((cp >> 6) & 0x3FU));
                            out[len++] = (char)(0x80U | (cp & 0x3FU));
                        }
                    }
                    continue;
                }
                default:
                    return false;
            }
            if (out && len + 1U < outCap) out[len++] = decoded;
        } else {
            if (out && len + 1U < outCap) out[len++] = ch;
        }
    }
    return false;
}

static bool Json_ParseBool(JsonCursor *c, bool *outVal) {
    Json_SkipWs(c);
    if ((size_t)(c->end - c->p) >= 4 && memcmp(c->p, "true", 4) == 0) {
        c->p += 4;
        *outVal = true;
        return true;
    }
    if ((size_t)(c->end - c->p) >= 5 && memcmp(c->p, "false", 5) == 0) {
        c->p += 5;
        *outVal = false;
        return true;
    }
    return false;
}

static bool Json_SkipValue(JsonCursor *c, int depth);

static bool Json_SkipObject(JsonCursor *c, int depth) {
    if (depth > 16 || !Json_ConsumeChar(c, '{')) return false;
    if (Json_ConsumeChar(c, '}')) return true;
    for (;;) {
        if (!Json_ParseStringUtf8(c, NULL, 0)) return false;
        if (!Json_ConsumeChar(c, ':')) return false;
        if (!Json_SkipValue(c, depth + 1)) return false;
        if (Json_ConsumeChar(c, ',')) continue;
        return Json_ConsumeChar(c, '}');
    }
}

static bool Json_SkipArray(JsonCursor *c, int depth) {
    if (depth > 16 || !Json_ConsumeChar(c, '[')) return false;
    if (Json_ConsumeChar(c, ']')) return true;
    for (;;) {
        if (!Json_SkipValue(c, depth + 1)) return false;
        if (Json_ConsumeChar(c, ',')) continue;
        return Json_ConsumeChar(c, ']');
    }
}

static bool Json_SkipValue(JsonCursor *c, int depth) {
    Json_SkipWs(c);
    if (c->p >= c->end) return false;
    char ch = *c->p;
    if (ch == '"') return Json_ParseStringUtf8(c, NULL, 0);
    if (ch == '{') return Json_SkipObject(c, depth);
    if (ch == '[') return Json_SkipArray(c, depth);
    if ((size_t)(c->end - c->p) >= 4 && memcmp(c->p, "true", 4) == 0)  { c->p += 4; return true; }
    if ((size_t)(c->end - c->p) >= 5 && memcmp(c->p, "false", 5) == 0) { c->p += 5; return true; }
    if ((size_t)(c->end - c->p) >= 4 && memcmp(c->p, "null", 4) == 0)  { c->p += 4; return true; }
    // Number
    const char *start = c->p;
    while (c->p < c->end) {
        char d = *c->p;
        if ((d >= '0' && d <= '9') || d == '-' || d == '+' || d == '.' || d == 'e' || d == 'E') {
            c->p++;
        } else {
            break;
        }
    }
    return c->p > start;
}

static bool Utf8ToWide(const char *src, WCHAR *dst, size_t dstChars) {
    if (!src || !dst || dstChars == 0) return false;
    if (src[0] == '\0') {
        dst[0] = L'\0';
        return true;
    }
    int n = MultiByteToWideChar(CP_UTF8, 0, src, -1, dst, (int)dstChars);
    if (n <= 0) {
        dst[0] = L'\0';
        return false;
    }
    return true;
}

static void ParseMappingsJsonObject(JsonCursor *c, PlbConfig *cfg) {
    if (!Json_ConsumeChar(c, '{')) return;
    if (Json_ConsumeChar(c, '}')) return;
    for (;;) {
        char keyUtf8[512];
        char valUtf8[MAX_PLB_URL * 2];
        if (!Json_ParseStringUtf8(c, keyUtf8, sizeof(keyUtf8))) return;
        if (!Json_ConsumeChar(c, ':')) return;
        if (Json_ParseStringUtf8(c, valUtf8, sizeof(valUtf8))) {
            WCHAR pkgW[MAX_PLB_PKG];
            WCHAR urlW[MAX_PLB_URL];
            if (Utf8ToWide(keyUtf8, pkgW, MAX_PLB_PKG) && Utf8ToWide(valUtf8, urlW, MAX_PLB_URL)) {
                UpsertMapping(cfg, pkgW, urlW);
            }
        } else {
            if (!Json_SkipValue(c, 1)) return;
        }
        if (Json_ConsumeChar(c, ',')) continue;
        Json_ConsumeChar(c, '}');
        return;
    }
}

static void LoadJsonConfigFile(PlbConfig *cfg, const WCHAR *filePath, bool loadSettings) {
    if (!cfg || !filePath || !filePath[0]) return;
    HANDLE hFile = CreateFileW(
        filePath,
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );
    if (hFile == INVALID_HANDLE_VALUE) return;

    LARGE_INTEGER li;
    if (!GetFileSizeEx(hFile, &li) || li.QuadPart <= 0 || li.QuadPart > 1024LL * 1024LL) {
        CloseHandle(hFile);
        return;
    }

    size_t sz = (size_t)li.QuadPart;
    char *buf = (char *)malloc(sz + 1U);
    if (!buf) {
        CloseHandle(hFile);
        return;
    }
    DWORD readBytes = 0;
    BOOL ok = ReadFile(hFile, buf, (DWORD)sz, &readBytes, NULL);
    CloseHandle(hFile);
    if (!ok || readBytes == 0) {
        free(buf);
        return;
    }
    buf[readBytes] = '\0';

    const char *p = buf;
    // Skip optional UTF-8 BOM
    if (readBytes >= 3 && (unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) {
        p += 3;
    }

    JsonCursor cur = { p, buf + readBytes };
    if (!Json_ConsumeChar(&cur, '{')) {
        free(buf);
        return;
    }
    if (Json_ConsumeChar(&cur, '}')) {
        free(buf);
        return;
    }

    for (;;) {
        char key[128];
        if (!Json_ParseStringUtf8(&cur, key, sizeof(key))) break;
        if (!Json_ConsumeChar(&cur, ':')) break;

        if (loadSettings && _stricmp(key, "enabled") == 0) {
            bool b = true;
            if (Json_ParseBool(&cur, &b)) cfg->enabled = b;
            else if (!Json_SkipValue(&cur, 1)) break;
        } else if (loadSettings && _stricmp(key, "interceptGroupClicks") == 0) {
            bool b = true;
            if (Json_ParseBool(&cur, &b)) cfg->interceptGroupClicks = b;
            else if (!Json_SkipValue(&cur, 1)) break;
        } else if (loadSettings && _stricmp(key, "browserMode") == 0) {
            char mode[64];
            if (Json_ParseStringUtf8(&cur, mode, sizeof(mode))) {
                if (_stricmp(mode, "default") == 0) {
                    cfg->browserMode = BROWSER_MODE_DEFAULT;
                } else if (_stricmp(mode, "edge") == 0) {
                    cfg->browserMode = BROWSER_MODE_EDGE;
                }
            } else if (!Json_SkipValue(&cur, 1)) {
                break;
            }
        } else if (loadSettings && _stricmp(key, "fallbackUrlTemplate") == 0) {
            char tmpl[MAX_PLB_URL * 2];
            if (Json_ParseStringUtf8(&cur, tmpl, sizeof(tmpl))) {
                WCHAR tmplW[MAX_PLB_URL];
                if (Utf8ToWide(tmpl, tmplW, MAX_PLB_URL) && tmplW[0]) {
                    wcscpy(cfg->fallbackUrlTemplate, tmplW);
                }
            } else if (!Json_SkipValue(&cur, 1)) {
                break;
            }
        } else if (_stricmp(key, "mappings") == 0) {
            ParseMappingsJsonObject(&cur, cfg);
        } else {
            if (!Json_SkipValue(&cur, 1)) break;
        }

        if (Json_ConsumeChar(&cur, ',')) continue;
        Json_ConsumeChar(&cur, '}');
        break;
    }

    free(buf);
}

#if ALLOW_RUNTIME_CONFIG

static bool ReadRegDword(HKEY hKey, const WCHAR *name, DWORD *outVal) {
    DWORD type = 0;
    DWORD data = 0;
    DWORD sz = sizeof(data);
    if (RegQueryValueExW(hKey, name, NULL, &type, (LPBYTE)&data, &sz) == ERROR_SUCCESS && type == REG_DWORD) {
        *outVal = data;
        return true;
    }
    return false;
}

static bool ReadRegString(HKEY hKey, const WCHAR *name, WCHAR *outBuf, size_t outChars) {
    DWORD type = 0;
    DWORD byteSz = (DWORD)(outChars * sizeof(WCHAR));
    LSTATUS st = RegQueryValueExW(hKey, name, NULL, &type, (LPBYTE)outBuf, &byteSz);
    if (st == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && outChars > 0) {
        outBuf[outChars - 1] = L'\0';
        return true;
    }
    return false;
}

static void LoadRegistryOverrides(PlbConfig *cfg) {
    HKEY hKey = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, APP_HKCU_REG_KEY, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD dw = 0;
        if (ReadRegDword(hKey, L"Enabled", &dw)) {
            cfg->enabled = (dw != 0);
        }
        if (ReadRegDword(hKey, L"InterceptGroupClicks", &dw)) {
            cfg->interceptGroupClicks = (dw != 0);
        }
        WCHAR buf[MAX_PLB_URL];
        if (ReadRegString(hKey, L"BrowserMode", buf, 64)) {
            if (_wcsicmp(buf, L"default") == 0) {
                cfg->browserMode = BROWSER_MODE_DEFAULT;
            } else if (_wcsicmp(buf, L"edge") == 0) {
                cfg->browserMode = BROWSER_MODE_EDGE;
            }
        }
        if (ReadRegString(hKey, L"FallbackUrlTemplate", buf, MAX_PLB_URL) && buf[0]) {
            wcscpy(cfg->fallbackUrlTemplate, buf);
        }
        RegCloseKey(hKey);
    }

    HKEY hMap = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, APP_HKCU_MAPPINGS_SUBKEY, 0, KEY_READ, &hMap) == ERROR_SUCCESS) {
        for (DWORD idx = 0; ; idx++) {
            WCHAR valName[MAX_PLB_PKG];
            DWORD nameLen = MAX_PLB_PKG;
            DWORD type = 0;
            WCHAR valData[MAX_PLB_URL];
            DWORD dataBytes = sizeof(valData);
            LSTATUS st = RegEnumValueW(hMap, idx, valName, &nameLen, NULL, &type, (LPBYTE)valData, &dataBytes);
            if (st == ERROR_NO_MORE_ITEMS) break;
            if (st != ERROR_SUCCESS) continue;
            if (type == REG_SZ || type == REG_EXPAND_SZ) {
                valName[MAX_PLB_PKG - 1] = L'\0';
                valData[MAX_PLB_URL - 1] = L'\0';
                UpsertMapping(cfg, valName, valData);
            }
        }
        RegCloseKey(hMap);
    }
}

#endif // ALLOW_RUNTIME_CONFIG

void Config_Free(PlbConfig *cfg) {
    if (!cfg) return;
    free(cfg->mappings);
    cfg->mappings = NULL;
    cfg->mappingCount = 0;
    cfg->mappingCapacity = 0;
}

void Config_LoadEffective(PlbConfig *cfg) {
    if (!cfg) return;
    Config_Free(cfg);
    ZeroMemory(cfg, sizeof(*cfg));

    cfg->enabled              = (DEFAULT_ENABLED != 0);
    cfg->browserMode          = DEFAULT_BROWSER_MODE;
    cfg->interceptGroupClicks = (DEFAULT_INTERCEPT_GROUP_CLICKS != 0);
    wcsncpy(cfg->fallbackUrlTemplate, DEFAULT_FALLBACK_URL_TEMPLATE, MAX_PLB_URL - 1);

    // Layer 1: external shared default_mappings.json next to the installed DLL/EXE
    if (ResolveDefaultMappingsPathW(cfg->defaultMappingsJsonPath, MAX_PLB_PATH)) {
        LoadJsonConfigFile(cfg, cfg->defaultMappingsJsonPath, false);
    }

    if (ResolveLocalAppDataW(cfg->localAppDataDir, MAX_PLB_PATH)) {
        Path_JoinW(cfg->dataDir, MAX_PLB_PATH, cfg->localAppDataDir, DEFAULT_DATA_SUBPATH);
        Path_JoinW(cfg->mappingsJsonPath, MAX_PLB_PATH, cfg->dataDir, L"mappings.json");
        Path_JoinW(cfg->logPath, MAX_PLB_PATH, cfg->dataDir, L"service.log");
        Path_JoinW(cfg->wpnDbPath, MAX_PLB_PATH, cfg->localAppDataDir, WPN_DB_REL_PATH);
    }

#if ALLOW_RUNTIME_CONFIG
    // Layer 2: per-user settings and custom/override mappings (%LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json)
    LoadJsonConfigFile(cfg, cfg->mappingsJsonPath, true);
    // Layer 3: HKCU registry overrides
    LoadRegistryOverrides(cfg);
#endif
}

static bool WriteAllUtf8(HANDLE hFile, const char *str) {
    if (!str) return false;
    DWORD len = (DWORD)strlen(str);
    if (len == 0) return true;
    DWORD written = 0;
    return WriteFile(hFile, str, len, &written, NULL) != FALSE && written == len;
}

static bool WriteJsonEscapedWide(HANDLE hFile, const WCHAR *w) {
    char utf8[MAX_PLB_URL * 3];
    int n = WideCharToMultiByte(CP_UTF8, 0, w ? w : L"", -1, utf8, (int)sizeof(utf8), NULL, NULL);
    if (n <= 0) return false;

    char escaped[MAX_PLB_URL * 4];
    size_t pos = 0;
    for (int i = 0; i < n - 1 && pos + 2U < sizeof(escaped); i++) {
        char ch = utf8[i];
        if (ch == '"' || ch == '\\') {
            escaped[pos++] = '\\';
        }
        escaped[pos++] = ch;
    }
    escaped[pos] = '\0';
    return WriteAllUtf8(hFile, escaped);
}

bool Config_EnsureDefaultJsonFile(const PlbConfig *cfg) {
    if (!cfg || !cfg->mappingsJsonPath[0] || !cfg->dataDir[0]) return false;
    if (GetFileAttributesW(cfg->mappingsJsonPath) != INVALID_FILE_ATTRIBUTES) {
        return true; // Preserve existing user config
    }
    if (!Dir_CreateRecursiveW(cfg->dataDir)) return false;

    HANDLE hFile = CreateFileW(
        cfg->mappingsJsonPath,
        GENERIC_WRITE,
        FILE_SHARE_READ,
        NULL,
        CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );
    if (hFile == INVALID_HANDLE_VALUE) {
        return (GetLastError() == ERROR_FILE_EXISTS);
    }

    // Shared popular app mappings load automatically from default_mappings.json next to the DLL.
    // This per-user file holds user settings and personal/regional/override rules.
    bool ok = true;
    ok = ok && WriteAllUtf8(hFile, "{\n");
    ok = ok && WriteAllUtf8(hFile, DEFAULT_ENABLED ? "  \"enabled\": true,\n" : "  \"enabled\": false,\n");
    ok = ok && WriteAllUtf8(hFile, (DEFAULT_BROWSER_MODE == BROWSER_MODE_EDGE)
                                       ? "  \"browserMode\": \"edge\",\n"
                                       : "  \"browserMode\": \"default\",\n");
    ok = ok && WriteAllUtf8(hFile, DEFAULT_INTERCEPT_GROUP_CLICKS
                                       ? "  \"interceptGroupClicks\": true,\n"
                                       : "  \"interceptGroupClicks\": false,\n");
    ok = ok && WriteAllUtf8(hFile, "  \"fallbackUrlTemplate\": \"");
    ok = ok && WriteJsonEscapedWide(hFile, DEFAULT_FALLBACK_URL_TEMPLATE);
    ok = ok && WriteAllUtf8(hFile, "\",\n  \"mappings\": {}\n}\n");

    CloseHandle(hFile);
    return ok;
}

void Plb_Log(const PlbConfig *cfg, const char *fmt, ...) {
    if (!cfg || !cfg->logPath[0] || !fmt) return;
    Dir_CreateRecursiveW(cfg->dataDir);

    HANDLE hFile = CreateFileW(
        cfg->logPath,
        FILE_APPEND_DATA | GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL,
        OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );
    if (hFile == INVALID_HANDLE_VALUE) return;

    LARGE_INTEGER sz;
    if (GetFileSizeEx(hFile, &sz) && sz.QuadPart > 64LL * 1024LL) {
        CloseHandle(hFile);
        WCHAR oldPath[MAX_PLB_PATH];
        _snwprintf(oldPath, MAX_PLB_PATH, L"%ls.old", cfg->logPath);
        oldPath[MAX_PLB_PATH - 1] = L'\0';
        MoveFileExW(cfg->logPath, oldPath, MOVEFILE_REPLACE_EXISTING);
        hFile = CreateFileW(
            cfg->logPath,
            FILE_APPEND_DATA,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            NULL,
            OPEN_ALWAYS,
            FILE_ATTRIBUTE_NORMAL,
            NULL
        );
        if (hFile == INVALID_HANDLE_VALUE) return;
    }

    SYSTEMTIME st;
    GetLocalTime(&st);

    char msg[1536];
    int prefixLen = snprintf(
        msg, sizeof(msg),
        "[%04u-%02u-%02u %02u:%02u:%02u.%03u] [pid=%lu] ",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
        (unsigned long)GetCurrentProcessId()
    );
    if (prefixLen < 0) prefixLen = 0;
    size_t pos = (size_t)prefixLen;
    if (pos >= sizeof(msg) - 4U) pos = sizeof(msg) - 4U;

    va_list ap;
    va_start(ap, fmt);
    int bodyLen = vsnprintf(msg + pos, sizeof(msg) - pos - 3U, fmt, ap);
    va_end(ap);
    if (bodyLen > 0) {
        size_t avail = sizeof(msg) - pos - 3U;
        pos += ((size_t)bodyLen < avail) ? (size_t)bodyLen : avail;
    }
    msg[pos++] = '\r';
    msg[pos++] = '\n';

    DWORD written = 0;
    WriteFile(hFile, msg, (DWORD)pos, &written, NULL);
    CloseHandle(hFile);
}
