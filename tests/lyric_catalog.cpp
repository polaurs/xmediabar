// This binary replaces the network transport at link time. All data below
// are labels and timestamps written for the test, never downloaded songs.
#include "lyrics.hpp"
#include "desktop.hpp"
#include "http.hpp"
#include "preferences.hpp"
#include <cstdio>

using namespace mb;
static int n=0;
static vector<Endpoint> calls;
static bool limited=false;
static string cloudHits,libraryHits;
namespace mb {
std::optional<Track> parse_lx(string const&){return {};}
Response request(Endpoint dest,wstring const& path,std::optional<string> body,size_t,const std::atomic<bool>* cancel) {
    if(body || !cancel || *cancel)return {};
    calls.push_back(dest);
    if(limited)return {429,{},15};
    auto data=[](string value)->Response{return {200,{value.begin(),value.end()}};};
    if(dest==Endpoint::Netease && path.starts_with(L"/api/search/get?") && !cloudHits.empty())return data(cloudHits);
    if(dest==Endpoint::Lrclib && path.starts_with(L"/api/search?") && !libraryHits.empty())return data(libraryHits);
    if(dest==Endpoint::Lrclib && path==L"/api/v2/search?track_name=Panel%20test&artist_name=Example")
        return data(R"([{"id":10,"trackName":"Panel test 2","artistName":"Example","duration":305},
        {"id":11,"trackName":"Panel test","artistName":"Example","albumName":"X","duration":31.5,"hasSyncedLyrics":true},
        {"id":11,"trackName":"duplicate"},{"id":12,"trackName":"instrumental","instrumental":true},null])");
    if(dest==Endpoint::Lrclib && path==L"/api/get/11")
        return data(R"({"id":11,"trackName":"Panel test","syncedLyrics":"[00:01.50]Click on the panel"})");
    if(dest==Endpoint::Netease && path.starts_with(L"/api/search/get?"))
        return data(R"({"result":{"songs":[{"id":12,"name":"Panel test","artists":[{"name":"Example"},{"name":"Studio"}],"duration":31500,"album":{"name":"X"}}]}})");
    if(dest==Endpoint::Netease && path.ends_with(L"&id=12"))
        return data(R"({"lrc":{"lyric":"[00:00.00]Panel"},"tlyric":{"lyric":"[00:00.00]Test translation"},"romalrc":{"lyric":"[00:00.00]Test romanization"}})");
    return {404,{}};
}
}
#define CHECK(c) do {++n;if(!(c)){std::fprintf(stderr,"FAIL candidates:%d %s\n",__LINE__,#c);return 1;}}while(0)
int main() {
    Apartment thread;
    CHECK(lyric_key(L"L2301") && lyric_key(L"N1") && !lyric_key(L"L01") && !lyric_key(L"Z1"));
    CHECK(!lyric_key(L"L14/15") && !lyric_key(L"N-20") && !lyric_key(L"N1&foo") && !lyric_key(L""));
    CHECK(!lyric_enabled(0,L'N') && !lyric_enabled(3,L'N') && !lyric_enabled(4,L'L'));
    CHECK(parse_candidates(L'N',"{").empty() && parse_candidates(L'L',R"([{"id":1.1,"trackName":"X"}])").empty());
    auto root=exe_path().parent_path()/L"fixtures"/L"catalog";
    std::atomic<bool> cancel=false;
    LyricQuery q;
    q.track.title=L"Panel test";q.track.artist=L"Example";q.track.duration=31500;
    q.search=true;q.cacheDir=root/L"cache";
    CHECK(find_lyrics(q,cancel).choices.empty() && calls.empty());
    q.provider=1;
    auto choices=find_lyrics(q,cancel).choices;
    CHECK(calls.size()==2 && calls[0]==Endpoint::Lrclib && choices.size()==3);
    CHECK(choices[0].key==L"L11" && choices[0].timed && choices[0].length==31500);
    CHECK(choices[2].key==L"N12" && choices[2].artist==L"Example / Studio" && choices[2].length==31500);
    calls.clear();q.provider=2;
    CHECK(find_lyrics(q,cancel).choices[0].key==L"N12" && calls.front()==Endpoint::Netease);
    calls.clear();q.provider=3;
    CHECK(find_lyrics(q,cancel).choices.size()==2 && calls.size()==1 && calls[0]==Endpoint::Lrclib);
    calls.clear();q.provider=4;
    CHECK(find_lyrics(q,cancel).choices.size()==1 && calls.size()==1 && calls[0]==Endpoint::Netease);
    calls.clear();cancel=true;
    CHECK(find_lyrics(q,cancel).choices.empty() && calls.empty());
    cancel=false;limited=true;
    CHECK(find_lyrics(q,cancel).status.find(L"限流")!=wstring::npos);
    limited=false;calls.clear();q.search=false;q.match=L"L11";q.provider=0;
    CHECK(find_lyrics(q,cancel).doc.lines.empty() && calls.empty());
    q.provider=3;q.force=true;
    auto selected=find_lyrics(q,cancel);
    CHECK(selected.doc.lines.size()==1 && selected.doc.lines[0].start==1500 && calls.size()==1);
    q.force=false;calls.clear();
    CHECK(find_lyrics(q,cancel).doc.lines.size()==1 && calls.empty());
    q.force=true;q.match=L"N12";q.provider=4;
    auto dual=find_lyrics(q,cancel).doc;
    CHECK(dual.lines.size()==1 && dual.lines.front().translation==L"Test translation" &&
          dual.lines.front().roman==L"Test romanization");
    CHECK(managed_cache(L"1234567890abcdef-1.xlyric") && !managed_cache(L"personal.xlyric"));
    CHECK(write_atomic(q.cacheDir/L"personal.xlyric","leave alone"));
    CHECK(write_atomic(q.cacheDir/L"notes.txt","keep"));
    CHECK(!purge_lyric_cache(q.cacheDir));
    CHECK(!fs::exists(q.cacheDir/(q.track.identity()+L"-N12.xlyric")) &&
          !fs::exists(q.cacheDir/(q.track.identity()+L"-L11.xlyric")));
    CHECK(read_file(q.cacheDir/L"personal.xlyric").size()==11 && read_file(q.cacheDir/L"notes.txt").size()==4);
    Preferences first;first.root=root;
    for(int k=0;k<70;++k)first.select_match(hex_id(std::to_wstring(k)),L"L11");
    first.select_match(hex_id(L"69"),L"N12");
    CHECK(first.matches.size()==64 && first.match(hex_id(L"0")).empty() && first.match(hex_id(L"69"))==L"N12");
    CHECK(first.save());Preferences second;second.root=root;second.load();
    CHECK(second.matches==first.matches);
    second.select_match(hex_id(L"69"),{});CHECK(second.matches.size()==63 && second.match(hex_id(L"69")).empty());
    auto config=decode_text(read_file(root/L"settings.json"));
    CHECK(config.find(L"Example")==wstring::npos && config.find(L"Panel test")==wstring::npos);
    // Use previously enabled catalog responses to supplement a missing
    // EndTime. An approximate text match is not enough to time a recording.
    LyricQuery time;
    time.track.title=L"Panel test";time.track.artist=L"Example / Studio";
    time.track.source=L"smtc/cloudmusic.exe";time.track.player=L"网易云音乐";
    time.track.app=L"cloudmusic.exe";time.track.album=L"X";
    time.cacheDir=root/L"clock";time.force=true;
    calls.clear();
    CHECK(!find_lyrics(time,cancel).matchedDuration && calls.empty());
    time.provider=4;
    auto match=find_lyrics(time,cancel);
    CHECK(match.matchedDuration==31500 && match.doc.lines.at(0).end==31500 && calls.size()==2);
    time.force=false;calls.clear();
    CHECK(find_lyrics(time,cancel).matchedDuration==31500 && calls.empty());
    time.match=L"N12";time.selection=choices[2];time.force=true;
    CHECK(find_lyrics(time,cancel).matchedDuration==31500 && calls.size()==1);
    time.force=false;time.selection.reset();calls.clear();
    CHECK(find_lyrics(time,cancel).matchedDuration==31500 && calls.empty());
    time.force=true;time.selection=choices[0];
    CHECK(!find_lyrics(time,cancel).matchedDuration);
    time.selection.reset();time.match.clear();calls.clear();
    time.provider=0;
    CHECK(!find_lyrics(time,cancel).matchedDuration && calls.empty());
    time.cache=false;time.provider=4;
    time.track.album=L"Other";
    match=find_lyrics(time,cancel);
    CHECK(!match.matchedDuration && !match.doc.lines.empty());
    time.track.album=L"X";time.track.artist=L"Example";
    CHECK(!find_lyrics(time,cancel).matchedDuration);
    cloudHits=R"({"result":{"songs":[
        {"id":22,"name":"Panel test","duration":83000,"ar":[{"name":"Example"}],"al":{"name":"Live"}},
        {"id":12,"name":"Panel test","duration":0,"dt":32140,"ar":[{"name":"Example"}],"al":{"name":"X"}}]}})";
    match=find_lyrics(time,cancel);
    CHECK(match.matchedDuration==32140 && !match.doc.lines.empty());
    time.track.album.clear();
    CHECK(!find_lyrics(time,cancel).matchedDuration); // same credits, ambiguous recording
    time.track.album=L"Live";calls.clear();
    match=find_lyrics(time,cancel);
    CHECK(match.matchedDuration==83000 && match.doc.lines.empty() && calls.size()==2);
    time.track.album=L"X";time.track.duration=170000;calls.clear();
    CHECK(!find_lyrics(time,cancel).matchedDuration && calls.size()==1);
    time.track.duration=0;time.provider=3;
    libraryHits=R"([{"trackName":"Panel test","artistName":"Example","albumName":"X","duration":35.75,"syncedLyrics":"[00:02.0]Display"}])";
    CHECK(find_lyrics(time,cancel).matchedDuration==35750);
    libraryHits=R"([{"trackName":"Panel test","artistName":"Example","duration":35,"syncedLyrics":"[00:02]Display"},
        {"trackName":"Panel test","artistName":"Example","duration":77,"syncedLyrics":"[00:02]Other"}])";
    CHECK(!find_lyrics(time,cancel).matchedDuration);
    libraryHits=R"([{"trackName":"Panel test","artistName":"Example","duration":35,"syncedLyrics":"[00:36]Out of range"}])";
    CHECK(!find_lyrics(time,cancel).matchedDuration);
    time.overrideFile=root/L"Clock.lrc";calls.clear();
    CHECK(write_atomic(time.overrideFile,"[length:01:03.50]\n[00:00.00]Start\n[00:45.00]End"));
    match=find_lyrics(time,cancel);
    CHECK(match.matchedDuration==63500 && match.doc.lines.back().end==63500 && calls.empty());
    CHECK(write_atomic(time.overrideFile,"[length:00:10]\n[00:30.00]Mismatch"));
    CHECK(!find_lyrics(time,cancel).matchedDuration && calls.empty());
    CHECK(write_atomic(time.overrideFile,"[00:12]No length\n[00:30]Last instruction"));
    CHECK(!find_lyrics(time,cancel).matchedDuration && calls.empty());
    std::printf("Offline lyric candidates, selection and cache: %d assertions passed\n",n);
    return 0;
}
