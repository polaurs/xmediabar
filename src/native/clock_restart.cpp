#include "clock_restart.hpp"
#include "desktop.hpp"
#include <wincrypt.h>

namespace mb::restart {
namespace {
constexpr auto value=L"Clock.v1";
struct Blob {
    DATA_BLOB bytes{};
    ~Blob(){if(bytes.pbData){SecureZeroMemory(bytes.pbData,bytes.cbData);LocalFree(bytes.pbData);}}
};
DATA_BLOB tag() {
    static BYTE purpose[]="XMediaBar/CloudMusic/clock/v1";
    return {sizeof(purpose),purpose};
}
wstring path(wstring const& slot) {return L"Software\\XMediaBar.Clock."+slot;}
wstring session() {
    DWORD id=0;
    return ProcessIdToSessionId(GetCurrentProcessId(),&id)?std::to_wstring(id):wstring{};
}
Moment moment() {
    ULONGLONG awake=0;
    if(!QueryUnbiasedInterruptTime(&awake))return {};
    return {ticks(),awake/10000};
}
Player cloud_player() {
    DWORD pid=0;
    for(auto const& w:player_windows())if(w.exe==L"cloudmusic.exe") {
        if(pid && pid!=w.pid)return {};
        pid=w.pid;
    }
    if(!pid)return {};
    auto handle=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!handle)return {};
    FILETIME created{},exit{},kernel{},user{};
    const bool ok=GetProcessTimes(handle,&created,&exit,&kernel,&user)!=FALSE;
    CloseHandle(handle);
    if(!ok)return {};
    return {pid,(uint64_t(created.dwHighDateTime)<<32)|created.dwLowDateTime};
}
}

// Unbiased time excludes suspended time. Do not count system sleep as playback.
bool Ticket::accepts(Player current,Moment check) const {
    if(!player.pid || !player.created || player!=current || !saved.now || !saved.awake ||
       !clock.at || clock.at>saved.now || saved.now-clock.at>5000 ||
       check.now<saved.now || check.now-clock.at>120000 || check.awake<saved.awake)return false;
    const auto elapsed=check.now-saved.now, awake=check.awake-saved.awake;
    return elapsed>awake?elapsed-awake<250:awake-elapsed<250;
}

bool offer(wstring const& slot,Ticket const& ticket) {
    if(slot.empty() || !ticket.accepts(ticket.player,ticket.saved))return false;
    static_assert(std::is_trivially_copyable_v<Ticket>);
    DATA_BLOB input{sizeof(ticket),reinterpret_cast<BYTE*>(const_cast<Ticket*>(&ticket))};
    Blob encrypted;
    auto entropy=tag();
    if(!CryptProtectData(&input,L"XMediaBar", &entropy,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&encrypted.bytes))return false;
    HKEY key{};DWORD disposition=0;
    const auto name=path(slot);
    if(RegCreateKeyExW(HKEY_CURRENT_USER,name.c_str(),0,nullptr,REG_OPTION_VOLATILE,KEY_SET_VALUE,
                       nullptr,&key,&disposition)!=ERROR_SUCCESS)return false;
    // Never write into a pre-existing (potentially persistent) key.
    const bool ok=disposition==REG_CREATED_NEW_KEY &&
        RegSetValueExW(key,value,0,REG_BINARY,encrypted.bytes.pbData,encrypted.bytes.cbData)==ERROR_SUCCESS;
    RegCloseKey(key);
    if(!ok && disposition==REG_CREATED_NEW_KEY)RegDeleteKeyW(HKEY_CURRENT_USER,name.c_str());
    return ok;
}
Ticket take(wstring const& slot) {
    if(slot.empty())return {};
    const auto name=path(slot);
    HKEY key{};
    if(RegOpenKeyExW(HKEY_CURRENT_USER,name.c_str(),0,KEY_QUERY_VALUE|KEY_SET_VALUE,&key)!=ERROR_SUCCESS)return {};
    BYTE buffer[4096]{};DWORD size=sizeof(buffer),type=0;
    const auto result=RegQueryValueExW(key,value,nullptr,&type,buffer,&size);
    const bool consumed=(result==ERROR_SUCCESS || result==ERROR_MORE_DATA) && RegDeleteValueW(key,value)==ERROR_SUCCESS;
    DWORD keys=0,values=0;
    const bool empty=consumed && RegQueryInfoKeyW(key,nullptr,nullptr,nullptr,&keys,nullptr,nullptr,
        &values,nullptr,nullptr,nullptr,nullptr)==ERROR_SUCCESS && !keys && !values;
    RegCloseKey(key);
    if(empty)RegDeleteKeyW(HKEY_CURRENT_USER,name.c_str());
    if(!consumed || result!=ERROR_SUCCESS || type!=REG_BINARY || !size)return {};
    DATA_BLOB input{size,buffer};
    auto entropy=tag();
    Blob plain;
    if(!CryptUnprotectData(&input,nullptr,&entropy,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&plain.bytes) ||
       plain.bytes.cbData!=sizeof(Ticket))return {};
    Ticket ticket{};
    memcpy(&ticket,plain.bytes.pbData,sizeof(ticket));
    return ticket;
}

void save(MediaState const& state) try {
    auto stamp=moment();
    auto clock=ClockResume::capture(state.track,stamp.now);
    if(!clock.at || FAILED(state.error) || std::count_if(state.sources.begin(),state.sources.end(),[&](Source const& s) {
        return s.key.starts_with(L"smtc/") && s.app==state.track.app;
    })!=1)return;
    offer(session(),{clock,cloud_player(),stamp});
} catch(...) {} // Optional continuity must never prevent exit.
ClockResume load(bool desktop) try {
    auto ticket=take(session());
    if(desktop && ticket.clock.at && ticket.accepts(cloud_player(),moment()))return ticket.clock;
    return {};
} catch(...){return {};}
}
