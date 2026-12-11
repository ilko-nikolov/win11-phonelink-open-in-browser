#include "config.h"
#include "resolver.h"
#include "winrt_defs.h"
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static HMODULE       g_hSelfModule = NULL;
static volatile LONG g_dllObjCount = 0;
static INIT_ONCE     g_rtInitOnce  = INIT_ONCE_STATIC_INIT;
static WinRtApi      g_rt          = {0};

static BOOL CALLBACK InitWinRtOnce(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once; (void)param; (void)ctx;
    HMODULE h = GetModuleHandleW(L"combase.dll");
    if (!h) {
        h = LoadLibraryExW(L"combase.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    }
    if (!h) return TRUE;

    g_rt.GetStringRawBuffer    = (PFN_WindowsGetStringRawBuffer)(void *)GetProcAddress(h, "WindowsGetStringRawBuffer");
    g_rt.CreateStringReference = (PFN_WindowsCreateStringReference)(void *)GetProcAddress(h, "WindowsCreateStringReference");
    g_rt.CreateString          = (PFN_WindowsCreateString)(void *)GetProcAddress(h, "WindowsCreateString");
    g_rt.DeleteString          = (PFN_WindowsDeleteString)(void *)GetProcAddress(h, "WindowsDeleteString");
    g_rt.RoActivateInstance    = (PFN_RoActivateInstance)(void *)GetProcAddress(h, "RoActivateInstance");
    g_rt.loaded = (g_rt.GetStringRawBuffer && g_rt.CreateStringReference &&
                   g_rt.CreateString && g_rt.DeleteString && g_rt.RoActivateInstance);
    return TRUE;
}

static bool EnsureWinRt(void) {
    PVOID ctx = NULL;
    InitOnceExecuteOnce(&g_rtInitOnce, InitWinRtOnce, NULL, &ctx);
    return g_rt.loaded;
}

static void WideToUtf8Trunc(const WCHAR *w, char *out, size_t outCap) {
    if (!out || outCap == 0) return;
    out[0] = '\0';
    if (!w || !w[0]) return;
    WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)outCap, NULL, NULL);
    out[outCap - 1U] = '\0';
}

static HRESULT EnsureFreeThreadedMarshaler(IUnknown *outer, IUnknown **ftmSlot) {
    IUnknown *cur = (IUnknown *)InterlockedCompareExchangePointer((PVOID volatile *)ftmSlot, NULL, NULL);
    if (cur) return S_OK;

    IUnknown *created = NULL;
    HRESULT hr = CoCreateFreeThreadedMarshaler(outer, &created);
    if (FAILED(hr) || !created) return FAILED(hr) ? hr : E_FAIL;

    IUnknown *prev = (IUnknown *)InterlockedCompareExchangePointer((PVOID volatile *)ftmSlot, created, NULL);
    if (prev != NULL) {
        created->lpVtbl->Release(created);
    }
    return S_OK;
}

// ============================================================================
// PropertySet inspection helpers (userInput size & IsGroupActivation)
// ============================================================================
static bool IsPropertySetNonEmpty(IPlbInspectable *propSet) {
    if (!propSet) return false;
    IPlbMap *map = NULL;
    HRESULT hr = propSet->lpVtbl->QueryInterface(propSet, &PLB_IID_IMap_HSTRING_IInspectable, (void **)&map);
    if (FAILED(hr) || !map) return false;

    UINT32 sz = 0;
    hr = map->lpVtbl->get_Size(map, &sz);
    map->lpVtbl->Release(map);
    return (SUCCEEDED(hr) && sz > 0);
}

static bool ReadHintsBoolKey(IPlbInspectable *hints, const WCHAR *keyName) {
    if (!hints || !keyName || !EnsureWinRt()) return false;
    IPlbMap *map = NULL;
    HRESULT hr = hints->lpVtbl->QueryInterface(hints, &PLB_IID_IMap_HSTRING_IInspectable, (void **)&map);
    if (FAILED(hr) || !map) return false;

    HSTRING_HEADER hdr;
    HSTRING hKey = NULL;
    bool result = false;
    hr = g_rt.CreateStringReference(keyName, (UINT32)wcslen(keyName), &hdr, &hKey);
    if (SUCCEEDED(hr)) {
        BOOLEAN hasKey = FALSE;
        if (SUCCEEDED(map->lpVtbl->HasKey(map, hKey, &hasKey)) && hasKey) {
            IPlbInspectable *val = NULL;
            if (SUCCEEDED(map->lpVtbl->Lookup(map, hKey, &val)) && val) {
                IPlbPropertyValue *pv = NULL;
                if (SUCCEEDED(val->lpVtbl->QueryInterface(val, &PLB_IID_IPropertyValue, (void **)&pv)) && pv) {
                    BOOLEAN b = FALSE;
                    if (SUCCEEDED(pv->lpVtbl->GetBoolean(pv, &b))) {
                        result = (b != FALSE);
                    }
                    pv->lpVtbl->Release(pv);
                }
                val->lpVtbl->Release(val);
            }
        }
    }
    map->lpVtbl->Release(map);
    return result;
}

// ============================================================================
// Browser launch helpers
// ============================================================================
static HRESULT LaunchViaBuiltInProtocolActivator(const WCHAR *url) {
    if (!url || !url[0] || !EnsureWinRt()) return E_INVALIDARG;

    static const WCHAR kProtoClass[] = L"Windows.Internal.Notifications.ToastActivator_Protocol";
    HSTRING_HEADER clsHdr;
    HSTRING hCls = NULL;
    HRESULT hr = g_rt.CreateStringReference(kProtoClass, (UINT32)(sizeof(kProtoClass) / sizeof(WCHAR) - 1U), &clsHdr, &hCls);
    if (FAILED(hr)) return hr;

    IPlbInspectable *insp = NULL;
    hr = g_rt.RoActivateInstance(hCls, &insp);
    if (FAILED(hr) || !insp) return FAILED(hr) ? hr : E_FAIL;

    IWpnToastActivator *proto = NULL;
    hr = insp->lpVtbl->QueryInterface(insp, &PLB_IID_IWpnToastActivator, (void **)&proto);
    insp->lpVtbl->Release(insp);
    if (FAILED(hr) || !proto) return FAILED(hr) ? hr : E_NOINTERFACE;

    HSTRING_HEADER aumidHdr, urlHdr, typeHdr;
    HSTRING hAumid = NULL, hUrl = NULL, hType = NULL;
    hr = g_rt.CreateStringReference(PHONELINK_PARENT_AUMID, (UINT32)wcslen(PHONELINK_PARENT_AUMID), &aumidHdr, &hAumid);
    if (SUCCEEDED(hr)) {
        hr = g_rt.CreateStringReference(url, (UINT32)wcslen(url), &urlHdr, &hUrl);
    }
    if (SUCCEEDED(hr)) {
        hr = g_rt.CreateStringReference(L"protocol", 8U, &typeHdr, &hType);
    }
    if (SUCCEEDED(hr)) {
        // Passing NULL hints ensures ToastActivator_Protocol calls Windows.System.Launcher::LaunchUriAsync
        // without restricting TargetApplicationPackageFamilyName to Phone Link.
        hr = proto->lpVtbl->Activate(proto, hAumid, hUrl, hType, NULL, NULL);
    }

    proto->lpVtbl->Release(proto);
    return hr;
}

static HRESULT LaunchViaEdgeDirect(const WCHAR *url) {
    WCHAR edgePath[MAX_PLB_PATH];
    if (!Resolver_GetEdgeExePath(edgePath, MAX_PLB_PATH)) {
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    }

    WCHAR params[MAX_PLB_URL + 64];
    int n = _snwprintf(params, MAX_PLB_URL + 64, L"--single-argument \"%ls\"", url);
    if (n <= 0 || n >= (int)(MAX_PLB_URL + 64)) {
        return E_INVALIDARG;
    }

    SHELLEXECUTEINFOW sei;
    ZeroMemory(&sei, sizeof(sei));
    sei.cbSize       = sizeof(sei);
    sei.fMask        = SEE_MASK_FLAG_NO_UI;
    sei.lpVerb       = L"open";
    sei.lpFile       = edgePath;
    sei.lpParameters = params;
    sei.nShow        = SW_SHOWNORMAL;

    if (!ShellExecuteExW(&sei)) {
        DWORD err = GetLastError();
        return err ? HRESULT_FROM_WIN32(err) : E_FAIL;
    }
    return S_OK;
}

static HRESULT LaunchViaShellExecuteOpen(const WCHAR *url) {
    SHELLEXECUTEINFOW sei;
    ZeroMemory(&sei, sizeof(sei));
    sei.cbSize = sizeof(sei);
    sei.fMask  = SEE_MASK_FLAG_NO_UI;
    sei.lpVerb = L"open";
    sei.lpFile = url;
    sei.nShow  = SW_SHOWNORMAL;

    if (!ShellExecuteExW(&sei)) {
        DWORD err = GetLastError();
        return err ? HRESULT_FROM_WIN32(err) : E_FAIL;
    }
    return S_OK;
}

static HRESULT LaunchTargetUrl(const PlbConfig *cfg, const WCHAR *url, const char **outMethod) {
    if (outMethod) *outMethod = "none";

    // Explicit Microsoft Edge mode when default https browser is NOT MSEdgeHTM
    if (cfg && cfg->browserMode == BROWSER_MODE_EDGE && !Resolver_IsHttpsDefaultEdge()) {
        HRESULT hr = LaunchViaEdgeDirect(url);
        if (SUCCEEDED(hr)) {
            if (outMethod) *outMethod = "msedge_direct";
            return S_OK;
        }
    }

    // Preferred path: Windows' native ToastActivator_Protocol (preserves modern shell foreground focus transfer)
    HRESULT hr = LaunchViaBuiltInProtocolActivator(url);
    if (SUCCEEDED(hr)) {
        if (outMethod) *outMethod = "toast_protocol";
        return S_OK;
    }

    // Fallback: ShellExecuteExW("open", url)
    hr = LaunchViaShellExecuteOpen(url);
    if (SUCCEEDED(hr)) {
        if (outMethod) *outMethod = "shellexecute";
        return S_OK;
    }

    return hr;
}

// ============================================================================
// PhoneLinkToastActivator COM/WinRT class (implements IWpnToastActivator)
// ============================================================================
typedef struct PhoneLinkToastActivator {
    const IWpnToastActivatorVtbl *lpVtbl;
    volatile LONG                 refCount;
    IUnknown                     *ftm;
} PhoneLinkToastActivator;

static HRESULT STDMETHODCALLTYPE Activator_QueryInterface(IWpnToastActivator *This, REFIID riid, void **ppv) {
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (!riid) return E_INVALIDARG;

    PhoneLinkToastActivator *self = (PhoneLinkToastActivator *)This;
    if (PlbGuidEquals(riid, &PLB_IID_IUnknown) ||
        PlbGuidEquals(riid, &PLB_IID_IInspectable) ||
        PlbGuidEquals(riid, &PLB_IID_IWpnToastActivator) ||
        PlbGuidEquals(riid, &PLB_IID_IAgileObject)) {
        *ppv = self;
        InterlockedIncrement(&self->refCount);
        return S_OK;
    }
    if (PlbGuidEquals(riid, &PLB_IID_IMarshal)) {
        if (SUCCEEDED(EnsureFreeThreadedMarshaler((IUnknown *)self, &self->ftm)) && self->ftm) {
            return self->ftm->lpVtbl->QueryInterface(self->ftm, riid, ppv);
        }
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE Activator_AddRef(IWpnToastActivator *This) {
    PhoneLinkToastActivator *self = (PhoneLinkToastActivator *)This;
    return (ULONG)InterlockedIncrement(&self->refCount);
}

static ULONG STDMETHODCALLTYPE Activator_Release(IWpnToastActivator *This) {
    PhoneLinkToastActivator *self = (PhoneLinkToastActivator *)This;
    LONG rc = InterlockedDecrement(&self->refCount);
    if (rc == 0) {
        if (self->ftm) {
            self->ftm->lpVtbl->Release(self->ftm);
            self->ftm = NULL;
        }
        free(self);
        InterlockedDecrement(&g_dllObjCount);
    }
    return (ULONG)rc;
}

static HRESULT STDMETHODCALLTYPE Activator_GetIids(IWpnToastActivator *This, ULONG *iidCount, IID **iids) {
    (void)This;
    if (!iidCount || !iids) return E_POINTER;
    *iidCount = 0;
    *iids = NULL;
    IID *arr = (IID *)CoTaskMemAlloc(sizeof(IID));
    if (!arr) return E_OUTOFMEMORY;
    arr[0] = PLB_IID_IWpnToastActivator;
    *iidCount = 1;
    *iids = arr;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Activator_GetRuntimeClassName(IWpnToastActivator *This, HSTRING *className) {
    (void)This;
    if (!className) return E_POINTER;
    *className = NULL;
    if (!EnsureWinRt()) return E_FAIL;
    return g_rt.CreateString(ACTIVATABLE_CLASS_ID, (UINT32)wcslen(ACTIVATABLE_CLASS_ID), className);
}

static HRESULT STDMETHODCALLTYPE Activator_GetTrustLevel(IWpnToastActivator *This, PlbTrustLevel *trustLevel) {
    (void)This;
    if (!trustLevel) return E_POINTER;
    *trustLevel = PLB_BASE_TRUST;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Activator_put_Context(
    IWpnToastActivator *This,
    uint32_t contextType,
    void *user,
    void *properties
) {
    (void)This; (void)contextType; (void)user; (void)properties;
    return S_OK;
}

static bool IsSkippedActivationType(const WCHAR *actType) {
    if (!actType || !actType[0]) return false;
    return (_wcsicmp(actType, L"background") == 0 ||
            _wcsicmp(actType, L"system") == 0 ||
            _wcsicmp(actType, L"dismiss") == 0 ||
            _wcsicmp(actType, L"snooze") == 0);
}

static HRESULT STDMETHODCALLTYPE Activator_Activate(
    IWpnToastActivator *This,
    HSTRING aumid,
    HSTRING arguments,
    HSTRING activationType,
    IPlbInspectable *hints,
    IPlbInspectable *userInput
) {
    (void)This;
    if (!aumid || !EnsureWinRt()) {
        return E_NOTIMPL;
    }

    UINT32 aumidLen = 0;
    const WCHAR *aumidStr = g_rt.GetStringRawBuffer(aumid, &aumidLen);
    if (!aumidStr || aumidLen <= PHONELINK_NOTIF_PREFIX_LEN ||
        _wcsnicmp(aumidStr, PHONELINK_NOTIF_PREFIX, PHONELINK_NOTIF_PREFIX_LEN) != 0) {
        // Fast path: non-PhoneLink or SMS/Calling/Setup notification -> let Windows handle normally.
        return E_NOTIMPL;
    }

    const WCHAR *actTypeStr = activationType ? g_rt.GetStringRawBuffer(activationType, NULL) : L"";
    const WCHAR *argsStr    = arguments      ? g_rt.GetStringRawBuffer(arguments, NULL)      : L"";
    if (!actTypeStr) actTypeStr = L"";
    if (!argsStr)    argsStr    = L"";

    // Preserve inline quick-reply / mark-as-read / mute / dismiss / snooze actions,
    // including protocol-type inline action buttons (notificationInlineActionIndex=).
    bool skippedType  = IsSkippedActivationType(actTypeStr);
    bool hasInput     = IsPropertySetNonEmpty(userInput);
    bool inlineAction = (wcsstr(argsStr, L"notificationInlineActionIndex=") != NULL);

    // Heap-allocate PlbConfig + ResolveResult: svchost threadpool stacks are small (256-512 KiB).
    PlbConfig *cfg = (PlbConfig *)calloc(1, sizeof(PlbConfig));
    if (!cfg) {
        return E_NOTIMPL;
    }
    Config_LoadEffective(cfg);

    HRESULT resultHr = E_NOTIMPL;
    ResolveResult *res = NULL;

    char pkgUtf8[256], typeUtf8[64], argsUtf8[256];
    WideToUtf8Trunc(aumidStr + PHONELINK_NOTIF_PREFIX_LEN, pkgUtf8, sizeof(pkgUtf8));
    WideToUtf8Trunc(actTypeStr, typeUtf8, sizeof(typeUtf8));
    WideToUtf8Trunc(argsStr, argsUtf8, sizeof(argsUtf8));

    if (skippedType || hasInput || inlineAction) {
        Plb_Log(cfg, "Passthrough (action): pkg=%s type=%s userInput=%d inlineBtn=%d origArgs=\"%s\"",
                pkgUtf8, typeUtf8, hasInput ? 1 : 0, inlineAction ? 1 : 0, argsUtf8);
        goto cleanup;
    }

    if (!cfg->enabled) {
        Plb_Log(cfg, "Passthrough (disabled): pkg=%s type=%s", pkgUtf8, typeUtf8);
        goto cleanup;
    }

    bool isGroup = ReadHintsBoolKey(hints, L"IsGroupActivation");
    if (isGroup && !cfg->interceptGroupClicks) {
        Plb_Log(cfg, "Passthrough (group click disabled): pkg=%s type=%s", pkgUtf8, typeUtf8);
        goto cleanup;
    }

    res = (ResolveResult *)calloc(1, sizeof(ResolveResult));
    if (!res) {
        goto cleanup;
    }
    Resolver_ResolveTargetUrl(cfg, aumidStr, false, res);
    if (res->outcome == RESOLVE_PASSTHROUGH || !res->targetUrl[0]) {
        Plb_Log(cfg, "Passthrough (mapped opt-out): pkg=%s type=%s", pkgUtf8, typeUtf8);
        goto cleanup;
    }

    const char *method = "none";
    HRESULT hr = LaunchTargetUrl(cfg, res->targetUrl, &method);

    char nameUtf8[256], urlUtf8[512];
    WideToUtf8Trunc(res->displayName, nameUtf8, sizeof(nameUtf8));
    WideToUtf8Trunc(res->targetUrl, urlUtf8, sizeof(urlUtf8));

    Plb_Log(
        cfg,
        "Activate: pkg=%s name=\"%s\" type=%s group=%d origArgs=\"%s\" -> url=%s via=%s hr=0x%08lx",
        pkgUtf8, nameUtf8, typeUtf8, isGroup ? 1 : 0, argsUtf8, urlUtf8, method, (unsigned long)hr
    );

    // If launching somehow failed, fall through to stock Windows activator instead of swallowing click.
    resultHr = SUCCEEDED(hr) ? S_OK : E_NOTIMPL;

cleanup:
    free(res);
    Config_Free(cfg);
    free(cfg);
    return resultHr;
}

static HRESULT STDMETHODCALLTYPE Activator_CanActivate(
    IWpnToastActivator *This,
    HSTRING aumid,
    HSTRING activationType,
    IPlbInspectable *hints,
    BOOLEAN *canActivate
) {
    (void)This; (void)aumid; (void)activationType; (void)hints;
    if (!canActivate) return E_POINTER;
    // Delegate CanActivate validation to Windows' built-in ToastActivator_Collection / RoutingActivator.
    // Our Activate() runs first (priority=100) whenever a valid Phone Link toast is actually clicked.
    *canActivate = FALSE;
    return S_OK;
}

static const IWpnToastActivatorVtbl kActivatorVtbl = {
    Activator_QueryInterface,
    Activator_AddRef,
    Activator_Release,
    Activator_GetIids,
    Activator_GetRuntimeClassName,
    Activator_GetTrustLevel,
    Activator_put_Context,
    Activator_Activate,
    Activator_CanActivate
};

// ============================================================================
// ActivationFactory COM/WinRT class (implements IActivationFactory)
// ============================================================================
typedef struct PhoneLinkActivationFactory {
    const IPlbActivationFactoryVtbl *lpVtbl;
    volatile LONG                    refCount;
    IUnknown                        *ftm;
} PhoneLinkActivationFactory;

static HRESULT STDMETHODCALLTYPE Factory_QueryInterface(IPlbActivationFactory *This, REFIID riid, void **ppv) {
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (!riid) return E_INVALIDARG;

    PhoneLinkActivationFactory *self = (PhoneLinkActivationFactory *)This;
    if (PlbGuidEquals(riid, &PLB_IID_IUnknown) ||
        PlbGuidEquals(riid, &PLB_IID_IInspectable) ||
        PlbGuidEquals(riid, &PLB_IID_IActivationFactory) ||
        PlbGuidEquals(riid, &PLB_IID_IAgileObject)) {
        *ppv = self;
        InterlockedIncrement(&self->refCount);
        return S_OK;
    }
    if (PlbGuidEquals(riid, &PLB_IID_IMarshal)) {
        if (SUCCEEDED(EnsureFreeThreadedMarshaler((IUnknown *)self, &self->ftm)) && self->ftm) {
            return self->ftm->lpVtbl->QueryInterface(self->ftm, riid, ppv);
        }
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE Factory_AddRef(IPlbActivationFactory *This) {
    PhoneLinkActivationFactory *self = (PhoneLinkActivationFactory *)This;
    return (ULONG)InterlockedIncrement(&self->refCount);
}

static ULONG STDMETHODCALLTYPE Factory_Release(IPlbActivationFactory *This) {
    PhoneLinkActivationFactory *self = (PhoneLinkActivationFactory *)This;
    LONG rc = InterlockedDecrement(&self->refCount);
    if (rc == 0) {
        if (self->ftm) {
            self->ftm->lpVtbl->Release(self->ftm);
            self->ftm = NULL;
        }
        free(self);
        InterlockedDecrement(&g_dllObjCount);
    }
    return (ULONG)rc;
}

static HRESULT STDMETHODCALLTYPE Factory_GetIids(IPlbActivationFactory *This, ULONG *iidCount, IID **iids) {
    (void)This;
    if (!iidCount || !iids) return E_POINTER;
    *iidCount = 0;
    *iids = NULL;
    IID *arr = (IID *)CoTaskMemAlloc(sizeof(IID));
    if (!arr) return E_OUTOFMEMORY;
    arr[0] = PLB_IID_IActivationFactory;
    *iidCount = 1;
    *iids = arr;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Factory_GetRuntimeClassName(IPlbActivationFactory *This, HSTRING *className) {
    (void)This;
    if (!className) return E_POINTER;
    *className = NULL;
    if (!EnsureWinRt()) return E_FAIL;
    return g_rt.CreateString(ACTIVATABLE_CLASS_ID, (UINT32)wcslen(ACTIVATABLE_CLASS_ID), className);
}

static HRESULT STDMETHODCALLTYPE Factory_GetTrustLevel(IPlbActivationFactory *This, PlbTrustLevel *trustLevel) {
    (void)This;
    if (!trustLevel) return E_POINTER;
    *trustLevel = PLB_BASE_TRUST;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Factory_ActivateInstance(IPlbActivationFactory *This, IPlbInspectable **instance) {
    (void)This;
    if (!instance) return E_POINTER;
    *instance = NULL;

    PhoneLinkToastActivator *obj = (PhoneLinkToastActivator *)calloc(1, sizeof(PhoneLinkToastActivator));
    if (!obj) return E_OUTOFMEMORY;

    obj->lpVtbl   = &kActivatorVtbl;
    obj->refCount = 1;
    obj->ftm      = NULL;
    InterlockedIncrement(&g_dllObjCount);

    *instance = (IPlbInspectable *)obj;
    return S_OK;
}

static const IPlbActivationFactoryVtbl kFactoryVtbl = {
    Factory_QueryInterface,
    Factory_AddRef,
    Factory_Release,
    Factory_GetIids,
    Factory_GetRuntimeClassName,
    Factory_GetTrustLevel,
    Factory_ActivateInstance
};

// ============================================================================
// Standard WinRT DLL exports
// ============================================================================
HRESULT WINAPI DllGetActivationFactory(HSTRING activatableClassId, IPlbActivationFactory **factory) {
    if (!factory) return E_POINTER;
    *factory = NULL;
    if (!activatableClassId || !EnsureWinRt()) {
        return CLASS_E_CLASSNOTAVAILABLE;
    }

    const WCHAR *cls = g_rt.GetStringRawBuffer(activatableClassId, NULL);
    if (!cls || wcscmp(cls, ACTIVATABLE_CLASS_ID) != 0) {
        return CLASS_E_CLASSNOTAVAILABLE;
    }

    PhoneLinkActivationFactory *fac = (PhoneLinkActivationFactory *)calloc(1, sizeof(PhoneLinkActivationFactory));
    if (!fac) return E_OUTOFMEMORY;

    fac->lpVtbl   = &kFactoryVtbl;
    fac->refCount = 1;
    fac->ftm      = NULL;
    InterlockedIncrement(&g_dllObjCount);

    *factory = (IPlbActivationFactory *)fac;
    return S_OK;
}

HRESULT WINAPI DllCanUnloadNow(void) {
    return (InterlockedCompareExchange(&g_dllObjCount, 0, 0) == 0) ? S_OK : S_FALSE;
}

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved) {
    (void)lpvReserved;
    if (fdwReason == DLL_PROCESS_ATTACH) {
        g_hSelfModule = hinstDLL;
        DisableThreadLibraryCalls(hinstDLL);
    }
    return TRUE;
}
