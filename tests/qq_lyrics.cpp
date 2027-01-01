// All records are synthetic timed instructions. This target has no network transport.
#include "qq_lyrics.hpp"
#include "http.hpp"
#include "desktop.hpp"
#include "preferences.hpp"
#include "json.hpp"
#include <cstdio>
using namespace mb;
static int checks=0;
static vector<Endpoint> calls;
static int mode=0;
static std::atomic<bool> stop=false;
static bool badRequest=false;
static string reply;
#define CHECK(c) do {++checks;if(!(c)){std::fprintf(stderr,"FAIL qq:%d %s\n",__LINE__,#c);return 1;}}while(0)
namespace mb {
std::optional<Track> parse_lx(string const&){return {};}
Response request(Endpoint host,wstring const& path,std::optional<string> body,size_t limit,std::atomic<bool> const* cancel){
    auto ok=[](string s)->Response{return {200,{s.begin(),s.end()}};};
    if(!cancel || *cancel || limit>3*1024*1024){badRequest=true;return {};}
    calls.push_back(host);
    if(mode==20 && host==Endpoint::Netease){
        if(path.starts_with(L"/api/search/get?"))return ok(R"({"result":{"songs":[{"id":401,"name":"Panel Test","duration":90350,"artists":[{"name":"Example、Studio"}]}]}})");
        if(path.ends_with(L"&id=401"))return ok(R"({"lrc":{"lyric":"[00:00.00]本机自动切换测试"}})");
        badRequest=true;return {};
    }
    if(host==Endpoint::Netease || host==Endpoint::Lrclib)return {404,{}};
    if(host==Endpoint::QQSuggestions){
        if(!path.starts_with(L"/splcloud/fcgi-bin/smartbox_new.fcg?format=json&key=") ||
           path.find(L"Panel%20Test")==wstring::npos || body || path.find(L"secret")!=wstring::npos)badRequest=true;
        if(mode==1)return {429,{},8};
        if(mode==2)return ok(R"({"code":0,"data":{"song":{"itemlist":[]}}})");
        if(mode==3)stop=true;
        if(mode==4)return ok("bad");
        if(mode==5)return {403,{}};
        if(mode==6 && path.ends_with(L"Example"))return ok(R"({"code":0,"data":{}})");
        return ok(R"json({"code":0,"data":{"song":{"itemlist":[
            {"id":"101","name":"Panel Test (Live)","singer":"Example"},
            {"id":102,"name":"Panel Test","singer":"Example & Studio"},
            {"id":103,"name":"Panel Test","singer":"Example X"},
            {"id":"102","name":"duplicate"},{"id":"109&x","name":"invalid"},
            {"id":0},{"id":1.3,"name":"invalid"},{"id":4294967296,"name":"invalid"},null]}}})json");
    }
    if(host!=Endpoint::QQCatalog || path!=L"/cgi-bin/musicu.fcg" || !body ||
       body->find("secret")!=body->npos || body->find("Test")!=body->npos ||
       body->find("qrc")!=body->npos || body->find("cookie")!=body->npos) {badRequest=true;return {};}
    auto doc=parse_json(*body);auto first=object(doc,L"req_0");auto param=object(first,L"param");
    if(str(first,L"method")==L"get_song_detail_yqq"){
        if(mode==10){
            if(number(param,L"song_id")!=102 && number(param,L"song_id")!=100 &&
               str(param,L"song_mid")!=L"XMB00000000001" && str(param,L"song_mid")!=L"XMB00000000002")badRequest=true;
            return ok(R"({"code":0,"req_0":{"code":0,"data":{"track_info":{"id":102,"mid":"XMB00000000001","name":"Example","interval":90}}}})");
        }
        if(str(first,L"module")!=L"music.pf_song_detail_svr" || number(param,L"song_id")!=101 ||
           number(object(object(doc,L"req_2"),L"param"),L"song_id")!=103 || object(doc,L"req_3"))badRequest=true;
        if(mode==7)return {503,{}};
        if(mode>=11){
            auto alternate=mode==12?"Other release":"UI Tests";
            auto length=mode==13?94:90;
            auto name=mode==14?"Panel Test (Live)":"Panel Test";
            return ok(string(R"json({"code":0,
                "req_0":{"code":0,"data":{"track_info":{"id":101,"title":"Panel Test (Live)","interval":90}}},
                "req_1":{"code":0,"data":{"track_info":{"id":102,"name":"Panel Test","album":{"name":"UI Tests"},"singer":[{"name":"Studio"},{"name":"Example"}],"interval":90}}},
                "req_2":{"code":0,"data":{"track_info":{"id":103,"name":")json")+name+
                R"json(","album":{"name":")json"+alternate+R"json("},"singer":[{"name":"Example"},{"name":"Studio"}],"interval":)json"+
                std::to_string(length)+"}}}}");
        }
        return ok(R"json({"code":0,
         "req_2":{"code":0,"data":{"track_info":{"id":103,"name":"Panel Test","singer":[{"name":"Example X"}],"interval":90}}},
         "req_0":{"code":0,"data":{"track_info":{"id":101,"name":"Panel Test","title":"Panel Test (Live)","singer":[{"name":"Example"}],"interval":90}}},
         "req_1":{"code":0,"data":{"track_info":{"id":102,"name":"Panel Test","album":{"name":"UI Tests"},"singer":[{"name":"Studio"},{"name":"Example"}],"interval":90}}}
        })json");
    }
    if(mode>=11 && number(param,L"songID")==103)
        return ok(R"({"code":0,"req_0":{"code":0,"data":{"songID":103,"lrc":"[00:00.00]备用测试说明"}}})");
    if(str(first,L"method")!=L"GetPlayLyricInfo" || str(first,L"module")!=L"music.musichallSong.PlayLyricInfo" ||
       number(param,L"trans")!=1 || number(param,L"roma")!=1 || number(param,L"songID")!=102)badRequest=true;
    if(mode==8)return {403,{}};
    if(mode==9)stop=true;
    if(!reply.empty())return ok(reply);
    return ok(R"({"code":0,"req_0":{"code":0,"data":{"songID":102,
       "lyric":"[00:00.00]静音测试\n[00:12.00]选择面板\n[00:20.00]继续测试",
       "trans":"[00:12.00]Choose a panel","roma":"[00:12.00]Panel roman"}}})");
}
}

int main() {
    Apartment apt;
    LyricQuery q;
    q.track.title=L"Panel Test";q.track.artist=L"Example、Studio";q.track.album=L"UI Tests";
    q.track.duration=90350;q.track.source=L"smtc/qqmusic.exe";q.track.app=L"QQMusic.exe";
    q.provider=7;q.cache=false;
    CHECK(lyric_key(L"Q102") && !lyric_key(L"Q01") && !lyric_key(L"Q1.1"));
    CHECK(lyric_label(L"Q102")==L"QQ 音乐  ·  102");
    for(int i=0;i<=4;i++)CHECK(!lyric_enabled(i,L'Q'));
    CHECK(lyric_enabled(6,L'Q') && !lyric_enabled(6,L'N') && !lyric_enabled(6,L'L'));
    CHECK(lyric_order(5)==L"QNL" && lyric_order(999).empty());
    CHECK(qq::reference(L"102")==L"Q102" && qq::reference(L"4294967296").empty());
    CHECK(qq::reference(L"https://y.qq.com/n/ryqq/songDetail/XMB00000000001?token=secret")==L"MXMB00000000001");
    CHECK(qq::reference(L"https://y.qq.com/n/yqq/song/XMB00000000001.html")==L"MXMB00000000001");
    CHECK(qq::reference(L"https://y.qq.com/n/ryqq/songDetail/102?ref=secret")==L"Q102");
    for(auto invalid:{L"Q102",L"qq.com/x",L"https://y.qq.com.example.com/n/ryqq/songDetail/102",
                      L"https://y.qq.com/n/ryqq/songDetail/102/other",L"102&arg=other",L"XMB00000000001",L"0000123"})
        CHECK(qq::reference(invalid).empty());
    q.search=true;q.qqReference=L"MXMB00000000001";mode=10;
    auto direct=find_lyrics(q,stop);
    CHECK(direct.choices.size()==1 && direct.choices[0].key==L"Q102" && calls.size()==1 && !badRequest);
    q.qqReference=L"Q102";CHECK(find_lyrics(q,stop).choices.size()==1);
    q.qqReference=L"Q100";CHECK(find_lyrics(q,stop).choices.empty());
    q.qqReference=L"MXMB00000000002";CHECK(find_lyrics(q,stop).choices.empty());
    q.qqReference=L"Q102";q.provider=4;calls.clear();CHECK(find_lyrics(q,stop).choices.empty() && calls.empty());
    q.search=false;q.qqReference.clear();q.provider=7;mode=0;
    CHECK(track_provider(7,q.track)==6);
    auto original=q.track;
    q.track.source=L"title/qqmusic.exe";q.match=L"Q102";
    CHECK(track_provider(7,q.track)==0 && find_lyrics(q,stop).doc.lines.empty() && calls.empty());
    q.track.source=L"smtc/notqq";q.track.app=L"Example.exe";
    CHECK(find_lyrics(q,stop).doc.lines.empty() && calls.empty());
    q.search=true;CHECK(find_lyrics(q,stop).choices.empty() && calls.empty());
    q.match.clear();q.track=original;
    auto songs=find_lyrics(q,stop).choices;
    CHECK(calls.size()==2 && calls[0]==Endpoint::QQSuggestions && calls[1]==Endpoint::QQCatalog && !badRequest);
    CHECK(songs.size()==3 && songs.front().key==L"Q102" && songs.front().length==90000);
    CHECK(songs.front().album==L"UI Tests" && songs.front().artist==L"Studio / Example");
    CHECK(qq::choose(q.track,songs)==L"Q102");
    q.track.artist=L"Example";CHECK(qq::choose(q.track,songs)==L"Q102");
    q.track.title=L"Panel Test（LIVE）";CHECK(qq::choose(q.track,songs)==L"Q101");
    q.track.title=L"Panel Test";q.track.artist=L"Example Y";CHECK(qq::choose(q.track,songs).empty());
    q.track=original;q.track.duration=96200;CHECK(qq::choose(q.track,songs).empty());
    q.track=original;q.track.artist.clear();CHECK(qq::choose(q.track,songs)==L"Q102");
    q.track.album.clear();CHECK(qq::choose(q.track,songs).empty());
    q.track=original;
    auto copy=songs.front();copy.key=L"Q114";songs.push_back(copy);
    CHECK(qq::choose(q.track,songs).empty());
    songs.pop_back();
    q.track.title=L"Panel Test（面板测试）";CHECK(qq::choose(q.track,songs)==L"Q102");
    q.track.title=L"Panel Test（合唱版）";CHECK(qq::choose(q.track,songs).empty());
    q.track.title=L"Panel Test（现场）";CHECK(qq::choose(q.track,songs).empty());
    q.track=original;
    q.search=false;calls.clear();
    auto doc=find_lyrics(q,stop).doc;
    CHECK(doc.source==L"QQ 音乐" && doc.identity==q.track.identity() && doc.lines.size()==3 && doc.index(12100)==1);
    CHECK(doc.lines[1].translation==L"Choose a panel" && doc.lines[1].roman==L"Panel roman");
    CHECK(calls.size()==3 && !badRequest);
    calls.clear();q.provider=6;q.match=L"Q102";
    reply=R"({"code":0,"req_0":{"code":0,"data":{"lyric":"WzAwOjAxLjAwXVRlc3Q=","trans":"broken"}}})";
    doc=find_lyrics(q,stop).doc;
    CHECK(calls.size()==1 && doc.lines.size()==1 && doc.lines[0].text==L"Test" && doc.lines[0].start==1000 && doc.lines[0].translation.empty());
    reply=R"json({"code":0,"req_0":{"code":0,"data":{"lrc":"[1000,2000]本(1000,900)机(1900,1100)"}}})json";
    doc=find_lyrics(q,stop).doc;CHECK(doc.syllables && doc.lines.front().text==L"本机");
    reply=R"({"code":0,"req_0":{"code":0,"data":{"lyric":"[00:01.00]Test","songID":123}}})";
    CHECK(find_lyrics(q,stop).doc.lines.empty());
    for(auto text:{"binary","0000FF008899AABB","<html>","[ti:metadata]","///=","AAECAA=="}) {
        reply=string(R"({"code":0,"req_0":{"code":0,"data":{"lyric":")")+text+R"("}}})";
        CHECK(find_lyrics(q,stop).doc.lines.empty());
    }
    reply.clear();
    mode=8;CHECK(find_lyrics(q,stop).status.find(L"未开放")!=wstring::npos);
    mode=9;CHECK(find_lyrics(q,stop).doc.lines.empty() && stop.load());
    stop=false;mode=0;
    auto root=exe_path().parent_path()/L"fixtures"/L"qq";
    q.cacheDir=root/L"cache";q.cache=true;q.force=true;
    CHECK(!find_lyrics(q,stop).doc.lines.empty());
    q.force=false;calls.clear();
    CHECK(find_lyrics(q,stop).doc.source==L"QQ 音乐 · 缓存" && calls.empty());
    CHECK(managed_cache(q.cacheDir/(q.track.identity()+L"-Q102.xlyric")) && managed_cache(L"1234567890abcdef-6.xlyric"));
    CHECK(!managed_cache(L"1234567890abcdef-7.xlyric") && !purge_lyric_cache(q.cacheDir));
    q.provider=0;CHECK(find_lyrics(q,stop).doc.lines.empty() && calls.empty());
    q.provider=7;q.match.clear();q.cache=false;
    q.folder=root/L"local";
    CHECK(write_atomic(q.folder/L"Panel Test.lrc","[00:00.00]Local"));
    CHECK(find_lyrics(q,stop).local && calls.empty());
    q.folder.clear();
    q.cache=true;q.force=true;calls.clear();
    CHECK(find_lyrics(q,stop).doc.lines.size()==3 && calls.size()==3);
    q.force=false;calls.clear();CHECK(find_lyrics(q,stop).doc.lines.size()==3 && calls.empty());
    q.track.duration=180000;
    CHECK(find_lyrics(q,stop).doc.lines.empty() && calls.size()==2);
    q.track=original;q.cache=false;CHECK(!purge_lyric_cache(q.cacheDir));
    for(auto code:{1,2,3,4,5,7}){
        calls.clear();mode=code;
        auto result=find_lyrics(q,stop);
        CHECK(result.doc.lines.empty() && !calls.empty() && calls.size()<=2);
        if(mode==1)CHECK(result.status.find(L"限流")!=wstring::npos);
        if(mode==3)CHECK(stop && calls.size()==1);
        stop=false;
    }
    calls.clear();mode=6;
    CHECK(find_lyrics(q,stop).doc.lines.size()==3 && calls.size()==4);
    mode=2;q.provider=5;calls.clear();find_lyrics(q,stop);
    CHECK(calls.size()>=4 && calls[2]==Endpoint::Netease && calls.back()==Endpoint::Lrclib);
    calls.clear();stop=true;CHECK(find_lyrics(q,stop).doc.lines.empty() && calls.empty());
    Preferences p;p.root=root;p.pinned=QQSessionPin;p.set(L"sourceOrder",7);p.select_match(original.identity(),L"Q102");
    CHECK(p.save());
    Preferences loaded;loaded.root=root;loaded.load();
    CHECK(loaded.pinned==QQSessionPin && loaded.get(L"sourceOrder")==7 && loaded.match(original.identity())==L"Q102");
    // Exhaust the three tag positions, eight masks and three privacy scopes.
    auto other=original;other.source=L"smtc/other";other.app=L"Other";
    auto cloud=other;cloud.source=L"smtc/cloudmusic.exe";cloud.app=L"CloudMusic.exe";
    auto qqWindow=original;qqWindow.source=L"title/qqmusic.exe";qqWindow.app=L"QQMusic.exe";
    auto cloudWindow=cloud;cloudWindow.source=L"title/cloudmusic.exe";
    Preferences saved;saved.root=root/L"priority";
    CHECK(!saved.get(L"preferPlayer"));
    wstring permutation=L"LNQ";
    std::set<int> uniqueOrders;
    do {
        for(int mask=0;mask<8;++mask)for(int scope=0;scope<3;++scope) {
            LyricPriority selected{permutation,mask,scope};
            wstring expected;
            for(auto c:permutation)if(scope && (mask&(c==L'Q'?1:c==L'N'?2:4)))expected+=c;
            auto code=selected.setting(),plain=track_provider(code,original);
            CHECK(lyric_order(plain)==expected);
            CHECK(track_provider(code,other)==(scope==2?plain:0));
            CHECK(qq_scope(code)==(scope==1 && mask));
            auto verifyPlayer=[&](Track const& player,wchar_t name,bool eligible) {
                auto copy=selected;
                int first=copy.preferred(player);
                auto effective=copy.setting(first);
                auto ordered=eligible?expected:wstring{};
                auto found=ordered.find(name);
                if(found!=wstring::npos)std::rotate(ordered.begin(),ordered.begin()+found,ordered.begin()+found+1);
                return (first==(found==wstring::npos?-1:name==L'Q'?0:1)) && copy==selected &&
                    qq_scope(code)==qq_scope(effective) && lyric_order(track_provider(effective,player))==ordered;
            };
            CHECK(verifyPlayer(original,L'Q',true));
            CHECK(verifyPlayer(cloud,L'N',scope==2));
            CHECK(verifyPlayer(qqWindow,L'Q',scope==2));
            CHECK(verifyPlayer(cloudWindow,L'N',scope==2));
            CHECK(verifyPlayer(other,L'?',scope==2));
            uniqueOrders.insert(plain);
            saved.set(L"preferPlayer",(mask+scope)%2);
            saved.priority=selected;saved.changed();CHECK(saved.save());
            Preferences reopened;reopened.root=saved.root;reopened.load();
            CHECK(reopened.priority==selected && reopened.get(L"sourceOrder")==code);
            CHECK(reopened.get(L"preferPlayer")==(mask+scope)%2);
            const auto disk=parse_json(utf8(decode_text(read_file(saved.root/L"settings.json"))));
            CHECK(number(object(disk,L"options"),L"sourceOrder")== (code<=7?code:0));
        }
    } while(std::next_permutation(permutation.begin(),permutation.end()));
    CHECK(uniqueOrders.size()==16);
    for(int code=0;code<=7;++code) {
        CHECK(write_atomic(saved.root/L"settings.json","{\"options\":{\"sourceOrder\":"+std::to_string(code)+"}}"));
        Preferences legacy;legacy.root=saved.root;legacy.load();
        CHECK(legacy.get(L"sourceOrder")==code && legacy.priority.valid() && !legacy.get(L"preferPlayer"));
    }
    for(auto bad:{R"({"tags":"QQQ","scope":2,"checked":1})",R"({"tags":"QNL","scope":2,"checked":8})",
                  R"({"tags":"QNL","scope":1.5,"checked":7})"}) {
        CHECK(write_atomic(saved.root/L"settings.json",string("{\"lyricPriority\":")+bad+"}"));
        Preferences invalid;invalid.root=saved.root;invalid.load();
        CHECK(!invalid.get(L"sourceOrder"));
    }
    stop=false;mode=2;
    q={};q.track=original;q.cache=false;
    auto orderOfCalls=[](){
        wstring order;
        for(auto host:calls){
            auto id=(host==Endpoint::QQSuggestions || host==Endpoint::QQCatalog)?L'Q':
                host==Endpoint::Netease?L'N':host==Endpoint::Lrclib?L'L':L'?';
            if(order.empty() || order.back()!=id)order+=id;
        }
        return order;
    };
    for(auto provider:uniqueOrders) {
        auto expected=lyric_order(provider);
        CHECK(managed_cache(L"1234567890abcdef-"+std::to_wstring(provider)+L".xlyric")==bool(provider));
        for(bool search:{false,true}){
            q.search=search;q.provider=provider;calls.clear();find_lyrics(q,stop);
            CHECK(orderOfCalls()==expected);
            q.provider=provider+qqScopeBit;q.track=other;calls.clear();find_lyrics(q,stop);
            CHECK(calls.empty());
            q.track=original;find_lyrics(q,stop);
            CHECK(orderOfCalls()==expected);
        }
    }
    CHECK(!managed_cache(L"1234567890abcdef-08.xlyric") && !managed_cache(L"1234567890abcdef-17.xlyric"));
    mode=0;q.provider=16;q.search=false;calls.clear();
    CHECK(find_lyrics(q,stop).doc.lines.size()==3 && calls.size()==3 && calls.front()==Endpoint::QQSuggestions);
    // The recording identity is intentionally identical across both sessions.
    // Automatic cache entries follow the effective order, not the saved tag row.
    {
        LyricPriority pair{L"QNL",3,LyricPriority::All};
        LyricQuery same=q;
        same.cacheDir=root/L"players";same.cache=true;same.force=false;
        CHECK(!purge_lyric_cache(same.cacheDir)); // A previous fixture run may have stopped mid-test.
        same.provider=pair.setting(pair.preferred(same.track));calls.clear();
        CHECK(find_lyrics(same,stop).doc.source==L"QQ 音乐" && calls.size()==3);
        mode=20;same.track=cloud;calls.clear();
        CHECK(same.track.identity()==original.identity());
        same.provider=pair.setting(pair.preferred(same.track));
        CHECK(find_lyrics(same,stop).doc.source==L"网易云音乐" && calls.size()==2 && orderOfCalls()==L"N");
        calls.clear();
        CHECK(find_lyrics(same,stop).doc.source==L"网易云音乐 · 缓存" && calls.empty());
        same.track=original;same.provider=pair.setting(pair.preferred(same.track));
        CHECK(find_lyrics(same,stop).doc.source==L"QQ 音乐 · 缓存" && calls.empty());
        pair.scope=LyricPriority::QQOnly;same.track=cloud;same.provider=pair.setting(pair.preferred(same.track));
        CHECK(find_lyrics(same,stop).doc.lines.empty() && calls.empty());
        pair.scope=LyricPriority::All;same.provider=pair.setting(pair.preferred(same.track));
        mode=0;same.force=true;
        CHECK(find_lyrics(same,stop).doc.source==L"QQ 音乐" && orderOfCalls()==L"NQ");
        CHECK(calls.size()==4 && calls[0]==Endpoint::Netease && calls[1]==Endpoint::QQSuggestions &&
              calls[2]==Endpoint::QQCatalog && calls[3]==Endpoint::QQCatalog);
        CHECK(!purge_lyric_cache(same.cacheDir));
    }
    mode=11;q.provider=7;calls.clear();
    reply=R"({"code":0,"req_0":{"code":0,"data":{"songID":102,"lyric":""}}})";
    auto fallback=find_lyrics(q,stop).doc;
    CHECK(calls.size()==4 && fallback.lines.size()==1 && fallback.lines.front().text==L"备用测试说明");
    q.track.artist=L"Example";calls.clear();CHECK(find_lyrics(q,stop).doc.lines.size()==1 && calls.size()==4);
    q.track=original;q.match=L"Q102";calls.clear();
    CHECK(find_lyrics(q,stop).doc.lines.empty() && calls.size()==1);
    q.match.clear();
    for(int variation:{12,13,14}){
        mode=variation;calls.clear();
        CHECK(find_lyrics(q,stop).doc.lines.empty() && calls.size()==3);
    }
    mode=11;q.track.duration=0;calls.clear();
    CHECK(find_lyrics(q,stop).doc.lines.empty() && calls.size()==2);
    q.track=original;
    for(auto denied:{R"({"code":0,"req_0":{"code":403,"data":{}}})",
                     R"({"code":0,"req_0":{"code":0,"data":{"songID":102,"lyric":{} }}})",
                     R"({"code":0,"req_0":{"code":0,"data":{"songID":102,"lyric":"0000FF008899AABB"}}})",
                     R"({"code":0,"req_0":{"code":0,"data":{"songID":999,"lyric":""}}})"}) {
        calls.clear();reply=denied;
        CHECK(find_lyrics(q,stop).doc.lines.empty() && calls.size()==3);
    }
    CHECK(!badRequest);
    std::printf("Offline QQ Music SMTC policy, text and catalog: %d assertions passed\n",checks);
    return 0;
}
