#include "config.h"
#include "resolver.h"
#include "winrt_defs.h"
#include <aclapi.h>
#include <sddl.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tlhelp32.h>
#include <wchar.h>

static bool LoadWinRt(WinRtApi *rt) {
    ZeroMemory(rt, sizeof(*rt));
    HMODULE h = LoadLibraryExW(L"combase.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!h) h = LoadLibraryW(L"combase.dll");
    if (!h) return false;
    rt->GetStringRawBuffer    = (PFN_WindowsGetStringRawBuffer)(void *)GetProcAddress(h, "WindowsGetStringRawBuffer");
    rt->CreateStringReference = (PFN_WindowsCreateStringReference)(void *)GetProcAddress(h, "WindowsCreateStringReference");
    rt->CreateString          = (PFN_WindowsCreateString)(void *)GetProcAddress(h, "WindowsCreateString");
    rt->DeleteString          = (PFN_WindowsDeleteString)(void *)GetProcAddress(h, "WindowsDeleteString");
    rt->RoActivateInstance    = (PFN_RoActivateInstance)(void *)GetProcAddress(h, "RoActivateInstance");
    rt->RoInitialize          = (PFN_RoInitialize)(void *)GetProcAddress(h, "RoInitialize");
    rt->RoUninitialize        = (PFN_RoUninitialize)(void *)GetProcAddress(h, "RoUninitialize");
    rt->loaded = (rt->GetStringRawBuffer && rt->CreateStringReference && rt->CreateString &&
                  rt->DeleteString && rt->RoActivateInstance && rt->RoInitialize && rt->RoUninitialize);
    return rt->loaded;
}

static bool IsProcessRunningAsSystem(void) {
    WCHAR user[128] = {0};
    DWORD n = 128;
    if (GetUserNameW(user, &n)) {
        return (_wcsicmp(user, L"SYSTEM") == 0);
    }
    return false;
}

static bool ResolveSiblingPluginDllPath(WCHAR *outPath, size_t outChars) {
    WCHAR exePath[MAX_PLB_PATH];
    DWORD len = GetModuleFileNameW(NULL, exePath, MAX_PLB_PATH);
    if (len == 0 || len >= MAX_PLB_PATH) return false;
    WCHAR dir[MAX_PLB_PATH];
    if (!Path_ParentDirW(dir, MAX_PLB_PATH, exePath)) return false;
    return Path_JoinW(outPath, outChars, dir, L"phonelink_toast_activator.dll");
}

static bool FindUserWpnService(WCHAR *outName, size_t outNameChars, DWORD *outPid, DWORD *outState) {
    if (outName && outNameChars > 0) outName[0] = L'\0';
    if (outPid) *outPid = 0;
    if (outState) *outState = 0;

    SC_HANDLE hScm = OpenSCManagerW(NULL, NULL, SC_MANAGER_ENUMERATE_SERVICE);
    if (!hScm) return false;

    DWORD bytesNeeded = 0, servicesReturned = 0, resumeHandle = 0;
    EnumServicesStatusExW(
        hScm, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_STATE_ALL,
        NULL, 0, &bytesNeeded, &servicesReturned, &resumeHandle, NULL
    );
    if (bytesNeeded == 0) {
        CloseServiceHandle(hScm);
        return false;
    }

    BYTE *buf = (BYTE *)malloc(bytesNeeded);
    if (!buf) {
        CloseServiceHandle(hScm);
        return false;
    }

    bool found = false;
    resumeHandle = 0;
    if (EnumServicesStatusExW(
            hScm, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_STATE_ALL,
            buf, bytesNeeded, &bytesNeeded, &servicesReturned, &resumeHandle, NULL)) {
        const ENUM_SERVICE_STATUS_PROCESSW *svcs = (const ENUM_SERVICE_STATUS_PROCESSW *)buf;
        for (DWORD i = 0; i < servicesReturned; i++) {
            const WCHAR *name = svcs[i].lpServiceName;
            if (_wcsnicmp(name, L"WpnUserService_", 15) == 0) {
                if (outName && outNameChars > 0) _snwprintf(outName, outNameChars, L"%ls", name);
                if (outPid) *outPid = svcs[i].ServiceStatusProcess.dwProcessId;
                if (outState) *outState = svcs[i].ServiceStatusProcess.dwCurrentState;
                found = true;
                if (svcs[i].ServiceStatusProcess.dwCurrentState == SERVICE_RUNNING) {
                    break;
                }
            }
        }
    }

    free(buf);
    CloseServiceHandle(hScm);
    return found;
}

static bool IsRemoteModuleLoaded(DWORD pid, const WCHAR *moduleName) {
    if (!pid || !moduleName) return false;
    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (hSnap == INVALID_HANDLE_VALUE) return false;

    MODULEENTRY32W me;
    me.dwSize = sizeof(me);
    bool found = false;
    if (Module32FirstW(hSnap, &me)) {
        do {
            if (_wcsicmp(me.szModule, moduleName) == 0) {
                found = true;
                break;
            }
        } while (Module32NextW(hSnap, &me));
    }
    CloseHandle(hSnap);
    return found;
}

static bool RestartWpnUserService(const WCHAR *svcName, DWORD *outErr) {
    SC_HANDLE hScm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!hScm) {
        if (outErr) *outErr = GetLastError();
        return false;
    }
    SC_HANDLE hSvc = OpenServiceW(hScm, svcName, SERVICE_STOP | SERVICE_START | SERVICE_QUERY_STATUS);
    if (!hSvc) {
        if (outErr) *outErr = GetLastError();
        CloseServiceHandle(hScm);
        return false;
    }

    SERVICE_STATUS_PROCESS ssp = {0};
    DWORD bytes = 0;
    if (QueryServiceStatusEx(hSvc, SC_STATUS_PROCESS_INFO, (LPBYTE)&ssp, sizeof(ssp), &bytes)) {
        if (ssp.dwCurrentState != SERVICE_STOPPED) {
            SERVICE_STATUS dummy = {0};
            ControlService(hSvc, SERVICE_CONTROL_STOP, &dummy);
            for (int i = 0; i < 60; i++) {
                Sleep(150);
                if (!QueryServiceStatusEx(hSvc, SC_STATUS_PROCESS_INFO, (LPBYTE)&ssp, sizeof(ssp), &bytes)) break;
                if (ssp.dwCurrentState == SERVICE_STOPPED) break;
            }
        }
    }

    BOOL started = StartServiceW(hSvc, 0, NULL);
    if (!started && GetLastError() != ERROR_SERVICE_ALREADY_RUNNING) {
        if (outErr) *outErr = GetLastError();
        CloseServiceHandle(hSvc);
        CloseServiceHandle(hScm);
        return false;
    }

    for (int i = 0; i < 50; i++) {
        Sleep(150);
        if (!QueryServiceStatusEx(hSvc, SC_STATUS_PROCESS_INFO, (LPBYTE)&ssp, sizeof(ssp), &bytes)) break;
        if (ssp.dwCurrentState == SERVICE_RUNNING) break;
    }

    CloseServiceHandle(hSvc);
    CloseServiceHandle(hScm);
    return (ssp.dwCurrentState == SERVICE_RUNNING);
}

// ============================================================================
// Registry inspection & TrustedInstaller-aware repair helpers
// ============================================================================
static bool EnablePrivilege(const WCHAR *privName) {
    HANDLE hTok = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hTok)) {
        return false;
    }
    LUID luid;
    bool ok = false;
    if (LookupPrivilegeValueW(NULL, privName, &luid)) {
        TOKEN_PRIVILEGES tp;
        tp.PrivilegeCount = 1;
        tp.Privileges[0].Luid = luid;
        tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        ok = (AdjustTokenPrivileges(hTok, FALSE, &tp, sizeof(tp), NULL, NULL) != FALSE) &&
             (GetLastError() == ERROR_SUCCESS);
    }
    CloseHandle(hTok);
    return ok;
}

static bool GrantAdminCreateSubkeyOnParent(const WCHAR *parentPath) {
    EnablePrivilege(L"SeTakeOwnershipPrivilege");
    EnablePrivilege(L"SeRestorePrivilege");

    PSID sidAdmins = NULL, sidSystem = NULL, sidTI = NULL;
    if (!ConvertStringSidToSidW(L"S-1-5-32-544", &sidAdmins) ||
        !ConvertStringSidToSidW(L"S-1-5-18", &sidSystem) ||
        !ConvertStringSidToSidW(L"S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464", &sidTI)) {
        if (sidAdmins) LocalFree(sidAdmins);
        if (sidSystem) LocalFree(sidSystem);
        if (sidTI)     LocalFree(sidTI);
        return false;
    }

    HKEY hOwnerKey = NULL;
    bool ok = false;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, parentPath, 0, WRITE_OWNER | READ_CONTROL, &hOwnerKey) == ERROR_SUCCESS) {
        if (SetSecurityInfo(hOwnerKey, SE_REGISTRY_KEY, OWNER_SECURITY_INFORMATION, sidAdmins, NULL, NULL, NULL) == ERROR_SUCCESS) {
            HKEY hDaclKey = NULL;
            if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, parentPath, 0, READ_CONTROL | WRITE_DAC, &hDaclKey) == ERROR_SUCCESS) {
                PACL oldDacl = NULL;
                PSECURITY_DESCRIPTOR sd = NULL;
                if (GetSecurityInfo(hDaclKey, SE_REGISTRY_KEY, DACL_SECURITY_INFORMATION, NULL, NULL, &oldDacl, NULL, &sd) == ERROR_SUCCESS) {
                    EXPLICIT_ACCESSW ea[2];
                    ZeroMemory(ea, sizeof(ea));
                    ea[0].grfAccessPermissions = KEY_ALL_ACCESS;
                    ea[0].grfAccessMode        = GRANT_ACCESS;
                    ea[0].grfInheritance       = NO_INHERITANCE;
                    ea[0].Trustee.TrusteeForm  = TRUSTEE_IS_SID;
                    ea[0].Trustee.TrusteeType  = TRUSTEE_IS_GROUP;
                    ea[0].Trustee.ptstrName    = (LPWSTR)sidAdmins;

                    ea[1].grfAccessPermissions = KEY_ALL_ACCESS;
                    ea[1].grfAccessMode        = GRANT_ACCESS;
                    ea[1].grfInheritance       = NO_INHERITANCE;
                    ea[1].Trustee.TrusteeForm  = TRUSTEE_IS_SID;
                    ea[1].Trustee.TrusteeType  = TRUSTEE_IS_USER;
                    ea[1].Trustee.ptstrName    = (LPWSTR)sidSystem;

                    PACL newDacl = NULL;
                    if (SetEntriesInAclW(2, ea, oldDacl, &newDacl) == ERROR_SUCCESS && newDacl) {
                        if (SetSecurityInfo(hDaclKey, SE_REGISTRY_KEY, DACL_SECURITY_INFORMATION, NULL, NULL, newDacl, NULL) == ERROR_SUCCESS) {
                            ok = true;
                        }
                        LocalFree(newDacl);
                    }
                    if (sd) LocalFree(sd);
                }
                RegCloseKey(hDaclKey);
            }
            // Restore TrustedInstaller as owner of the parent Microsoft key
            SetSecurityInfo(hOwnerKey, SE_REGISTRY_KEY, OWNER_SECURITY_INFORMATION, sidTI, NULL, NULL, NULL);
        }
        RegCloseKey(hOwnerKey);
    }

    LocalFree(sidAdmins);
    LocalFree(sidSystem);
    LocalFree(sidTI);
    return ok;
}

static bool ReadPluginRegistration(
    bool *outHasPlugin,
    DWORD *outPriority,
    bool *outHasClass,
    WCHAR *outDllPath,
    size_t outDllChars,
    DWORD *outActType,
    DWORD *outThreading,
    DWORD *outTrust
) {
    *outHasPlugin = false;
    *outPriority  = 0;
    *outHasClass  = false;
    if (outDllPath && outDllChars > 0) outDllPath[0] = L'\0';
    *outActType   = 0xFFFFFFFFU;
    *outThreading = 0xFFFFFFFFU;
    *outTrust     = 0xFFFFFFFFU;

    HKEY hKey = NULL;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, ACTIVATION_PLUGIN_SUBKEY, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        *outHasPlugin = true;
        DWORD type = 0, val = 0, sz = sizeof(val);
        if (RegQueryValueExW(hKey, L"priority", NULL, &type, (LPBYTE)&val, &sz) == ERROR_SUCCESS && type == REG_DWORD) {
            *outPriority = val;
        }
        RegCloseKey(hKey);
    }

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, WINRT_CLASS_SUBKEY, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        *outHasClass = true;
        DWORD type = 0, val = 0, sz = sizeof(val);
        if (RegQueryValueExW(hKey, L"ActivationType", NULL, &type, (LPBYTE)&val, &sz) == ERROR_SUCCESS && type == REG_DWORD) {
            *outActType = val;
        }
        sz = sizeof(val);
        if (RegQueryValueExW(hKey, L"Threading", NULL, &type, (LPBYTE)&val, &sz) == ERROR_SUCCESS && type == REG_DWORD) {
            *outThreading = val;
        }
        sz = sizeof(val);
        if (RegQueryValueExW(hKey, L"TrustLevel", NULL, &type, (LPBYTE)&val, &sz) == ERROR_SUCCESS && type == REG_DWORD) {
            *outTrust = val;
        }
        if (outDllPath && outDllChars > 0) {
            DWORD byteSz = (DWORD)(outDllChars * sizeof(WCHAR));
            if (RegQueryValueExW(hKey, L"DllPath", NULL, &type, (LPBYTE)outDllPath, &byteSz) == ERROR_SUCCESS &&
                (type == REG_SZ || type == REG_EXPAND_SZ)) {
                outDllPath[outDllChars - 1U] = L'\0';
            }
        }
        RegCloseKey(hKey);
    }

    return (*outHasPlugin && *outHasClass);
}

static bool GrantAdminFullAccessOnOwnSubkey(const WCHAR *subkeyPath) {
    PSID sidAdmins = NULL, sidSystem = NULL;
    if (!ConvertStringSidToSidW(L"S-1-5-32-544", &sidAdmins) ||
        !ConvertStringSidToSidW(L"S-1-5-18", &sidSystem)) {
        if (sidAdmins) LocalFree(sidAdmins);
        if (sidSystem) LocalFree(sidSystem);
        return false;
    }

    HKEY hKey = NULL;
    bool ok = false;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, subkeyPath, 0, READ_CONTROL | WRITE_DAC, &hKey) == ERROR_SUCCESS) {
        PACL oldDacl = NULL;
        PSECURITY_DESCRIPTOR sd = NULL;
        if (GetSecurityInfo(hKey, SE_REGISTRY_KEY, DACL_SECURITY_INFORMATION, NULL, NULL, &oldDacl, NULL, &sd) == ERROR_SUCCESS) {
            EXPLICIT_ACCESSW ea[2];
            ZeroMemory(ea, sizeof(ea));
            ea[0].grfAccessPermissions = KEY_ALL_ACCESS;
            ea[0].grfAccessMode        = GRANT_ACCESS;
            ea[0].grfInheritance       = NO_INHERITANCE;
            ea[0].Trustee.TrusteeForm  = TRUSTEE_IS_SID;
            ea[0].Trustee.TrusteeType  = TRUSTEE_IS_GROUP;
            ea[0].Trustee.ptstrName    = (LPWSTR)sidAdmins;

            ea[1].grfAccessPermissions = KEY_ALL_ACCESS;
            ea[1].grfAccessMode        = GRANT_ACCESS;
            ea[1].grfInheritance       = NO_INHERITANCE;
            ea[1].Trustee.TrusteeForm  = TRUSTEE_IS_SID;
            ea[1].Trustee.TrusteeType  = TRUSTEE_IS_USER;
            ea[1].Trustee.ptstrName    = (LPWSTR)sidSystem;

            PACL newDacl = NULL;
            if (SetEntriesInAclW(2, ea, oldDacl, &newDacl) == ERROR_SUCCESS && newDacl) {
                ok = (SetSecurityInfo(hKey, SE_REGISTRY_KEY, DACL_SECURITY_INFORMATION, NULL, NULL, newDacl, NULL) == ERROR_SUCCESS);
                LocalFree(newDacl);
            }
            if (sd) LocalFree(sd);
        }
        RegCloseKey(hKey);
    }

    LocalFree(sidAdmins);
    LocalFree(sidSystem);
    return ok;
}

static bool DeleteOwnSubkeyCleanly(const WCHAR *parentPath, const WCHAR *subkeyName, const WCHAR *fullSubkeyPath) {
    HKEY hCheck = NULL;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, fullSubkeyPath, 0, KEY_READ, &hCheck) != ERROR_SUCCESS) {
        return true; // Already absent
    }
    RegCloseKey(hCheck);

    // Ensure owner/ACL allows deletion on our own subkey and parent key
    GrantAdminFullAccessOnOwnSubkey(fullSubkeyPath);
    HKEY hParent = NULL;
    LSTATUS st = RegOpenKeyExW(HKEY_LOCAL_MACHINE, parentPath, 0, DELETE | KEY_WRITE, &hParent);
    if (st == ERROR_ACCESS_DENIED) {
        GrantAdminCreateSubkeyOnParent(parentPath);
        st = RegOpenKeyExW(HKEY_LOCAL_MACHINE, parentPath, 0, DELETE | KEY_WRITE, &hParent);
    }
    if (st != ERROR_SUCCESS) return false;

    st = RegDeleteKeyW(hParent, subkeyName);
    RegCloseKey(hParent);
    return (st == ERROR_SUCCESS || st == ERROR_FILE_NOT_FOUND);
}

static bool WritePluginRegistration(const WCHAR *dllPath, DWORD priority, DWORD *outErr) {
    HKEY hClass = NULL;
    LSTATUS st = RegCreateKeyExW(HKEY_LOCAL_MACHINE, WINRT_CLASS_SUBKEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &hClass, NULL);
    if (st == ERROR_ACCESS_DENIED) {
        GrantAdminCreateSubkeyOnParent(WINRT_CLASS_REG_KEY);
        st = RegCreateKeyExW(HKEY_LOCAL_MACHINE, WINRT_CLASS_SUBKEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &hClass, NULL);
    }
    if (st != ERROR_SUCCESS) {
        if (outErr) *outErr = (DWORD)st;
        return false;
    }

    DWORD actType   = 0U; // InProcess
    DWORD threading = 2U; // MTA (matches Windows' own ToastActivator_Collection / Protocol)
    DWORD trust     = 0U; // BaseTrust
    DWORD pathBytes = (DWORD)((wcslen(dllPath) + 1U) * sizeof(WCHAR));

    st = RegSetValueExW(hClass, L"ActivationType", 0, REG_DWORD, (const BYTE *)&actType, sizeof(actType));
    if (st == ERROR_SUCCESS) st = RegSetValueExW(hClass, L"Threading", 0, REG_DWORD, (const BYTE *)&threading, sizeof(threading));
    if (st == ERROR_SUCCESS) st = RegSetValueExW(hClass, L"TrustLevel", 0, REG_DWORD, (const BYTE *)&trust, sizeof(trust));
    if (st == ERROR_SUCCESS) st = RegSetValueExW(hClass, L"DllPath", 0, REG_SZ, (const BYTE *)dllPath, pathBytes);
    RegCloseKey(hClass);
    if (st != ERROR_SUCCESS) {
        if (outErr) *outErr = (DWORD)st;
        return false;
    }
    GrantAdminFullAccessOnOwnSubkey(WINRT_CLASS_SUBKEY);

    HKEY hPlugin = NULL;
    st = RegCreateKeyExW(HKEY_LOCAL_MACHINE, ACTIVATION_PLUGIN_SUBKEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &hPlugin, NULL);
    if (st == ERROR_ACCESS_DENIED) {
        GrantAdminCreateSubkeyOnParent(ACTIVATION_PLUGINS_REG_KEY);
        st = RegCreateKeyExW(HKEY_LOCAL_MACHINE, ACTIVATION_PLUGIN_SUBKEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &hPlugin, NULL);
    }
    if (st != ERROR_SUCCESS) {
        if (outErr) *outErr = (DWORD)st;
        return false;
    }
    st = RegSetValueExW(hPlugin, L"priority", 0, REG_DWORD, (const BYTE *)&priority, sizeof(priority));
    RegCloseKey(hPlugin);
    if (st != ERROR_SUCCESS) {
        if (outErr) *outErr = (DWORD)st;
        return false;
    }
    GrantAdminFullAccessOnOwnSubkey(ACTIVATION_PLUGIN_SUBKEY);
    return true;
}

static bool VerifyWinRtSelfActivation(HRESULT *outHr) {
    if (outHr) *outHr = E_FAIL;
    WinRtApi rt;
    if (!LoadWinRt(&rt)) return false;

    HRESULT hrInit = rt.RoInitialize(1); // RO_INIT_MULTITHREADED
    HSTRING_HEADER hdr;
    HSTRING hCls = NULL;
    HRESULT hr = rt.CreateStringReference(ACTIVATABLE_CLASS_ID, (UINT32)wcslen(ACTIVATABLE_CLASS_ID), &hdr, &hCls);
    if (SUCCEEDED(hr)) {
        IPlbInspectable *insp = NULL;
        hr = rt.RoActivateInstance(hCls, &insp);
        if (SUCCEEDED(hr) && insp) {
            IWpnToastActivator *act = NULL;
            hr = insp->lpVtbl->QueryInterface(insp, &PLB_IID_IWpnToastActivator, (void **)&act);
            insp->lpVtbl->Release(insp);
            if (SUCCEEDED(hr) && act) {
                BOOLEAN canAct = TRUE;
                HSTRING_HEADER aHdr, tHdr;
                HSTRING hAumid = NULL, hType = NULL;
                rt.CreateStringReference(L"Microsoft.YourPhone_8wekyb3d8bbwe!App", 37U, &aHdr, &hAumid);
                rt.CreateStringReference(L"foreground", 10U, &tHdr, &hType);
                hr = act->lpVtbl->CanActivate(act, hAumid, hType, NULL, &canAct);
                act->lpVtbl->Release(act);
            }
        }
    }
    if (SUCCEEDED(hrInit)) {
        rt.RoUninitialize();
    }
    if (outHr) *outHr = hr;
    return SUCCEEDED(hr);
}

// ============================================================================
// CLI subcommands
// ============================================================================
static const WCHAR *OutcomeLabel(ResolveOutcome o) {
    switch (o) {
        case RESOLVE_MAPPED_URL:    return L"MAPPED";
        case RESOLVE_SEARCH_FALLBACK: return L"FALLBACK";
        default:                    return L"PASSTHROUGH";
    }
}

static int CmdStatus(const PlbConfig *cfg) {
    bool hasPlugin = false, hasClass = false;
    DWORD priority = 0, actType = 0, threading = 0, trust = 0;
    WCHAR dllPath[MAX_PLB_PATH] = {0};
    ReadPluginRegistration(&hasPlugin, &priority, &hasClass, dllPath, MAX_PLB_PATH, &actType, &threading, &trust);

    bool dllExists = (dllPath[0] != L'\0' && GetFileAttributesW(dllPath) != INVALID_FILE_ATTRIBUTES);

    WCHAR svcName[128] = {0};
    DWORD svcPid = 0, svcState = 0;
    bool hasSvc = FindUserWpnService(svcName, 128, &svcPid, &svcState);
    bool loadedInSvc = (hasSvc && svcPid != 0) ? IsRemoteModuleLoaded(svcPid, L"phonelink_toast_activator.dll") : false;

    HRESULT actHr = E_FAIL;
    bool actOk = VerifyWinRtSelfActivation(&actHr);

    WCHAR httpsProgId[128] = {0};
    bool hasProgId = Resolver_GetHttpsDefaultProgId(httpsProgId, 128);
    WCHAR edgeExe[MAX_PLB_PATH] = {0};
    bool hasEdge = (cfg->browserMode == BROWSER_MODE_EDGE) ? Resolver_GetEdgeExePath(edgeExe, MAX_PLB_PATH) : false;

    wprintf(L"=== Win11 Phone Link Browser Redirect Status ===\n");
    wprintf(L"ActivationPlugin    : %ls", hasPlugin ? L"REGISTERED" : L"MISSING");
    if (hasPlugin) wprintf(L" (priority=%lu)", (unsigned long)priority);
    wprintf(L"\n");

    wprintf(L"ActivatableClassId  : %ls", hasClass ? L"REGISTERED" : L"MISSING");
    if (hasClass) {
        wprintf(L" (ActivationType=%lu, Threading=%lu, TrustLevel=%lu)",
                (unsigned long)actType, (unsigned long)threading, (unsigned long)trust);
    }
    wprintf(L"\n");

    wprintf(L"Plugin DLL Path     : %ls (%ls)\n",
            dllPath[0] ? dllPath : L"<unset>",
            dllExists ? L"EXISTS" : L"MISSING");
    wprintf(L"WinRT Self-Test     : %ls (hr=0x%08lx)\n", actOk ? L"OK" : L"FAILED", (unsigned long)actHr);

    if (!hasSvc) {
        wprintf(L"WpnUserService      : <not found for current session>\n");
    } else {
        const WCHAR *stText = (svcState == SERVICE_RUNNING) ? L"Running" :
                              (svcState == SERVICE_STOPPED) ? L"Stopped" : L"Transitioning";
        wprintf(L"WpnUserService      : %ls (State=%ls, PID=%lu)\n", svcName, stText, (unsigned long)svcPid);
        wprintf(L"Plugin Loaded InSvc : %ls\n",
                loadedInSvc ? L"YES (phonelink_toast_activator.dll)"
                            : L"NOT YET (loads lazily on first notification click)");
    }

    wprintf(L"Enabled             : %ls\n", cfg->enabled ? L"YES" : L"NO");
    wprintf(L"Browser Mode        : %ls (Windows https handler: %ls)\n",
            (cfg->browserMode == BROWSER_MODE_EDGE) ? L"edge" : L"default",
            hasProgId ? httpsProgId : L"<unknown>");
    if (cfg->browserMode == BROWSER_MODE_EDGE) {
        wprintf(L"Edge Executable     : %ls\n", hasEdge ? edgeExe : L"<not found>");
    }
    wprintf(L"Group Header Clicks : %ls\n", cfg->interceptGroupClicks ? L"REDIRECT" : L"PASSTHROUGH");
    wprintf(L"Fallback Template   : %ls\n", cfg->fallbackUrlTemplate);
    wprintf(L"Default Mappings    : %ls (%ls)\n",
            cfg->defaultMappingsJsonPath[0] ? cfg->defaultMappingsJsonPath : L"<unresolved>",
            (cfg->defaultMappingsJsonPath[0] && GetFileAttributesW(cfg->defaultMappingsJsonPath) != INVALID_FILE_ATTRIBUTES)
                ? L"PRESENT" : L"MISSING");
    wprintf(L"User Mappings JSON  : %ls (%ls)\n",
            cfg->mappingsJsonPath[0] ? cfg->mappingsJsonPath : L"<unresolved>",
            (cfg->mappingsJsonPath[0] && GetFileAttributesW(cfg->mappingsJsonPath) != INVALID_FILE_ATTRIBUTES)
                ? L"PRESENT" : L"not created");
    wprintf(L"Effective Mappings  : %u rules\n", cfg->mappingCount);
    wprintf(L"Log File            : %ls\n", cfg->logPath[0] ? cfg->logPath : L"<unresolved>");
    return (hasPlugin && hasClass && dllExists && actOk) ? 0 : 1;
}

static void PrintJsonEscapedUtf8W(const WCHAR *w) {
    char utf8[MAX_PLB_URL * 3];
    int n = WideCharToMultiByte(CP_UTF8, 0, w ? w : L"", -1, utf8, (int)sizeof(utf8), NULL, NULL);
    putchar('"');
    if (n > 1) {
        for (int i = 0; i < n - 1; i++) {
            unsigned char ch = (unsigned char)utf8[i];
            switch (ch) {
                case '"':  fputs("\\\"", stdout); break;
                case '\\': fputs("\\\\", stdout); break;
                case '\b': fputs("\\b", stdout);  break;
                case '\f': fputs("\\f", stdout);  break;
                case '\n': fputs("\\n", stdout);  break;
                case '\r': fputs("\\r", stdout);  break;
                case '\t': fputs("\\t", stdout);  break;
                default:
                    if (ch < 0x20U) {
                        printf("\\u%04x", (unsigned int)ch);
                    } else {
                        putchar((int)ch);
                    }
                    break;
            }
        }
    }
    putchar('"');
}

typedef struct ListAppsCtx {
    const PlbConfig *cfg;
    bool             onlyUnmapped;
    bool             asJson;
    uint32_t         count;
} ListAppsCtx;

static void OnListApp(const WCHAR *primaryId, const WCHAR *displayName, void *ctxPtr) {
    (void)displayName;
    ListAppsCtx *ctx = (ListAppsCtx *)ctxPtr;
    ResolveResult res;
    Resolver_ResolveTargetUrl(ctx->cfg, primaryId, false, &res);
    if (ctx->onlyUnmapped && res.outcome != RESOLVE_SEARCH_FALLBACK) {
        return;
    }
    if (ctx->asJson) {
        printf("%s  {\"package\": ", (ctx->count == 0U) ? "" : ",\n");
        PrintJsonEscapedUtf8W(res.packageName);
        fputs(", \"displayName\": ", stdout);
        PrintJsonEscapedUtf8W(res.displayName);
        fputs(", \"mode\": ", stdout);
        PrintJsonEscapedUtf8W(OutcomeLabel(res.outcome));
        fputs(", \"targetUrl\": ", stdout);
        PrintJsonEscapedUtf8W(res.targetUrl);
        putchar('}');
    } else {
        wprintf(L"%-44ls %-18ls %-11ls %ls\n",
                res.packageName,
                res.displayName,
                OutcomeLabel(res.outcome),
                res.targetUrl[0] ? res.targetUrl : L"<Phone Link>");
    }
    ctx->count++;
}

static int CmdListApps(const PlbConfig *cfg, int argc, LPWSTR *argv) {
    bool onlyUnmapped = false;
    bool asJson = false;
    for (int i = 2; i < argc; i++) {
        if (_wcsicmp(argv[i], L"--unmapped") == 0) {
            onlyUnmapped = true;
        } else if (_wcsicmp(argv[i], L"--json") == 0) {
            asJson = true;
        }
    }

    ListAppsCtx ctx = { cfg, onlyUnmapped, asJson, 0 };
    if (asJson) {
        fputs("[\n", stdout);
        if (!Resolver_EnumWpnPhoneLinkApps(cfg, OnListApp, &ctx)) {
            fputs("]\n", stdout);
            return 1;
        }
        if (ctx.count > 0U) putchar('\n');
        fputs("]\n", stdout);
        return 0;
    }

    wprintf(L"%-44ls %-18ls %-11ls %ls\n", L"ANDROID PACKAGE", L"DISPLAY NAME", L"MODE", L"TARGET URL");
    wprintf(L"%-44ls %-18ls %-11ls %ls\n",
            L"--------------------------------------------",
            L"------------------",
            L"-----------",
            L"----------------------------------------");
    if (!Resolver_EnumWpnPhoneLinkApps(cfg, OnListApp, &ctx)) {
        wprintf(L"ERROR: Failed to read %ls\n", cfg->wpnDbPath);
        return 1;
    }
    wprintf(L"\n%ls: %u\n",
            onlyUnmapped ? L"Unmapped Phone Link app handlers in wpndatabase.db"
                         : L"Total Phone Link app handlers in wpndatabase.db",
            ctx.count);
    return 0;
}

static int CmdResolve(const PlbConfig *cfg, const WCHAR *input) {
    ResolveResult res;
    Resolver_ResolveTargetUrl(cfg, input, true, &res);
    wprintf(L"Input       : %ls\n", input);
    wprintf(L"Package     : %ls\n", res.packageName[0] ? res.packageName : L"<none / non-mobile-app>");
    wprintf(L"DisplayName : %ls\n", res.displayName[0] ? res.displayName : L"<n/a>");
    wprintf(L"Outcome     : %ls\n", OutcomeLabel(res.outcome));
    wprintf(L"Target URL  : %ls\n", res.targetUrl[0] ? res.targetUrl : L"<passthrough to Phone Link>");
    return 0;
}

static int CmdTestActivate(int argc, LPWSTR *argv) {
    if (argc < 3) {
        wprintf(L"Usage: phonelink_browser_ctl.exe test-activate <aumid-or-pkg> [--type <foreground|protocol|background>] [--args <str>] [--via-switch]\n");
        return 1;
    }

    const WCHAR *target  = argv[2];
    const WCHAR *actType = L"foreground";
    const WCHAR *args    = L"ms-phone:remoting?notificationId=test";
    bool viaSwitch       = false;

    for (int i = 3; i < argc; i++) {
        if (_wcsicmp(argv[i], L"--type") == 0 && i + 1 < argc) {
            actType = argv[++i];
        } else if (_wcsicmp(argv[i], L"--args") == 0 && i + 1 < argc) {
            args = argv[++i];
        } else if (_wcsicmp(argv[i], L"--via-switch") == 0) {
            viaSwitch = true;
        }
    }

    WCHAR fullAumid[MAX_PLB_PATH];
    if (wcschr(target, L'!') != NULL) {
        wcsncpy(fullAumid, target, MAX_PLB_PATH - 1U);
        fullAumid[MAX_PLB_PATH - 1U] = L'\0';
    } else {
        _snwprintf(fullAumid, MAX_PLB_PATH, L"%ls%ls", PHONELINK_NOTIF_PREFIX, target);
        fullAumid[MAX_PLB_PATH - 1U] = L'\0';
    }

    WinRtApi rt;
    if (!LoadWinRt(&rt)) {
        wprintf(L"ERROR: Failed to load WinRT APIs from combase.dll.\n");
        return 1;
    }

    HRESULT hrInit = rt.RoInitialize(1);
    const WCHAR *clsName = viaSwitch
        ? L"Windows.Internal.Notifications.ToastActivatorSwitch"
        : ACTIVATABLE_CLASS_ID;

    HSTRING_HEADER clsHdr, aumidHdr, argsHdr, typeHdr;
    HSTRING hCls = NULL, hAumid = NULL, hArgs = NULL, hType = NULL;
    rt.CreateStringReference(clsName, (UINT32)wcslen(clsName), &clsHdr, &hCls);
    rt.CreateStringReference(fullAumid, (UINT32)wcslen(fullAumid), &aumidHdr, &hAumid);
    rt.CreateStringReference(args, (UINT32)wcslen(args), &argsHdr, &hArgs);
    rt.CreateStringReference(actType, (UINT32)wcslen(actType), &typeHdr, &hType);

    IPlbInspectable *insp = NULL;
    HRESULT hr = rt.RoActivateInstance(hCls, &insp);
    if (FAILED(hr) || !insp) {
        wprintf(L"ERROR: RoActivateInstance(%ls) failed: hr=0x%08lx\n", clsName, (unsigned long)hr);
        if (SUCCEEDED(hrInit)) rt.RoUninitialize();
        return 1;
    }

    IWpnToastActivator *act = NULL;
    hr = insp->lpVtbl->QueryInterface(insp, &PLB_IID_IWpnToastActivator, (void **)&act);
    insp->lpVtbl->Release(insp);
    if (FAILED(hr) || !act) {
        wprintf(L"ERROR: QueryInterface(IWpnToastActivator) failed: hr=0x%08lx\n", (unsigned long)hr);
        if (SUCCEEDED(hrInit)) rt.RoUninitialize();
        return 1;
    }

    wprintf(L"Invoking %ls::Activate\n", clsName);
    wprintf(L"  AUMID          : %ls\n", fullAumid);
    wprintf(L"  ActivationType : %ls\n", actType);
    wprintf(L"  Arguments      : %ls\n", args);

    hr = act->lpVtbl->Activate(act, hAumid, hArgs, hType, NULL, NULL);
    act->lpVtbl->Release(act);
    if (SUCCEEDED(hrInit)) rt.RoUninitialize();

    wprintf(L"Result           : hr=0x%08lx (%ls)\n",
            (unsigned long)hr,
            (hr == S_OK) ? L"S_OK (handled)" :
            (hr == E_NOTIMPL) ? L"E_NOTIMPL (passthrough)" : L"ERROR");
    return (hr == S_OK || hr == E_NOTIMPL) ? 0 : 1;
}

static int CmdSetMap(const WCHAR *pkg, const WCHAR *url) {
    HKEY hKey = NULL;
    LSTATUS st = RegCreateKeyExW(HKEY_CURRENT_USER, APP_HKCU_MAPPINGS_SUBKEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &hKey, NULL);
    if (st != ERROR_SUCCESS) {
        wprintf(L"ERROR: Failed to open HKCU\\%ls (err=%ld)\n", APP_HKCU_MAPPINGS_SUBKEY, (long)st);
        return 1;
    }
    DWORD bytes = (DWORD)((wcslen(url) + 1U) * sizeof(WCHAR));
    st = RegSetValueExW(hKey, pkg, 0, REG_SZ, (const BYTE *)url, bytes);
    RegCloseKey(hKey);
    if (st != ERROR_SUCCESS) {
        wprintf(L"ERROR: RegSetValueExW failed (err=%ld)\n", (long)st);
        return 1;
    }
    wprintf(L"Mapped %ls -> %ls (active immediately on next click)\n", pkg, url);
    return 0;
}

static int CmdDelMap(const WCHAR *pkg) {
    HKEY hKey = NULL;
    LSTATUS st = RegOpenKeyExW(HKEY_CURRENT_USER, APP_HKCU_MAPPINGS_SUBKEY, 0, KEY_SET_VALUE, &hKey);
    if (st != ERROR_SUCCESS) {
        wprintf(L"No HKCU mapping key exists.\n");
        return 0;
    }
    st = RegDeleteValueW(hKey, pkg);
    RegCloseKey(hKey);
    if (st == ERROR_FILE_NOT_FOUND) {
        wprintf(L"Mapping for %ls not present in HKCU.\n", pkg);
        return 0;
    }
    if (st != ERROR_SUCCESS) {
        wprintf(L"ERROR: RegDeleteValueW failed (err=%ld)\n", (long)st);
        return 1;
    }
    wprintf(L"Removed HKCU override for %ls.\n", pkg);
    return 0;
}

static int CmdRestartService(void) {
    WCHAR svcName[128] = {0};
    DWORD pid = 0, state = 0;
    if (!FindUserWpnService(svcName, 128, &pid, &state)) {
        wprintf(L"ERROR: Could not find WpnUserService_<LUID>.\n");
        return 1;
    }
    DWORD err = 0;
    if (!RestartWpnUserService(svcName, &err)) {
        wprintf(L"ERROR: Failed to restart %ls (err=%lu).\n", svcName, (unsigned long)err);
        return 1;
    }
    wprintf(L"Restarted %ls cleanly.\n", svcName);
    return 0;
}

static int CmdSelfHeal(const PlbConfig *cfg) {
    bool isSystem = IsProcessRunningAsSystem();
    WCHAR expectedDll[MAX_PLB_PATH];
    if (!ResolveSiblingPluginDllPath(expectedDll, MAX_PLB_PATH) ||
        GetFileAttributesW(expectedDll) == INVALID_FILE_ATTRIBUTES) {
        if (!isSystem) {
            Plb_Log(cfg, "SelfHeal ERROR: Missing phonelink_toast_activator.dll next to phonelink_browser_ctl.exe");
        }
        return 1;
    }

    bool hasPlugin = false, hasClass = false;
    DWORD priority = 0, actType = 0, threading = 0, trust = 0;
    WCHAR curDll[MAX_PLB_PATH] = {0};
    ReadPluginRegistration(&hasPlugin, &priority, &hasClass, curDll, MAX_PLB_PATH, &actType, &threading, &trust);

    bool needsFix = !hasPlugin || !hasClass ||
                    priority < DEFAULT_PLUGIN_PRIORITY ||
                    actType != 0U || threading != 2U || trust != 0U ||
                    _wcsicmp(curDll, expectedDll) != 0;

    if (needsFix) {
        DWORD err = 0;
        if (!WritePluginRegistration(expectedDll, DEFAULT_PLUGIN_PRIORITY, &err)) {
            if (!isSystem) {
                Plb_Log(cfg, "SelfHeal ERROR: Failed to repair plugin registration (err=%lu)", (unsigned long)err);
            }
            return 1;
        }
        if (!isSystem) {
            Plb_Log(cfg, "SelfHeal: Repaired ActivationPlugins / ActivatableClassId registration.");
        }
        WCHAR svcName[128] = {0};
        DWORD pid = 0, state = 0;
        if (FindUserWpnService(svcName, 128, &pid, &state) && state == SERVICE_RUNNING) {
            RestartWpnUserService(svcName, &err);
        }
    }

    return 0;
}

static int CmdUnregister(void) {
    bool ok1 = DeleteOwnSubkeyCleanly(ACTIVATION_PLUGINS_REG_KEY, ACTIVATABLE_CLASS_ID, ACTIVATION_PLUGIN_SUBKEY);
    bool ok2 = DeleteOwnSubkeyCleanly(WINRT_CLASS_REG_KEY, ACTIVATABLE_CLASS_ID, WINRT_CLASS_SUBKEY);
    if (ok1) wprintf(L"Removed HKLM\\%ls\n", ACTIVATION_PLUGIN_SUBKEY);
    else     wprintf(L"ERROR: Failed to remove HKLM\\%ls\n", ACTIVATION_PLUGIN_SUBKEY);
    if (ok2) wprintf(L"Removed HKLM\\%ls\n", WINRT_CLASS_SUBKEY);
    else     wprintf(L"ERROR: Failed to remove HKLM\\%ls\n", WINRT_CLASS_SUBKEY);
    return (ok1 && ok2) ? 0 : 1;
}

static void PrintUsage(void) {
    wprintf(
        L"Usage: phonelink_browser_ctl.exe <command> [args]\n"
        L"Commands:\n"
        L"  status                           Inspect plugin registration, WpnUserService, and active config\n"
        L"  list-apps [--unmapped] [--json]  List Phone Link apps from wpndatabase.db with resolved URLs\n"
        L"  resolve <aumid-or-package>       Dry-run URL resolution for an AUMID or Android package\n"
        L"  test-activate <aumid-or-pkg>     Test IWpnToastActivator::Activate [--type ...] [--args ...] [--via-switch]\n"
        L"  set-map <package> <url|fallback|passthrough>  Add/override a mapping in HKCU immediately\n"
        L"  del-map <package>                Remove an HKCU mapping override\n"
        L"  init-config                      Create starter %%LOCALAPPDATA%%\\Win11PhoneLinkBrowser\\mappings.json\n"
        L"  restart-service                  Restart WpnUserService_<LUID>\n"
        L"  self-heal                        Verify/repair ActivationPlugins registration after Windows Updates\n"
        L"  unregister                       Remove ActivationPlugins and ActivatableClassId registry entries\n"
    );
}

int main(void) {
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return 1;

    PlbConfig *cfg = (PlbConfig *)calloc(1, sizeof(PlbConfig));
    if (!cfg) {
        LocalFree(argv);
        return 1;
    }
    Config_LoadEffective(cfg);

    int rc = 0;
    if (argc < 2 || _wcsicmp(argv[1], L"status") == 0) {
        rc = CmdStatus(cfg);
    } else if (_wcsicmp(argv[1], L"list-apps") == 0) {
        rc = CmdListApps(cfg, argc, argv);
    } else if (_wcsicmp(argv[1], L"resolve") == 0 && argc >= 3) {
        rc = CmdResolve(cfg, argv[2]);
    } else if (_wcsicmp(argv[1], L"test-activate") == 0) {
        rc = CmdTestActivate(argc, argv);
    } else if (_wcsicmp(argv[1], L"set-map") == 0 && argc >= 4) {
        rc = CmdSetMap(argv[2], argv[3]);
    } else if (_wcsicmp(argv[1], L"del-map") == 0 && argc >= 3) {
        rc = CmdDelMap(argv[2]);
    } else if (_wcsicmp(argv[1], L"init-config") == 0) {
        if (Config_EnsureDefaultJsonFile(cfg)) {
            wprintf(L"Config ready: %ls\n", cfg->mappingsJsonPath);
            rc = 0;
        } else {
            wprintf(L"ERROR: Failed to initialize %ls\n", cfg->mappingsJsonPath);
            rc = 1;
        }
    } else if (_wcsicmp(argv[1], L"restart-service") == 0) {
        rc = CmdRestartService();
    } else if (_wcsicmp(argv[1], L"self-heal") == 0) {
        rc = CmdSelfHeal(cfg);
    } else if (_wcsicmp(argv[1], L"unregister") == 0) {
        rc = CmdUnregister();
    } else {
        PrintUsage();
        rc = 1;
    }

    Config_Free(cfg);
    free(cfg);
    LocalFree(argv);
    return rc;
}
