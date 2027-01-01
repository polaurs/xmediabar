#include "app.hpp"
#include "qq_lyrics.hpp"

namespace mb {
namespace {
struct Clipboard {
    bool opened;
    explicit Clipboard(HWND h):opened(OpenClipboard(h)!=0){}
    ~Clipboard(){if(opened)CloseClipboard();}
};
bool copy_redirect(HWND owner) {
    Clipboard clip(owner);
    if(!clip.opened)return false;
    auto bytes=(wcslen(SpotifyRedirect)+1)*sizeof(wchar_t);
    HGLOBAL handle=GlobalAlloc(GMEM_MOVEABLE,bytes);
    if(!handle)return false;
    if(auto chars=GlobalLock(handle)){
        memcpy(chars,SpotifyRedirect,bytes);GlobalUnlock(handle);
        if(EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,handle))return true;
    }
    GlobalFree(handle);return false;
}
wstring paste_public_id(HWND owner) {
    Clipboard clip(owner);
    if(!clip.opened || !IsClipboardFormatAvailable(CF_UNICODETEXT))return {};
    auto handle=GetClipboardData(CF_UNICODETEXT);
    if(!handle)return {};
    size_t units=GlobalSize(handle)/sizeof(wchar_t);
    if(units<33 || units>512)return {};
    const auto* text=static_cast<const wchar_t*>(GlobalLock(handle));
    if(!text)return {};
    auto len=wcsnlen_s(text,units);
    wstring id=len<units?trim({text,len}):L"";
    GlobalUnlock(handle);
    return spotify_client(id)?id:L"";
}
}
void App::paste_qq_link() {
    if(quiet || demo || !get(L"qqLyrics") || identity.empty() || searching){toast(L"请先播放歌曲并启用 QQ 音乐歌词");return;}
    wstring ref;
    {
        Clipboard clip(views[Settings].window);
        if(clip.opened && IsClipboardFormatAvailable(CF_UNICODETEXT)) {
            if(auto h=GetClipboardData(CF_UNICODETEXT)) {
                size_t units=GlobalSize(h)/sizeof(wchar_t);
                if(units && units<=4096)if(auto text=static_cast<PCWSTR>(GlobalLock(h))) {
                    size_t len=wcsnlen_s(text,units);
                    if(len<units)ref=qq::reference({text,len});
                    GlobalUnlock(h);
                }
            }
        }
    }
    if(ref.empty()){toast(L"请复制 y.qq.com 的歌曲详情长链接或纯数字歌曲编号");return;}
    lookup_lyrics(std::move(ref));
}
bool App::spotify_ready() const {
    return !demo && !quiet && spotifyState.linked && spotifyState.ready && track.player==L"Spotify" &&
           !identity.empty() && spotifyState.identity==identity && spotifyState.source==track.source;
}
void App::spotify_action(wstring_view key) {
    if(quiet || demo || !persist || prefs.root.empty()) {toast(L"请先退出演示并确认本地存储可用");return;}
    auto owner=views[Settings].window;
    if(key==L"spotifyCopy"){toast(copy_redirect(owner)?L"已复制回调地址":L"剪贴板不可用");return;}
    if(key==L"spotifyPaste"){
        auto id=paste_public_id(owner);
        if(id.empty()){toast(L"请复制 32 位公开 Client ID");return;}
        spotifyClient=std::move(id);toast(L"已填入 Client ID");return;
    }
    if(spotifyState.working && key!=L"spotifyCancel")return;
    if(key==L"spotifyAuth") {
        if(!spotify_client(spotifyClient)){toast(L"请先粘贴 Client ID");return;}
        spotify.request(Spotify::Authorize,0,spotifyClient);
        spotifyClient.clear();
    } else if(key==L"spotifyClear"){spotify.request(Spotify::Clear);spotifyClient.clear();}
    else if(key==L"spotifyCancel")spotify.request(Spotify::Cancel);
    else if(key==L"spotifyInspect")spotify.request(Spotify::Inspect);
    else if(key==L"spotifyBind")spotify.request(Spotify::Bind);
    else if(key==L"spotifyCheck")spotify.request(Spotify::Check);
    spotifyState=spotify.read();invalidate();
}
} // namespace mb
