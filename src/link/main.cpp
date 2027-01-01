// Optional, explicitly enabled local startup companion. No audio, accounts,
// network, window automation or player launch. Watch one known desktop app.
#include "player_link.hpp"
#include <wtsapi32.h>
#include <shellapi.h>
#include <array>

using namespace mb::link;
namespace {
Presence selected_player(int player) {
    DWORD session=0;
    if(!ProcessIdToSessionId(GetCurrentProcessId(),&session))return Presence::Unknown;
    DWORD level=1,countRows=0;
    LPWSTR raw=nullptr;
    if(!WTSEnumerateProcessesExW(WTS_CURRENT_SERVER_HANDLE,&level,session,&raw,&countRows) || !raw)return Presence::Unknown;
    auto entries=reinterpret_cast<WTS_PROCESS_INFO_EXW*>(raw);
    PSID self=nullptr;
    for(DWORD i=0;i<countRows;++i){
        auto& row=entries[i];
        if(row.SessionId==session && row.ProcessId==GetCurrentProcessId()){self=row.pUserSid;break;}
    }
    Presence result=Presence::Unknown;
    if(self && IsValidSid(self)){
        result=Presence::Absent;
        for(DWORD i=0;i<countRows;++i){
            auto& row=entries[i];
            if(row.SessionId!=session || !matches(player,row.pProcessName))continue;
            if(!row.pUserSid || !IsValidSid(row.pUserSid)){result=Presence::Unknown;continue;}
            if(EqualSid(self,row.pUserSid)){result=Presence::Running;break;}
        }
    }
    WTSFreeMemoryExW(WTSTypeProcessInfoLevel1,raw,countRows);
    return result;
}
bool desktop_open() {
    HANDLE existing=OpenMutexW(SYNCHRONIZE,FALSE,L"Local\\XMediaBar.Main.1");
    if(!existing)return GetLastError()!=ERROR_FILE_NOT_FOUND;
    CloseHandle(existing);return true;
}
int run_watch(int id,bool rearm) {
    std::array<wchar_t,32768> file{};
    auto n=GetModuleFileNameW(nullptr,file.data(),DWORD(file.size()));
    if(!n || n>=file.size())return 2;
    const fs::path exe=file.data(),folder=exe.parent_path();
    if(_wcsicmp(exe.filename().c_str(),L"XMBLink.exe") || current(folder)!=id)return 3;
    const auto name=std::wstring(L"Local\\XMediaBar.Link.")+choices[id-1].id;
    auto marker=CreateMutexW(nullptr,FALSE,name.c_str());
    if(!marker)return 4;
    if(GetLastError()==ERROR_ALREADY_EXISTS){CloseHandle(marker);return 0;}
    Gate gate(rearm);
    int code=0;
    while(current(folder)==id && !desktop_open()) {
        if(GetFileAttributesW((folder/L"XMediaBar.exe").c_str())==INVALID_FILE_ATTRIBUTES)break;
        if(gate.observe(selected_player(id))) {
            if(current(folder)==id && !desktop_open() && !launch(folder,direct,false))code=5;
            break;
        }
        Sleep(1800);
    }
    CloseHandle(marker);return code;
}
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) try {
    int n=0;
    auto args=CommandLineToArgvW(GetCommandLineW(),&n);
    if(!args)return 64;
    bool after=n==4 && !wcscmp(args[3],L"--after-exit");
    int chosen=(n==3 || after) && !wcscmp(args[1],L"--watch")?index(args[2]):off;
    LocalFree(args);
    return valid(chosen)?run_watch(chosen,after):64;
} catch(...) {return 6;}
