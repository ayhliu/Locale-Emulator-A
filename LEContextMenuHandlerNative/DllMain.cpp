#include "Module.h"

#include <shlobj.h>

#include <new>

#include "ContextMenuHandler.h"

HINSTANCE g_module = nullptr;

namespace
{
    volatile LONG g_moduleReferences = 0;
    volatile LONG g_serverLocks = 0;

    const CLSID CLSID_LocaleEmulatorContextMenu =
        {0xC52B9871, 0xE5E9, 0x41FD, {0xB8, 0x4D, 0xC5, 0xAC, 0xAD, 0xBE, 0xC7, 0xAE}};

    class ClassFactory final : public IClassFactory
    {
    public:
        ClassFactory() noexcept : referenceCount_(1)
        {
            AddModuleReference();
        }

        ClassFactory(const ClassFactory&) = delete;
        ClassFactory& operator=(const ClassFactory&) = delete;

        IFACEMETHODIMP QueryInterface(REFIID interfaceId, void** object) override
        {
            if (object == nullptr)
                return E_POINTER;

            *object = nullptr;
            if (IsEqualIID(interfaceId, IID_IUnknown) || IsEqualIID(interfaceId, IID_IClassFactory))
                *object = static_cast<IClassFactory*>(this);
            else
                return E_NOINTERFACE;

            AddRef();
            return S_OK;
        }

        IFACEMETHODIMP_(ULONG) AddRef() override
        {
            return static_cast<ULONG>(InterlockedIncrement(&referenceCount_));
        }

        IFACEMETHODIMP_(ULONG) Release() override
        {
            const LONG remaining = InterlockedDecrement(&referenceCount_);
            if (remaining == 0)
                delete this;
            return static_cast<ULONG>(remaining);
        }

        IFACEMETHODIMP CreateInstance(IUnknown* outer, REFIID interfaceId, void** object) override
        {
            if (object == nullptr)
                return E_POINTER;
            *object = nullptr;

            if (outer != nullptr)
                return CLASS_E_NOAGGREGATION;
            return CreateContextMenuHandler(interfaceId, object);
        }

        IFACEMETHODIMP LockServer(BOOL lock) override
        {
            if (lock)
                AddServerLock();
            else
                ReleaseServerLock();
            return S_OK;
        }

    private:
        ~ClassFactory()
        {
            ReleaseModuleReference();
        }

        LONG referenceCount_;
    };
}

void AddModuleReference() noexcept
{
    InterlockedIncrement(&g_moduleReferences);
}

void ReleaseModuleReference() noexcept
{
    InterlockedDecrement(&g_moduleReferences);
}

long ModuleReferenceCount() noexcept
{
    return InterlockedCompareExchange(&g_moduleReferences, 0, 0);
}

long ServerLockCount() noexcept
{
    return InterlockedCompareExchange(&g_serverLocks, 0, 0);
}

void AddServerLock() noexcept
{
    InterlockedIncrement(&g_serverLocks);
}

void ReleaseServerLock() noexcept
{
    InterlockedDecrement(&g_serverLocks);
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, void* reserved)
{
    UNREFERENCED_PARAMETER(reserved);

    if (reason == DLL_PROCESS_ATTACH)
    {
        g_module = instance;
    }
    return TRUE;
}

STDAPI DllCanUnloadNow()
{
    return ModuleReferenceCount() == 0 && ServerLockCount() == 0 ? S_OK : S_FALSE;
}

STDAPI DllGetClassObject(REFCLSID classId, REFIID interfaceId, void** object)
{
    if (object == nullptr)
        return E_POINTER;
    *object = nullptr;

    if (!IsEqualCLSID(classId, CLSID_LocaleEmulatorContextMenu))
        return CLASS_E_CLASSNOTAVAILABLE;

    ClassFactory* factory = new (std::nothrow) ClassFactory();
    if (factory == nullptr)
        return E_OUTOFMEMORY;

    const HRESULT result = factory->QueryInterface(interfaceId, object);
    factory->Release();
    return result;
}
