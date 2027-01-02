#include "app.hpp"
#include <cstdio>

namespace mb {
// Deterministic hidden rendering exercises the actual Win32 windows, Direct2D
// path, XTS layout and hit maps. Images are read back from our own DIBs.
void App::render_setup() {
    auto frame=frameNo;
    for(auto& v:views){v.visible=false;v.dirty=true;}
    auto show=[&](int i,int w,int h,float z=1.f) {
        auto& v=views[i];
        v.visible=true;v.place(box(0,0,px(float(w),z),px(float(h),z)),z,false);
    };
    page=clamp(frame-1,0,8);subPage=0;
    searchOpen=false;searchText.clear();searchIndex=0;
    phase=7.5f;spin=0.22f;islandAngle=0.55f;volumeEnd=0;noticeEnd=0;
    gallery=false;isVertical=false;isDocked=true;
    if(frame>=95 && frame<=108) {
        prefs=Preferences{};prefs.temporary=true;
        const bool lower=frame>=107, compact=frame==99 || frame==100;
        const bool light=frame==100 || frame==101 || frame==102;
        demo=true;demoPlaying=frame!=105 && frame!=106;
        demo_track(compact?1:light || lower?2:0);
        track.position=26600;track.sampled=now;noticeEnd=0;
        page=0;subPage=8;sampleLight=light;glassSample=0;
        prefs.set(L"theme",light?2:1);prefs.set(L"floating",1);prefs.set(L"floatMode",lower?2:1);
        prefs.set(L"edgeStyle",0);prefs.set(L"waveStyle",2);prefs.set(L"waveCover",frame!=97);
        prefs.set(L"islandSpin",frame!=103 && frame!=104);
        prefs.set(L"mirror",frame==101 || frame==102);
        prefs.set(L"waveHeight",frame==101?55:frame==102?135:100);
        islandOpen=compact || lower?0.f:1.f;
        if(frame==96 || frame==104 || frame==108)islandAngle+=1.8f;
        if(frame==98)phase+=0.36f;
        if(frame==106)advance_rotation(4.f);
        if(compact){show(Float,292,48,1.5f);show(Settings,836,636,light?1.5f:1.f);}
        else if(lower)show(Float,412,66,1.5f);
        else show(Float,354,134,1.5f);
        if(frame==101 || frame==102)show(Bar,380,44,1.5f);
        return;
    }
    if(frame>=91) {
        if(frame==109)frame=91;
        prefs=Preferences{};prefs.temporary=true;
        demo=true;demoPlaying=true;demo_track(0);demo=false;
        page=1;subPage=frame>=93?1:7;
        prefs.set(L"desktop",frame!=94);
        prefs.set(L"theme",frame%2?1:2);
        track.player=L"网易云音乐";track.source=L"smtc/cloudmusic.exe";
        track.position=38200;track.sampled=now;track.duration=259640;
        auto session=make_shared<MediaState>();
        session->fields.readAt=now;
        if(frame==91) {
            track.localClock=true;track.caps=Toggle|Previous|Next;track.uncertainStart=true;
            track.durationSource=DurationSource::NetEaseQueue;track.anchor=ClockAnchor::Joined;
            if(frameNo==109){track.gapMs=3200;track.gapAt=now;}
            session->fields.timeline={0,0,-1,0};
        } else {
            track.localClock=false;track.caps=Toggle|Seek;track.uncertainStart=false;
            track.durationSource=DurationSource::Player;track.anchor=ClockAnchor::Player;
            session->fields.timeline={37100,259640,1100,1};session->fields.seek=true;
            session->fields.repeat=1;session->fields.shuffle=0;session->fields.rateMilli=1000;
        }
        session->track=track;snapshot=session;
        show(Settings,836,636,frame%2?1.5f:1.f);
        return;
    }
    if(frame>=88) {
        // Time beyond the last lyric, manual browsing, and the provisional
        // phase before the next full period confirms the unknown length.
        prefs=Preferences{};prefs.temporary=true;
        demo=true;demoPlaying=true;demo_track(0);demo=false;
        track.player=L"网易云音乐";track.source=L"smtc/cloudmusic.exe";
        track.caps=Toggle|Previous|Next;track.localClock=true;track.repeat=0;
        track.duration=0;track.position=frame==90?26600:648516;track.sampled=now;
        track.uncertainStart=true;
        track.anchor=frame==90?ClockAnchor::CycleCandidate:ClockAnchor::Joined;
        views[Panel].follow();views[Card].follow();
        if(frame==89){views[Panel].browseRow=4;views[Panel].browseUntil=now+5000;}
        show(Panel,420,554,frame==89?1.5f:1.f);
        if(frame!=89)show(Bar,380,44,1.5f);
        if(frame==88)show(Card,376,478);
        return;
    }
    if(frame>=80) {
        // Keep timing, width, DPI and all other options identical across
        // finish and spectrum comparisons. Only in-memory fixtures are used.
        prefs=Preferences{};prefs.temporary=true;
        demo=true;demoPlaying=true;demo_track(0);track.position=26600;track.sampled=now;
        noticeEnd=0;islandOpen=0;
        page=0;subPage=(frame==81 || frame==83)?8:7;
        sampleLight=frame==82 || frame==83;
        glassSample=frame==87?2:frame==82?1:0;
        prefs.set(L"barGlass",frame!=80 && frame!=87);
        prefs.set(L"barFinish",frame==82?2:frame==83?3:1);
        prefs.set(L"waveStyle",frame==84?1:frame==85?2:0);
        prefs.set(L"edgeGlow",frame!=87);
        if(frame==86)phase=11.6f;
        if(frame==87)prefs.set(L"spectrum",0);
        show(Bar,380,44,1.5f);
        if(frame<=83 || frame==87)show(Settings,836,636,sampleLight?1.5f:1.f);
        if(frame==80 || frame==82) {
            quickOrigin=Bar;
            if(frame==82){
                demo=false;track.caps&=~Seek;track.localClock=true;
                prefs.set(L"telemetry",1);
            }
            show(Quick,352,436,sampleLight?1.5f:1.f);
        }
        if(frame==81 || frame==83) {
            prefs.set(L"floating",1);prefs.set(L"floatMode",frame==81?1:2);
            if(frame==81)show(Float,270,48,1.5f);
            else show(Float,412,66,1.5f);
        }
        return;
    }
    if(frame==11) {
        identity.clear();lyrics.reset();song={};track={};mix={};volume=-1;sourceStatus=L"等待播放器开始播放";
    } else {
        int wanted=frame==2?1:frame==3?2:0;
        if(track.source.empty() || wanted!=demoIndex)demo_track(wanted);
        track.position=26600;track.sampled=now;track.playing=true;
    }
    prefs.set(L"compact",frame==2);
    prefs.set(L"material",frame==2?1:frame==3?2:0);
    prefs.set(L"gameCompact",frame!=2);
    prefs.set(L"gameControls",frame==2);
    prefs.set(L"theme",frame==5?2:0);
    prefs.set(L"scene",frame>12?frame-13:0);
    if(frame<=9)show(Settings,836,636);
    if(frame==14) {page=1;subPage=2;show(Settings,836,636);}
    if(frame==16) {page=0;subPage=2;show(Settings,836,636);}
    if(frame==17 || frame==18){
        searchOpen=true;searchText=frame==17?L"歌词":L"点不动";
        page=0;show(Settings,836,636);
    }
    if(frame>=19 && frame<=21){page=1;subPage=frame-16;show(Settings,836,636);}
    if(frame==22) {
        show(Panel,420,554);show(Card,376,478);
        for(auto i:{Panel,Card,Focus}){views[i].browseRow=8;views[i].browseUntil=now+5500;}
    } else if(frame==23)for(auto& v:views)v.follow();
    if(frame==25){page=2;subPage=3;show(Settings,836,636);}
    if(frame==15){
        prefs.textFamily=L"Microsoft YaHei UI";prefs.set(L"fontScale",300);
        show(Panel,420,554);show(Bar,290,40);
    }
    if(frame==16){prefs.textFamily.clear();prefs.set(L"fontScale",100);}
    if(frame==26){page=2;subPage=4;show(Settings,836,636);}
    if(frame>=27 && frame<=29) {
        page=0;subPage=frame-24;
        prefs.set(L"barZones",1);prefs.set(L"barHeart",1);prefs.set(L"barVolume",1);prefs.set(L"barDevice",1);
        prefs.set(L"barTapArt",1);prefs.set(L"barTapBands",2);prefs.set(L"barTapGap",4);
        prefs.components={1,2,3,4,5,6,0};
        prefs.set(L"barShape",frame-27);prefs.set(L"barSecond",1);prefs.set(L"barItalic",1);
        prefs.set(L"tapProgress",1);prefs.set(L"barArtSize",117);
        if(frame==28){systemLight=true;prefs.set(L"followSystem",1);}
        else prefs.set(L"followSystem",0);
        show(Settings,836,636);show(Bar,frame==29?310:465,44,1.5f);
    }
    if(frame>=30 && frame<=41) {
        if(frame==30){
            prefs.components=defaultComponents;
            for(auto key:{L"barZones",L"barHeart",L"barVolume",L"barDevice",L"barShape",L"barSecond",L"barItalic"})prefs.set(key,0);
            prefs.set(L"barArtSize",100);
        }
        page=9;
        prefs.set(L"floating",frame!=37);
        prefs.set(L"floatMode",frame==32 || frame==38 || frame==39?2:frame==33?3:1);
        islandOpen=frame==31?1.f:frame==40?0.5f:0.f;
        if(frame<=37)show(Settings,836,636);
        if(frame==30)show(Float,220,48);
        if(frame==31){prefs.set(L"islandAlways",1);show(Float,354,134,1.5f);}
        if(frame==32){phase=0.1f;show(Float,310,66,1.5f);}
        if(frame==33)show(Float,380,44);
        if(frame==34){
            subPage=1;prefs.set(L"changeCard",1);prefs.set(L"peekBar",1);
            prefs.set(L"panelCompact",1);show(Peek,324,118);show(Panel,376,150);
        }
        if(frame==35){
            subPage=2;prefs.set(L"cardMaterial",3);prefs.set(L"discCover",1);
            prefs.set(L"panelLyrics",0);prefs.set(L"panelCompact",0);show(Card,376,478);show(Panel,420,368);
        }
        if(frame==36){
            subPage=3;prefs.set(L"panelLock",1);prefs.set(L"panelLyrics",1);show(Panel,420,554);
        }
        if(frame==37){show(Bar,368,42);armPosition=1;show(Deck,412,544);}
        if(frame==38){show(Float,208,66);prefs.set(L"theme",2);}
        if(frame==39){show(Float,460,66);prefs.set(L"barHeart",1);}
        if(frame==40)show(Float,287,91);
        if(frame==38 || frame==39){
            prefs.set(L"deckMaterial",frame==38?1:2);prefs.set(L"deck",1);subPage=4;
            if(frame==38){
                track.title=L"很长的测试篇名 · A quiet afternoon at the turntable · 暮色中的湖与山";
                armPosition=0;track.playing=false;
            } else {track.title=L"晴岚入海";armPosition=1;show(Settings,836,636);}
            show(Deck,412,544,frame==38?0.75f:1.5f);
        }
        if(frame==40){
            armPosition=0.6f;prefs.set(L"deckMaterial",3);show(Deck,412,544);
            page=2;subPage=5;prefs.textFamily=L"Segoe UI";show(Settings,836,636);
        }
        if(frame==41)show(Float,164,48,2);
    }
    if(frame==42 || frame==43) {
        prefs.textFamily.clear();prefs.set(L"photoActive",1);prefs.set(L"photoSaved",1);
        prefs.set(L"focusRows",frame==42?1:2);photo=sample_picture(2);
        if(frame==42){page=4;subPage=1;show(Settings,836,636);}
        else {prefs.set(L"fullscreen",1);focusIdle=true;}
        show(Focus,1140,696);
    }
    tagDrag={};
    capsulePress={};
    if(frame>=76 && frame<=79) {
        // Render the production controls with deterministic state. In quiet
        // mode all update actions, including the browser, remain disabled.
        demo=false;page=8;subPage=1;updateInfo={};
        prefs.set(L"updateAuto",0);
        if(frame==77 || frame==78) {
            auto& r=updateInfo.release;
            r.version=L"0.1.21-beta";r.newer=true;
            auto base=L"XMediaBar-"+r.version+L"-win-x64";
            r.msi={base+L".msi",wstring(64,L'0'),1138688};
            r.zip={base+L".zip",wstring(64,L'0'),1113046};
            updateInfo.remote=true;
            updateInfo.message=L"发现新版本 "+r.version+L"  ·  更新签名已验证";
            if(frame==78) {
                prefs.set(L"theme",2);
                updateInfo.file=r.msi.name;
                updateInfo.message=L"更新签名、版本和安装包校验通过，可确认升级";
            }
        } else if(frame==79) {
            updateInfo.working=true;updateInfo.message=L"正在检查更新…";
        }
        show(Settings,836,636,frame==77 || frame==78?1.5f:1.f);
    }
    if(frame>=73 && frame<=75){
        // Deterministic in-memory fixtures, never access the real diagnostic folder.
        demo=true;demo_track(0);demo=false;
        if(frame<75){
            page=8;subPage=3;
            reports={};
            if(frame==74){
                prefs.set(L"theme",2);prefs.set(L"telemetry",1);
                reports.files={{134432000000000000ull,diag::Fault::LyricMismatch},
                    {134431999000000000ull,diag::Fault::SlowFrame}};
                reports.bytes=2734;
            }
            show(Settings,836,636,frame==73?1.f:1.5f);
        } else {
            track.caps&=~Seek;track.localClock=true;track.durationSource=DurationSource::Metadata;
            track.uncertainStart=true;track.anchor=ClockAnchor::Joined;
            auto& panel=views[Panel];panel.browseRow=4;panel.browseUntil=now+5500;
            show(Panel,420,554);
            views[Card].follow();show(Card,376,478);
        }
    }
    if(frame>=70 && frame<=72) {
        // No real player or text service. Render the same anchor on both
        // sides of a wrap, with the last frame dedicated to source details.
        demo_track(0);
        track.repeat=1;track.playing=true;track.durationSource=DurationSource::Metadata;
        track.position=70000;track.sampled=now-(frame==70?650:2850);
        track.caps&=~Seek;
        track.app=L"CloudMusic.exe";track.source=L"smtc/cloudmusic.exe";track.player=L"网易云音乐";
        if(frame==72) {
            auto fake=make_shared<MediaState>();
            fake->sources.push_back({track.source,track.app,track.player,true,false,true});
            fake->track=track;snapshot=fake;
            demo=false;page=1;subPage=0;
            show(Settings,836,636,1.5f);
        } else {
            if(frame==71){demo=false;track.localClock=true;track.anchor=ClockAnchor::Restart;}
            show(Panel,420,554,1.5f);
        }
    }
    if(frame>=63 && frame<=69){
        // The same demo title can be played by either app. Its lyric provider
        // is independent of the transport, including when reading a cache.
        page=2;subPage=0;lyrics.reset();++documentSerial;
        prefs.select_match(identity,L"");prefs.priority={frame==64?L"NQL":L"QNL",7,LyricPriority::All};
        if(frame==66){
            track={};identity.clear();playerKey.clear();sourceStatus=L"等待播放器开始播放";
        }else{
            track.app=frame==64 || frame==69?L"QQMusic.exe":L"CloudMusic.exe";
            track.source=L"smtc/"+lower(track.app);track.player=describe(track.app).name;
            playerKey=player_key(track);identity=track.identity();
            auto result=make_shared<LyricResult>();result->doc.identity=identity;
            if(frame==65)result->status=L"未匹配到歌词，可选择本地文件";
            else{
                result->doc.source=frame==63?L"QQ 音乐":L"网易云音乐 · 缓存";
                result->doc.lines.push_back({0,72000,L"演示文字",L"",L"",{}});
            }
            lyrics=result;
        }
        if(frame>=67){
            prefs.set(L"preferPlayer",1);prefs.priority.tags=L"LQN";
            subPage=frame==68?0:1;
            if(frame==69)prefs.set(L"theme",2);
        }
        show(Settings,836,636,frame==63 || frame==67?1.5f:1.f);
    }
    if(frame>=54 && frame<=62){
        prefs.set(L"motion",1);prefs.set(L"focusWords",2);prefs.set(L"focusStrength",1);
        prefs.set(L"focusLanguage",0);prefs.set(L"focusClock",0);
        prefs.set(L"photoActive",0);prefs.set(L"fullscreen",0);prefs.set(L"scene",0);
        focusIdle=false;song={};prefs.calibrate_player(playerKey,0);
        if(frame==62){
            page=4;subPage=2;effectSample=2;show(Settings,836,636);
        }else{
            // Keep all visible text and the base scene identical across these frames.
            static constexpr PCWSTR terms[]={L"咖啡",L"流星",L"雨",L"雪",L"花瓣",L"海浪",L"萤火",L"心跳"};
            auto doc=make_shared<LyricResult>(*lyrics);
            doc->doc.lines.at(4).translation=terms[frame-54];
            lyrics=doc;++documentSerial;show(Focus,1140,696);
        }
    }
    if(frame==53){
        page=2;subPage=6;prefs.calibrate_player(playerKey,-200);
        song.offset=100;song.calibrated=true;show(Settings,836,636);
    }
    if(frame>=50 && frame<=52){
        capsulePress.hint=DropHint(frame-49);
        show(Peek,272,76,frame==52?1.5f:1.f);
        if(frame==50){page=0;subPage=6;show(Settings,836,636);}
        if(frame==51){page=9;subPage=1;prefs.set(L"changeNear",1);show(Settings,836,636);}
    }
    if(frame==46){page=8;subPage=2;show(Settings,836,636);}
    if(frame==47 || frame==48 || frame==49){
        page=2;subPage=1;prefs.priority={L"QNL",7,LyricPriority::All};
        if(frame==48)tagDrag={2,0,-327};
        if(frame==49){prefs.set(L"theme",2);prefs.priority={L"LQN",5,LyricPriority::QQOnly};}
        show(Settings,836,636,frame==49?1.5f:1.f);
    }
    if(frame==44 || frame==45){
        page=frame==44?1:2;subPage=frame==44?6:1;
        prefs.set(L"sourceOrder",7);show(Settings,836,636);
    }
    if(frame==23){page=9;subPage=0;prefs.set(L"floating",1);prefs.set(L"floatMode",4);
        show(Settings,836,636);show(Float,72,72,1.5f);}
    if(frame==24){prefs.set(L"floating",0);}
    if(frame==24){page=8;subPage=1;show(Settings,836,636);}
    if(frame==15) {
        page=2;subPage=2;show(Settings,836,636);
        auto sample=make_shared<LyricResult>();
        sample->doc.identity=identity;sample->status=L"3 个版本 · 离线示例";
        sample->choices={{L"L1001",track.title,track.artist,track.album,72000,true},
                         {L"L1002",track.title+L"（演示版）",track.artist,L"山与海之间",77000,false},
                         {L"N1003",track.title+L"（双语版）",track.artist,L"静音演示",72000,false}};
        catalog=sample;prefs.set(L"sourceOrder",1);prefs.select_match(identity,L"L1001");
    }
    if(frame==10 || frame==11 || frame==13) {
        page=frame==10?2:frame==11?1:3;
        subPage=1;show(Settings,836,636);
    }
    if(frame==1 || frame==11) {
        show(Bar,368,42);show(Panel,420,554);show(Card,376,478);
        show(Focus,1140,696);show(Game,360,38);
    } else if(frame==2) {
        show(Bar,280,40);show(Panel,420,554);show(Card,376,150);show(Game,380,48);
    } else if(frame==3) {
        show(Panel,420,554);show(Bar,48,48);isVertical=true;
    } else if(frame==4) {
        show(Bar,368,42,2);show(Panel,420,554,1.5f);show(Focus,836,540);
    } else if(frame==5) {
        show(Bar,360,40);volumeEnd=now+830;show(Card,376,478);
    } else if(frame==6) {
        show(Bar,144,36);show(Focus,760,1080,0.85f);
    } else if(frame==7 || frame==8 || frame==10) {
        gallery=true;galleryPage=frame==7?1:frame==8?2:0;show(Focus,1140,696);
    } else if(frame==12) {
        show(Settings,836,636);subPage=1;page=0;
        show(Bar,500,44);show(Focus,1440,810);
    } else if(frame>12 && frame<=41)show(Focus,1032,628);
}
bool App::capture(int index,void const* pixels,int w,int h) {
    if(!renderTest || !pixels || index<0 || index>=ViewCount)return false;
    auto const& view=views[index];
    auto has=[&](wstring_view key){return std::any_of(view.hits.begin(),view.hits.end(),
        [key](Hit const& hit){return hit.action==key;});};
    if(index==Settings && frameNo==40 && !has(L"fontPick"))return false;
    if((index==Panel || index==Card) && frameNo>=88) {
        if(has(L"seek") || has(L"jump") || text(L"total")!=L"--:--")return false;
        if(frameNo==88 && (row!=-1 || !waitingForClock || text(L"elapsed")!=L"--:--" ||
                           !has(L"alignClock") || !has(L"browse") || !has(L"lyricPad")))return false;
        if(frameNo==89 && (!has(L"alignLyrics") || !has(L"follow") || has(L"alignClock")))return false;
        if(frameNo==90 && (row<0 || waitingForClock || !has(L"alignClock") ||
                           text(L"clockAction")!=L"循环待确认 · 校准"))return false;
    }
    if(index==Settings && frameNo==109 && (!has(L"alignClock") ||
        text(L"clockGap").find(L"3200")==wstring::npos))return false;
    if(index==Settings && frameNo>=91 && frameNo<=94) {
        if(frameNo==91 && (!has(L"alignClock") || text(L"sessionValue",0)!=L"未提供" ||
            text(L"sessionValue",1)!=L"未提供" || text(L"sessionValue",4)!=L"未提供" ||
            text(L"clockLength")!=L"网易云本地时长 4:19"))return false;
        if(frameNo==92 && (has(L"alignClock") || text(L"sessionValue",0)!=L"0:37" ||
            text(L"sessionValue",1)!=L"4:19" || text(L"sessionValue",4)!=L"单曲循环"))return false;
        if(frameNo>=93 && (!has(L"desktop") || has(L"cloudQueue")!=(frameNo==93)))return false;
    }
    if(frameNo>=95 && frameNo<=108 && index==Float) {
        if(!has(L"panel") || ((frameNo!=99 && frameNo!=100) && (!has(L"toggle") || !has(L"next"))))return false;
    }
    if(((frameNo>=80 && frameNo<=87) || frameNo==99 || frameNo==100) && index==Settings) {
        if(!has(L"sampleLight") || !has(L"glassSample") || !has(L"inspectPart"))return false;
        if(subPage==7 && (!has(L"finish") || !has(L"widthMode") || !has(L"fitFloat")))return false;
        if(subPage==8 && (!has(L"edgeGlow") || !has(L"waveStyle") || !has(L"spectrum") || !has(L"waveCover")))return false;
    }
    if(index==Quick){
        if(!has(L"quickMore") || !has(L"finish") || !has(L"mode") || !has(L"studio") ||
           has(L"alignClock")!=(frameNo==82) || has(L"diagMark")!=(frameNo==82))return false;
    }
    if(frameNo>=80 && (index==Settings || index==Quick)){
        for(auto const& item:view.hits){
            RECT r=item.rect;
            if(r.left<0 || r.top<0 || r.right>w || r.bottom>h)return false;
            auto center=view.hit((r.left+r.right)/2,(r.top+r.bottom)/2);
            if(center.action!=item.action || center.value!=item.value)return false;
        }
    }
    if(index==Settings && frameNo==42 && !has(L"photoRemove"))return false;
    if(index==Settings && frameNo==46 && !has(L"watchPlayer"))return false;
    if(index==Settings && frameNo==73 && (!has(L"telemetry") || has(L"diagMark") || has(L"diagIssues")))return false;
    if(index==Settings && frameNo==74 && (!has(L"telemetry") || !has(L"diagMark") || !has(L"diagClear") ||
        !has(L"diagPreview") || !has(L"diagExport") || !has(L"diagIssues") || !has(L"diagPage")))return false;
    if(index==Panel && frameNo==75 && (!has(L"alignLyrics") || !has(L"follow") || has(L"seek") || has(L"alignClock")))return false;
    if(index==Card && frameNo==75 && (!has(L"alignClock") || has(L"seek") || has(L"alignLyrics")))return false;
    if((index==Card && frameNo==75) || (index==Panel && frameNo==71)){
        auto button=std::find_if(view.hits.begin(),view.hits.end(),[](Hit const& hit){return hit.action==L"alignClock";});
        if(button==view.hits.end() || button->binding!=target(L"alignClock",0))return false;
        auto rect=button->rect;
        for(int x:{rect.left+2,(rect.left+rect.right)/2,rect.right-3})
            if(view.hit(x,(rect.top+rect.bottom)/2).action!=L"alignClock")return false;
    }
    if(index==Settings && frameNo>=76 && frameNo<=79) {
        auto online=!release_host().empty();
        if(has(L"updateAuto")!=online || has(L"updatePage")!=github_releases() ||
           has(L"updateCheck")!=(online && frameNo!=79) || has(L"updateLocal")!=(frameNo!=79) ||
           has(L"updateZip")!=(online && frameNo==77) || has(L"updateDownload")!=(online && frameNo==77) ||
           has(L"updateFile")!=(frameNo==78) || has(L"updateCancel")!=(frameNo==79) ||
           has(L"updateInstall")!=(frameNo==78) || updateInfo.installable() || updateInfo.downloadable())return false;
    }
    if(index==Settings && frameNo==63 && (text(L"player")!=L"网易云音乐" || text(L"lyricsSource")!=L"QQ 音乐" ||
       !text(L"matchedFile").ends_with(L"本地 → QQ 音乐 → 网易云音乐 → LRCLIB")))return false;
    if(index==Settings && frameNo==64 && (text(L"player")!=L"QQ 音乐" || text(L"lyricsSource")!=L"网易云音乐 · 缓存" ||
       !text(L"matchedFile").ends_with(L"本地 → 网易云音乐 → QQ 音乐 → LRCLIB")))return false;
    if(index==Settings && frameNo==65 && (get(L"lines") || text(L"player")!=L"网易云音乐" || !get(L"hasTrack")))return false;
    if(index==Settings && frameNo==66 && (get(L"hasTrack") || get(L"hasPlayer") || get(L"lines") ||
       has(L"file") || has(L"offset") || has(L"retry")))return false;
    if(index==Settings && frameNo==72 && (text(L"capability").find(L"参考时长 1:12")==wstring::npos ||
        !has(L"source")))return false;
    if(index==Panel && (frameNo==70 || frameNo==71) && (text(L"total")!=L"1:12" ||
       position!=(frameNo==70?70650:850) || row!=(frameNo==70?11:0) || has(L"seek")))return false;
    if(index==Settings && frameNo>=67 && frameNo<=69 && (get(L"preferredSource")!=(frameNo==69?0:1) ||
       lyric_order(lyric_setting())!=(frameNo==69?L"QLN":L"NLQ") || prefs.priority.tags!=L"LQN"))return false;
    if(index==Settings && frameNo==62 && (!has(L"focusWords") || !has(L"focusStrength") ||
       std::count_if(view.hits.begin(),view.hits.end(),[](auto const& h){return h.action==L"effectSample";})!=8))return false;
    if(index==Focus && frameNo>=54 && frameNo<=61 && get(L"focusEffect")!=frameNo-53)return false;
    if(index==Settings && frameNo==44 && (!has(L"sourceOrder") || !has(L"lyricTab")))return false;
    if(index==Settings && page==2 && subPage==1 && (!has(L"sourceScope") || !has(L"preferPlayer") ||
        std::count_if(view.hits.begin(),view.hits.end(),[](auto const& h){return h.action==L"sourceTag";})!=3))return false;
    if(index==Focus && (frameNo==42 || frameNo==43) && has(L"seek")!=(frameNo==42))return false;
    if(index==Settings && (frameNo==30 || frameNo==32) && !has(L"mode"))return false;
    if(index==Float && (frameNo==31 || frameNo==32) && (!has(L"toggle") || !has(L"next")))return false;
    if(w!=width(view.rect) || h!=height(view.rect))return false;
    const wchar_t* names[]={L"bar",L"panel",L"card",L"focus",L"settings",L"game",L"float",L"peek",L"deck",L"quick"};
    static_assert(std::size(names)==ViewCount);
    wchar_t file[128]{};
    if(frameNo>12 && frameNo<=41 && index==Focus)swprintf_s(file,L"scene-%02d.png",frameNo-12);
    else swprintf_s(file,L"%02d-%s.png",frameNo,names[index]);
    const auto* bytes=static_cast<uint8_t const*>(pixels);
    size_t visible=0;
    for(size_t j=3;j<size_t(w)*h*4;j+=4)if(bytes[j]>20)++visible;
    const bool clear=(index==Bar || index==Float) && !prefs.get(L"barGlass");
    if(visible<size_t(w)*h/(clear?30:4) && index!=Game)return false;
    return save_png(outDir/file,pixels,w,h);
}
} // namespace mb
