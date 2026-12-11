#ifndef WIN11_PHONELINK_BROWSER_WINRT_DEFS_H
#define WIN11_PHONELINK_BROWSER_WINRT_DEFS_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <stdint.h>
#include <stdbool.h>

typedef struct HSTRING__ {
    int unused;
} *HSTRING;

typedef struct HSTRING_HEADER {
    union {
        PVOID Reserved1;
        char  Reserved2[24];
    } Reserved;
} HSTRING_HEADER;

typedef enum PlbTrustLevel {
    PLB_BASE_TRUST    = 0,
    PLB_PARTIAL_TRUST = 1,
    PLB_FULL_TRUST    = 2
} PlbTrustLevel;

// Forward declarations
typedef struct IPlbInspectable      IPlbInspectable;
typedef struct IPlbActivationFactory IPlbActivationFactory;
typedef struct IWpnToastActivator   IWpnToastActivator;
typedef struct IPlbMap              IPlbMap;
typedef struct IPlbPropertyValue    IPlbPropertyValue;

// IInspectable ({AF86E2E0-B12D-4C6A-9C5A-D7AA65101E90})
typedef struct IPlbInspectableVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IPlbInspectable *This, REFIID riid, void **ppv);
    ULONG   (STDMETHODCALLTYPE *AddRef)(IPlbInspectable *This);
    ULONG   (STDMETHODCALLTYPE *Release)(IPlbInspectable *This);
    HRESULT (STDMETHODCALLTYPE *GetIids)(IPlbInspectable *This, ULONG *iidCount, IID **iids);
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(IPlbInspectable *This, HSTRING *className);
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(IPlbInspectable *This, PlbTrustLevel *trustLevel);
} IPlbInspectableVtbl;

struct IPlbInspectable {
    const IPlbInspectableVtbl *lpVtbl;
};

// IActivationFactory ({00000035-0000-0000-C000-000000000046})
typedef struct IPlbActivationFactoryVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IPlbActivationFactory *This, REFIID riid, void **ppv);
    ULONG   (STDMETHODCALLTYPE *AddRef)(IPlbActivationFactory *This);
    ULONG   (STDMETHODCALLTYPE *Release)(IPlbActivationFactory *This);
    HRESULT (STDMETHODCALLTYPE *GetIids)(IPlbActivationFactory *This, ULONG *iidCount, IID **iids);
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(IPlbActivationFactory *This, HSTRING *className);
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(IPlbActivationFactory *This, PlbTrustLevel *trustLevel);
    HRESULT (STDMETHODCALLTYPE *ActivateInstance)(IPlbActivationFactory *This, IPlbInspectable **instance);
} IPlbActivationFactoryVtbl;

struct IPlbActivationFactory {
    const IPlbActivationFactoryVtbl *lpVtbl;
};

// Windows::Internal::Notifications::IWpnToastActivator ({6152E266-8805-4B1E-9FC9-4DF263E44E8B})
// Vtable verified directly from C:\Windows\System32\wpnclient.dll (Build 26100/26300)
typedef struct IWpnToastActivatorVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IWpnToastActivator *This, REFIID riid, void **ppv);
    ULONG   (STDMETHODCALLTYPE *AddRef)(IWpnToastActivator *This);
    ULONG   (STDMETHODCALLTYPE *Release)(IWpnToastActivator *This);
    HRESULT (STDMETHODCALLTYPE *GetIids)(IWpnToastActivator *This, ULONG *iidCount, IID **iids);
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(IWpnToastActivator *This, HSTRING *className);
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(IWpnToastActivator *This, PlbTrustLevel *trustLevel);
    HRESULT (STDMETHODCALLTYPE *put_Context)(IWpnToastActivator *This, uint32_t contextType, void *user, void *properties);
    HRESULT (STDMETHODCALLTYPE *Activate)(
        IWpnToastActivator *This,
        HSTRING aumid,
        HSTRING arguments,
        HSTRING activationType,
        IPlbInspectable *hints,
        IPlbInspectable *userInput
    );
    HRESULT (STDMETHODCALLTYPE *CanActivate)(
        IWpnToastActivator *This,
        HSTRING aumid,
        HSTRING activationType,
        IPlbInspectable *hints,
        BOOLEAN *canActivate
    );
} IWpnToastActivatorVtbl;

struct IWpnToastActivator {
    const IWpnToastActivatorVtbl *lpVtbl;
};

// Windows::Foundation::Collections::IMap<HSTRING, IInspectable*> ({1B0D3570-0877-5EC2-8A2C-3B9539506ACA})
typedef struct IPlbMapVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IPlbMap *This, REFIID riid, void **ppv);
    ULONG   (STDMETHODCALLTYPE *AddRef)(IPlbMap *This);
    ULONG   (STDMETHODCALLTYPE *Release)(IPlbMap *This);
    HRESULT (STDMETHODCALLTYPE *GetIids)(IPlbMap *This, ULONG *iidCount, IID **iids);
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(IPlbMap *This, HSTRING *className);
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(IPlbMap *This, PlbTrustLevel *trustLevel);
    HRESULT (STDMETHODCALLTYPE *Lookup)(IPlbMap *This, HSTRING key, IPlbInspectable **value);
    HRESULT (STDMETHODCALLTYPE *get_Size)(IPlbMap *This, UINT32 *size);
    HRESULT (STDMETHODCALLTYPE *HasKey)(IPlbMap *This, HSTRING key, BOOLEAN *found);
} IPlbMapVtbl;

struct IPlbMap {
    const IPlbMapVtbl *lpVtbl;
};

// Windows::Foundation::IPropertyValue ({4BD682DD-7554-40E9-9A9B-82654EDE7E62})
typedef struct IPlbPropertyValueVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IPlbPropertyValue *This, REFIID riid, void **ppv);
    ULONG   (STDMETHODCALLTYPE *AddRef)(IPlbPropertyValue *This);
    ULONG   (STDMETHODCALLTYPE *Release)(IPlbPropertyValue *This);
    HRESULT (STDMETHODCALLTYPE *GetIids)(IPlbPropertyValue *This, ULONG *iidCount, IID **iids);
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(IPlbPropertyValue *This, HSTRING *className);
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(IPlbPropertyValue *This, PlbTrustLevel *trustLevel);
    HRESULT (STDMETHODCALLTYPE *get_Type)(IPlbPropertyValue *This, int *value);
    HRESULT (STDMETHODCALLTYPE *get_IsNumericScalar)(IPlbPropertyValue *This, BOOLEAN *value);
    HRESULT (STDMETHODCALLTYPE *GetUInt8)(IPlbPropertyValue *This, uint8_t *value);
    HRESULT (STDMETHODCALLTYPE *GetInt16)(IPlbPropertyValue *This, int16_t *value);
    HRESULT (STDMETHODCALLTYPE *GetUInt16)(IPlbPropertyValue *This, uint16_t *value);
    HRESULT (STDMETHODCALLTYPE *GetInt32)(IPlbPropertyValue *This, int32_t *value);
    HRESULT (STDMETHODCALLTYPE *GetUInt32)(IPlbPropertyValue *This, uint32_t *value);
    HRESULT (STDMETHODCALLTYPE *GetInt64)(IPlbPropertyValue *This, int64_t *value);
    HRESULT (STDMETHODCALLTYPE *GetUInt64)(IPlbPropertyValue *This, uint64_t *value);
    HRESULT (STDMETHODCALLTYPE *GetSingle)(IPlbPropertyValue *This, float *value);
    HRESULT (STDMETHODCALLTYPE *GetDouble)(IPlbPropertyValue *This, double *value);
    HRESULT (STDMETHODCALLTYPE *GetChar16)(IPlbPropertyValue *This, WCHAR *value);
    HRESULT (STDMETHODCALLTYPE *GetBoolean)(IPlbPropertyValue *This, BOOLEAN *value);
} IPlbPropertyValueVtbl;

struct IPlbPropertyValue {
    const IPlbPropertyValueVtbl *lpVtbl;
};

static const GUID PLB_IID_IUnknown =
    { 0x00000000, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };

static const GUID PLB_IID_IMarshal =
    { 0x00000003, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };

static const GUID PLB_IID_IInspectable =
    { 0xAF86E2E0, 0xB12D, 0x4C6A, { 0x9C, 0x5A, 0xD7, 0xAA, 0x65, 0x10, 0x1E, 0x90 } };

static const GUID PLB_IID_IActivationFactory =
    { 0x00000035, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };

static const GUID PLB_IID_IAgileObject =
    { 0x94EA2B94, 0xE9CC, 0x49E0, { 0xC0, 0xFF, 0xEE, 0x64, 0xCA, 0x8F, 0x5B, 0x90 } };

static const GUID PLB_IID_IWpnToastActivator =
    { 0x6152E266, 0x8805, 0x4B1E, { 0x9F, 0xC9, 0x4D, 0xF2, 0x63, 0xE4, 0x4E, 0x8B } };

static const GUID PLB_IID_IMap_HSTRING_IInspectable =
    { 0x1B0D3570, 0x0877, 0x5EC2, { 0x8A, 0x2C, 0x3B, 0x95, 0x39, 0x50, 0x6A, 0xCA } };

static const GUID PLB_IID_IPropertyValue =
    { 0x4BD682DD, 0x7554, 0x40E9, { 0x9A, 0x9B, 0x82, 0x65, 0x4E, 0xDE, 0x7E, 0x62 } };

// Dynamic combase.dll WinRT API bindings
typedef PCWSTR  (WINAPI *PFN_WindowsGetStringRawBuffer)(HSTRING string, UINT32 *length);
typedef HRESULT (WINAPI *PFN_WindowsCreateStringReference)(PCWSTR sourceString, UINT32 length, HSTRING_HEADER *hstringHeader, HSTRING *string);
typedef HRESULT (WINAPI *PFN_WindowsCreateString)(PCWSTR sourceString, UINT32 length, HSTRING *string);
typedef HRESULT (WINAPI *PFN_WindowsDeleteString)(HSTRING string);
typedef HRESULT (WINAPI *PFN_RoActivateInstance)(HSTRING activatableClassId, IPlbInspectable **instance);
typedef HRESULT (WINAPI *PFN_RoInitialize)(int initType);
typedef void    (WINAPI *PFN_RoUninitialize)(void);

typedef struct WinRtApi {
    PFN_WindowsGetStringRawBuffer    GetStringRawBuffer;
    PFN_WindowsCreateStringReference CreateStringReference;
    PFN_WindowsCreateString          CreateString;
    PFN_WindowsDeleteString          DeleteString;
    PFN_RoActivateInstance           RoActivateInstance;
    PFN_RoInitialize                 RoInitialize;
    PFN_RoUninitialize               RoUninitialize;
    bool                             loaded;
} WinRtApi;

static inline bool PlbGuidEquals(REFIID a, REFIID b) {
    return (a && b && memcmp(a, b, sizeof(GUID)) == 0);
}

#endif
