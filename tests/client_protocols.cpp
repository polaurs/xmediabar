// Link the production player adapters against an in-memory test transport.
// No HTTP library, credentials, third-party app, or local listening socket.
#include "players.hpp"
#include "desktop.hpp"
#include "artwork.hpp"
#include "http.hpp"
#include "lyrics.hpp"
#include <wincrypt.h>
#include <cstdio>

using namespace mb;
static std::atomic<int> operations=0;
static std::atomic<bool> replaced=false,foreignArt=false,liked=false,ackCollect=true;
static std::atomic<int> pendingLikes=0;
static std::atomic<bool> timedWords=true;
static vector<uint8_t> art;
static string embedded,latest;
static std::mutex logMutex;
static string last() {std::lock_guard lock(logMutex);return latest;}
static Response note(wstring const& path,std::optional<string> const& payload){
    std::lock_guard lock(logMutex);latest=utf8(path)+" "+payload.value_or("");++operations;return {204,{}};
}
static Response json(string const& data){return {200,{data.begin(),data.end()}};}
namespace mb {
wstring process_name(DWORD){std::abort();}
vector<PlayerWindow> player_windows(){std::abort();}
PlayerProcess cloud_process(std::span<const PlayerWindow>){std::abort();}
std::optional<Track> desktop_track(PlayerWindow const&){std::abort();}
bool inspect_window(PlayerWindow const&,Track&){std::abort();}
bool control_window(PlayerWindow const&,Track const&,Request const&){std::abort();}
std::optional<Track> itunes_track(Request const*){std::abort();}
Response request(Endpoint endpoint,wstring const& path,std::optional<string> body,size_t,
                 std::atomic<bool> const* cancel) {
    if(cancel && *cancel)return {};
    if(endpoint==Endpoint::Lx){
        if(body)std::abort();
        if(path.starts_with(L"/status?filter=")) {
            string title=replaced?"Different":"Local test";
            if(pendingLikes>0 && --pendingLikes==0 && ackCollect)liked=true;
            string collect=path.find(L",collect")!=wstring::npos?(liked?"true":"false"):"null";
            return json(R"({"collect":)"+collect+R"(,"name":")"+title+R"(","status":"playing","singer":"Studio","albumName":"UI","duration":60,"progress":12,"playbackRate":1,"picUrl":"data:image/png;base64,)"+embedded+"\"}");
        }
        if(path==L"/collect"){pendingLikes=2;return note(path,body);}
        if(path==L"/uncollect"){liked=false;return note(path,body);}
        if(path==L"/lyric-all" && timedWords)return json(R"({"lyric":"[00:10.00]Choose a button","lxlyric":"[00:10.00]<0,500>Choose <530,350>a button","rlyric":"[00:10.00]Romanization","tlyric":"[00:10.00]Example"})");
        if(path==L"/lyric-all")return json(R"({"lyric":"[00:10.00]Choose a button","rlyric":"[00:10.00]Romanization","tlyric":"[00:10.00]Example"})");
        return note(path,body);
    }
    if(endpoint==Endpoint::Beefweb) {
        if(path.starts_with(L"/api/player?columns=") && !body) {
            string title=replaced?"Different":"Adapter test";
            return json(R"beef({"player":{"activeItem":{"columns":[")beef"+title+
                R"beef(","Studio","UI"],"duration":90,"position":2},"playbackState":"playing","options":[{"id":"playbackOrder","value":0,"enumNames":["Default","Repeat (playlist)","Repeat (track)","Shuffle (tracks)"]}]}})beef");
        }
        if(path==L"/api/artwork/current" && !body)return {200,art};
        return note(path,body);
    }
    if(endpoint==Endpoint::Netease && path.starts_with(L"/api/search/get?")) {
        string url=foreignArt?"https://p1.music.126.net.bad.invalid/bad.jpg":"http://p1.music.126.net/album/test.jpg";
        return json(R"({"result":{"songs":[{"name":"Local test","artists":[{"name":"Studio"}],"duration":60000,"album":{"name":"UI","picUrl":")"+url+R"("}}]}})");
    }
    if(endpoint==Endpoint::Art1 && path==L"/album/test.jpg?param=640y640" && !foreignArt)return {200,art};
    std::abort();
}
}

#define CHECK(c) do {++checks;if(!(c)){std::fprintf(stderr,"FAIL protocol:%d %s\n",__LINE__,#c);return 1;}}while(0)
int main(){
    Apartment thread;
    int checks=0;
    auto file=exe_path().parent_path()/L"fixtures"/L"generated.png";
    art=read_file(file);
    CHECK(!art.empty());
    constexpr auto flags=CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF;
    DWORD len=0;
    CHECK(CryptBinaryToStringA(art.data(),DWORD(art.size()),flags,nullptr,&len)!=0);
    embedded.resize(len);
    CHECK(CryptBinaryToStringA(art.data(),DWORD(art.size()),flags,embedded.data(),&len)!=0);
    embedded.resize(len);
    Players players;Options options;options.desktop=false;options.lx=options.beefweb=true;
    players.configure(options);
    auto until=[](auto condition){
        auto deadline=ticks()+2500;
        do{if(condition())return true;Sleep(10);}while(ticks()<deadline);
        return false;
    };
    CHECK(until([&]{return players.read()->tracks.size()==2;}));
    auto tracks=players.read()->tracks;
    auto beef=tracks[0],lx=tracks[1];
    CHECK(beef.source==L"beefweb" && beef.picture && beef.playing && beef.duration==90000);
    CHECK(lx.source==L"lx" && lx.picture && lx.duration==60000 && lx.position==12000);
    CHECK((beef.caps&Shuffle) && (beef.caps&Repeat) && (beef.caps&Seek));
    auto run=[&](Track const& t,Control op,int value,string const& expected) {
        int before=operations;
        players.queue({op,value,t.source,t.identity()},t);
        return until([&]{return operations==before+1;}) && last()==expected;
    };
    CHECK(run(beef,Control::Toggle,0,"/api/player/play-pause "));
    CHECK(run(beef,Control::Next,0,"/api/player/next "));
    CHECK(run(beef,Control::Previous,0,"/api/player/previous "));
    CHECK(run(beef,Control::Seek,18765,R"(/api/player {"position":18.765})"));
    CHECK(run(beef,Control::Repeat,1,R"(/api/player {"options":[{"id":"playbackOrder","value":2}]})"));
    CHECK(run(beef,Control::Shuffle,1,R"(/api/player {"options":[{"id":"playbackOrder","value":3}]})"));
    CHECK(run(lx,Control::Seek,56789,"/seek?offset=56.789 "));
    CHECK(run(lx,Control::Toggle,0,"/pause "));
    CHECK(run(lx,Control::Next,0,"/skip-next "));
    CHECK(run(lx,Control::Previous,0,"/skip-prev "));
    CHECK((lx.caps&Favorite) && !lx.favorite);
    CHECK(run(lx,Control::Favorite,1,"/collect "));
    CHECK(until([&]{auto s=players.read();return s->tracks.size()==2 && s->tracks[1].favorite &&
        s->notice==L"洛雪音乐已收藏";}));
    CHECK(run(lx,Control::Favorite,0,"/uncollect "));
    CHECK(until([&]{auto s=players.read();return s->tracks.size()==2 && !s->tracks[1].favorite &&
        s->notice==L"洛雪音乐已取消收藏";}));
    ackCollect=false;
    int prior=operations;
    CHECK(run(lx,Control::Favorite,1,"/collect "));
    CHECK(until([&]{return players.read()->notice.starts_with(L"未确认洛雪");}));
    CHECK(!liked && operations==prior+1);
    LyricQuery q;q.track=lx;q.lx=true;std::atomic<bool> cancel=false;
    auto doc=find_lyrics(q,cancel).doc;
    CHECK(doc.lines.size()==1 && doc.lines[0].roman==L"Romanization" && doc.lines[0].translation==L"Example");
    CHECK(doc.syllables && doc.lines[0].text==L"Choose a button" && doc.lines[0].segment(10600).start==10530);
    timedWords=false;doc=find_lyrics(q,cancel).doc;
    CHECK(!doc.syllables && doc.lines.size()==1 && doc.lines[0].text==L"Choose a button");
    ArtQuery artQuery;artQuery.track=lx;artQuery.online=true;
    CHECK(find_artwork(artQuery,cancel).image);
    foreignArt=true;CHECK(!find_artwork(artQuery,cancel).image);
    replaced=true;
    CHECK(find_lyrics(q,cancel).doc.lines.empty());
    int count=operations;
    players.queue({Control::Next,0,lx.source,lx.identity()},lx);
    players.queue({Control::Toggle,0,beef.source,beef.identity()},beef);
    players.queue({Control::Favorite,1,lx.source,lx.identity()},lx);
    CHECK(until([&]{auto s=players.read();return s->tracks.size()==2 && s->tracks[0].title==L"Different" && s->tracks[1].title==L"Different";}));
    players.configure({false,false,false,false,{}});
    CHECK(until([&]{return players.read()->tracks.empty();}));
    players.close();
    CHECK(operations==count);
    std::printf("BeefWeb and LX offline transport, artwork and lyric checks: %d passed\n",checks);
    return 0;
}
