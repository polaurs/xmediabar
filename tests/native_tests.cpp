#include "common.hpp"
#include "lyrics.hpp"
#include "desktop.hpp"
#include "preferences.hpp"
#include "audio.hpp"
#include "placement.hpp"
#include "spotify.hpp"
#include "artwork.hpp"
#include <cstdio>

using namespace mb;
static int assertions=0;
#define CHECK(c) do {++assertions; if (!(c)) {std::fprintf(stderr,"FAIL %s:%d %s\n",__FILE__,__LINE__,#c); return false;}} while(0)
static bool clock_tests() {
    PlaybackClock clock;
    Track track;
    track.source=L"smtc/a";track.title=L"Clock A";track.playing=true;
    CHECK(track.time(78500000)==0);
    auto tick=[&](Tick now,TimelineSample sample,bool playing=true,double rate=1.,
                  Track const* desktop=nullptr,wstring title=L"Clock A",wstring source=L"smtc/a"){
        Track next;
        next.title=title;next.source=source;next.playing=playing;next.rate=rate;next.caps=Toggle|Seek;
        if(desktop)next.desktopCaps=desktop->desktopCaps;
        clock.apply(next,track,sample,desktop,now);
        track=std::move(next);
    };
    tick(1000,{244000,310000,0,1});
    CHECK(track.position==244000 && track.duration==310000 && (track.caps&Seek));
    for(int n=1;n<=24;++n) {
        tick(1000+n*150,{244000,n%2?0:310000,0,n+1});
        CHECK(track.position==244000+n*150 && track.duration==310000 && bool(track.caps&Seek)==!(n%2));
    }
    tick(5000,{});
    CHECK(track.position==248000 && track.duration==310000 && !(track.caps&Seek));
    tick(6000,{0,0,0,30});
    CHECK(track.position==249000 && track.duration==310000);
    tick(7000,{244000,0,0,31},false);
    CHECK(track.position==250000 && track.time(15000)==250000 && clock.gaps==3);
    tick(15000,{244000,310000,14000,1},true,1.5);
    CHECK(track.position==250000 && track.time(17000)==253000 && !clock.gaps);
    tick(17000,{244000,310000,0,32},true,1.5);
    CHECK(track.position==253000);
    clock.seek(244000,17005);
    tick(17100,{244000,310000,0,32});
    CHECK(track.position==253150);
    tick(17200,{244000,310000,0,33});
    CHECK(track.position==244000);
    tick(18000,{265000,315000,500,34});
    CHECK(track.position==265500 && track.duration==315000);
    tick(19000,{9000,315000,0,35});
    CHECK(track.position==9000);
    tick(20000,{0,315000,0,36});
    CHECK(track.position==0);
    tick(335000,{0,315000,0,37});
    CHECK(track.position==0);
    tick(336000,{},true,1.,nullptr,L"Clock B");
    CHECK(!track.duration && !track.sampled && track.time(340000)==0);
    tick(337000,{8000,0,0,38},true,1.,nullptr,L"Clock B");
    CHECK(!track.duration && track.time(338000)==9000 && !(track.caps&Seek));
    tick(338000,{8000,89000,0,39},true,1.,nullptr,L"Clock B");
    CHECK(track.duration==89000 && track.position==9000);
    tick(339000,{},true,1.,nullptr,L"Clock B",L"smtc/b");
    CHECK(!track.duration && !track.position);
    tick(340000,{21000,75000,0,40});
    clock={}; // new session with the same app ID and song
    tick(341000,{});
    CHECK(!track.duration && !track.position);
    Track desk;
    desk.duration=80000;desk.desktopCaps=Seek;
    tick(342000,{10000,0,0,41},true,1.,&desk);
    CHECK(!track.duration && track.position==10000 && !(track.caps&Seek));
    desk.sampled=342900;desk.position=11000;
    tick(343000,{},true,1.,&desk);
    CHECK(track.duration==80000 && (track.caps&Seek) && track.position==11000);
    CHECK(track.durationSource==DurationSource::Desktop && track.reported_duration()==80000);
    desk.sampled=344000;
    tick(344000,{},true,1.,&desk);
    CHECK(track.position==12000);
    tick(350000,{},true,1.,&desk);
    CHECK(track.duration==80000 && track.position==18000 && !(track.caps&Seek));
    tick(351000,{INT_MAX,80000,0,42});
    CHECK(track.position==19000);
    clock={};
    desk.sampled=351200;
    tick(352000,{0,0,3800000,43},true,1.,&desk);
    CHECK(!track.duration && !(track.caps&Seek) && track.position==0);
    tick(353000,{0,0,0,44});
    CHECK(track.position==1000 && !track.duration);
    tick(354000,{0,91000,0,45});
    CHECK(track.position==2000 && track.duration==91000 && (track.caps&Seek));
    tick(355000,{15000,91000,0,46});
    CHECK(track.position==15000);
    // CloudMusic may report the same raw time throughout multiple plays,
    // or publish a temporary all-zero range as it restarts the same song.
    clock={};track={};
    auto cycle=[&](Tick now, TimelineSample sample, int mode=1, bool playing=true, double rate=1.,int hint=0,bool known=false){
        Track next;next.source=L"smtc/cloudmusic";next.player=L"网易云音乐";
        next.title=L"Loop fixture";next.artist=L"Studio";next.playing=playing;
        next.repeat=mode;next.repeatKnown=known;next.rate=rate;next.caps=Toggle|Seek;
        clock.apply(next,track,sample,nullptr,now,hint);
        track=std::move(next);
    };
    cycle(1000,{59000,60000,0,1});
    CHECK(track.time(2350)==350 && track.time(122350)==350);
    cycle(2350,{59000,60000,0,2});
    CHECK(track.position==350);
    cycle(2450,{0,0,0,3});
    CHECK(track.position<600 && track.duration==60000 && !(track.caps&Seek));
    cycle(2900,{0,0,0,4});
    CHECK(track.position>=450 && track.position<1000);
    cycle(3500,{1200,60000,0,5},1,false);
    CHECK(track.position==1200 && track.time(80500)==1200);
    cycle(80500,{1200,60000,0,6},1,true,1.5);
    CHECK(track.time(120500)==1200);
    cycle(120500,{1200,60000,0,7},1,true,1.5);
    CHECK(track.position==1200);
    cycle(121000,{59800,60000,0,8});
    cycle(121130,{0,0,0,9});
    CHECK(track.position==0 && track.duration==60000 && track.time(121300)==170);
    cycle(121400,{0,0,0,10});
    CHECK(track.position==270);
    cycle(122000,{53000,60000,0,11},2);
    CHECK(track.time(135000)==60000);
    cycle(135000,{0,0,0,12},2);
    CHECK(track.position==0 && track.time(135150)==150);
    clock={};
    cycle(140000,{41000,0,0,21});
    cycle(140800,{0,0,0,22});
    CHECK(!track.duration && !track.position && track.time(141000)==200);
    cycle(141100,{0,0,0,23});
    CHECK(track.position==300);
    // An end-time correction may cross the old estimate between two polls.
    clock={};
    cycle(150000,{59000,0,0,1},1,true,1.,60000);
    CHECK(track.duration==60000 && track.durationSource==DurationSource::Metadata && !(track.caps&Seek));
    CHECK(!track.reported_duration());
    cycle(151200,{59000,62000,0,2},1,true,1.,60000);
    CHECK(track.position==60200 && track.duration==62000 && track.durationSource==DurationSource::Player);
    cycle(151600,{59000,0,0,3},1,true,1.,60000);
    CHECK(track.position==60600 && track.duration==62000 && !(track.caps&Seek));
    // Sustained, timestamped empty ranges do not signal an early restart.
    cycle(151750,{0,0,0,4});
    cycle(152400,{0,0,0,5});
    CHECK(track.position==61400);
    cycle(153250,{0,0,0,6});
    CHECK(track.position==250 && track.time(153500)==500);
    // A same-song publication can be the only replay signal, with a frozen
    // non-zero position and no usable repeat mode.
    clock={};
    cycle(160000,{51000,60000,0,1},0);
    cycle(161000,{51000,60000,0,1,0,true},0);
    CHECK(track.position==52000);
    cycle(169100,{51000,60000,0,1,0,true},0);
    CHECK(!track.position && track.time(169200)==100);
    cycle(169350,{51000,60000,0,1},0);
    CHECK(track.position==250);
    // A moving buffer boundary must not supply a clock or seek permission.
    clock={};
    cycle(180000,{13000,0,0,10,20000});
    cycle(180500,{13000,0,0,11,25000});
    CHECK(!track.duration && !(track.caps&Seek));
    cycle(181000,{13000,0,0,12,72000});
    CHECK(!track.duration);
    cycle(181650,{13000,0,0,13,72000});
    CHECK(track.duration==72000 && track.durationSource==DurationSource::SeekLimit && !(track.caps&Seek));
    cycle(181850,{0,0,0,14});
    CHECK(track.duration==72000 && track.position==14850 && !(track.caps&Seek));
    cycle(182000,{13000,0,0,14,72000},1,true,1.,78000);
    CHECK(track.duration==78000 && track.durationSource==DurationSource::Metadata && !(track.caps&Seek));
    cycle(182500,{13000,0,0,15,72000},1,true,1.,0);
    CHECK(track.duration==72000 && track.position==15500);
    cycle(183000,{13000,79500,0,16,72000},1,true,1.,78000);
    CHECK(track.duration==79500 && track.durationSource==DurationSource::Player && (track.caps&Seek));
    clock={};
    cycle(190000,{13000,0,0,17,12000},1,true,1.,12000);
    cycle(191000,{13000,0,0,18,12000},1,true,1.,12000);
    CHECK(!track.duration && track.position==14000);
    cycle(192000,{13000,0,0,19,0},1,true,1.,60000);
    cycle(193000,{13000,0,0,20,0},1,true,1.,0);
    CHECK(!track.duration && !(track.caps&Seek)); // provider disabled
    cycle(194000,{13000,0,0,21,20000});
    cycle(195000,{13000,0,0,22,20000});
    CHECK(track.duration==20000 && !(track.caps&Seek));
    cycle(196000,{20100,0,0,23});
    CHECK(!track.duration && track.position==20100); // player moved beyond an estimated limit
    cycle(197000,{21000,0,0,24,76000});
    cycle(198000,{21000,0,0,25,76000});
    CHECK(track.duration==76000);
    tick(199000,{0,0,0,26},true,1.,nullptr,L"Next recording",L"smtc/cloudmusic");
    CHECK(!track.duration && !track.position);
    // Desktop CloudMusic with no SMTC repeat, position, stamp or seek range.
    // Grace at the end of the song must not add a second to every lap.
    clock={};track={};
    auto missing=[&](Tick ms,bool playing=true,double rate=1.,int hint=205000){
        cycle(ms,{0,0,-1,0},0,playing,rate,hint);
    };
    missing(1000,true,1.,0);
    missing(1800);
    CHECK(track.position==800 && track.can_align() && !track.repeat && !(track.caps&(Seek|Repeat)));
    missing(206150);
    CHECK(track.position==205000 && !track.estimatedLoops);
    missing(207000);
    missing(207450);
    CHECK(track.position==1450 && track.estimatedLoops==1);
    CHECK(track.time(411250)==250);
    missing(411320);
    CHECK(track.position==320 && track.estimatedLoops==2);
    missing(412810);
    CHECK(track.position==1810 && track.estimatedLoops==2);
    missing(1040800);
    CHECK(track.position==14800 && track.estimatedLoops==5);
    missing(1041800,false);
    missing(1241800,false);
    CHECK(track.position==15800 && track.time(1242800)==15800);
    missing(1241800,true,2.);
    missing(1337800,true,2.);
    CHECK(track.position==2800 && track.estimatedLoops==6);
    CHECK(clock.align(track,64000,1337800) && !clock.align(track,205000,1337800));
    missing(1338050);
    CHECK(track.position==64500 && track.estimatedLoops==6);
    cycle(1338100,{23000,207000,0,25},0);
    CHECK(track.position==23000 && !track.can_align() && !clock.align(track,15000,1338100));
    tick(1338500,{0,0,-1,0},true,1.,nullptr,L"New",L"smtc/other");
    CHECK(!track.estimatedLoops && !track.position && !track.localClock);
    // A normal track change, a late correction and an explicit repeat-off
    // mode must not be mistaken for an unreported single-track loop.
    clock={};missing(2000000);
    missing(2205400);
    cycle(2206500,{0,0,-1,0},0,true,1.,210000);
    CHECK(track.position==206500 && !track.estimatedLoops);
    cycle(2214000,{0,0,-1,0},0,true,1.,210000,true);
    CHECK(track.position==210000 && !track.estimatedLoops);
    missing(2220000,true,1.,210000);
    CHECK(track.position==210000 && track.repeatKnown && !track.estimatedLoops);
    clock={};missing(2300000);
    missing(2505300);
    tick(2505500,{0,93000,0,41},true,1.,nullptr,L"Next recording",L"smtc/cloudmusic");
    CHECK(!track.position && !track.estimatedLoops);
    clock={};missing(2600000);
    missing(2805500);
    missing(2805600,false);
    missing(2905600,false);
    missing(2905600);
    missing(2906400);
    CHECK(track.position==1400 && track.estimatedLoops==1);
    clock={};cycle(3000000,{},0,true,1.,205000);
    cycle(3207000,{},0,true,1.,205000);
    CHECK(track.position==2000 && track.estimatedLoops==1);
    clock={};cycle(3300000,{184000,0,0,1},0,true,1.,205000);
    cycle(3325000,{184000,0,0,1},0,true,1.,205000);
    CHECK(track.position==4000 && track.estimatedLoops==1);
    clock={};cycle(3400000,{0,0,0,1},0,true,1.,205000);
    cycle(3605450,{0,0,0,2},0,true,1.,205000);
    cycle(3606500,{0,0,0,3},0,true,1.,205000);
    CHECK(track.position==1500 && track.estimatedLoops==1);
    clock={};cycle(3700000,{0,0,-1,0},2,true,1.,205000);
    cycle(3908500,{0,0,-1,0},2,true,1.,205000);
    CHECK(track.position==205000 && !track.estimatedLoops);
    clock={};cycle(4000000,{12000,205000,0,1},0);
    for(int i=1;i<=198;++i)cycle(4000000+i*1000,{12000,205000,0,1+i},0);
    CHECK(track.estimatedLoops==1 && track.position==5000);
    clock={};cycle(4300000,{204500,205000,0,1});
    cycle(4300900,{204500,205000,0,1},1,false);
    CHECK(track.position==400 && track.time(4400900)==400);
    // A working desktop clock outranks an unchanged SMTC position even
    // when the latter still reports a full time range.
    clock={};track={};
    auto observed=[&](Tick now,int position,int duration){
        desk.sampled=now;desk.position=position;desk.duration=duration;
        Track next;next.source=L"smtc/cloudmusic";next.player=L"网易云音乐";next.title=L"Desk";next.playing=true;
        clock.apply(next,track,{195000,205000,0,1},&desk,now);
        track=std::move(next);
    };
    observed(4500000,195000,205000);
    observed(4509000,204000,205000);
    observed(4511000,900,205000);
    CHECK(track.position==900 && !track.localClock && !track.estimatedLoops);
    observed(4513000,190000,310000);
    CHECK(track.position==2900 && track.localClock);
    observed(4514000,3970,205000);
    CHECK(!track.localClock && track.position==3900);
    observed(4519700,3970,205000);
    CHECK(track.localClock && track.position==9600);
    return true;
}
static bool transport_tests() {
    CHECK(clock_tests());
    auto web=describe(L"Chrome.exe");
    auto music=describe(L"CloudMusic.exe");
    CHECK(web.browser && !web.music && music.music && !music.browser);
    vector<Source> s={{L"browser",L"chrome.exe",L"Chrome",true,true,false},
                      {L"one",L"CloudMusic.exe",L"网易云音乐",false,false,true},
                      {L"two",L"QQMusic.exe",L"QQ 音乐",true,false,true}};
    Options o;
    CHECK(select_source(s,L"browser",L"one",o)==2);
    o.pinned=L"browser";
    CHECK(select_source(s,L"browser",L"one",o)==-1);
    o.allowOther=true;
    CHECK(select_source(s,L"browser",L"one",o)==0);
    o.pinned=L"gone";
    CHECK(select_source(s,L"browser",L"one",o)==-1);
    vector<Source> duplicate={{L"smtc/lx",L"LX-Music.exe",L"洛雪音乐",true,false,true},
                              {L"lx",L"lx-music-desktop.exe",L"洛雪接口",true,false,true}};
    o={};o.lx=true;
    CHECK(select_source(duplicate,L"smtc/lx",L"",o)==1);
    o.pinned=L"smtc/lx";CHECK(select_source(duplicate,L"smtc/lx",L"",o)==0);
    o.pinned.clear();duplicate[1].playing=false;
    CHECK(select_source(duplicate,L"smtc/lx",L"lx",o)==0);
    duplicate[1].playing=true;duplicate.push_back({L"smtc/lx2",L"lx-music.exe",L"另一会话",true,false,true});
    CHECK(select_source(duplicate,L"smtc/lx2",L"lx",o)==2);
    for(auto app:{L"QQMusic.exe",L"qqmusic",L"QQ音乐",L"QQ 音乐",L"QQMusicSMTC.exe",L"QQ.Music",
                  L"C:\\Program Files\\Tencent\\QQMusic\\QQMusic.exe",L"Tencent.QQMusic_123!App"})
        CHECK(qq_music(app) && describe(app).music && describe(app).name==L"QQ 音乐");
    for(auto app:{L"QQ.exe",L"QQBrowser.exe",L"NotQQMusic.exe",L"D:\\QQMusic\\Chrome.exe",L"QQMusicHelper.exe"})
        CHECK(!qq_music(app));
    vector<Source> qqs={{L"other",L"CloudMusic.exe",L"网易云音乐",true,false,true},
        {L"title/qqmusic.exe",L"QQMusic.exe",L"QQ 音乐",true,false,true}};
    o={};o.pinned=QQSessionPin;
    CHECK(select_source(qqs,L"other",L"",o)==-1);
    o.pinned=L"title/qqmusic.exe";
    CHECK(select_source(qqs,L"other",L"",o)==1);
    qqs.push_back({L"smtc/id1",L"QQ.Music",L"QQ 音乐",false,false,true});
    CHECK(select_source(qqs,L"other",L"",o)==2);
    qqs.push_back({L"smtc/id2",L"qqmusic.exe",L"QQ 音乐 · 2",true,false,true});
    o.pinned=QQSessionPin;
    CHECK(select_source(qqs,L"other",L"smtc/id1",o)==3);
    qqs[2].playing=true;
    CHECK(select_source(qqs,L"smtc/id1",L"smtc/id2",o)==2);
    o.pinned=L"smtc/id2";CHECK(select_source(qqs,L"smtc/id1",L"",o)==3);
    Options automatic;
    vector<Source> simultaneous={{L"smtc/cloudmusic.exe",L"CloudMusic.exe",L"网易云音乐",true,false,true},
                                 {L"smtc/qqmusic.exe",L"QQMusic.exe",L"QQ 音乐",false,false,true}};
    CHECK(select_source(simultaneous,simultaneous[1].key,simultaneous[1].key,automatic)==0);
    simultaneous[1].playing=true;
    CHECK(select_source(simultaneous,simultaneous[0].key,simultaneous[1].key,automatic)==0);
    simultaneous[0].playing=false;
    CHECK(select_source(simultaneous,simultaneous[0].key,simultaneous[0].key,automatic)==1);
    automatic.pinned=simultaneous[0].key;
    CHECK(select_source(simultaneous,simultaneous[1].key,simultaneous[1].key,automatic)==0);
    Track qq;qq.app=L"QQMusic.exe";qq.source=L"smtc/qqmusic.exe";qq.album=L"面板";qq.title=L"静音示例（Live） - 演示组 - QQ音乐";
    normalize_metadata(qq,L"演示组",L"群星");CHECK(qq.title==L"静音示例（Live）" && qq.artist==L"演示组");
    qq.artist.clear();normalize_metadata(qq,L"面板",L"演示组");CHECK(qq.artist==L"演示组");
    qq.artist=L"合作者";normalize_metadata(qq,L"演示组",L"群星");CHECK(qq.artist==L"合作者");
    qq.artist.clear();normalize_metadata(qq,L"QQ音乐",L"Various Artists");CHECK(qq.artist.empty());
    qq.title=L"演示 - QQ音乐";normalize_metadata(qq,L"演示",L"实验组");
    CHECK(qq.title==L"演示" && qq.artist==L"实验组");
    qq.artist.clear();normalize_metadata(qq,L"01 / 12",L"实验组");CHECK(qq.artist==L"实验组");
    qq.artist.clear();qq.title=L"正在加载…";qq.picture=sample_picture(0);
    normalize_metadata(qq,L"QQ 音乐",L"群星");CHECK(qq.identity().empty() && !qq.picture && qq.album.empty());
    qq.title=L"Loading";qq.artist=L"实验组";normalize_metadata(qq);CHECK(qq.title==L"Loading");
    qq.title=L"Loading...";qq.artist=L"网易云音乐";qq.app=L"cloudmusic.exe";normalize_metadata(qq);
    CHECK(qq.title.empty() && qq.artist.empty());
    qq.app=L"MusicBee.exe";normalize_metadata(qq,L"任意副标题",L"专辑歌手");CHECK(qq.artist==L"专辑歌手");
    Track video;video.player=L"YouTube Music";video.title=L"界面演示 (Official MV) - YouTube";video.artist=L"Studio - Topic";
    normalize_metadata(video);CHECK(video.title==L"界面演示" && video.artist==L"Studio");
    video.player=L"MusicBee";video.title=L"D:\\Samples\\演示.FLAC";normalize_metadata(video);
    CHECK(video.title==L"演示");
    video.title=L"Left / Right";normalize_metadata(video);CHECK(video.title==L"Left / Right");
    CHECK(timeline_position(1000,5000,2000,1.5,true)==4000);
    CHECK(timeline_position(1000,5000,9000,1.,true)==5000);
    CHECK(timeline_position(1000,5000,9000,1.,false)==1000);
    CHECK(timeline_position(1000,0,-100,1.,true)==1000);
    CHECK(format_time(65000)==L"1:05" && format_time(7322000)==L"2:02:02");
    int elapsed=0,total=0;
    CHECK(parse_clock_pair(L"FLAC | 1:25 / 3:14 | Stereo",elapsed,total) && elapsed==85000 && total==194000);
    CHECK(parse_clock_pair(L"1:01:00.12 / -0:14.001",elapsed,total) && elapsed==3660120 && total==3674121);
    CHECK(!parse_clock_pair(L"1:86 / 2:59",elapsed,total) && !parse_clock_pair(L"3 / 87",elapsed,total));
    CHECK(!parse_clock_pair(L"4:00 / 3:15",elapsed,total) && !parse_clock_pair(L"00:00 / 00:00",elapsed,total));
    PlayerWindow window{nullptr,0,L"foobar2000.exe",L"foobar2000"};
    auto caption=caption_track(window,L"Sample Artist - [A Test #03] Demo Title [foobar2000 v2.24]");
    CHECK(caption && caption->title==L"Demo Title" && caption->artist==L"Sample Artist" &&
          caption->album==L"A Test" && !caption->caps && !caption->playing);
    CHECK(!caption_track(window,L"foobar2000") && !caption_track(window,L" - foobar2000"));
    auto lx=parse_lx(R"({"name":"Fixture","singer":"Demo","albumName":"Only","status":"playing","duration":90.25,"progress":"4.5","playbackRate":1.25})");
    CHECK(lx && lx->duration==90250 && lx->position==4500 && lx->rate==1.25 && lx->playing);
    CHECK(!parse_lx(R"({"status":"stopped","name":"ignored"})"));
    CHECK(!parse_lx(R"({"status":"unknown","name":"ignored"})"));
    auto response=parse_lx(R"({"status":"paused","name":"test","collect":"true"})");
    CHECK(response && !(response->caps&Favorite));
    response=parse_lx(R"({"status":"playing","name":"test","collect":true})");
    CHECK(response && (response->caps&Favorite) && response->favorite);
    auto beef=parse_beefweb(R"json({"player":{"playbackState":"playing","activeItem":{"columns":["Demo","Artist","Disc"],"duration":111,"position":1.5},"options":[{"id":"playbackOrder","value":2,"enumNames":["Default","Repeat (playlist)","Repeat (track)","Shuffle (tracks)"]}]}})json");
    CHECK(beef && beef->position==1500 && beef->title==L"Demo" && beef->repeat==1 && (beef->caps&Shuffle));
    CHECK(!parse_beefweb("not json"));
    std::array<uint8_t,2048> aimp{};
    aimp[40]=1;aimp[44]=1;aimp[60]=2;aimp[88]='A';aimp[90]='B';aimp[92]='C';aimp[94]='D';
    auto a=parse_aimp(aimp);
    CHECK(a && a->title==L"CD" && a->artist==L"B" && a->album==L"A");
    aimp[61]=0xf0;
    CHECK(!parse_aimp(aimp));
    return true;
}
static bool cue_tests() {
    Cue caption{100,5000,L"字幕测试 咖啡和落雪",L"Rain",L"",{{100,1550,0,5},{1550,2340,5,2}}};
    auto visual=lyric_accent(caption,true);
    CHECK(visual.effect==1 && visual.start==1550 && visual.end==5000);
    caption.text=L"train training seaweed coffeemaker starlights";
    CHECK(!lyric_accent(caption,false).effect);
    CHECK(lyric_accent(caption,true).effect==3 && lyric_accent(caption,true).start==100);
    caption.text=L"test train, RAIN! snow";
    CHECK(lyric_accent(caption,false).effect==3);
    caption.text=L"试雪 流星";CHECK(lyric_accent(caption,true).effect==4);
    caption.end=caption.start;CHECK(!lyric_accent(caption,true).effect);
    caption.end=5000;
    for(auto [name,id]:{std::pair{L"コーヒー",1},{L"星空",2},{L"raindrops",3},{L"Snowfall",4},
                      {L"桜",5},{L"潮水",6},{L"螢火",7},{L"heartbeat",8}}){
        caption.text=name;CHECK(lyric_accent(caption,false).effect==id);
    }
    auto lines=parse_lyrics(L"[offset:-20]\r\n[00:03.100][01:01]多次\n[00:01.50]中文\n[00:01.50]Test\n[00:01.50]Pinyin",80000);
    CHECK(lines.offset==-20 && lines.lines.size()==3);
    CHECK(lines.index(1499)==-1 && lines.index(1500)==0 && lines.index(3099)==0 && lines.index(3100)==1);
    CHECK(lines.lines[0].translation==L"Test" && lines.lines[0].roman==L"Pinyin");
    CHECK(lines.lines[2].start==61000 && lines.lines[2].end==80000);
    auto enhanced=parse_lyrics(L"[00:01.00]<00:01.00>左<00:01.55>右<00:02.0>",4000);
    CHECK(enhanced.syllables && enhanced.lines.size()==1 && enhanced.lines[0].text==L"左右");
    CHECK(enhanced.lines[0].segment(1300).end==1550 && enhanced.lines[0].segment(1550).offset==1);
    CHECK(enhanced.lines[0].segment(2300).end==2000);
    auto lxWords=parse_lyrics(L"\xfeff[00:15.900]<0,200>字<250,850>形<1120,230>测试",20000);
    CHECK(lxWords.syllables && lxWords.lines[0].text==L"字形测试" && lxWords.lines[0].words.size()==3);
    CHECK(lxWords.lines[0].segment(16200).start==16150 && lxWords.lines[0].segment(16800).end==17000);
    CHECK(lxWords.lines[0].segment(17100).length==2 && lxWords.lines[0].segment(17600).end==17250);
    auto yrc=parse_lyrics(L"[1200,1000](1200,300,0)A(1500,700,0)B",5000);
    CHECK(yrc.lines.size()==1 && yrc.lines[0].text==L"AB" && yrc.lines[0].segment(1520).offset==1);
    auto qrc=parse_lyrics(L"[1200,1000]A(1200,300)B(1500,700)",5000);
    CHECK(qrc.lines.size()==1 && qrc.lines[0].text==L"AB" && qrc.lines[0].segment(1520).end==2200);
    auto srt=parse_lyrics(L"1\r\n00:00:01,200 --> 00:00:02,000\r\ntext\r\n说明\r\n\r\n2\r\n00:00:02,500 --> 00:00:04,000\r\nnext",6000);
    CHECK(srt.lines.size()==2 && srt.lines[0].end==2000 && srt.lines[0].translation==L"说明");
    auto ttml=parse_lyrics(LR"(<tt xmlns:t="urn:test"><body><p begin="1.25s" end="00:03.000"><span begin="1.25s" end="2s">左</span><span begin="2s" end="3s">右</span><span t:role="x-translation">translation</span></p></body></tt>)",5000);
    CHECK(ttml.lines.size()==1 && ttml.lines[0].start==1250 && ttml.lines[0].text==L"左右");
    CHECK(ttml.lines[0].words.size()==2 && ttml.lines[0].translation==L"translation");
    CHECK(!parse_lyrics(L"说明一\n说明二",12000).timed);
    CHECK(display_entities(L"l&#39;œil &amp; &eacute; &#x2019; &oelig;")==L"l'œil & é ’ œ");
    CHECK(display_entities(L"&#x1f984; &#xD800; &#0; &unk;")==L"🦄 &#xD800; &#0; &unk;");
    CHECK(display_entities(L"普通 & 字符 &amp;apos;")==L"普通 & 字符 &apos;");
    CHECK(untranslated_title(L"Panel Test（面板测试）")==L"Panel Test");
    CHECK(untranslated_title(L"パネル (面板)")==L"パネル");
    CHECK(untranslated_title(L"Окно（窗口）")==L"Окно");
    CHECK(untranslated_title(L"화면 (屏幕)")==L"화면");
    for(auto title:{L"面板（窗口）",L"Panel (Live)",L"Panel（现场）",L"Panel（翻唱）",L"Panel（伴奏）",L"Panel (Remix)",L"Panel（混音）",L"Panel（测试版）"})
        CHECK(untranslated_title(title).empty());
    CHECK(parse_lyrics(L"[bad]\n[99:99]?",0).lines.empty());
    auto layer=parse_lyrics(L"[00:01.4]translation",2000);
    overlay(enhanced,layer);
    CHECK(enhanced.lines[0].translation==L"translation");
    return true;
}
// Header-only fixtures. No audio frames or external song data.
static bool embedded_tests(fs::path const& dir){
    auto le=[](uint32_t n){string data;for(int i=0;i<4;i++)data+=char(n>>(8*i));return data;};
    auto field=[&](string const& s){return le(uint32_t(s.size()))+s;};
    string metadata=field("XMB test")+le(5)+field("UNSYNCEDLYRICS=Plain instructions")+
        field(utf8(L"LYRICS=[00:01.00]本机说明\n[00:03.00]第二条说明"))+
        field("LYRICS_TRANSLATION=[00:01.00]Local instructions")+
        field("ROMALRC=[00:01.00]Demo")+
        field("COMMENT="+string(360,'A'));
    auto flac=[](string const& data){
        string f="fLaC";f+=string("\0\0\0\x22",4);f+=string(34,'\0');
        f+='\x84';for(int shift:{16,8,0})f+=char(data.size()>>shift);
        return f+data;
    };
    LyricQuery q;q.folder=dir;q.track.title=L"Tags only";q.track.duration=5500;q.embedded=true;
    auto file=dir/L"Tags only.flac";
    CHECK(write_atomic(file,flac(metadata)));
    CHECK(write_atomic(dir/L"Tags only.lrc","[00:00.00]Sidecar"));
    std::atomic<bool> stop=false;
    auto doc=find_lyrics(q,stop).doc;
    CHECK(doc.lines.size()==2 && doc.lines[0].text==L"本机说明" && doc.source==L"本地内嵌 · FLAC");
    CHECK(doc.lines[0].translation==L"Local instructions" && doc.lines[0].roman==L"Demo");
    q.embedded=false;CHECK(find_lyrics(q,stop).doc.lines[0].text==L"Sidecar");
    q.overrideFile=file;CHECK(find_lyrics(q,stop).doc.lines.size()==2);
    auto bad=dir/L"bad.flac";
    for(auto const& bytes:{flac(le(9999)),flac(field("x")+le(1)+le(65536)),flac(metadata).substr(0,89),flac(field("x")+le(UINT_MAX))}){
        CHECK(write_atomic(bad,bytes) && !tagged_lyrics(bad));
    }
    auto page=[&](int flags,int n,string const& laces,string const& data){
        string bytes="OggS";bytes+='\0';bytes+=char(flags);
        bytes+=string(8,'\0')+le(11)+le(n)+le(0);bytes+=char(laces.size());
        return bytes+laces+data;
    };
    for(bool opus:{false,true}) {
        string head=opus?"OpusHead":"\1vorbis";
        head.resize(opus?19:30);
        auto first=page(2,0,string(1,char(head.size())),head);
        string comment=(opus?"OpusTags":"\3vorbis")+metadata+(opus?"":"\1");
        auto second=page(0,1,string(1,'\xff'),comment.substr(0,255));
        auto rest=comment.substr(255);
        string laces(rest.size()/255,'\xff');laces+=char(rest.size()%255);
        file=dir/(opus?L"isolated.opus":L"isolated.ogg");
        CHECK(write_atomic(file,first+second+page(1,2,laces,rest)));
        auto got=tagged_lyrics(file);
        CHECK(got.main.find(L"本机说明")!=wstring::npos && !got.roman.empty() && !got.translation.empty());
        CHECK(write_atomic(file,first+second+page(0,2,laces,rest)) && !tagged_lyrics(file));
        CHECK(write_atomic(file,first+second+page(1,3,laces,rest)) && !tagged_lyrics(file));
        CHECK(write_atomic(file,first+second+page(1,2,laces,rest.substr(2))) && !tagged_lyrics(file));
    }
    q.overrideFile=dir/L"Instructions.qrc";
    CHECK(write_atomic(q.overrideFile,utf8(LR"xml(<?xml version="1.0"?>
<QrcInfos><LyricInfo LyricCount="1"><Lyric_1 LyricType="1" LyricContent="[ti:Test]
[1000,1100]一(1000,400)二(1400,700)&#10;[3000,1300]界面 &amp; 测试(3000,1300)" /></LyricInfo></QrcInfos>)xml")));
    auto xml=find_lyrics(q,stop).doc;
    CHECK(xml.lines.size()==2 && xml.syllables && xml.lines.front().words.size()==2);
    CHECK(xml.lines.back().text==L"界面 & 测试" && xml.index(3250)==1);
    CHECK(write_atomic(q.overrideFile,"unreadable data") && find_lyrics(q,stop).doc.lines.empty());
    CHECK(write_atomic(q.overrideFile,R"(<!DOCTYPE x><Lyric_1 LyricContent="[00:01]XML" />)") && find_lyrics(q,stop).doc.lines.empty());
    q.overrideFile.clear();
    CHECK(write_atomic(dir/L"Tags only.qrc","invalid") && find_lyrics(q,stop).doc.lines[0].text==L"Sidecar");
    return true;
}
static bool storage_tests(fs::path const& dir) {
    CHECK(embedded_tests(dir/L"comments"));
    std::atomic<bool> cancelled=false;
    CHECK(write_atomic(dir/L"Test - Sample.lrc",utf8(L"[00:01.00]字形测试")));
    CHECK(write_atomic(dir/L"Test - Sample.trans.lrc","[00:01.00]English"));
    CHECK(write_atomic(dir/L"Test - Sample.roma.lrc","[00:01.00]Pinyin"));
    LyricQuery q;q.folder=dir;q.track.title=L"Sample";q.track.artist=L"Test";q.track.duration=12000;
    auto res=find_lyrics(q,cancelled);
    CHECK(res.doc.lines.size()==1 && res.doc.lines[0].translation==L"English" && res.doc.lines[0].roman==L"Pinyin");
    q.overrideFile=dir/L"Missing.lrc";
    CHECK(find_lyrics(q,cancelled).doc.lines.empty());
    q.overrideFile.clear();
    q.track.title=L"Sample（示例）";
    auto alias=find_lyrics(q,cancelled);
    CHECK(alias.local && alias.doc.lines.size()==1 && alias.doc.lines[0].text==L"字形测试" && alias.doc.identity==q.track.identity());
    q.track.title=L"Sample";
    LyricService svc;
    for(int i=0;i<20;++i){q.track.title=std::to_wstring(i);svc.submit(q);}
    q.track.title=L"Sample";svc.submit(q);
    for(int i=0;i<200 && !svc.current();++i)Sleep(10);
    auto p=svc.current();
    CHECK(p && p->doc.identity==q.track.identity() && p->revision==21 && p->doc.lines.size()==1);
    svc.close();
    Preferences paths;paths.temporary=true;
    auto one=dir/L"primary"/L"Album"/L"Track";
    auto two=dir/L"secondary";
    CHECK(write_atomic(one/L"Library Sample.lrc","[00:02.00]primary"));
    CHECK(write_atomic(two/L"Library Sample.lrc","[00:02.00]secondary"));
    CHECK(paths.add_folder((dir/L"primary").wstring()) && paths.add_folder(two.wstring()));
    q.folder.clear();q.track.title=L"Library Sample";q.library=paths.index();
    auto indexed=find_lyrics(q,cancelled);
    CHECK(indexed.doc.lines.size()==1 && indexed.doc.lines.front().text==L"primary");
    CHECK(q.library->count>=2 && paths.index()==q.library);
    CHECK(paths.edit_folder(1,false) && !paths.edit_folder(0,false));
    q.library=paths.index();auto reordered=find_lyrics(q,cancelled);
    CHECK(reordered.doc.lines.size()==1 && reordered.doc.lines.front().text==L"secondary");
    CHECK(paths.edit_folder(0,true) && fs::exists(two/L"Library Sample.lrc"));
    q.library=paths.index();auto removed=find_lyrics(q,cancelled);
    CHECK(removed.doc.lines.size()==1 && removed.doc.lines.front().text==L"primary");
    CHECK(!paths.edit_folder(8,true));
    CHECK(!local_path(L"\\\\remote\\library") && local_path(L"D:\\Metadata"));
    auto img=sample_picture(1);
    CHECK(save_png(dir/L"generated.png",img->pixels.data(),img->width,img->height));
    auto decoded=decode_image(read_file(dir/L"generated.png"),128);
    CHECK(decoded && decoded->width==128 && decoded->height==128 && decoded->pixels.size()==65536);
    CHECK(!decode_image(read_file(dir/L"Test - Sample.lrc")));
    auto photos=dir/L"photos";
    CHECK(!focus_picture({},{}).image && !focus_picture(photos,dir/L"Test - Sample.lrc").error.empty());
    CHECK(focus_picture({},dir/L"generated.png").image && !fs::exists(photos/L"focus-image.bin"));
    CHECK(focus_picture(photos,dir/L"generated.png").image);
    auto cached=focus_picture(photos,{});
    CHECK(cached.image && cached.image->width==img->width && cached.image->height==img->height);
    CHECK(!focus_picture(photos,dir/L"missing.png").image && focus_picture(photos,{}).image);
    CHECK(forget_picture(photos) && !focus_picture(photos,{}).image && fs::exists(dir/L"generated.png"));
    CHECK(forget_picture(photos));
    return true;
}

static bool art_tests(fs::path const& dir){
    auto png=read_file(dir/L"generated.png");
    CHECK(!png.empty());
    std::atomic<bool> cancelled=false;
    ArtQuery q;q.track.title=L"Album Art";q.track.artist=L"Studio";q.file=dir/L"generated.png";
    auto picked=find_artwork(q,cancelled);CHECK(picked.image && picked.identity==q.track.identity());
    q.file=dir/L"Test - Sample.lrc";CHECK(!find_artwork(q,cancelled).image);
    auto put=[](string& s,uint32_t value,int count=4,int shift=8){
        for(int i=count-1;i>=0;--i)s.push_back(char((value>>(i*shift))&((1u<<shift)-1)));
    };
    auto picture=string(png.begin(),png.end());
    q.file.clear();q.folder=dir/L"art";
    CHECK(write_atomic(q.folder/L"Studio - Album Art.png",picture));
    CHECK(find_artwork(q,cancelled).image);
    ArtQuery folderArt=q;folderArt.folder.clear();
    folderArt.library=make_shared<FolderIndex>(vector<wstring>{dir.wstring()});
    CHECK(find_artwork(folderArt,cancelled).image && folderArt.library->count>0);
    q.track.title=L"Cover in ID3";
    string data(1,0);data+="image/png";data.push_back(0);data.push_back(3);data.push_back(0);data+=picture;
    string frame="APIC";put(frame,uint32_t(data.size()));frame+=string(2,0);frame+=data;
    string tag="ID3";tag.push_back(3);tag+=string(2,0);put(tag,uint32_t(frame.size()),4,7);tag+=frame;
    CHECK(write_atomic(q.folder/L"Cover in ID3.mp3",tag));
    CHECK(!find_artwork(q,cancelled).image);
    q.embedded=true;
    CHECK(find_artwork(q,cancelled).image);
    q.track.title=L"Cover in FLAC";
    string block;put(block,3);put(block,9);block+="image/png";put(block,0);
    put(block,picked.image->width);put(block,picked.image->height);put(block,32);put(block,0);
    put(block,uint32_t(picture.size()));block+=picture;
    string stream="fLaC";stream.push_back(char(-122));put(stream,uint32_t(block.size()),3);stream+=block;
    CHECK(write_atomic(q.folder/L"Cover in FLAC.flac",stream));CHECK(find_artwork(q,cancelled).image);
    CHECK(!data_art(L"https://example.invalid/anything") && !data_art(L"data:text/html;base64,QQ=="));
    cancelled=true;CHECK(!find_artwork(q,cancelled).image);
    ArtService art;
    for(int k=0;k<20;++k){q.track.title=std::to_wstring(k);art.submit(q);}
    q.track.title=L"Cover in FLAC";art.submit(q);
    for(int k=0;k<300 && !art.read();++k)Sleep(10);
    auto active=art.read();CHECK(active && active->image && active->identity==q.track.identity());
    art.submit({});CHECK(!art.read());art.close();
    return true;
}
static bool settings_tests(fs::path const& dir){
    Preferences first;
    first.root=dir / L"prefs";
    first.set(L"width",10000);
    first.set(L"position",3);first.set(L"freeX",-1210);
    first.textFamily=L"Microsoft YaHei UI";first.set(L"fontScale",500);first.set(L"captionScale",180);
    CHECK(first.get(L"floating")==0 && first.get(L"floatHideBar")==1 && first.get(L"lowerDistance")==16);
    first.set(L"floating",1);first.set(L"floatMode",2);first.set(L"floatScreen",1);
    first.set(L"lowerDistance",250);first.set(L"islandWidth",12);first.set(L"islandTop",0);
    first.set(L"floatX",-1720);first.set(L"cardPass",1);first.set(L"panelSize",82);
    first.set(L"wheel",0);first.set(L"scene",31);
    CHECK(first.add_folder(L"C:\\Test files\\歌词"));
    CHECK(!first.add_folder(L"c:/Test files/歌词/") && !first.add_folder(L"relative"));
    CHECK(first.add_folder(L"C:\\Second Folder"));
    first.pinned=L"source";
    CHECK(first.move_component(0,6) && first.components[6]==0 && first.components[0]==1);
    CHECK(first.move_component(6,1) && first.components[1]==0 && !first.move_component(-1,0) && !first.move_component(0,7));
    first.shortcuts[3]=chord('P',MOD_ALT|MOD_SHIFT);
    CHECK(valid_chord(first.shortcuts[3]) && !valid_chord(chord(VK_F12)) && !valid_chord(chord('A',0)));
    CHECK(describe_chord(first.shortcuts[3])==L"Alt + Shift + P");
    Track t;t.title=L"Sample";t.artist=L"中文";
    TrackPrefs one;one.heart=true;one.offset=180;one.file=L"Test.lrc";one.cover=L"album.png";
    Track smtc=t;smtc.source=L"smtc/qqmusic.exe";smtc.app=L"QQMusic.exe";
    Track alias=t;alias.source=L"title/qqmusic.exe";alias.app=L"QQ 音乐";
    Track different=t;different.source=L"smtc/musicbee.exe";different.app=L"MusicBee.exe";
    CHECK(player_key(smtc)==player_key(alias) && player_key(alias)!=player_key(different) && player_key(t).empty());
    first.calibrate_player(player_key(smtc),-320);
    first.calibrate_player(player_key(different),900000);
    first.calibrate_player(L"not-an-id",100);
    CHECK(first.playerOffsets.size()==2 && first.player_offset(player_key(different))==600000);
    Track custom=t;custom.title=L"Custom zero";
    TrackPrefs zero;zero.calibrated=true;first.remember(custom,zero);
    first.remember(t,one);
    CHECK(first.get(L"wheel")==1 && first.get(L"width")==720 && first.get(L"scene")==28);
    CHECK(first.save());
    Preferences second;second.root=first.root;second.load();
    CHECK(second.folders==first.folders && second.pinned==first.pinned);
    CHECK(second.components==first.components);
    CHECK(first.shortcuts==second.shortcuts);
    CHECK(second.song(t.identity()).offset==180 && second.song(t.identity()).heart && second.song(t.identity()).cover==one.cover);
    CHECK(second.get(L"freeX")==-1210 && second.get(L"position")==3);
    CHECK(second.textFamily==L"Microsoft YaHei UI" && second.get(L"fontScale")==300 && second.get(L"captionScale")==180);
    CHECK(second.get(L"floating")==1 && second.get(L"floatMode")==2 && second.get(L"floatScreen")==1);
    CHECK(second.get(L"lowerDistance")==40 && second.get(L"islandWidth")==164 && second.get(L"islandTop")==0);
    CHECK(second.get(L"floatX")==-1720 && second.get(L"cardPass")==1 && second.get(L"panelSize")==82);
    CHECK(second.player_offset(player_key(alias))==-320 && second.song(t.identity()).has_offset());
    CHECK(second.song(custom.identity()).has_offset() && !second.song(custom.identity()).offset);
    second.calibrate_player(player_key(alias),0);CHECK(second.playerOffsets.size()==1 && !second.player_offset(player_key(smtc)));
    second.remember(custom,{});second.remember(t,{}); CHECK(second.tracks.empty());
    CHECK(write_atomic(first.root/L"settings.json",R"({"folder":"C:\\Legacy"})"));
    Preferences legacy;legacy.root=first.root;legacy.load();
    CHECK(!legacy.get(L"telemetry") && !legacy.options().diagnostics);
    CHECK(!legacy.get(L"updateAuto") && !legacy.get(L"updateDay"));
    CHECK(legacy.set(L"updateAuto",1) && legacy.save());
    Preferences autoCheck;autoCheck.root=legacy.root;autoCheck.load();
    CHECK(autoCheck.get(L"updateAuto")==1 && !autoCheck.get(L"telemetry"));
    CHECK(legacy.set(L"updateAuto",0) && legacy.save());
    CHECK(legacy.set(L"telemetry",1) && legacy.save());
    Preferences opted;opted.root=legacy.root;opted.load();
    CHECK(opted.get(L"telemetry")==1 && opted.options().diagnostics);
    opted.temporary=true;CHECK(!opted.options().diagnostics);
    CHECK(legacy.set(L"telemetry",0) && legacy.save());
    opted.temporary=false;opted.load();CHECK(!opted.get(L"telemetry") && !opted.options().diagnostics);
    CHECK(legacy.folders.size()==1 && legacy.folders.front()==L"C:\\Legacy");
    CHECK(legacy.add_folder(L"C:\\Fresh") && legacy.save());
    legacy.folders.clear();legacy.load();
    CHECK(legacy.folders.size()==2 && legacy.folders[0]==L"C:\\Legacy" && legacy.folders[1]==L"C:\\Fresh");
    for(auto bad:{"2","-1","1.1","true","\"1\"","null"}){
        CHECK(write_atomic(first.root/L"settings.json",string("{\"options\":{\"telemetry\":")+bad+",\"updateAuto\":"+bad+"}}"));
        Preferences off;off.root=first.root;off.load();
        CHECK(!off.get(L"telemetry") && !off.options().diagnostics && !off.get(L"updateAuto"));
    }
    CHECK(write_atomic(first.root/L"settings.json","{malformed"));
    Preferences third;third.root=first.root;third.load();
    CHECK(!third.get(L"sourceOrder") && third.tracks.empty());
    std::array<float,2048> data{};
    auto flat=analyze(data,48000);
    CHECK(*std::max_element(flat.begin(),flat.end())==0);
    // Isolated synthetic bin, no audio is played, captured or saved.
    for(size_t i=0;i<data.size();++i) data[i]=float(std::sin(double(i)*6.283185307179586*40/2048));
    auto bars=analyze(data,48000);
    auto pos=std::max_element(bars.begin(),bars.end())-bars.begin();
    CHECK(pos>=15 && pos<19 && bars[pos]>0.95 && bars[0]<0.01);
    return true;
}
static bool spotify_tests(fs::path const& dir) {
    Track t;t.player=L"Spotify";t.title=L"Sample";t.artist=L"Example";t.source=L"smtc/spotify";t.duration=30000;
    const string json=R"({"device":{"id":"desk","type":"Computer","name":"X","is_active":true},"item":{"name":"Sample","artists":[{"name":"Example"}],"duration_ms":30100,"type":"track","uri":"spotify:track:0123456789ABCDEFGHIJKL"}})";
    CHECK(spotify_client(L"0123456789abcdef0123456789ABCDEF"));
    CHECK(!spotify_client(L"z123456789abcdef0123456789ABCDEF") && !spotify_client(L"123"));
    auto now=spotify_current(json,t);
    CHECK(now && now->device==L"desk" && now->uri==L"spotify:track:0123456789ABCDEFGHIJKL");
    t.duration=36000;CHECK(!spotify_current(json,t));t.duration=30000;
    t.artist=L"Other";CHECK(!spotify_current(json,t));t.artist=L"Example";
    t.title=L"Other";CHECK(!spotify_current(json,t));t.title=L"Sample";
    auto wrong=json;wrong.replace(wrong.find("Computer"),8,"Smartphone");
    CHECK(!spotify_current(wrong,t));
    wrong=json;wrong.replace(wrong.find("true"),4,"false");CHECK(!spotify_current(wrong,t));
    wrong=json;wrong.replace(wrong.find("track:0"),7,"track:#");CHECK(!spotify_current(wrong,t));
    t.source=L"other";CHECK(!spotify_current(json,t));CHECK(!spotify_current("{}",t));
    CHECK(spotify_saved("[true]")==true && spotify_saved("[false]")==false);
    CHECK(!spotify_saved("[]") && !spotify_saved("[null]") && !spotify_saved("[true,true]"));
    // A synthetic string, never an account or an existing user file.
    auto sealed=dir/L"synthetic-test.bin";
    CHECK(oauth::protect(sealed,L"only for an offline test"));
    CHECK(oauth::unprotect(sealed)==L"only for an offline test");
    CHECK(write_atomic(sealed,"not a protected blob") && oauth::unprotect(sealed).empty());
    return true;
}
static bool placement_tests() {
    Display d;
    d.area=box(-1920,0,1920,1080);
    d.work=box(-1920,0,1920,1032);
    d.tray=box(-1920,1032,1920,48);
    d.shell=reinterpret_cast<HWND>(uintptr_t(1));
    Blocked taken={box(-1320,1032,660,48),box(-325,1032,325,48)};
    auto slot=capsule_slot(d,taken,340,0,0,0);
    Slot edge=slot;
    fit_edges(edge,d,taken,true,true);
    CHECK(edge.rect.left==d.tray.left && edge.rect.top==d.tray.top && edge.rect.bottom==d.tray.bottom);
    Track song;song.player=L"Spotify";song.source=L"instance";song.title=L"Name";song.artist=L"Demo";
    CHECK(player_caption_matches(song,L"spotify.exe",L"Demo - Name"));
    CHECK(!player_caption_matches(song,L"spotify.exe",L"Demo - Name 2") && !player_caption_matches(song,L"other.exe",L"Demo - Name"));
    song.player=L"网易云音乐";CHECK(player_caption_matches(song,L"cloudmusic.exe",L"Name - Demo - 网易云音乐"));
    song.player=L"QQ 音乐";CHECK(player_caption_matches(song,L"qqmusic.exe",L"Name - Demo - QQ音乐"));
    CHECK(!player_caption_matches(song,L"qqmusic.exe",L"Name - Other") && !player_caption_matches(song,L"qq.exe",L"Name - Demo"));
    CHECK(keep_probe(d,taken) && !keep_probe(d,{}) && !keep_probe(d,{taken.back()}));
    auto changed=d;
    CHECK(same_tray(d,changed));changed.dpi=144;
    CHECK(!same_tray(d,changed));changed=d;changed.monitor=reinterpret_cast<HMONITOR>(uintptr_t(2));
    CHECK(!same_tray(d,changed));changed=d;changed.tray.left+=5;
    CHECK(!same_tray(d,changed));changed=d;changed.shell=nullptr;
    CHECK(!same_tray(d,changed));
    CHECK(slot.inside && slot.rect.left< -1800 && slot.rect.bottom<=1080 && width(slot.rect)==340);
    RECT overlap{};
    for(auto r:taken)CHECK(!IntersectRect(&overlap,&slot.rect,&r));
    auto panel=anchor_panel(d,slot.rect,420,570);
    CHECK(panel.left>=-1920 && panel.bottom<=d.work.bottom);
    taken={box(-1920,1032,1450,48),box(-372,1032,372,48)};
    auto fallback=capsule_slot(d,taken,350,0,0,0);
    CHECK(!fallback.inside && fallback.rect.bottom<=1032);
    auto free=capsule_slot(d,{},360,3,9999,-900);
    CHECK(free.rect.right==0 && free.rect.top==0);
    d.edge=Edge::Left;d.dpi=144;d.tray=box(-1920,0,72,1080);d.work=box(-1848,0,1848,1080);
    taken={box(-1920,0,72,380)};
    auto verticalSlot=capsule_slot(d,taken,0,0,0,0);
    CHECK(verticalSlot.inside && verticalSlot.vertical && width(verticalSlot.rect)==60);
    CHECK(verticalSlot.rect.top>=380 && verticalSlot.rect.right<=d.work.left);
    d.edge=Edge::Top;d.tray=box(-1920,0,1920,72);d.work=box(-1920,72,1920,1008);
    auto top=capsule_slot(d,{box(-1920,0,890,72)},240,2,0,0);
    CHECK(top.inside && width(top.rect)==360 && top.rect.top<72);
    CHECK(anchor_panel(d,top.rect,420,550).top>=72);
    d.edge=Edge::Right;d.tray=box(-72,0,72,1080);d.work=box(-1920,0,1848,1080);
    auto right=capsule_slot(d,{box(-72,0,72,375)},0,0,0,0);
    CHECK(right.inside && anchor_panel(d,right.rect,420,550).right<=-72);
    Display reference;
    reference.area=box(0,0,2048,1152);reference.work=box(0,0,2048,1114);
    auto referenceRect=centered_bar(reference,2,310,16,0);
    CHECK((referenceRect.left+referenceRect.right)/2==1024 && (referenceRect.top+referenceRect.bottom)/2==968);
    CHECK(referenceRect.bottom<reference.work.bottom);
    auto high=centered_bar(reference,2,310,40,0);
    CHECK(high.top<referenceRect.top && (high.top+high.bottom)/2==691);
    auto low=centered_bar(reference,2,310,6,0);
    CHECK(low.top>referenceRect.top && low.bottom==reference.work.bottom);
    reference.dpi=144;
    reference.area=box(-1920,-1200,1920,1200);reference.work=box(-1920,-1128,1920,1128);
    auto lower=centered_bar(reference,2,310,16,0);
    CHECK(lower.top==-241 && lower.bottom==-142 && lower.left==-1193 && width(lower)==465);
    CHECK(floating_panel(reference,lower,630,831).bottom<lower.top);
    auto folded=centered_bar(reference,1,220,12,0),expanded=centered_bar(reference,1,220,12,1);
    CHECK(folded.top==-1110 && folded.top==expanded.top && height(folded)==72 && height(expanded)==201);
    CHECK(width(folded)==330 && width(expanded)==531 && floating_panel(reference,expanded,630,831).top>expanded.bottom);
    for(int n=0;n<=32;++n) {
        auto mid=centered_bar(reference,1,220,12,n/32.f);
        CHECK(mid.top==expanded.top && std::abs(mid.right+mid.left+1920)<=1);
    }
    reference.work=box(-1700,-1100,372,179);
    auto tiny=centered_bar(reference,2,760,6,0);
    CHECK(tiny.left==reference.work.left && tiny.right==reference.work.right && tiny.bottom==reference.work.bottom);
    return true;
}
int main() {
    Apartment apt;
    auto dir=exe_path().parent_path()/L"fixtures";
    if(!transport_tests() || !cue_tests() || !storage_tests(dir) || !art_tests(dir) || !settings_tests(dir) || !placement_tests() || !spotify_tests(dir))return 1;
    std::printf("native: %d assertions passed\n",assertions);
    return 0;
}
