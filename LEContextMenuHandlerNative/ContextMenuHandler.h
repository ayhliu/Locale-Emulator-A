#pragma once

#include <windows.h>
#include <shlobj.h>

#include <string>
#include <vector>

#include "ContextMenuSupport.h"

class ContextMenuHandler final : public IShellExtInit, public IContextMenu
{
public:
    ContextMenuHandler();

    ContextMenuHandler(const ContextMenuHandler&) = delete;
    ContextMenuHandler& operator=(const ContextMenuHandler&) = delete;

    IFACEMETHODIMP QueryInterface(REFIID interfaceId, void** object) override;
    IFACEMETHODIMP_(ULONG) AddRef() override;
    IFACEMETHODIMP_(ULONG) Release() override;

    IFACEMETHODIMP Initialize(PCIDLIST_ABSOLUTE folder, IDataObject* dataObject, HKEY programId) override;
    IFACEMETHODIMP QueryContextMenu(HMENU menu, UINT indexMenu, UINT firstCommandId,
                                    UINT lastCommandId, UINT flags) override;
    IFACEMETHODIMP InvokeCommand(CMINVOKECOMMANDINFO* commandInfo) override;
    IFACEMETHODIMP GetCommandString(UINT_PTR commandOffset, UINT flags, UINT* reserved,
                                    LPSTR name, UINT maxNameLength) override;

private:
    ~ContextMenuHandler();

    class UniqueBitmap;

    enum class CommandType
    {
        None,
        RunDefault,
        ManageApplication,
        ManageAll,
        RunProfile
    };

    struct MenuCommand
    {
        CommandType type;
        std::wstring text;
        std::wstring profileGuid;
        bool showInMainMenu;
        HBITMAP bitmap;
    };

    HRESULT InsertCommand(HMENU menu, UINT position, UINT commandId,
                          const MenuCommand& command, HMENU submenu = nullptr) const;
    HRESULT Invoke(const MenuCommand& command) const;
    void BuildCommands();

    LONG referenceCount_;
    std::wstring selectedFile_;
    std::vector<MenuCommand> commands_;
    UniqueBitmap* purpleBitmap_;
    UniqueBitmap* grayBitmap_;
    UniqueBitmap* blueBitmap_;
    UniqueBitmap* yellowBitmap_;
};

HRESULT CreateContextMenuHandler(REFIID interfaceId, void** object);
