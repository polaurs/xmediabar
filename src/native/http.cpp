#include "http.hpp"
#include "github.hpp"
#include "xmb_build.h"
#include <winhttp.h>

namespace mb {
namespace {
struct Handle {
    HINTERNET raw;
    explicit Handle(HINTERNET h) : raw(h) {}
    ~Handle() { if (raw) WinHttpCloseHandle(raw); }
    Handle(Handle const&) = delete;
    operator HINTERNET() const { return raw; }
};
}
static Response perform(Endpoint dest,wstring const& path,std::optional<string> payload,size_t limit,
                        const std::atomic<bool>* cancelled,PCWSTR method,wstring_view access={},bool cdn=false) {
    if (path.empty() || path[0]!=L'/' || path.size()>4096 || path.find_first_of(L"\r\n")!=wstring::npos ||
        (payload && payload->size()>8192) || limit>16*1024*1024) return {};
    const bool local=dest==Endpoint::Beefweb || dest==Endpoint::Lx;
    const bool token=dest==Endpoint::SpotifyAccounts;
    if((dest==Endpoint::SpotifyApi)!=!access.empty())return {};
    if(access.size()>8192 || access.find_first_of(L"\r\n")!=wstring_view::npos)return {};
    const wchar_t* host=token?L"accounts.spotify.com":!access.empty()?L"api.spotify.com":
        local?L"127.0.0.1":(dest==Endpoint::Lrclib?L"lrclib.net":L"music.163.com");
    if(dest==Endpoint::QQSuggestions) {
        if(payload || !path.starts_with(L"/splcloud/fcgi-bin/smartbox_new.fcg?format=json&key="))return {};
        host=L"c.y.qq.com";
    }
    if(dest==Endpoint::QQCatalog) {
        if(!payload || path!=L"/cgi-bin/musicu.fcg")return {};
        host=L"u.y.qq.com";
    }
    const bool githubUpdate=dest==Endpoint::Update && XMB_GITHUB_RELEASES;
    bool asset=false;
    if(dest==Endpoint::Update) {
        if(!XMB_RELEASE_HOST[0] || payload || !access.empty())return {};
        if(githubUpdate) {
            asset=!cdn && github::is_asset(path);
            if(!asset && !cdn && path!=github::listPath && path!=github::latestPath)return {};
            host=cdn?github::cdn:L"api.github.com";
        } else {
            if(path.find(L"..")!=wstring::npos || !path.starts_with(XMB_RELEASE_PREFIX L"/XMediaBar-") ||
               path.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/-._~")!=wstring::npos)return {};
            host=XMB_RELEASE_HOST;
        }
    }
    if(dest>=Endpoint::Art1 && dest<=Endpoint::Art4){
        if(payload || !access.empty() || !path.ends_with(L".jpg?param=640y640"))return {};
        constexpr PCWSTR hosts[]={L"p1.music.126.net",L"p2.music.126.net",L"p3.music.126.net",L"p4.music.126.net"};
        host=hosts[int(dest)-int(Endpoint::Art1)];
    }
    int port=local?(dest==Endpoint::Beefweb?8880:23330):443;
    Handle session(WinHttpOpen(L"XMediaBar/0.1 (Windows desktop lyrics)",local?WINHTTP_ACCESS_TYPE_NO_PROXY:WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                               WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0));
    int timeout=local?550:githubUpdate?8000:3200;
    if (!session || !WinHttpSetTimeouts(session,timeout,timeout,timeout,timeout)) return {};
    Handle connection(WinHttpConnect(session,host,INTERNET_PORT(port),0));
    if (!connection) return {};
    Handle operation(WinHttpOpenRequest(connection,method,path.c_str(),nullptr,WINHTTP_NO_REFERER,
                                        WINHTTP_DEFAULT_ACCEPT_TYPES,local?0:WINHTTP_FLAG_SECURE));
    if (!operation) return {};
    DWORD disabled=WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_AUTHENTICATION|WINHTTP_DISABLE_COOKIES;
    if (!WinHttpSetOption(operation,WINHTTP_OPTION_DISABLE_FEATURE,&disabled,sizeof(disabled))) return {};
    wstring fields;
    if(githubUpdate && !cdn)
        fields=asset?L"Accept: application/octet-stream\r\n":L"Accept: application/vnd.github+json\r\n";
    if(token)fields=L"Content-Type: application/x-www-form-urlencoded\r\n";
    else if(payload)fields=L"Content-Type: application/json\r\n";
    if(!access.empty())fields+=L"Authorization: Bearer "+wstring(access)+L"\r\n";
    const wchar_t* headers=fields.empty()?WINHTTP_NO_ADDITIONAL_HEADERS:fields.c_str();
    DWORD length=payload ? DWORD(payload->size()) : 0;
    auto stopped=[&] {return cancelled && cancelled->load();};
    Tick deadline=ticks()+uint64_t(timeout)*3;
    if (stopped() || !WinHttpSendRequest(operation,headers,headers?DWORD(-1):0,length?payload->data():nullptr,length,length,0) ||
        !WinHttpReceiveResponse(operation,nullptr)) return {};
    Response result;
    DWORD size=sizeof(DWORD);
    if (!WinHttpQueryHeaders(operation,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&result.status,&size,nullptr)) return {};
    if(asset && result.status==302 && !stopped()) {
        wchar_t target[4097]{};size=sizeof(target);
        if(!WinHttpQueryHeaders(operation,WINHTTP_QUERY_LOCATION,nullptr,target,&size,nullptr))return {};
        auto follow=github::redirect_path(wstring_view(target,size/sizeof(wchar_t)));
        if(follow.empty())return {};
        return perform(Endpoint::Update,follow,{},limit,cancelled,L"GET",{},true);
    }
    if(result.status==429) {
        size=sizeof(DWORD);
        if(!WinHttpQueryHeaders(operation,WINHTTP_QUERY_RETRY_AFTER|WINHTTP_QUERY_FLAG_NUMBER,
            nullptr,&result.retryAfter,&size,nullptr))result.retryAfter=60;
    }
    if (!result) return result;
    uint8_t chunk[8192];
    while (!stopped() && ticks()<=deadline) {
        DWORD got=0;
        if (!WinHttpReadData(operation,chunk,sizeof(chunk),&got)) return {};
        if (!got) return result;
        if (result.bytes.size()+got>limit) return {};
        result.bytes.insert(result.bytes.end(),chunk,chunk+got);
    }
    return {};
}
#ifndef XMB_TEST_PUBLISHER
Response request(Endpoint dest,wstring const& path,std::optional<string> payload,size_t limit,
                 const std::atomic<bool>* cancelled) {
    const auto method=payload?L"POST":L"GET";
    if(dest==Endpoint::SpotifyAccounts || dest==Endpoint::SpotifyApi)return {};
    return perform(dest,path,std::move(payload),limit,cancelled,method);
}
#endif
namespace oauth {
Response exchange(wstring const& form) {
    return perform(Endpoint::SpotifyAccounts,L"/api/token",utf8(form),65536,nullptr,L"POST");
}
Response player(wstring const& access) {
    if(access.empty())return {};
    return perform(Endpoint::SpotifyApi,L"/v1/me/player",{},256*1024,nullptr,L"GET",access);
}
Response library(wstring const& access,wstring const& uri,std::optional<bool> write) {
    if(access.empty() || !uri.starts_with(L"spotify:track:") || uri.size()!=36)return {};
    wstring path=write?L"/v1/me/library?uris=":L"/v1/me/library/contains?uris=";
    return perform(Endpoint::SpotifyApi,path+url_part(uri),{},65536,nullptr,!write?L"GET":*write?L"PUT":L"DELETE",access);
}
}
}
