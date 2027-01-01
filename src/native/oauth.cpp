#include <winsock2.h>
#include <ws2tcpip.h>
#include "spotify.hpp"
#include <shellapi.h>
#include <bcrypt.h>
#include <wincrypt.h>

namespace mb::oauth {
namespace {
struct Socket {
    SOCKET value;
    explicit Socket(SOCKET v):value(v){}
    ~Socket(){if(value!=INVALID_SOCKET)closesocket(value);}
    Socket(Socket const&)=delete;
};
struct Network {
    WSADATA data{};
    bool ok=WSAStartup(MAKEWORD(2,2),&data)==0;
    ~Network(){if(ok)WSACleanup();}
};
wstring encode(std::span<const uint8_t> bytes) {
    DWORD n=0;constexpr DWORD flags=CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF;
    if(!CryptBinaryToStringW(bytes.data(),DWORD(bytes.size()),flags,nullptr,&n))return {};
    wstring result(n,0);
    if(!CryptBinaryToStringW(bytes.data(),DWORD(bytes.size()),flags,result.data(),&n))return {};
    result.resize(n);
    while(!result.empty() && (result.back()==0 || result.back()==L'='))result.pop_back();
    for(auto& c:result)if(c==L'+')c=L'-';else if(c==L'/')c=L'_';
    return result;
}
wstring random_text() {
    std::array<uint8_t,32> bytes{};
    if(BCryptGenRandom(nullptr,bytes.data(),ULONG(bytes.size()),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0)return {};
    return encode(bytes);
}
wstring challenge(wstring_view verifier) {
    auto data=utf8(verifier);
    std::array<uint8_t,32> bytes{};
    if(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,reinterpret_cast<PUCHAR>(data.data()),ULONG(data.size()),bytes.data(),ULONG(bytes.size()))<0)return {};
    return encode(bytes);
}
struct ProtectedData {
    DATA_BLOB blob{};
    ~ProtectedData(){if(blob.pbData){SecureZeroMemory(blob.pbData,blob.cbData);LocalFree(blob.pbData);}}
};
std::optional<string> query_value(std::string_view query,std::string_view name) {
    std::optional<string> result;
    while(!query.empty()){
        auto sep=query.find('&');
        auto pair=query.substr(0,sep);
        auto eq=pair.find('=');
        if(eq!=pair.npos && pair.substr(0,eq)==name){
            if(result)return {};
            auto value=pair.substr(eq+1);
            // Authorization codes are opaque. Preserve percent-encoding for
            // the token form and accept no form separators from a callback.
            if(value.empty() || value.size()>3000 || !std::all_of(value.begin(),value.end(),[](unsigned char ch){
                return (ch<'z'+1 && isalnum(ch)) || ch=='%' || ch=='-' || ch=='_' || ch=='.' || ch=='~' || ch=='=';
            }))return {};
            result=string(value);
        }
        if(sep==query.npos)break;
        query.remove_prefix(sep+1);
    }
    return result;
}
}
bool protect(fs::path const& path,wstring_view value) {
    if(path.empty() || value.empty() || value.size()>32768)return false;
    DATA_BLOB plain{DWORD(value.size()*sizeof(wchar_t)),reinterpret_cast<BYTE*>(const_cast<wchar_t*>(value.data()))};
    ProtectedData bytes;
    if(!CryptProtectData(&plain,L"XMediaBar Spotify",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&bytes.blob))return false;
    return write_atomic(path,{reinterpret_cast<char const*>(bytes.blob.pbData),bytes.blob.cbData});
}
wstring unprotect(fs::path const& path) {
    auto data=read_file(path,128*1024);if(data.empty())return {};
    DATA_BLOB blob{DWORD(data.size()),data.data()};
    ProtectedData plain;
    if(!CryptUnprotectData(&blob,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&plain.blob) || plain.blob.cbData%2)return {};
    return {reinterpret_cast<wchar_t*>(plain.blob.pbData),plain.blob.cbData/2};
}

std::optional<Grant> authorize(wstring const& client,std::atomic<bool> const& cancel) {
    if(!spotify_client(client))return {};
    Network network;
    if(!network.ok)return {};
    Socket listener(socket(AF_INET,SOCK_STREAM,IPPROTO_TCP));
    if(listener.value==INVALID_SOCKET)return {};
    BOOL exclusive=TRUE;
    if(setsockopt(listener.value,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,reinterpret_cast<char*>(&exclusive),sizeof(exclusive)))return {};
    sockaddr_in local{};local.sin_family=AF_INET;local.sin_addr.s_addr=htonl(INADDR_LOOPBACK);local.sin_port=htons(53973);
    if(bind(listener.value,reinterpret_cast<sockaddr*>(&local),sizeof(local)) || listen(listener.value,1))return {};
    auto state=random_text(), verifier=random_text(), hashed=challenge(verifier);
    if(state.empty() || verifier.size()!=43 || hashed.empty())return {};
    auto target=L"https://accounts.spotify.com/authorize?response_type=code&client_id="+client+
        L"&redirect_uri="+url_part(SpotifyRedirect)+L"&code_challenge_method=S256&code_challenge="+hashed+
        L"&state="+state+L"&scope=user-read-playback-state%20user-library-read%20user-library-modify";
    if(cancel || reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr,L"open",target.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32)return {};
    auto expires=ticks()+120000;
    while(!cancel && ticks()<expires) {
        WSAPOLLFD fd{listener.value,POLLRDNORM,0};
        auto available=WSAPoll(&fd,1,160);
        if(available==SOCKET_ERROR)return {};
        if(!available)continue;
        sockaddr_in peer{};int len=sizeof(peer);
        Socket connection(accept(listener.value,reinterpret_cast<sockaddr*>(&peer),&len));
        if(connection.value==INVALID_SOCKET || peer.sin_addr.s_addr!=htonl(INADDR_LOOPBACK))continue;
        DWORD timeout=700;
        if(setsockopt(connection.value,SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<char*>(&timeout),sizeof(timeout)))continue;
        string data;
        auto deadline=ticks()+1500;
        while(!cancel && data.size()<8192 && data.find("\r\n\r\n")==string::npos && ticks()<deadline){
            char buffer[1536];
            int n=recv(connection.value,buffer,sizeof(buffer),0);
            if(n<=0)break;
            data.append(buffer,n);
        }
        constexpr std::string_view prefix="GET /xmediabar?";
        if(!data.starts_with(prefix) || data.find("\r\nHost: 127.0.0.1:53973\r\n")==string::npos)continue;
        auto end=data.find(" HTTP/",prefix.size());
        if(end==string::npos)continue;
        std::string_view values(data.data()+prefix.size(),end-prefix.size());
        if(query_value(values,"state")!=utf8(state))continue;
        auto code=query_value(values,"code");
        string reply="HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\nCache-Control: no-store\r\n"
                     "Referrer-Policy: no-referrer\r\nConnection: close\r\n\r\n";
        reply+=code?"Return to XMediaBar to complete setup. You can close this tab.":"Authorization was cancelled. You can close this tab.";
        send(connection.value,reply.c_str(),int(reply.size()),0);
        if(!code || cancel)return {};
        return Grant{wide(*code),std::move(verifier)};
    }
    return {};
}
} // namespace mb::oauth
