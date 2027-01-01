#pragma once
#include <windows.h>
#include <filesystem>
#include <string>
#include <string_view>
#include <iterator>

// Shared policy for the UI, the small login companion and deterministic tests.
// The only launch paths are the two known binaries under the current package.
namespace mb::link {
namespace fs=std::filesystem;
struct Player {
    PCWSTR id, title, first, second;
};
inline constexpr Player choices[]={
    {L"netease",L"网易云音乐",L"cloudmusic.exe",nullptr},
    {L"qq",L"QQ 音乐",L"qqmusic.exe",nullptr},
    {L"spotify",L"Spotify",L"spotify.exe",nullptr},
    {L"apple",L"Apple Music",L"applemusic.exe",nullptr},
    {L"itunes",L"iTunes",L"itunes.exe",nullptr},
    {L"kugou",L"酷狗音乐",L"kugou.exe",L"kgmusic.exe"},
    {L"kuwo",L"酷我音乐",L"kwmusic.exe",L"kuwo.exe"},
    {L"soda",L"汽水音乐",L"soda.exe",L"qishui.exe"},
    {L"bodian",L"波点音乐",L"bodian.exe",L"bodianmusic.exe"},
    {L"foobar",L"foobar2000",L"foobar2000.exe",nullptr},
    {L"aimp",L"AIMP",L"aimp.exe",nullptr},
    {L"musicbee",L"MusicBee",L"musicbee.exe",nullptr},
    {L"lx",L"洛雪音乐",L"lx-music-desktop.exe",nullptr},
    {L"salt",L"椒盐音乐",L"saltplayer.exe",L"salt player.exe"},
    {L"anylisten",L"AnyListen",L"anylisten.exe",nullptr},
    {L"musicplayer2",L"MusicPlayer2",L"musicplayer2.exe",nullptr},
    {L"youtube",L"YouTube Music 桌面版",L"youtube music.exe",L"youtube-music.exe"},
    {L"myplayergo",L"MyPlayerGO",L"myplayergo.exe",nullptr}
};
constexpr int count=int(std::size(choices)),direct=-1,off=0,other=-2;
constexpr PCWSTR registry=L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr PCWSTR valueName=L"XMediaBar";
inline bool valid(int id){return id>=1 && id<=count;}
inline int index(std::wstring_view key) {
    for(int i=0;i<count;++i)if(key==choices[i].id)return i+1;
    return off;
}
inline bool matches(int id,PCWSTR name) {
    if(!valid(id) || !name)return false;
    auto const& player=choices[id-1];
    return !_wcsicmp(name,player.first) || (player.second && !_wcsicmp(name,player.second));
}
inline std::wstring command(fs::path const& folder,int id) {
    if(!folder.is_absolute() || (!valid(id) && id!=direct))return {};
    if(id==direct)return L"\""+(folder/L"XMediaBar.exe").wstring()+L"\" --background";
    return L"\""+(folder/L"XMBLink.exe").wstring()+L"\" --watch "+choices[id-1].id;
}
inline int decode(fs::path const& folder,std::wstring_view line) {
    if(line.empty() || !folder.is_absolute())return off;
    if(line==command(folder,direct))return direct;
    auto pos=line.rfind(L' ');
    if(pos==std::wstring_view::npos)return off;
    int id=index(line.substr(pos+1));
    return valid(id) && line==command(folder,id)?id:off;
}
inline int current(fs::path const& folder) {
    wchar_t value[1024]{};DWORD bytes=sizeof(value);
    auto result=RegGetValueW(HKEY_CURRENT_USER,registry,valueName,RRF_RT_REG_SZ,nullptr,value,&bytes);
    if(result==ERROR_FILE_NOT_FOUND || result==ERROR_PATH_NOT_FOUND)return off;
    if(result!=ERROR_SUCCESS || bytes<sizeof(wchar_t) || bytes%sizeof(wchar_t) || bytes>sizeof(value))return other;
    auto mode=decode(folder,{value,bytes/sizeof(wchar_t)-1});
    return mode==off?other:mode;
}
inline bool launch(fs::path const& folder,int id,bool afterExit) {
    auto line=command(folder,id);
    if(line.empty())return false;
    const auto exe=folder/(id==direct?L"XMediaBar.exe":L"XMBLink.exe");
    if(afterExit && valid(id))line+=L" --after-exit";
    PROCESS_INFORMATION process{};STARTUPINFOW start{sizeof(start)};
    if(!CreateProcessW(exe.c_str(),line.data(),nullptr,nullptr,FALSE,0,nullptr,folder.c_str(),&start,&process))return false;
    CloseHandle(process.hThread);CloseHandle(process.hProcess);return true;
}
enum class Presence { Unknown, Absent, Running };
struct Gate {
    bool armed;
    unsigned absent=0;
    bool done=false;
    explicit Gate(bool afterExit):armed(!afterExit){}
    bool observe(Presence state) {
        if(done)return false;
        if(state==Presence::Absent) {
            if(!armed && ++absent>=2)armed=true;
            return false;
        }
        absent=0;
        if(!armed || state!=Presence::Running)return false;
        done=true;return true;
    }
};
} // namespace mb::link
