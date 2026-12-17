#include "ContextMenuSupport.h"

#include <shellapi.h>
#include <shlwapi.h>
#include <xmllite.h>
#include <wrl/client.h>

#include <algorithm>
#include <cwctype>
#include <string>
#include <utility>
#include <vector>

#include "resource.h"

using Microsoft::WRL::ComPtr;

namespace
{
    HRESULT LastErrorAsHresult() noexcept
    {
        const DWORD error = GetLastError();
        return error == ERROR_SUCCESS ? E_FAIL : HRESULT_FROM_WIN32(error);
    }

    bool FileExists(const std::wstring& path) noexcept
    {
        const DWORD attributes = GetFileAttributesW(path.c_str());
        return attributes != INVALID_FILE_ATTRIBUTES &&
               (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
    }

    std::wstring CombinePath(const std::wstring& directory, const std::wstring& name)
    {
        if (directory.empty())
            return name;

        if (directory.back() == L'\\' || directory.back() == L'/')
            return directory + name;

        return directory + L"\\" + name;
    }

    std::wstring LoadStringResource(HINSTANCE module, UINT id)
    {
        wchar_t buffer[256] = {};
        const int length = LoadStringW(module, id, buffer,
                                       static_cast<int>(ARRAYSIZE(buffer)));
        return length > 0 ? std::wstring(buffer, static_cast<size_t>(length)) : std::wstring();
    }

    HRESULT OpenXmlReader(const std::wstring& path, ComPtr<IStream>* stream,
                          ComPtr<IXmlReader>* reader)
    {
        if (stream == nullptr || reader == nullptr)
            return E_POINTER;

        HRESULT result = SHCreateStreamOnFileEx(
            path.c_str(), STGM_READ | STGM_SHARE_DENY_WRITE, FILE_ATTRIBUTE_NORMAL,
            FALSE, nullptr, stream->GetAddressOf());
        if (FAILED(result))
            return result;

        result = CreateXmlReader(__uuidof(IXmlReader),
                                 reinterpret_cast<void**>(reader->GetAddressOf()), nullptr);
        if (FAILED(result))
            return result;

        result = (*reader)->SetProperty(XmlReaderProperty_DtdProcessing, DtdProcessing_Prohibit);
        if (FAILED(result))
            return result;

        return (*reader)->SetInput(stream->Get());
    }

    bool GetLocalName(IXmlReader* reader, std::wstring* name)
    {
        const wchar_t* value = nullptr;
        UINT length = 0;
        if (reader == nullptr || name == nullptr || FAILED(reader->GetLocalName(&value, &length)))
            return false;

        name->assign(value, static_cast<size_t>(length));
        return true;
    }

    bool GetNodeValue(IXmlReader* reader, std::wstring* value)
    {
        const wchar_t* text = nullptr;
        UINT length = 0;
        if (reader == nullptr || value == nullptr || FAILED(reader->GetValue(&text, &length)))
            return false;

        value->assign(text, static_cast<size_t>(length));
        return true;
    }

    bool GetAttribute(IXmlReader* reader, const wchar_t* name, std::wstring* value)
    {
        if (reader == nullptr || name == nullptr || value == nullptr)
            return false;

        const HRESULT moveResult = reader->MoveToAttributeByName(name, nullptr);
        if (moveResult != S_OK)
        {
            reader->MoveToElement();
            return false;
        }

        const bool found = GetNodeValue(reader, value);
        reader->MoveToElement();
        return found;
    }

    std::wstring Trim(std::wstring value)
    {
        const auto isSpace = [](wchar_t character) { return std::iswspace(character) != 0; };
        value.erase(value.begin(), std::find_if(value.begin(), value.end(),
                                                [&](wchar_t character) { return !isSpace(character); }));
        value.erase(std::find_if(value.rbegin(), value.rend(),
                                 [&](wchar_t character) { return !isSpace(character); }).base(),
                    value.end());
        return value;
    }

    bool ParseBoolean(const std::wstring& value, bool* parsed)
    {
        if (parsed == nullptr)
            return false;

        const std::wstring trimmed = Trim(value);
        if (_wcsicmp(trimmed.c_str(), L"true") == 0)
        {
            *parsed = true;
            return true;
        }
        if (_wcsicmp(trimmed.c_str(), L"false") == 0)
        {
            *parsed = false;
            return true;
        }
        return false;
    }

    bool ReadProfilesXml(const std::wstring& path,
                         std::vector<LocaleEmulator::ProfileMenuEntry>* profiles)
    {
        if (profiles == nullptr)
            return false;

        ComPtr<IStream> stream;
        ComPtr<IXmlReader> reader;
        if (FAILED(OpenXmlReader(path, &stream, &reader)))
            return false;

        std::vector<LocaleEmulator::ProfileMenuEntry> parsedProfiles;
        bool insideProfiles = false;
        UINT profilesDepth = 0;
        XmlNodeType nodeType = XmlNodeType_None;
        HRESULT readResult = S_OK;

        while ((readResult = reader->Read(&nodeType)) == S_OK)
        {
            UINT depth = 0;
            if (FAILED(reader->GetDepth(&depth)))
                return false;

            if (nodeType == XmlNodeType_Element)
            {
                std::wstring elementName;
                if (!GetLocalName(reader.Get(), &elementName))
                    return false;

                if (elementName == L"Profiles")
                {
                    insideProfiles = true;
                    profilesDepth = depth;
                    continue;
                }

                if (insideProfiles && depth == profilesDepth + 1 && elementName == L"Profile")
                {
                    LocaleEmulator::ProfileMenuEntry profile;
                    std::wstring mainMenu;
                    if (!GetAttribute(reader.Get(), L"Name", &profile.name) ||
                        !GetAttribute(reader.Get(), L"Guid", &profile.guid) ||
                        !GetAttribute(reader.Get(), L"MainMenu", &mainMenu) ||
                        !ParseBoolean(mainMenu, &profile.showInMainMenu))
                    {
                        return false;
                    }
                    parsedProfiles.push_back(std::move(profile));
                }
            }
            else if (nodeType == XmlNodeType_EndElement && insideProfiles && depth == profilesDepth + 1)
            {
                std::wstring elementName;
                if (!GetLocalName(reader.Get(), &elementName))
                    return false;
                if (elementName == L"Profiles")
                    insideProfiles = false;
            }
        }

        if (readResult != S_FALSE)
            return false;

        *profiles = std::move(parsedProfiles);
        return true;
    }

    void AssignLabel(const std::wstring& key, const std::wstring& value,
                     LocaleEmulator::Labels* labels)
    {
        if (labels == nullptr || value.empty())
            return;

        if (key == L"RunDefault")
            labels->runDefault = value;
        else if (key == L"Submenu")
            labels->submenu = value;
        else if (key == L"ManageApp")
            labels->manageApp = value;
        else if (key == L"ManageAll")
            labels->manageAll = value;
    }

    bool IsLabelKey(const std::wstring& key)
    {
        return key == L"RunDefault" || key == L"Submenu" ||
               key == L"ManageApp" || key == L"ManageAll";
    }

    bool ReadLabelsXml(const std::wstring& path, LocaleEmulator::Labels* labels)
    {
        if (labels == nullptr)
            return false;

        ComPtr<IStream> stream;
        ComPtr<IXmlReader> reader;
        if (FAILED(OpenXmlReader(path, &stream, &reader)))
            return false;

        LocaleEmulator::Labels parsed = {L"RunDefault", L"Submenu", L"ManageApp", L"ManageAll"};
        bool insideStrings = false;
        UINT stringsDepth = 0;
        std::wstring activeKey;
        std::wstring activeValue;
        UINT activeDepth = 0;
        XmlNodeType nodeType = XmlNodeType_None;
        HRESULT readResult = S_OK;

        while ((readResult = reader->Read(&nodeType)) == S_OK)
        {
            UINT depth = 0;
            if (FAILED(reader->GetDepth(&depth)))
                return false;

            if (nodeType == XmlNodeType_Element)
            {
                std::wstring elementName;
                if (!GetLocalName(reader.Get(), &elementName))
                    return false;

                if (elementName == L"Strings")
                {
                    insideStrings = true;
                    stringsDepth = depth;
                    continue;
                }

                if (insideStrings && depth == stringsDepth + 1 && IsLabelKey(elementName))
                {
                    activeKey = elementName;
                    activeValue.clear();
                    activeDepth = depth;

                    if (reader->IsEmptyElement())
                    {
                        activeKey.clear();
                        activeValue.clear();
                    }
                }
            }
            else if (!activeKey.empty() &&
                     (nodeType == XmlNodeType_Text || nodeType == XmlNodeType_CDATA ||
                      nodeType == XmlNodeType_Whitespace))
            {
                std::wstring value;
                if (!GetNodeValue(reader.Get(), &value))
                    return false;
                activeValue += value;
            }
            else if (nodeType == XmlNodeType_EndElement)
            {
                std::wstring elementName;
                if (!GetLocalName(reader.Get(), &elementName))
                    return false;

                if (!activeKey.empty() && depth == activeDepth + 1 && elementName == activeKey)
                {
                    AssignLabel(activeKey, activeValue, &parsed);
                    activeKey.clear();
                    activeValue.clear();
                }
                else if (insideStrings && depth == stringsDepth + 1 && elementName == L"Strings")
                {
                    insideStrings = false;
                }
            }
        }

        if (readResult != S_FALSE)
            return false;

        *labels = std::move(parsed);
        return true;
    }

    std::wstring GuidWithoutBraces()
    {
        GUID guid = {};
        if (FAILED(CoCreateGuid(&guid)))
            return std::wstring();

        wchar_t buffer[40] = {};
        if (StringFromGUID2(guid, buffer, static_cast<int>(ARRAYSIZE(buffer))) == 0)
            return std::wstring();

        std::wstring value(buffer);
        if (value.size() >= 2 && value.front() == L'{' && value.back() == L'}')
            value = value.substr(1, value.size() - 2);
        return value;
    }

    std::string WideToUtf8(const std::wstring& value)
    {
        if (value.empty())
            return std::string();

        const int required = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.c_str(),
                                                  static_cast<int>(value.size()), nullptr, 0,
                                                  nullptr, nullptr);
        if (required <= 0)
            return std::string();

        std::string result(static_cast<size_t>(required), '\0');
        if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.c_str(),
                                static_cast<int>(value.size()), &result[0], required,
                                nullptr, nullptr) != required)
        {
            return std::string();
        }
        return result;
    }

    bool EnsureDefaultConfig(const std::wstring& path)
    {
        if (FileExists(path))
            return true;

        const std::wstring firstGuid = GuidWithoutBraces();
        const std::wstring secondGuid = GuidWithoutBraces();
        if (firstGuid.empty() || secondGuid.empty())
            return false;

        const std::wstring xml =
            L"<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n"
            L"<LEConfig><Profiles>"
            L"<Profile Name=\"Run in Japanese\" Guid=\"" + firstGuid + L"\" MainMenu=\"false\">"
            L"<Parameter></Parameter><Location>ja-JP</Location>"
            L"<Timezone>Tokyo Standard Time</Timezone><RunAsAdmin>false</RunAsAdmin>"
            L"<RedirectRegistry>true</RedirectRegistry><IsAdvancedRedirection>false</IsAdvancedRedirection>"
            L"<RunWithSuspend>false</RunWithSuspend></Profile>"
            L"<Profile Name=\"Run in Japanese (Admin)\" Guid=\"" + secondGuid + L"\" MainMenu=\"false\">"
            L"<Parameter></Parameter><Location>ja-JP</Location>"
            L"<Timezone>Tokyo Standard Time</Timezone><RunAsAdmin>true</RunAsAdmin>"
            L"<RedirectRegistry>true</RedirectRegistry><IsAdvancedRedirection>false</IsAdvancedRedirection>"
            L"<RunWithSuspend>false</RunWithSuspend></Profile>"
            L"</Profiles></LEConfig>\r\n";

        const std::string utf8 = WideToUtf8(xml);
        if (utf8.empty())
            return false;

        HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return GetLastError() == ERROR_FILE_EXISTS;

        DWORD written = 0;
        const BOOL succeeded = WriteFile(file, utf8.data(), static_cast<DWORD>(utf8.size()),
                                         &written, nullptr);
        const DWORD writeError = succeeded ? ERROR_SUCCESS : GetLastError();
        CloseHandle(file);

        if (!succeeded || written != static_cast<DWORD>(utf8.size()))
        {
            DeleteFileW(path.c_str());
            SetLastError(writeError);
            return false;
        }
        return true;
    }

    std::wstring GetUiLocaleName()
    {
        wchar_t localeName[LOCALE_NAME_MAX_LENGTH] = {};
        const LCID locale = MAKELCID(GetThreadUILanguage(), SORT_DEFAULT);
        if (LCIDToLocaleName(locale, localeName,
                             static_cast<int>(ARRAYSIZE(localeName)), 0) == 0)
            return std::wstring();
        return localeName;
    }

    std::wstring GetLanguageFile(const std::wstring& directory)
    {
        const std::wstring localeName = GetUiLocaleName();
        if (localeName.empty())
            return std::wstring();

        const std::wstring languageDirectory = CombinePath(directory, L"Lang");
        const std::wstring exact = CombinePath(languageDirectory, localeName + L".xml");
        if (FileExists(exact))
            return exact;

        wchar_t language[LOCALE_NAME_MAX_LENGTH] = {};
        if (GetLocaleInfoEx(localeName.c_str(), LOCALE_SISO639LANGNAME,
                            language, static_cast<int>(ARRAYSIZE(language))) == 0)
        {
            return std::wstring();
        }
        return CombinePath(languageDirectory, std::wstring(language) + L".xml");
    }

    std::wstring ResolveAssociatedExecutable(const std::wstring& extension)
    {
        DWORD characterCount = 32768;
        std::wstring executable(characterCount, L'\0');
        const HRESULT result = AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_EXECUTABLE,
                                                  extension.c_str(), L"open",
                                                  &executable[0], &characterCount);
        if (FAILED(result))
            return std::wstring();

        executable.resize(wcslen(executable.c_str()));
        return executable;
    }

    std::wstring RedirectSystem32ToSysWow64(std::wstring path)
    {
        wchar_t windowsDirectory[MAX_PATH] = {};
        const UINT capacity = static_cast<UINT>(ARRAYSIZE(windowsDirectory));
        const UINT length = GetWindowsDirectoryW(windowsDirectory, capacity);
        if (length == 0 || length >= capacity)
            return path;

        const std::wstring system32 = std::wstring(windowsDirectory) + L"\\System32\\";
        if (path.size() >= system32.size() &&
            _wcsnicmp(path.c_str(), system32.c_str(), system32.size()) == 0)
        {
            path = std::wstring(windowsDirectory) + L"\\SysWOW64\\" + path.substr(system32.size());
        }
        return path;
    }

    bool Is32BitExecutable(const std::wstring& path) noexcept
    {
        DWORD binaryType = 0;
        return GetBinaryTypeW(path.c_str(), &binaryType) != FALSE && binaryType == SCS_32BIT_BINARY;
    }

    std::wstring QuoteArgument(const std::wstring& argument)
    {
        std::wstring quoted;
        quoted.push_back(L'"');
        size_t backslashes = 0;

        for (const wchar_t character : argument)
        {
            if (character == L'\\')
            {
                ++backslashes;
                continue;
            }

            if (character == L'"')
            {
                quoted.append(backslashes * 2 + 1, L'\\');
                quoted.push_back(L'"');
                backslashes = 0;
                continue;
            }

            quoted.append(backslashes, L'\\');
            backslashes = 0;
            quoted.push_back(character);
        }

        quoted.append(backslashes * 2, L'\\');
        quoted.push_back(L'"');
        return quoted;
    }
}

namespace LocaleEmulator
{
    std::wstring GetModuleDirectory(HINSTANCE module)
    {
        std::vector<wchar_t> buffer(MAX_PATH);
        for (;;)
        {
            SetLastError(ERROR_SUCCESS);
            const DWORD length = GetModuleFileNameW(module, buffer.data(),
                                                     static_cast<DWORD>(buffer.size()));
            if (length == 0)
                return std::wstring();

            if (static_cast<size_t>(length) < buffer.size() - 1)
            {
                std::wstring path(buffer.data(), static_cast<size_t>(length));
                const size_t separator = path.find_last_of(L"\\/");
                return separator == std::wstring::npos ? std::wstring() : path.substr(0, separator);
            }

            if (buffer.size() >= 32768)
                return std::wstring();
            buffer.resize(std::min<size_t>(buffer.size() * 2, 32768));
        }
    }

    Labels LoadLabels(HINSTANCE module)
    {
        Labels labels = {
            LoadStringResource(module, IDS_RUN_DEFAULT),
            LoadStringResource(module, IDS_SUBMENU),
            LoadStringResource(module, IDS_MANAGE_APP),
            LoadStringResource(module, IDS_MANAGE_ALL)};

        const std::wstring languageFile = GetLanguageFile(GetModuleDirectory(module));
        Labels localized;
        if (!languageFile.empty() && ReadLabelsXml(languageFile, &localized))
            labels = std::move(localized);
        return labels;
    }

    std::vector<ProfileMenuEntry> LoadProfiles(HINSTANCE module)
    {
        const std::wstring configPath = CombinePath(GetModuleDirectory(module), L"LEConfig.xml");
        std::vector<ProfileMenuEntry> profiles;
        if (EnsureDefaultConfig(configPath))
            ReadProfilesXml(configPath, &profiles);
        return profiles;
    }

    bool UseHighDpiBitmaps() noexcept
    {
        HDC desktop = GetDC(nullptr);
        if (desktop == nullptr)
            return false;

        const int logicalHeight = GetDeviceCaps(desktop, VERTRES);
        const int logicalDpi = GetDeviceCaps(desktop, LOGPIXELSY);
        const int physicalHeight = GetDeviceCaps(desktop, DESKTOPVERTRES);
        ReleaseDC(nullptr, desktop);

        return (logicalHeight > 0 && physicalHeight / logicalHeight == 2) ||
               (logicalDpi > 0 && logicalDpi / 96 == 2);
    }

    HRESULT GetSupportedSelection(IDataObject* dataObject, std::wstring* selectedFile)
    {
        if (dataObject == nullptr || selectedFile == nullptr)
            return E_INVALIDARG;

        FORMATETC format = {static_cast<CLIPFORMAT>(CF_HDROP), nullptr,
                            DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        STGMEDIUM medium = {};
        HRESULT result = dataObject->GetData(&format, &medium);
        if (FAILED(result))
            return result;

        struct MediumGuard
        {
            STGMEDIUM* value;
            ~MediumGuard() { ReleaseStgMedium(value); }
        } guard = {&medium};

        const HDROP drop = static_cast<HDROP>(medium.hGlobal);
        if (drop == nullptr || DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0) != 1)
            return E_FAIL;

        const UINT required = DragQueryFileW(drop, 0, nullptr, 0);
        if (required == 0)
            return E_FAIL;

        std::wstring path(static_cast<size_t>(required) + 1, L'\0');
        const UINT copied = DragQueryFileW(drop, 0, &path[0], required + 1);
        if (copied == 0)
            return E_FAIL;
        path.resize(copied);

        const wchar_t* extensionPointer = PathFindExtensionW(path.c_str());
        const std::wstring extension = extensionPointer == nullptr ? std::wstring() : extensionPointer;
        std::wstring executable;
        if (_wcsicmp(extension.c_str(), L".exe") == 0)
        {
            executable = path;
        }
        else
        {
            if (extension.empty())
                return E_FAIL;
            executable = RedirectSystem32ToSysWow64(ResolveAssociatedExecutable(extension));
        }

        if (executable.empty() || !Is32BitExecutable(executable))
            return E_FAIL;

        *selectedFile = std::move(path);
        return S_OK;
    }

    HRESULT LaunchLeProc(HINSTANCE module, const std::vector<std::wstring>& arguments)
    {
        const std::wstring directory = GetModuleDirectory(module);
        if (directory.empty())
            return E_FAIL;

        const std::wstring executable = CombinePath(directory, L"LEProc.exe");
        std::wstring parameters;
        for (const std::wstring& argument : arguments)
        {
            if (!parameters.empty())
                parameters.push_back(L' ');
            parameters += QuoteArgument(argument);
        }

        SHELLEXECUTEINFOW executeInfo = {};
        executeInfo.cbSize = sizeof(executeInfo);
        executeInfo.fMask = SEE_MASK_FLAG_NO_UI;
        executeInfo.lpVerb = L"open";
        executeInfo.lpFile = executable.c_str();
        executeInfo.lpParameters = parameters.empty() ? nullptr : parameters.c_str();
        executeInfo.lpDirectory = directory.c_str();
        executeInfo.nShow = SW_SHOWNORMAL;

        return ShellExecuteExW(&executeInfo) ? S_OK : LastErrorAsHresult();
    }
}
