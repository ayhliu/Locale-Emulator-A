#include "ContextMenuHandler.h"

#include <climits>
#include <new>
#include <utility>

#include "Module.h"
#include "resource.h"

namespace
{
    HRESULT LastErrorAsHresult() noexcept
    {
        const DWORD error = GetLastError();
        return error == ERROR_SUCCESS ? E_FAIL : HRESULT_FROM_WIN32(error);
    }

    HBITMAP LoadBitmapResource(UINT resourceId) noexcept
    {
        return static_cast<HBITMAP>(LoadImageW(g_module, MAKEINTRESOURCEW(resourceId),
                                               IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION));
    }

    HRESULT InsertSeparator(HMENU menu, UINT position) noexcept
    {
        MENUITEMINFOW separator = {};
        separator.cbSize = sizeof(separator);
        separator.fMask = MIIM_FTYPE;
        separator.fType = MFT_SEPARATOR;

        SetLastError(ERROR_SUCCESS);
        return InsertMenuItemW(menu, position, TRUE, &separator) ? S_OK : LastErrorAsHresult();
    }

    class UniqueMenu final
    {
    public:
        explicit UniqueMenu(HMENU menu = nullptr) noexcept : menu_(menu) {}
        ~UniqueMenu()
        {
            if (menu_ != nullptr)
                DestroyMenu(menu_);
        }

        UniqueMenu(const UniqueMenu&) = delete;
        UniqueMenu& operator=(const UniqueMenu&) = delete;

        HMENU get() const noexcept { return menu_; }
        HMENU release() noexcept
        {
            const HMENU menu = menu_;
            menu_ = nullptr;
            return menu;
        }

    private:
        HMENU menu_;
    };
}

class ContextMenuHandler::UniqueBitmap final
{
public:
    explicit UniqueBitmap(HBITMAP bitmap = nullptr) noexcept : bitmap_(bitmap) {}
    ~UniqueBitmap()
    {
        if (bitmap_ != nullptr)
            DeleteObject(bitmap_);
    }

    UniqueBitmap(const UniqueBitmap&) = delete;
    UniqueBitmap& operator=(const UniqueBitmap&) = delete;

    HBITMAP get() const noexcept { return bitmap_; }

private:
    HBITMAP bitmap_;
};

ContextMenuHandler::ContextMenuHandler()
    : referenceCount_(1),
      purpleBitmap_(nullptr),
      grayBitmap_(nullptr),
      blueBitmap_(nullptr),
      yellowBitmap_(nullptr)
{
    AddModuleReference();

    try
    {
        const bool highDpi = LocaleEmulator::UseHighDpiBitmaps();
        purpleBitmap_ = new UniqueBitmap(LoadBitmapResource(highDpi ? IDB_PURPLE_200 : IDB_PURPLE));
        grayBitmap_ = new UniqueBitmap(LoadBitmapResource(highDpi ? IDB_GRAY_200 : IDB_GRAY));
        blueBitmap_ = new UniqueBitmap(LoadBitmapResource(highDpi ? IDB_BLUE_200 : IDB_BLUE));
        yellowBitmap_ = new UniqueBitmap(LoadBitmapResource(highDpi ? IDB_YELLOW_200 : IDB_YELLOW));
        BuildCommands();
    }
    catch (...)
    {
        delete yellowBitmap_;
        delete blueBitmap_;
        delete grayBitmap_;
        delete purpleBitmap_;
        ReleaseModuleReference();
        throw;
    }
}

ContextMenuHandler::~ContextMenuHandler()
{
    commands_.clear();
    delete yellowBitmap_;
    delete blueBitmap_;
    delete grayBitmap_;
    delete purpleBitmap_;
    ReleaseModuleReference();
}

void ContextMenuHandler::BuildCommands()
{
    const LocaleEmulator::Labels labels = LocaleEmulator::LoadLabels(g_module);
    const std::vector<LocaleEmulator::ProfileMenuEntry> profiles =
        LocaleEmulator::LoadProfiles(g_module);

    commands_.clear();
    commands_.reserve(4 + profiles.size());
    commands_.push_back({CommandType::None, labels.submenu, std::wstring(), false,
                         yellowBitmap_->get()});
    commands_.push_back({CommandType::RunDefault, labels.runDefault, std::wstring(), false,
                         yellowBitmap_->get()});
    commands_.push_back({CommandType::ManageApplication, labels.manageApp, std::wstring(), false,
                         grayBitmap_->get()});
    commands_.push_back({CommandType::ManageAll, labels.manageAll, std::wstring(), false,
                         blueBitmap_->get()});

    for (const LocaleEmulator::ProfileMenuEntry& profile : profiles)
    {
        commands_.push_back({CommandType::RunProfile, profile.name, profile.guid,
                             profile.showInMainMenu, purpleBitmap_->get()});
    }
}

HRESULT ContextMenuHandler::QueryInterface(REFIID interfaceId, void** object)
{
    if (object == nullptr)
        return E_POINTER;

    *object = nullptr;
    if (IsEqualIID(interfaceId, IID_IUnknown) || IsEqualIID(interfaceId, IID_IShellExtInit))
        *object = static_cast<IShellExtInit*>(this);
    else if (IsEqualIID(interfaceId, IID_IContextMenu))
        *object = static_cast<IContextMenu*>(this);
    else
        return E_NOINTERFACE;

    AddRef();
    return S_OK;
}

ULONG ContextMenuHandler::AddRef()
{
    return static_cast<ULONG>(InterlockedIncrement(&referenceCount_));
}

ULONG ContextMenuHandler::Release()
{
    const LONG remaining = InterlockedDecrement(&referenceCount_);
    if (remaining == 0)
        delete this;
    return static_cast<ULONG>(remaining);
}

HRESULT ContextMenuHandler::Initialize(PCIDLIST_ABSOLUTE folder, IDataObject* dataObject,
                                       HKEY programId)
{
    UNREFERENCED_PARAMETER(folder);
    UNREFERENCED_PARAMETER(programId);
    selectedFile_.clear();

    try
    {
        std::wstring selectedFile;
        const HRESULT result = LocaleEmulator::GetSupportedSelection(dataObject, &selectedFile);
        if (SUCCEEDED(result))
            selectedFile_ = std::move(selectedFile);
        return result;
    }
    catch (const std::bad_alloc&)
    {
        return E_OUTOFMEMORY;
    }
    catch (...)
    {
        return E_FAIL;
    }
}

HRESULT ContextMenuHandler::InsertCommand(HMENU menu, UINT position, UINT commandId,
                                          const MenuCommand& command, HMENU submenu) const
{
    MENUITEMINFOW item = {};
    item.cbSize = sizeof(item);
    item.fMask = MIIM_FTYPE | MIIM_ID | MIIM_STATE | MIIM_STRING;
    item.fType = MFT_STRING;
    item.fState = MFS_ENABLED;
    item.wID = commandId;
    item.dwTypeData = const_cast<wchar_t*>(command.text.c_str());

    if (command.bitmap != nullptr)
    {
        item.fMask |= MIIM_BITMAP;
        item.hbmpItem = command.bitmap;
    }
    if (submenu != nullptr)
    {
        item.fMask |= MIIM_SUBMENU;
        item.hSubMenu = submenu;
    }

    SetLastError(ERROR_SUCCESS);
    return InsertMenuItemW(menu, position, TRUE, &item) ? S_OK : LastErrorAsHresult();
}

HRESULT ContextMenuHandler::QueryContextMenu(HMENU menu, UINT indexMenu, UINT firstCommandId,
                                             UINT lastCommandId, UINT flags)
{
    if ((flags & CMF_DEFAULTONLY) != 0)
        return MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_NULL, 0);
    if (menu == nullptr || selectedFile_.empty() || commands_.empty())
        return E_FAIL;
    if (lastCommandId < firstCommandId ||
        commands_.size() > static_cast<size_t>(USHRT_MAX) ||
        commands_.size() > static_cast<size_t>(lastCommandId - firstCommandId) + 1)
    {
        return E_FAIL;
    }

    try
    {
        UniqueMenu submenu(CreatePopupMenu());
        if (submenu.get() == nullptr)
            return E_OUTOFMEMORY;

        UINT submenuPosition = 0;
        for (size_t index = 4; index < commands_.size(); ++index)
        {
            if (!commands_[index].showInMainMenu)
            {
                const HRESULT result = InsertCommand(
                    submenu.get(), submenuPosition++, firstCommandId + static_cast<UINT>(index),
                    commands_[index]);
                if (FAILED(result))
                    return result;
            }
        }

        HRESULT result = InsertSeparator(submenu.get(), submenuPosition++);
        if (FAILED(result))
            return result;
        result = InsertCommand(submenu.get(), submenuPosition++, firstCommandId + 1, commands_[1]);
        if (FAILED(result))
            return result;
        result = InsertSeparator(submenu.get(), submenuPosition++);
        if (FAILED(result))
            return result;
        result = InsertCommand(submenu.get(), submenuPosition++, firstCommandId + 2, commands_[2]);
        if (FAILED(result))
            return result;
        result = InsertCommand(submenu.get(), submenuPosition, firstCommandId + 3, commands_[3]);
        if (FAILED(result))
            return result;

        UINT mainPosition = indexMenu;
        result = InsertSeparator(menu, mainPosition++);
        if (FAILED(result))
            return result;

        for (size_t index = 4; index < commands_.size(); ++index)
        {
            if (commands_[index].showInMainMenu)
            {
                result = InsertCommand(menu, mainPosition++,
                                       firstCommandId + static_cast<UINT>(index), commands_[index]);
                if (FAILED(result))
                    return result;
            }
        }

        result = InsertCommand(menu, mainPosition, firstCommandId, commands_[0], submenu.get());
        if (FAILED(result))
            return result;

        submenu.release();
        return MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_NULL,
                            static_cast<USHORT>(commands_.size()));
    }
    catch (const std::bad_alloc&)
    {
        return E_OUTOFMEMORY;
    }
    catch (...)
    {
        return E_FAIL;
    }
}

HRESULT ContextMenuHandler::Invoke(const MenuCommand& command) const
{
    switch (command.type)
    {
        case CommandType::RunDefault:
            return LocaleEmulator::LaunchLeProc(g_module, {L"-run", selectedFile_});
        case CommandType::ManageApplication:
            return LocaleEmulator::LaunchLeProc(g_module, {L"-manage", selectedFile_});
        case CommandType::ManageAll:
            return LocaleEmulator::LaunchLeProc(g_module, {L"-global"});
        case CommandType::RunProfile:
            return LocaleEmulator::LaunchLeProc(
                g_module, {L"-runas", command.profileGuid, selectedFile_});
        case CommandType::None:
        default:
            return E_INVALIDARG;
    }
}

HRESULT ContextMenuHandler::InvokeCommand(CMINVOKECOMMANDINFO* commandInfo)
{
    if (commandInfo == nullptr || !IS_INTRESOURCE(commandInfo->lpVerb))
        return E_INVALIDARG;

    const UINT commandOffset = LOWORD(reinterpret_cast<ULONG_PTR>(commandInfo->lpVerb));
    if (static_cast<size_t>(commandOffset) >= commands_.size())
        return E_INVALIDARG;

    try
    {
        return Invoke(commands_[commandOffset]);
    }
    catch (const std::bad_alloc&)
    {
        return E_OUTOFMEMORY;
    }
    catch (...)
    {
        return E_FAIL;
    }
}

HRESULT ContextMenuHandler::GetCommandString(UINT_PTR commandOffset, UINT flags, UINT* reserved,
                                             LPSTR name, UINT maxNameLength)
{
    UNREFERENCED_PARAMETER(reserved);

    if (flags == GCS_VALIDATEA || flags == GCS_VALIDATEW)
        return commandOffset < commands_.size() ? S_OK : E_INVALIDARG;

    if (name != nullptr && maxNameLength > 0)
        name[0] = '\0';
    return E_NOTIMPL;
}

HRESULT CreateContextMenuHandler(REFIID interfaceId, void** object)
{
    if (object == nullptr)
        return E_POINTER;
    *object = nullptr;

    try
    {
        ContextMenuHandler* handler = new ContextMenuHandler();
        const HRESULT result = handler->QueryInterface(interfaceId, object);
        handler->Release();
        return result;
    }
    catch (const std::bad_alloc&)
    {
        return E_OUTOFMEMORY;
    }
    catch (...)
    {
        return E_FAIL;
    }
}
