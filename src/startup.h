#pragma once
#include <windows.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <string>

namespace mirra {
// A single, user-visible shortcut in the current user's Startup folder.
// The executable has no personal paths and never enables itself on first run.
struct Startup {
    enum State { Off, On, Conflict, Unavailable };
    std::wstring file, exe;
    static constexpr wchar_t argument[] = L"--tray";

    void locate() {
        wchar_t path[32768]{};
        DWORD length=GetModuleFileNameW(nullptr,path,32768);
        if (!length || length>=32768) return;
        exe.assign(path,length);
        PWSTR folder=nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Startup,KF_FLAG_DEFAULT,nullptr,&folder)))
            file=std::wstring(folder)+L"\\Mirra.lnk";
        CoTaskMemFree(folder);
    }

    struct Link {
        Microsoft::WRL::ComPtr<IShellLinkW> shortcut;
        Microsoft::WRL::ComPtr<IPersistFile> disk;
        bool create() {
            return SUCCEEDED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,
                                              IID_PPV_ARGS(shortcut.GetAddressOf()))) &&
                   SUCCEEDED(shortcut.As(&disk));
        }
    };

    State read() const {
        if (file.empty() || exe.empty()) return Unavailable;
        DWORD attrs=GetFileAttributesW(file.c_str());
        if (attrs==INVALID_FILE_ATTRIBUTES)
            return GetLastError()==ERROR_FILE_NOT_FOUND ? Off : Unavailable;
        if (attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) return Conflict;
        Link link;
        if (!link.create()) return Unavailable;
        wchar_t path[32768]{},args[128]{};
        if (FAILED(link.disk->Load(file.c_str(),STGM_READ)) ||
            FAILED(link.shortcut->GetPath(path,32768,nullptr,SLGP_RAWPATH)) ||
            FAILED(link.shortcut->GetArguments(args,128))) return Conflict;
        if (_wcsicmp(path,exe.c_str())!=0 || wcscmp(args,argument)!=0) return Conflict;
        return On;
    }

    bool set(bool enabled) const {
        State existing=read();
        if (existing==Conflict || existing==Unavailable) return false;
        if ((existing==On)==enabled) return true;
        if (!enabled) return DeleteFileW(file.c_str()) && read()==Off;
        Link link;
        std::wstring directory=exe.substr(0,exe.find_last_of(L"\\/"));
        return link.create() &&
            SUCCEEDED(link.shortcut->SetPath(exe.c_str())) &&
            SUCCEEDED(link.shortcut->SetArguments(argument)) &&
            SUCCEEDED(link.shortcut->SetWorkingDirectory(directory.c_str())) &&
            SUCCEEDED(link.shortcut->SetDescription(L"Запуск Mirra в трее при входе в Windows")) &&
            SUCCEEDED(link.shortcut->SetShowCmd(SW_SHOWNORMAL)) &&
            SUCCEEDED(link.disk->Save(file.c_str(),TRUE)) && read()==On;
    }
};
}
