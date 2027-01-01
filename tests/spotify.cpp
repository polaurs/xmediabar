// Link the worker against these fakes only. Neither WinHTTP, browser OAuth,
// nor DPAPI is reached by this executable.
#include "spotify.hpp"
#include <cstdio>

using namespace mb;
static wstring store;
static std::atomic<int> changes=0,queries=0,tokens=0;
static std::atomic<bool> saved=false,otherDevice=false,otherSong=false,limited=false,held=false,entered=false,holdAuth=false;
static Response data(string s) {return {200,{s.begin(),s.end()}};}
namespace mb::oauth {
bool protect(fs::path const&,wstring_view value){store=value;return true;}
wstring unprotect(fs::path const&){return store;}
std::optional<Grant> authorize(wstring const& id,std::atomic<bool> const& cancel) {
    if(!spotify_client(id))return {};
    while(holdAuth && !cancel)Sleep(2);
    if(cancel)return {};
    return Grant{L"fixture%2Fgrant",L"test-verifier"};
}
Response exchange(wstring const& form) {
    ++tokens;
    if(form.starts_with(L"grant_type=authorization_code&code=fixture%2Fgrant&") ||
       (form.starts_with(L"grant_type=refresh_token&") && form.ends_with(L"refresh_token=fixture%2Frenew")))
        return data(R"({"access_token":"fixture-access","token_type":"Bearer","expires_in":3600,"refresh_token":"fixture/renew"})");
    return {400,{}};
}
Response player(wstring const& access) {
    if(access!=L"fixture-access")return {401,{}};
    ++queries;
    if(limited)return {429,{},30};
    entered=true;while(held)Sleep(2);
    string device=otherDevice?"other":"desk",last=otherSong?"M":"L";
    return data(R"({"device":{"id":")"+device+R"(","type":"Computer","name":"Studio","is_active":true},"item":{"name":"Sample","artists":[{"name":"Example"}],"duration_ms":30000,"type":"track","uri":"spotify:track:0123456789ABCDEFGHIJK)"+last+R"("}})");
}
Response library(wstring const& access,wstring const& uri,std::optional<bool> write) {
    if(access!=L"fixture-access" || uri!=L"spotify:track:0123456789ABCDEFGHIJKL")return {403,{}};
    if(write){saved=*write;++changes;return {204,{}};}
    return data(saved?"[true]":"[false]");
}
}
#define CHECK(c) do {++n;if(!(c)){held=false;holdAuth=false;std::fprintf(stderr,"FAIL spotify.cpp:%d %s\n",__LINE__,#c);return 1;}}while(0)
int main() {
    Apartment mainThread{true};
    int n=0;Spotify service;
    Track t;t.source=L"smtc/fixture";t.player=L"Spotify";t.title=L"Sample";t.artist=L"Example";t.duration=30000;
    auto where=exe_path().parent_path()/L"fixtures"/L"mock-spotify";
    auto wait=[&] {
        auto until=ticks()+3500;
        while(ticks()<until) {
            auto s=service.read();
            if(s.revision && !s.working)return s;
            Sleep(5);
        }
        return SpotifyStatus{};
    };
    auto submit=[&](Spotify::Action what,int value=0) {
        service.request(what,value,L"0123456789abcdef0123456789ABCDEF");return wait();
    };
    service.start(where);
    CHECK(wait().revision && !service.read().linked && !queries && !tokens);
    service.watch(t);
    holdAuth=true;
    service.request(Spotify::Authorize,0,L"0123456789abcdef0123456789ABCDEF");
    CHECK(service.read().working);
    service.request(Spotify::Cancel);CHECK(wait().revision && !tokens && !service.read().linked);
    holdAuth=false;
    auto initial=submit(Spotify::Authorize);
    if(!initial.linked)std::fprintf(stderr,"Auth: %s rev %llu %d\n",utf8(initial.info).c_str(),initial.revision,int(tokens));
    CHECK(initial.linked && tokens==1);
    CHECK(!submit(Spotify::Bind).ready && !queries);
    CHECK(submit(Spotify::Inspect).candidate==L"Studio");
    otherDevice=true;
    CHECK(!submit(Spotify::Bind).ready && service.read().device.empty());
    otherDevice=false;
    CHECK(submit(Spotify::Inspect).candidate==L"Studio");
    CHECK(submit(Spotify::Bind).ready && service.read().device==L"Studio" && !service.read().favorite);
    CHECK(submit(Spotify::Save,1).favorite && changes==1);
    CHECK(!submit(Spotify::Save,0).favorite && changes==2);
    otherDevice=true;
    CHECK(!submit(Spotify::Save,1).ready && changes==2);
    otherDevice=false;
    CHECK(submit(Spotify::Check).ready);
    otherSong=true;
    CHECK(!submit(Spotify::Save,1).ready && changes==2);
    otherSong=false;
    CHECK(submit(Spotify::Check).ready);
    held=true;entered=false;
    service.request(Spotify::Save,1);
    for(int a=0;a<500 && !entered;++a)Sleep(3);
    CHECK(entered);
    service.watch({});held=false;
    CHECK(!wait().ready && changes==2);
    service.close();CHECK(!store.empty() && store.find(L"fixture-access")==wstring::npos);
    for(int k=0;k<8;++k) {
        service.start(where);CHECK(wait().linked);
        service.close();
    }
    service.start(where);CHECK(wait().linked);
    service.watch(t);
    CHECK(submit(Spotify::Check).ready && tokens==2);
    limited=true;
    CHECK(!submit(Spotify::Check).ready);
    int count=queries;
    CHECK(!submit(Spotify::Check).ready && queries==count);
    CHECK(!submit(Spotify::Clear).linked);
    service.close();
    std::printf("Spotify worker (offline): %d assertions, 2 intended synthetic mutations\n",n);
    return 0;
}
