// Linked exclusively into build/session-ui/xmbhost.dll. The published application
// has no publisher, test receiver, command-line target override or IPC endpoint.
#include "app.hpp"
#include "clock_restart.hpp"
#include "http.hpp"
#include <shobjidl.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>
#include <SystemMediaTransportControlsInterop.h>
#include <cstdio>
namespace mb {
namespace {
namespace wm=winrt::Windows::Media;
using Session=wm::SystemMediaTransportControls;
using Status=wm::MediaPlaybackStatus;
using Button=wm::SystemMediaTransportControlsButton;
struct Fixture {
    Session session{nullptr};
    Session::ButtonPressed_revoker press;
    Session::PlaybackPositionChangeRequested_revoker seek;
    wstring id, title, key;
    bool cloud=false;
    shared_ptr<std::atomic<int>> button=make_shared<std::atomic<int>>(-1);
    shared_ptr<std::atomic<int>> position=make_shared<std::atomic<int>>(-1);
    int stage=0;
    Tick last=0, nextPulse=0;
    int before=0;
    void stamp(int ms, int length=90000, int limit=-1) {
        wm::SystemMediaTransportControlsTimelineProperties timeline;
        timeline.StartTime(0s);timeline.MinSeekTime(0s);
        timeline.EndTime(std::chrono::milliseconds(length));timeline.MaxSeekTime(std::chrono::milliseconds(limit<0?length:limit));
        timeline.Position(std::chrono::milliseconds(ms));
        session.UpdateTimelineProperties(timeline);
    }
    void publish(wstring name) {
        auto update=session.DisplayUpdater();
        update.Type(wm::MediaPlaybackType::Music);
        update.MusicProperties().Title(name);
        update.MusicProperties().Artist(L"XMediaBar integration");
        update.MusicProperties().AlbumTitle(L"Silent test");
        update.Update();
    }
    bool click(App& app, PCWSTR keyName, int value=0,int view=Panel) {
        auto const& v=app.views[view];
        for(auto const& h:v.hits)if(h.action==keyName && h.value==value) {
            int cx=(h.rect.left+h.rect.right)/2,cy=(h.rect.top+h.rect.bottom)/2;
            auto hit=v.hit(cx,cy);
            if(hit.action!=keyName || hit.value!=value)return false;
            SendMessageW(v.window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(cx,cy));
            SendMessageW(v.window,WM_LBUTTONUP,0,MAKELPARAM(cx,cy));
            return true;
        }
        return false;
    }
    bool tag(App& app,UINT msg,int slot){
        auto const& v=app.views[Settings];
        for(auto const& h:v.hits)if(h.action==L"sourceTag" && h.value==slot){
            auto p=MAKELPARAM((h.rect.left+h.rect.right)/2,(h.rect.top+h.rect.bottom)/2);
            SendMessageW(v.window,msg,msg==WM_LBUTTONUP?0:MK_LBUTTON,p);return true;
        }
        return false;
    }
};
std::unique_ptr<Fixture> test;
std::atomic<int> mockRequests=0;
std::atomic<int> slow=0,suggestions=0,detail=0,texts=0;
std::atomic<bool> staleStarted=false,staleCancelled=false;
}
// Replaces the complete outbound request function in this DLL. The real
// player, its credentials, and all public lyric services are out of scope.
Response request(Endpoint endpoint,wstring const& path,std::optional<string> body,size_t,std::atomic<bool> const* cancel){
    if(!cancel || *cancel)return {};
    ++mockRequests;
    auto ok=[](string s)->Response{return {200,{s.begin(),s.end()}};};
    if(endpoint==Endpoint::Netease && path.starts_with(L"/api/search/get?") && path.find(L"XMB%20Loop")!=path.npos)
        return ok(R"({"result":{"songs":[{"id":501,"name":"XMB Loop","dt":6000,"ar":[{"name":"XMediaBar integration"}],"al":{"name":"Silent test"}}]}})");
    if(endpoint==Endpoint::Netease && path.starts_with(L"/api/song/lyric?") && path.ends_with(L"&id=501"))
        return ok(R"({"lrc":{"lyric":"[00:00.00]回到开头\n[00:02.00]第二段\n[00:04.00]播放尾段"}})");
    if(endpoint==Endpoint::Netease && path.starts_with(L"/api/search/get?") && path.find(L"XMB%20Panel")!=path.npos)
        return ok(R"({"result":{"songs":[{"id":401,"name":"XMB Panel","duration":90000,"artists":[{"name":"XMediaBar integration"}]}]}})");
    if(endpoint==Endpoint::Netease && path.starts_with(L"/api/song/lyric?") && path.ends_with(L"&id=401"))
        return ok(R"({"lrc":{"lyric":"[00:00.00]测试会话\n[00:10.00]同平台测试\n[00:13.00]重复上报\n[00:15.00]时间轴缺失\n[00:18.00]校准位置"}})");
    if(endpoint==Endpoint::Lrclib && path.starts_with(L"/api/get-cached?track_name=XMB%20Panel&"))
        return ok(R"({"trackName":"XMB Panel","artistName":"XMediaBar integration","duration":90,"syncedLyrics":"[00:00.00]模拟来源\n[00:10.00]标签排序"})");
    if(endpoint==Endpoint::QQSuggestions){
        ++suggestions;
        if(path.find(L"XMB%20Stale")!=path.npos) {
            ++slow;
            staleStarted=true;
            for(int n=0;n<150 && !*cancel;n++)Sleep(10);
            staleCancelled=cancel->load();
        }
        return ok(R"({"code":0,"data":{"song":{"itemlist":[{"id":"201","name":"XMB Panel","singer":"XMediaBar integration"}]}}})");
    }
    if(endpoint!=Endpoint::QQCatalog || !body)return {};
    if(body->find("get_song_detail_yqq")!=body->npos) {
        ++detail;
        return ok(R"({"code":0,"req_0":{"code":0,"data":{"track_info":{"id":201,"name":"XMB Panel","interval":90,"album":{"name":"Silent test"}}}}})");
    }
    if(body->find("GetPlayLyricInfo")!=body->npos && body->find("201")!=body->npos){
        ++texts;
        return ok(R"({"code":0,"req_0":{"code":0,"data":{"songID":201,"lyric":"[00:00.00]测试会话\n[00:10.00]测试面板","trans":"[00:10.00]Test panel"}}})");
    }
    return {};
}
void publish_test_start(App& app) {
    if(!app.quiet || app.persist || app.demo || app.single || app.tray.hWnd ||
       !app.prefs.root.empty() || !app.prefs.temporary)std::abort();
    test=std::make_unique<Fixture>();
    auto& t=*test;
    auto id=std::to_wstring(GetCurrentProcessId());
    t.cloud=lower(exe_path().filename().wstring())==L"xmbcloudmusicfixture.exe";
    t.id=(t.cloud?L"XMediaBar.Test.CloudMusic.":L"XMediaBar.Test.UI.")+id;
    t.title=L"XMB 界面测试 "+id;
    winrt::check_hresult(SetCurrentProcessExplicitAppUserModelID(t.id.c_str()));
    auto interop=winrt::get_activation_factory<Session,ISystemMediaTransportControlsInterop>();
    winrt::check_hresult(interop->GetForWindow(app.views[Bar].window,winrt::guid_of<Session>(),winrt::put_abi(t.session)));
    auto& s=t.session;
    t.press=s.ButtonPressed(winrt::auto_revoke,[button=t.button](auto const&,auto const& args) {
        button->store(int(args.Button()));
    });
    t.seek=s.PlaybackPositionChangeRequested(winrt::auto_revoke,[position=t.position](auto const&,auto const& args) {
        position->store(int(args.RequestedPlaybackPosition().count()/10000));
    });
    s.IsEnabled(true);s.IsPlayEnabled(true);s.IsPauseEnabled(true);s.IsNextEnabled(true);
    t.publish(t.title);t.stamp(12000);s.PlaybackStatus(Status::Paused);
    app.prefs.set(L"panelLock",1);app.prefs.set(L"desktop",0);app.prefs.set(L"other",1);
    app.prefs.set(L"spectrum",0);app.prefs.set(L"sourceOrder",0);app.prefs.set(L"autoHide",0);
    if(!app.prefs.add_folder((exe_path().parent_path()/L"lyrics").wstring()))std::abort();
    if(!write_atomic(fs::path(app.prefs.folders.at(0))/(t.title+L".lrc"),utf8(
        L"[00:00.00]静音测试开始\n[00:10.00]<00:10.00>本地<00:14.00>字幕\n"
        L"[00:10.00]Local text\n[00:20.00]点击跳转\n[00:40.00]切换曲目\n")))std::abort();
    app.prefs.pinned=L"none";
    app.views[Panel].visible=true;
    app.media.start(app.prefs.options());t.last=ticks();
}
void publish_test_step(App& app) {
    Sleep(12);
    auto& t=*test;
    auto& s=t.session;
    auto snap=app.snapshot;
    auto fail=[&](PCSTR why) {
        std::fprintf(stderr,"Session UI stage %d failed (%s), hr=%08X\n",t.stage,why,snap?unsigned(snap->error):0u);
        std::fprintf(stderr,"Fixture time %d/%d row=%d repeat=%d playing=%d calls=%d\n",
            app.position,app.get(L"duration"),app.row,app.track.repeat,int(app.track.playing),mockRequests.load());
        app.exitCode=90+t.stage;app.run=false;
    };
    if(ticks()-t.last>8000){fail("timeout");return;}
    if(!snap || !snap->revision)return;
    if(FAILED(snap->error)){fail("GSMTC");return;}
    auto advance=[&]{t.stage++;t.last=ticks();};
    if(t.stage==0) {
        for(auto const& entry:snap->sources) {
            auto id=lower(entry.app);
            if(id!=lower(t.id) && id!=lower(exe_path().filename().wstring()) && id!=lower(exe_path().wstring()))continue;
            if(!t.key.empty()){fail("ambiguous fixture");return;}
            t.key=entry.key;
        }
        if(t.key.empty())return;
        app.prefs.pinned=t.key;
        app.media.configure(app.prefs.options());advance();return;
    }
    if(t.cloud){
        // Own session only. Replace every HTTP request in this test DLL.
        if(app.track.source!=t.key)return;
        if(app.get(L"qqSelected") || app.text(L"player")!=L"网易云音乐"){
            fail("wrong playback label in alternate session");return;
        }
        if(t.stage==1 && app.track.title==t.title && app.document() && app.document()->syllables){
            app.set(L"page",2);app.set(L"subPage",1);app.activate(Settings,true);
            app.set(L"sourceOrder",7);t.publish(L"XMB Panel");t.stamp(12000);advance();
        }else if(t.stage==2 && app.track.title==L"XMB Panel" && app.lyrics && !app.document()){
            if(mockRequests || app.text(L"matchedFile").find(L"当前只查本地")==wstring::npos){
                fail("QQ-only scope on a different player");return;
            }
            if(t.click(app,L"sourceScope",2,Settings))advance();
        }else if(t.stage==3 && app.document() && app.text(L"line")==L"测试面板"){
            if(mockRequests!=3 || app.text(L"lyricsSource")!=L"QQ 音乐" ||
               !app.text(L"matchedFile").ends_with(L"本地 → QQ 音乐")){
                fail("player and lyric provider were not independent");return;
            }
            if(t.click(app,L"subPage",0,Settings))advance();
        }else if(t.stage==4 && !app.subPage && app.views[Settings].painted){
            if(app.text(L"lyricsSource")!=L"QQ 音乐" || app.text(L"player")!=L"网易云音乐"){
                fail("lyrics settings labels changed after navigation");return;
            }
            if(t.click(app,L"subPage",1,Settings))advance();
        }else if(t.stage==5 && app.subPage==1 && t.click(app,L"sourceScope",1,Settings)){
            advance();
        }else if(t.stage==6 && !app.document() && app.lyrics){
            if(mockRequests!=3 || app.get(L"lines") || app.text(L"lyricsSource")==L"QQ 音乐"){
                fail("provider remained after disabling the current player's lookup");return;
            }
            std::puts("Own SMTC + mock lyrics passed: CloudMusic player, QQ lyrics, scope changes, no stale label.");
            if(t.click(app,L"preferPlayer",-10000,Settings))advance();
        }else if(t.stage==7 && app.get(L"preferPlayer")){
            if(mockRequests!=3 || app.preferred_source()!=-1){fail("inactive preference opt-in");return;}
            if(t.click(app,L"sourceTag",1,Settings))advance();
        }else if(t.stage==8 && app.prefs.priority.checked==3 && app.lyrics){
            if(mockRequests!=3 || app.preferred_source()!=-1){fail("scoped preference");return;}
            if(t.click(app,L"sourceScope",2,Settings))advance();
        }else if(t.stage==9 && app.text(L"line")==L"同平台测试"){
            if(mockRequests!=5 || app.preferred_source()!=1 || app.prefs.priority.tags!=L"QNL" ||
               app.text(L"lyricsSource")!=L"网易云音乐" || !app.text(L"matchedFile").ends_with(L"本地 → 网易云音乐 → QQ 音乐")){
                fail("prefer enabled provider only");return;
            }
            t.tag(app,WM_LBUTTONDOWN,1);t.tag(app,WM_MOUSEMOVE,0);t.tag(app,WM_LBUTTONUP,0);advance();
        }else if(t.stage==10 && app.prefs.priority.tags==L"NQL"){
            if(mockRequests!=5 || !app.document()){fail("same effective order caused a second lookup");return;}
            t.tag(app,WM_LBUTTONDOWN,0);t.tag(app,WM_MOUSEMOVE,1);t.tag(app,WM_LBUTTONUP,1);advance();
        }else if(t.stage==11 && app.prefs.priority.tags==L"QNL"){
            if(mockRequests!=5 || app.text(L"line")!=L"同平台测试"){fail("priority undo changed active provider");return;}
            if(t.click(app,L"preferPlayer",-10000,Settings))advance();
        }else if(t.stage==12 && app.text(L"line")==L"测试面板"){
            if(mockRequests!=8 || app.preferred_source()!=-1 || app.text(L"lyricsSource")!=L"QQ 音乐"){
                fail("restore the tag order");return;
            }
            app.prefs.select_match(app.identity,L"Q201");app.reload_lyrics(false);advance();
        }else if(t.stage==13 && app.document()){
            if(mockRequests!=9 || !app.text(L"matchedFile").starts_with(L"指定歌词")){fail("manual selection");return;}
            if(t.click(app,L"preferPlayer",-10000,Settings))advance();
        }else if(t.stage==14 && app.get(L"preferPlayer")){
            if(mockRequests!=9 || app.text(L"lyricsSource")!=L"QQ 音乐"){fail("manual selection changed");return;}
            if(t.click(app,L"sourceTag",0,Settings))advance();
        }else if(t.stage==15 && app.text(L"line")==L"同平台测试"){
            if(mockRequests!=11 || app.text(L"lyricsSource")!=L"网易云音乐"){fail("disabled manual provider");return;}
            std::puts("Same-player preference passed: scoped, automatic, unchanged drag, revert, manual choice, disabled source.");
            s.PlaybackStatus(Status::Playing);t.stamp(12000);advance();
        }else if(t.stage==16 && app.track.playing){
            // Exercise real TimelinePropertiesChanged callbacks, including a
            // new UTC stamp for the same raw position every 150 milliseconds.
            if(ticks()>=t.nextPulse){t.stamp(12000);t.nextPulse=ticks()+150;}
            if(app.position>=13400 && app.text(L"line")==L"重复上报"){
                t.stamp(0,0);advance();
            }
        }else if(t.stage==17){
            if(app.get(L"duration")!=90000 || app.text(L"total")!=L"1:30" || app.get(L"positionMs")<13000){
                fail("empty timeline erased progress");return;
            }
            if(ticks()>=t.nextPulse){t.stamp(0,0);t.nextPulse=ticks()+150;}
            if(app.position>=15200 && app.text(L"line")==L"时间轴缺失" && !(app.track.caps&Seek)){
                s.PlaybackStatus(Status::Paused);advance();
            }
        }else if(t.stage==18 && !app.track.playing){
            t.before=app.position;advance();
        }else if(t.stage==19 && ticks()-t.last>1100){
            if(app.position!=t.before || app.text(L"line")!=L"时间轴缺失"){fail("pause drift");return;}
            t.stamp(19000,95000);advance();
        }else if(t.stage==20 && app.position==19000 && app.text(L"total")==L"1:35" &&
                 app.text(L"line")==L"校准位置" && (app.track.caps&Seek)){
            t.stamp(11000,95000);advance();
        }else if(t.stage==21 && app.position==11000 && app.text(L"line")==L"同平台测试"){
            if(mockRequests!=11){fail("time recovery caused another lookup");return;}
            std::puts("Own SMTC clock passed: repeated stamps, missing range, timed lines, pause, corrected duration and rewind.");
            // Never set AutoRepeatMode on this publisher until this case is
            // finished. A null mode is what the desktop client returned.
            if(!write_atomic(fs::path(app.prefs.folders.at(0))/L"XMB Blank.lrc",utf8(
                L"[length:00:05.00]\n[00:00.00]本地起点\n[00:03.20]本地对齐\n"))) {fail("blank file");return;}
            app.prefs.set(L"sourceOrder",0);
            t.stamp(0,0);t.publish(L"XMB Blank");advance();t.stage=31;
        }else if(t.stage==31 && app.track.title==L"XMB Blank" && app.document() && app.track.duration==5000){
            if(app.track.repeatKnown || !app.get(L"canAlign") || app.track.caps&Seek){fail("missing mode and position");return;}
            app.activate(Panel,true);
            auto& panel=app.views[Panel];panel.browseRow=1;panel.browseUntil=app.now+5500;panel.dirty=true;
            advance();
        }else if(t.stage==32 && t.click(app,L"alignLyrics",1)){
            advance();
        }else if(t.stage==33 && app.position==3200 && app.text(L"line")==L"本地对齐"){
            if(t.position->load()!=-1 || app.track.playing || app.views[Panel].browseRow!=-1){fail("local-only alignment");return;}
            if(app.track.anchor!=ClockAnchor::Manual || app.track.uncertainStart){fail("manual anchor");return;}
            // Exercise the encrypted, one-use handoff under a private volatile
            // slot. Never address the running application's real session slot.
            const auto stamp=ticks();
            auto slot=L"test-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(stamp);
            restart::Ticket handoff{ClockResume::capture(app.track,stamp),{GetCurrentProcessId(),987654321},{stamp,stamp}};
            if(!restart::offer(slot,handoff)){fail("offer clock");return;}
            auto copy=restart::take(slot);
            Track resumed=app.track;
            resumed.position=0;resumed.anchor=ClockAnchor::Joined;resumed.uncertainStart=true;
            if(!copy.accepts(handoff.player,{stamp+1000,stamp+1000}) || restart::take(slot).clock.at ||
               !copy.clock.restore(resumed,stamp+1000,ClockAnchor::Restart) || resumed.position!=3200 ||
               resumed.uncertainStart || !restart::offer(slot,handoff) || !restart::take(slot).clock.at){
                fail("one-time encrypted clock handoff");return;
            }
            std::puts("Clock restart passed: user-protected volatile state read once, same paused song.");
            app.command(L"refresh",0,Settings);advance();t.stage=38;
        }else if(t.stage==38 && app.track.anchor==ClockAnchor::Reconnect){
            if(app.position!=3200 || app.track.uncertainStart || t.position->load()!=-1 || app.track.estimatedLoops ||
               !std::any_of(app.views[Panel].hits.begin(),app.views[Panel].hits.end(),
                           [](Hit const& hit){return hit.action==L"alignClock";})){
                fail("refresh lost the aligned clock");return;
            }
            std::puts("CloudMusic refresh passed: same paused song, kept local time and alignment action, no seek.");
            s.PlaybackStatus(Status::Playing);advance();t.stage=34;
        }else if(t.stage==34 && app.position>=4550 && !app.track.estimatedLoops){
            advance();
        }else if(t.stage==35 && app.track.estimatedLoops==1 && app.text(L"line")==L"本地起点"){
            advance();
        }else if(t.stage==36 && app.track.estimatedLoops==2 && app.text(L"line")==L"本地起点"){
            if(t.position->load()!=-1 || mockRequests!=11 || app.track.repeat || (app.track.caps&(Repeat|Seek))){
                fail("estimated loop changed the player");return;
            }
            std::puts("CloudMusic empty SMTC passed: no repeat mode, local lyric alignment, two inferred loops, no seek or refetch.");
            s.PlaybackStatus(Status::Paused);advance();
        }else if(t.stage==37 && !app.track.playing){
            app.prefs.set(L"sourceOrder",4);
            s.AutoRepeatMode(wm::MediaPlaybackAutoRepeatMode::Track);
            t.stamp(0,0);t.publish(L"XMB Loop");advance();t.stage=22;
        }else if(t.stage==22 && app.track.title==L"XMB Loop" && app.lyrics && app.get(L"duration")){
            if(app.get(L"duration")!=6000 || app.text(L"total")!=L"0:06" ||
               app.text(L"capability").find(L"参考时长 0:06")==wstring::npos ||
               (app.track.caps&Seek) || app.text(L"line")!=L"回到开头" || mockRequests!=13){
                fail("missing duration on first play");return;
            }
            if(app.track.repeat!=1)return;
            s.PlaybackStatus(Status::Playing);t.stamp(0,0);advance();
        }else if(t.stage==23 && app.track.playing){
            if(ticks()>=t.nextPulse){t.stamp(0,0);t.nextPulse=ticks()+150;}
            if(app.position>=4200 && app.text(L"line")==L"播放尾段")advance();
        }else if(t.stage==24){
            if(app.position>=200 && app.position<1600 && app.text(L"line")==L"回到开头"){
                if(mockRequests!=13 || (app.track.caps&Seek)){fail("loop reloaded or enabled seek");return;}
                t.stamp(2300,8000);advance();
            }
        }else if(t.stage==25 && app.get(L"duration")==8000 && app.text(L"line")==L"第二段"){
            t.stamp(7650,8000);advance();
        }else if(t.stage==26 && app.position>=7600 && app.text(L"line")==L"播放尾段"){
            t.stamp(0,0);advance();
        }else if(t.stage==27 && app.position<1600 && app.text(L"line")==L"回到开头"){
            if(mockRequests!=13 || app.text(L"total")!=L"0:08" ||
               app.text(L"capability").find(L"播放器时长 0:08")==wstring::npos){fail("native correction lost across repeat");return;}
            std::puts("Own CloudMusic fixture passed: missing end from launch, catalog, repeated zero, two wraps, real duration, no refetch.");
            app.set(L"sourceOrder",0);
            s.PlaybackStatus(Status::Paused);
            t.stamp(0,0,64000);t.publish(L"XMB Range");advance();
        }else if(t.stage==28 && app.track.title==L"XMB Range" && app.lyrics && app.track.duration){
            if(mockRequests!=13 || (app.track.caps&Seek) || app.text(L"total")!=L"1:04" ||
               app.text(L"capability").find(L"进度范围估计 1:04")==wstring::npos){fail("seek limit only");return;}
            if(!write_atomic(fs::path(app.prefs.folders.at(0))/L"XMB Length.lrc",utf8(
                L"[length:02:03.45]\n[00:00.00]本地时长\n[00:12.00]下一段\n"))) {fail("local file");return;}
            t.stamp(0,0);t.publish(L"XMB Length");advance();
        }else if(t.stage==29 && app.track.title==L"XMB Length" && app.document() && app.track.duration){
            if(mockRequests!=13 || (app.track.caps&Seek) || app.track.duration!=123450 ||
               app.text(L"line")!=L"本地时长" || app.text(L"total")!=L"2:03") {fail("local length");return;}
            t.publish(L"XMB Unknown");advance();
        }else if(t.stage==30 && app.track.title==L"XMB Unknown" && app.lyrics){
            if(mockRequests!=13 || app.track.duration || app.text(L"total")!=L"--:--" ||
               app.text(L"capability").find(L"等待时长")==wstring::npos){fail("duration crossed tracks");return;}
            std::puts("Offline CloudMusic fixture passed: stable seek limit, LRC length, next track unknown, no network or seek.");
            app.run=false;
        }
        return;
    }
    if(t.stage<=6 && (app.track.source!=t.key || app.track.title!=t.title ||
       app.track.artist!=L"XMediaBar integration" || app.track.album!=L"Silent test"))return;
    if(t.stage==1) {
        if(!app.document() || !app.document()->syllables || app.text(L"line")!=L"本地字幕" ||
           app.text(L"translation")!=L"Local text" || app.get(L"first")!=0 ||
           app.track.duration!=90000 || app.position!=12000 || !app.views[Panel].painted)return;
        if(t.click(app,L"toggle"))advance();
    } else if(t.stage==2 && *t.button==int(Button::Play)) {
        s.PlaybackStatus(Status::Playing);advance();
    } else if(t.stage==3 && app.track.playing && t.click(app,L"toggle"))advance();
    else if(t.stage==4 && *t.button==int(Button::Pause)) {
        s.PlaybackStatus(Status::Paused);t.stamp(12000);advance();
    } else if(t.stage==5 && !app.track.playing && t.click(app,L"jump",2))advance();
    else if(t.stage==6 && *t.position==20000) {
        t.stamp(20000);advance();
    } else if(t.stage==7 && app.track.source==t.key && app.track.title==t.title && app.track.position==20000 &&
              app.text(L"line")==L"点击跳转" && t.click(app,L"next"))advance();
    else if(t.stage==8 && *t.button==int(Button::Next)) {
        t.publish(t.title+L" B");t.stamp(0);advance();
    } else if(t.stage==9 && app.track.title==t.title+L" B" && !app.document() && app.lyrics) {
        if(!app.get(L"qqSelected") || mockRequests.load()){fail("QQ fixture identification or opt-in");return;}
        t.publish(L"XMB Stale");advance();
    } else if(t.stage==10 && app.track.title==L"XMB Stale"){
        app.set(L"sourceOrder",7);advance();
    } else if(t.stage==11 && staleStarted) {
        t.publish(L"XMB Panel");t.stamp(12000);advance();
    } else if(t.stage==12 && app.track.title==L"XMB Panel" && app.document() && app.text(L"line")==L"测试面板"){
        std::printf("Mock requests=%d suggestions=%d slow=%d detail=%d text=%d staleCancelled=%d timed=%d translation=%d source=%d\n",
            mockRequests.load(),suggestions.load(),slow.load(),detail.load(),texts.load(),int(staleCancelled.load()),app.lyricDuration,
            int(app.text(L"translation")==L"Test panel"),int(app.text(L"lyricsSource")==L"QQ 音乐"));
        if(app.text(L"translation")!=L"Test panel" || !staleCancelled || mockRequests!=4 ||
           app.text(L"lyricsSource")!=L"QQ 音乐"){fail("QQ simulated provider or stale request");return;}
        app.set(L"sourceOrder",0);advance();
    } else if(t.stage==13 && !app.document() && app.lyrics) {
        app.set(L"page",2);app.set(L"subPage",1);app.activate(Settings,true);advance();
    } else if(t.stage==14 && t.tag(app,WM_LBUTTONDOWN,2)){
        t.tag(app,WM_MOUSEMOVE,0);advance();
    } else if(t.stage==15){
        if(app.tagDrag.to!=0 || mockRequests!=4){fail("tag drag changed requests");return;}
        t.tag(app,WM_LBUTTONUP,0);advance();
    } else if(t.stage==16){
        if(app.prefs.priority.tags!=L"LQN" || !t.click(app,L"sourceTag",0,Settings)){fail("offline reorder");return;}
        advance();
    } else if(t.stage==17){
        if(mockRequests!=4 || !t.click(app,L"sourceScope",1,Settings)){fail("offline toggle");return;}
        advance();
    } else if(t.stage==18 && app.document() && app.text(L"line")==L"标签排序"){
        if(mockRequests!=5 || app.text(L"lyricsSource")!=L"LRCLIB"){fail("initial tag priority");return;}
        t.tag(app,WM_LBUTTONDOWN,1);t.tag(app,WM_MOUSEMOVE,0);advance();
    } else if(t.stage==19){
        if(mockRequests!=5 || app.text(L"line")!=L"标签排序"){fail("changed while dragging");return;}
        t.tag(app,WM_LBUTTONUP,0);advance();
    } else if(t.stage==20 && app.document() && app.text(L"line")==L"测试面板"){
        if(app.prefs.priority.tags!=L"QLN" || app.prefs.priority.scope!=LyricPriority::QQOnly ||
           mockRequests!=8 || texts!=2){fail("prefer QQ after drop");return;}
        std::puts("Priority labels passed: offline move, toggle, scope, LRCLIB first, drag, QQ first, stop at first result.");
        t.click(app,L"sourceScope",0,Settings);advance();
    } else if(t.stage==21 && !app.document() && app.lyrics){
        s.PlaybackStatus(Status::Closed);s.IsEnabled(false);advance();
    } else if(t.stage==22 && app.track.source.empty()) {
        std::puts("QQ simulation passed: per-session opt-in, stale lookup cancelled, bilingual mock, disable.");
        std::puts("XTS UI + own Windows SMTC passed: app identity, bilingual file, word timing, play/pause, jump, next, lyrics invalidation, disconnect.");
        app.run=false;
    }
}
void publish_test_end() {
    if(test && test->session){test->session.PlaybackStatus(Status::Closed);test->session.IsEnabled(false);}
    test.reset();
}
} // namespace mb
