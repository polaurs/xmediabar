#include "desktop.hpp"
#include "players.hpp"
#include <wrl/client.h>
#include <oleauto.h>

namespace mb {
using Microsoft::WRL::ComPtr;
wstring process_name(DWORD pid) {
    if (!pid) return {};
    HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if (!h) return {};
    wchar_t path[32768]{};
    DWORD length=DWORD(std::size(path));
    bool ok=QueryFullProcessImageNameW(h,0,path,&length)!=0;
    CloseHandle(h);
    if (!ok) return {};
    const wchar_t* file=wcsrchr(path,L'\\');
    return lower(file ? file+1 : path);
}
namespace {
const std::map<wstring,wstring> executables={
    {L"cloudmusic.exe",L"网易云音乐"},{L"qqmusic.exe",L"QQ 音乐"},{L"applemusic.exe",L"Apple Music"},
    {L"itunes.exe",L"iTunes"},{L"kugou.exe",L"酷狗音乐"},{L"kgmusic.exe",L"酷狗音乐"},
    {L"kwmusic.exe",L"酷我音乐"},{L"kuwo.exe",L"酷我音乐"},{L"soda.exe",L"汽水音乐"},
    {L"qishui.exe",L"汽水音乐"},{L"bodianmusic.exe",L"波点音乐"},{L"bodian.exe",L"波点音乐"},
    {L"foobar2000.exe",L"foobar2000"},{L"lx-music-desktop.exe",L"洛雪音乐"},
    {L"musicbee.exe",L"MusicBee"},{L"youtube music.exe",L"YouTube Music"},{L"youtube-music.exe",L"YouTube Music"},
    {L"musicplayer2.exe",L"MusicPlayer2"},{L"anylisten.exe",L"AnyListen"},{L"saltplayer.exe",L"椒盐音乐"}
};
wstring caption(HWND h) {
    wchar_t text[768]{};
    GetWindowTextW(h,text,int(std::size(text)));
    return clean(text,700);
}
} // namespace

vector<PlayerWindow> player_windows() {
    struct Context {vector<PlayerWindow> items; std::map<DWORD,wstring> cache;} context;
    EnumWindows([](HWND h,LPARAM l)->BOOL {
        auto& ctx=*reinterpret_cast<Context*>(l);
        if (GetWindow(h,GW_OWNER) || h==GetShellWindow()) return TRUE;
        DWORD pid=0;
        GetWindowThreadProcessId(h,&pid);
        if (!pid || pid==GetCurrentProcessId()) return TRUE;
        auto [it,added]=ctx.cache.try_emplace(pid);
        if (added) it->second=process_name(pid);
        auto match=executables.find(it->second);
        if (match==executables.end() || !GetWindowTextLengthW(h)) return TRUE;
        PlayerWindow item{h,pid,it->second,match->second};
        if (IsWindowVisible(h)) ctx.items.insert(ctx.items.begin(),std::move(item));
        else ctx.items.push_back(std::move(item));
        return TRUE;
    },reinterpret_cast<LPARAM>(&context));
    return context.items;
}

PlayerProcess cloud_process(std::span<const PlayerWindow> windows) {
    DWORD pid=0;
    for(auto const& window:windows)if(window.exe==L"cloudmusic.exe") {
        if(pid && pid!=window.pid)return {};
        pid=window.pid;
    }
    return PlayerProcess::query(pid);
}

bool player_caption_matches(Track const& track,wstring_view exe,wstring_view title) {
    if(track.title.empty() || track.artist.empty() || track.source.empty())return false;
    if(track.player==L"Spotify") {if(exe!=L"spotify.exe")return false;}
    else if(track.player==L"网易云音乐") {if(exe!=L"cloudmusic.exe")return false;}
    else if(track.player==L"QQ 音乐") {if(exe!=L"qqmusic.exe")return false;}
    else return false;
    auto text=lower(trim(title));
    auto a=lower(trim(track.artist)),b=lower(trim(track.title));
    for(auto sep:{L" - ",L" – ",L" — "}) {
        for(auto const& ordered:{a+sep+b,b+sep+a}) {
            if(text==ordered || text==ordered+sep+lower(track.player) || text==ordered+L" | "+lower(track.player))return true;
            if(track.player==L"QQ 音乐" && (text==ordered+sep+L"qq音乐" || text==ordered+sep+L"qqmusic"))return true;
        }
    }
    return false;
}
bool reveal_player(Track const& track) {
    if(track.player!=L"Spotify" && track.player!=L"网易云音乐" && track.player!=L"QQ 音乐")return false;
    struct Find {Track const& track;HWND match=nullptr;bool ambiguous=false;} find{track};
    EnumWindows([](HWND h,LPARAM data)->BOOL {
        auto& find=*reinterpret_cast<Find*>(data);
        if(GetWindow(h,GW_OWNER) || (GetWindowLongPtrW(h,GWL_EXSTYLE)&WS_EX_TOOLWINDOW) ||
            (!IsWindowVisible(h) && !IsIconic(h)))return TRUE;
        DWORD pid=0;GetWindowThreadProcessId(h,&pid);
        auto exe=process_name(pid);
        if(exe!=L"cloudmusic.exe" && exe!=L"spotify.exe" && exe!=L"qqmusic.exe")return TRUE;
        if(!player_caption_matches(find.track,exe,caption(h)))return TRUE;
        if(find.match){find.ambiguous=true;return FALSE;}
        find.match=h;return TRUE;
    },reinterpret_cast<LPARAM>(&find));
    if(!find.match || find.ambiguous || IsHungAppWindow(find.match))return false;
    DWORD pid=0;GetWindowThreadProcessId(find.match,&pid);
    if(!player_caption_matches(track,process_name(pid),caption(find.match)))return false;
    if(IsIconic(find.match))ShowWindowAsync(find.match,SW_RESTORE);
    return SetForegroundWindow(find.match)!=FALSE;
}

bool supports_favorite(wstring_view player) {
    return std::any_of(executables.begin(),executables.end(),[&](auto const& p){return p.second==player;});
}

std::optional<Track> caption_track(PlayerWindow const& w,wstring text) {
    text=clean(text,700);
    if(text.empty() || text==w.label)return {};
    if(w.label==L"foobar2000") {
        auto ending=lower(text).rfind(L" [foobar2000");
        if(ending!=wstring::npos && text.back()==L']')text.resize(ending);
    }
    for(auto const& suffix:{L" - "+w.label,L" | "+w.label,L" ["+w.label+L"]",L" – "+w.label})
        if(text.ends_with(suffix))text.resize(text.size()-suffix.size());
    size_t delimiter=wstring::npos;
    for(auto sep:{L" - ",L" – ",L" — "}) {
        auto i=text.find(sep);
        if(i!=wstring::npos){delimiter=i;break;}
    }
    if(delimiter==wstring::npos || !delimiter || delimiter+3>=text.size())return {};
    Track t;
    t.title=clean(text.substr(0,delimiter));t.artist=clean(text.substr(delimiter+3));
    if(w.label==L"foobar2000" || w.label==L"MusicBee")std::swap(t.title,t.artist);
    if(w.label==L"foobar2000" && t.title.starts_with(L"[")){
        auto bracket=t.title.find(L"] ");
        if(bracket!=wstring::npos && bracket+2<t.title.size()){
            auto album=t.title.substr(1,bracket-1);
            auto index=album.rfind(L" #");
            t.album=clean(album.substr(0,index));t.title=clean(t.title.substr(bracket+2));
        }
    }
    if(t.title==w.label || t.artist==w.label || t.title.empty() || t.artist.empty())return {};
    t.app=w.exe;t.source=L"title/"+w.exe;t.player=w.label;
    return t;
}
std::optional<Track> desktop_track(PlayerWindow const& w) {
    auto result=caption_track(w,caption(w.hwnd));
    if(result)inspect_window(w,*result);
    return result;
}

namespace {
struct Value:VARIANT {
    Value(){VariantInit(this);}
    Value(Value const&)=delete;
    ~Value(){VariantClear(this);}
    wstring text() const { return vt==VT_BSTR && bstrVal?clean(bstrVal):wstring{}; }
    int integer() const { return vt==VT_I4?lVal:0; }
};
bool dispatch(IDispatch* object,const wchar_t* name, WORD flags, Value* result, VARIANT* parameter=nullptr) {
    if (!object) return false;
    LPOLESTR key=const_cast<LPOLESTR>(name);
    DISPID id=0;
    if (FAILED(object->GetIDsOfNames(IID_NULL,&key,1,LOCALE_USER_DEFAULT,&id))) return false;
    DISPID putId=DISPID_PROPERTYPUT;
    const bool put=parameter && (flags&DISPATCH_PROPERTYPUT);
    DISPPARAMS args{parameter,put?&putId:nullptr,parameter?1u:0u,put?1u:0u};
    return SUCCEEDED(object->Invoke(id,IID_NULL,LOCALE_USER_DEFAULT,flags,&args,result,nullptr,nullptr));
}
}
std::optional<Track> itunes_track(Request const* r) {
    CLSID id{};
    ComPtr<IUnknown> active;
    ComPtr<IDispatch> app;
    // Never instantiate iTunes in the background.
    if(FAILED(CLSIDFromProgID(L"iTunes.Application",&id)) || FAILED(GetActiveObject(id,nullptr,&active)) ||
       FAILED(active.As(&app))) return {};
    return itunes_session(app.Get(),r);
}
std::optional<Track> itunes_session(IDispatch* player,Request const* r) {
    Value current,title,artist,album,duration,position,state;
    if(!dispatch(player,L"CurrentTrack",DISPATCH_PROPERTYGET,&current) || current.vt!=VT_DISPATCH) return {};
    auto track=current.pdispVal;
    if(!dispatch(track,L"Name",DISPATCH_PROPERTYGET,&title) || title.text().empty()) return {};
    dispatch(track,L"Artist",DISPATCH_PROPERTYGET,&artist);
    dispatch(track,L"Album",DISPATCH_PROPERTYGET,&album);
    dispatch(track,L"Duration",DISPATCH_PROPERTYGET,&duration);
    dispatch(player,L"PlayerPosition",DISPATCH_PROPERTYGET,&position);
    dispatch(player,L"PlayerState",DISPATCH_PROPERTYGET,&state);
    Track t;
    t.source=L"itunes"; t.app=L"iTunes.exe"; t.player=L"iTunes";
    t.title=title.text();t.artist=artist.text();t.album=album.text();
    t.duration=bounded_ms(int64_t(duration.integer())*1000); t.position=bounded_ms(int64_t(position.integer())*1000);
    t.playing=state.integer()==1; t.sampled=ticks(); t.caps=Previous|Next|Toggle|(t.duration?Seek:0);
    Value playlist,shuffle,repeat,canShuffle,canRepeat;
    if(dispatch(player,L"CurrentPlaylist",DISPATCH_PROPERTYGET,&playlist) &&
       playlist.vt==VT_DISPATCH && playlist.pdispVal) {
        auto list=playlist.pdispVal;
        if(dispatch(list,L"Shuffle",DISPATCH_PROPERTYGET,&shuffle) && shuffle.vt==VT_BOOL) {
            t.shuffle=shuffle.boolVal==VARIANT_TRUE;
            if(dispatch(player,L"CanSetShuffle",DISPATCH_METHOD,&canShuffle,&playlist) &&
               canShuffle.vt==VT_BOOL && canShuffle.boolVal==VARIANT_TRUE)t.caps|=Shuffle;
        }
        if(dispatch(list,L"SongRepeat",DISPATCH_PROPERTYGET,&repeat) && repeat.vt==VT_I4 &&
           repeat.lVal>=0 && repeat.lVal<=2) {
            t.repeat=repeat.lVal;
            if(dispatch(player,L"CanSetSongRepeat",DISPATCH_METHOD,&canRepeat,&playlist) &&
               canRepeat.vt==VT_BOOL && canRepeat.boolVal==VARIANT_TRUE)t.caps|=Repeat;
        }
    }
    if (r) {
        if (r->target!=t.source || r->identity!=t.identity() || !(t.caps&(1<<int(r->control)))) return {};
        bool ok=false;
        switch(r->control) {
            case Control::Previous:ok=dispatch(player,L"PreviousTrack",DISPATCH_METHOD,nullptr);break;
            case Control::Next:ok=dispatch(player,L"NextTrack",DISPATCH_METHOD,nullptr);break;
            case Control::Toggle:ok=dispatch(player,L"PlayPause",DISPATCH_METHOD,nullptr);break;
            case Control::Repeat:
            case Control::Shuffle:{
                const bool order=r->control==Control::Shuffle;
                if(r->value<0 || r->value>(order?1:2))return {};
                if(r->value==(order?int(t.shuffle):t.repeat))return t;
                Value p,verified;
                auto property=order?L"Shuffle":L"SongRepeat";
                if(order) {p.vt=VT_BOOL;p.boolVal=r->value?VARIANT_TRUE:VARIANT_FALSE;}
                else {p.vt=VT_I4;p.lVal=r->value;}
                ok=dispatch(playlist.pdispVal,property,DISPATCH_PROPERTYPUT,nullptr,&p) &&
                   dispatch(playlist.pdispVal,property,DISPATCH_PROPERTYGET,&verified) &&
                   verified.vt==p.vt && (order?verified.boolVal==p.boolVal:verified.lVal==p.lVal);
                break;
            }
            case Control::Seek:{
                Value p;p.vt=VT_I4;p.lVal=clamp(r->value,0,t.duration)/1000;
                ok=dispatch(player,L"PlayerPosition",DISPATCH_PROPERTYPUT,nullptr,&p);break;
            }
            default:break;
        }
        if(!ok) return {};
    }
    return t;
}
} // namespace mb
