#pragma once

#include <windows.h>
#include <shobjidl.h>

#include <string>
#include <vector>

namespace LocaleEmulator
{
    struct Labels
    {
        std::wstring runDefault;
        std::wstring submenu;
        std::wstring manageApp;
        std::wstring manageAll;
    };

    struct ProfileMenuEntry
    {
        std::wstring name;
        std::wstring guid;
        bool showInMainMenu;
    };

    std::wstring GetModuleDirectory(HINSTANCE module);
    Labels LoadLabels(HINSTANCE module);
    std::vector<ProfileMenuEntry> LoadProfiles(HINSTANCE module);
    bool UseHighDpiBitmaps() noexcept;
    HRESULT GetSupportedSelection(IDataObject* dataObject, std::wstring* selectedFile);
    HRESULT LaunchLeProc(HINSTANCE module, const std::vector<std::wstring>& arguments);
}
