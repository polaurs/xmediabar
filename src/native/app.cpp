#include "app.hpp"
#include "clock_restart.hpp"
#include <shlobj.h>
#include <cstdio>

namespace mb {
void detach_window(HWND,int);
#ifdef XMB_TEST_PUBLISHER
void publish_test_start(App&);
void publish_test_step(App&);
void publish_test_end();
#endif
bool App::claim_instance() {
    if(single)return true;
    single=CreateMutexW(nullptr,FALSE,L"Local\\XMediaBar.Main.1");
    auto error=GetLastError();
    if(!single)return false;
    if(error!=ERROR_ALREADY_EXISTS)return true;
    if(!background)PostMessageW(HWND_BROADCAST,RegisterWindowMessageW(L"XMediaBar.Show.1"),0,0);
    CloseHandle(single);single=nullptr;
    return false;
}
int App::boot() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    int count=0;
    auto args=CommandLineToArgvW(GetCommandLineW(),&count);
    int demoMode=0;
    if(!args)return 1;
#ifdef XMB_TEST_PUBLISHER
    auto fixture=lower(exe_path().filename().wstring());
    if(count!=1 || (fixture!=L"xmbuifixture.exe" && fixture!=L"xmbcloudmusicfixture.exe")) {LocalFree(args);return 64;}
    quiet=true;
#endif
    for(int i=1;i<count;++i) {
        wstring_view arg=args[i];
        if(arg==L"--demo")demo=true;
        else if(arg==L"--island" || arg==L"--lower") {
            demo=true;demoMode=arg==L"--island"?1:2;
        }
        else if(arg==L"--background")background=true;
        else if(arg==L"--render-test" || arg==L"--render-all") {
            demo=true;quiet=true;renderTest=true;frameLimit=arg==L"--render-test"?12:109;
        } else if(arg==L"--probe") {probeOnly=true;quiet=true;}
        else if(arg==L"--exercise") {demo=true;quiet=true;exercise=true;}
        else if(arg==L"--stress") {demo=true;quiet=true;stress=true;}
        else if(arg==L"--idle-test") {demo=true;quiet=true;idle=true;}
        else if(arg==L"--smoke"){demo=true;quiet=true;frameLimit=3;}
        else if(arg==L"--preview" || arg==L"--shell-test"){demo=true;previewEnd=ticks()+(arg==L"--preview"?10000:20000);}
        else if(arg==L"--output" && i+1<count)outDir=args[++i];
        else if(arg==L"--focus")views[Focus].visible=true;
        else if(arg==L"--settings")views[Settings].visible=true;
        else if(arg==L"--card")views[Card].visible=true;
        else if(arg==L"--help") {
            std::puts("XMediaBar [--demo | --island | --lower | --background | --settings | --card | --focus | --probe | --smoke | --render-test | --render-all | --exercise | --stress | --idle-test]");
            LocalFree(args);return -1;
        } else {LocalFree(args);return 64;}
    }
    LocalFree(args);
    if(int(renderTest)+int(exercise)+int(stress)+int(probeOnly)+int(idle)+int(frameLimit==3)>1 || (quiet && previewEnd))return 64;
    if(idle)for(auto const& v:views)if(v.visible)return 64;
    if(renderTest) {
        if(outDir.empty())outDir=exe_path().parent_path()/L"shots";
        std::error_code ec;fs::create_directories(outDir,ec);if(ec)return 2;
    }
    if(!quiet && !demo && !claim_instance())return -1;
    persist=!quiet && !demo;
    prefs.temporary=!persist;
    if(persist){prefs.root=data_root();prefs.load();}
    if(demoMode)choose_mode(demoMode);
    if(persist)startupMode=link::current(exe_path().parent_path());
    icon=LoadIconW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(101));
    if(!icon)icon=LoadIconW(nullptr,IDI_APPLICATION);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_STANDARD_CLASSES|ICC_WIN95_CLASSES};
    InitCommonControlsEx(&init);
    return 0;
}

bool App::start() {
    for(auto const& v:views)if(!v.window)return false;
    screens=displays();startedUI=true;
    if(exercise || stress || idle) {
        Display main{};
        main.area=box(0,0,1280,800);main.work=box(0,0,1280,752);
        main.tray=box(0,752,1280,48);main.primary=true;
        Display left=main;
        left.area=box(-1920,0,1920,1200);left.work=box(-1920,0,1920,1128);
        left.tray=box(-1920,1128,1920,72);left.primary=false;left.dpi=144;
        main.monitor=reinterpret_cast<HMONITOR>(uintptr_t(1));
        left.monitor=reinterpret_cast<HMONITOR>(uintptr_t(2));
        screens={main,left};
        nextCheck=nextLayout=UINT64_MAX;
    }
    if(!quiet) {read_theme();tray_icon(true);register_keys();}
    if(persist)spotify.start(prefs.root);
    configure_diagnostics();
#ifdef XMB_TEST_PUBLISHER
    publish_test_start(*this);
    return true;
#endif
    if(demo) {
        if(idle)demoPlaying=false;
        demo_track(0);
        views[Panel].visible=!quiet && !prefs.get(L"floating") && !views[Focus].visible && !views[Settings].visible && !views[Card].visible;
    } else {
        auto config=prefs.options();
        if(probeOnly) {config={};config.allowOther=false;config.desktop=false;config.pinned=L"probe/none";}
        media.start(config,persist?restart::load(config.desktop):ClockResume{});
        if(prefs.get(L"firstRun") && !background && !quiet && !views[Settings].visible &&
           !views[Focus].visible && !views[Card].visible)views[Panel].visible=true;
    }
    if(!background && !quiet)prefs.set(L"firstRun",0);
    views[Card].visible=views[Card].visible || prefs.get(L"card")!=0;
    views[Deck].visible=prefs.get(L"deck")!=0;
    sourceStatus=demo?L"静音演示":L"连接系统媒体会话…";
    focusInput=lastActivity=ticks();nextLayout=0;
    return true;
}

void App::finish() {
    diagnostics.stop();
#ifdef XMB_TEST_PUBLISHER
    publish_test_end();
#endif
    {
        if(hotkeys)for(int i=0;i<5;++i)UnregisterHotKey(views[Bar].window,500+i);
        if(power)UnregisterPowerSettingNotification(power);
        screen_awake(false);tray_icon(false);drop_dock();
        for(int i=0;i<ViewCount;++i)if(views[i].window) {
            views[i].show(false);
            // WM_NCDESTROY is delivered after the facade has returned. Remove
            // the subclass while the App object is still alive.
            detach_window(views[i].window,i);
        }
        startedUI=false;
    }
    if(livePrefs)livePrefs->save();
    else if(persist)prefs.save();
    if(persist && !demo && !quiet && !spwMatch && prefs.get(L"desktop"))
        if(auto current=media.read())restart::save(*current);
    spw.close();updates.close();spotify.close();audio.close();artService.close();lookup.close();lyricService.close();media.close();probe.close();
    if(single){CloseHandle(single);single=nullptr;}
    if(rearmOnExit && !quiet && persist && link::valid(startupMode)) {
        auto folder=exe_path().parent_path();
        if(link::current(folder)==startupMode)link::launch(folder,startupMode,true);
    }
}

wstring App::target(wstring_view key,int value) const {
    if(key==L"diagMark")return track.source+L"/"+identity+L"/"+std::to_wstring(documentSerial);
    if(key==L"diagExport" || key==L"diagIssues" || key==L"diagPreview")
        return reportIndex>=0 && reportIndex<int(reports.files.size())?
            L"report/"+std::to_wstring(reports.files[reportIndex].id):L"report/none";
    if(key==L"sourceTag" || key==L"sourceMove")
        return page==2 && subPage==1 && !searchOpen?L"priority/"+prefs.priority.tags:L"priority/closed";
    if(key==L"searchPick")return L"query/"+searchText;
    if(key==L"playerOffset" || key==L"followOffset")return L"offset/"+playerKey+L"/"+identity;
    if(key==L"componentUp" || key==L"componentDown")return L"component/"+std::to_wstring(get(L"component",value));
    if(key==L"removeFolder" || key==L"moveFolder")return value>=0 && value<int(prefs.folders.size())?
        L"folder/"+prefs.folders[value]:L"no/folder";
    if(key==L"source" && value>=0)return snapshot && value<int(snapshot->sources.size())?
        L"source/"+snapshot->sources[value].key:L"no/source";
    if(key==L"device")return value>=0 && value<int(mix.devices.size())?L"device/"+mix.devices[value].id:L"no/device";
    if(key==L"mixSet" || key==L"mute" || key==L"mixDrag" || key==L"volumeWheel") {
        int i=key==L"mixDrag"?value/10001-1:key==L"volumeWheel"?-1:value;
        if(i<0)i=current_audio()?mix.selected:-1;
        return i>=0 && i<int(mix.sessions.size())?L"mixer/"+mix.sessions[i].key:L"no/session";
    }
    if(key==L"savedHeart")return value>=0 && value<int(prefs.tracks.size())?
        L"record/"+std::next(prefs.tracks.begin(),value)->first:L"no/record";
    if(key==L"pasteQQ" || key==L"findMatches" || key==L"retry")
        return track.source+L"/"+identity+L"/"+std::to_wstring(prefs.get(L"sourceOrder"));
    if(key==L"applyMatch")return catalog && value>=0 && value<int(catalog->choices.size())?
        identity+L"/"+catalog->choices[value].key:L"no/choice";
    if(key==L"updateFile" || key==L"updateInstall" || key==L"updateDownload" || key==L"updateZip" ||
       key==L"updatePage" || key==L"updateCancel")
        return L"release/"+std::to_wstring(updateInfo.revision);
    if(key==L"spotifyBind")return identity+L"/"+std::to_wstring(spotifyState.revision);
    if(key==L"browse" || key==L"lyricPad" || key==L"jump" || key==L"follow" || key==L"alignLyrics")
        return track.source+L"/"+identity+L"/"+std::to_wstring(documentSerial);
    if(key==L"heart" || (key==L"barPress" && value==5))return track.source+L"/"+identity+(spotify_ready()?L"/spotify":
        (track.caps&Favorite)?L"/player":L"/local");
    if(key==L"openPlayer" || key==L"alignClock" || (key==L"barPress" && value==2) || key==L"seek" || key==L"seekPercent" || key==L"file" || key==L"resetFile" || key==L"offset" ||
       key==L"artFile" || key==L"resetArt" ||
       key==L"repeat" || key==L"shuffle" || key==L"bookmark" || key==L"toggle" || key==L"prev" || key==L"next")
        return track.source+L"/"+identity;
    return {};
}
void App::post(wstring_view key,int value,int origin) {
    if(key.empty() || key==L"drag")return;
    if(origin==Quick) {
        if(!views[Quick].visible)return;
        const bool live=key==L"finish" || key==L"barHeart" || key==L"edgeGlow" ||
            key==L"widthMode" || key==L"fitFloat" || (key==L"quickSpectrum" && prefs.get(L"spectrum"));
        if(!live)activate(Quick,false);
        if(key==L"close")return;
        origin=quickOrigin;
    }
    if((key==L"mixDrag" || key==L"range") && !actions.empty() && actions.back().key==key &&
        actions.back().value/10001==value/10001)actions.pop_back();
    if(actions.size()<128)actions.push_back({wstring(key),value,origin,target(key,value)});
}
void App::toast(wstring message,int duration) {
    notice=std::move(message);noticeEnd=ticks()+max(0,duration);
    for(auto& v:views)v.dirty=true;
}

Display const& App::display(int i) const {
    return screens[size_t(clamp(i,0,int(screens.size())-1))];
}
void App::refresh_screen() {
    if(exercise || stress || idle) {nextLayout=UINT64_MAX;return;}
    auto old=display(prefs.get(L"monitor"));
    screens=displays();
    for(auto& screen:screens)retain_tray(screen,old);
    auto const& d=display(prefs.get(L"monitor"));
    if(!same_tray(old,d)){blocked.clear();probeReady=false;probeStarted=0;dockRetry=0;}
    if(!quiet && d.shell && prefs.get(L"position")!=3 && prefs.get(L"bar") &&
       !(prefs.get(L"floating") && prefs.get(L"floatHideBar"))) {
        if(!probeStarted)probeStarted=now;
        if(blocked.empty() || !shell_panel(d))probe.request(d);
    }
    nextLayout=now+3200;
}

void App::layout(bool recheck) {
    if(renderTest)return;
    if(recheck)refresh_screen();
    needLayout=false;
    auto const& d=display(prefs.get(L"monitor"));
    auto const& fd=display(prefs.get(L"focusMonitor"));
    float scale=d.dpi/96.f;
    auto place=[&](int i,RECT r,float z,bool top) {
        if(views[i].visible || i==Bar)views[i].place(r,z,top);
    };
    auto slot=capsule_slot(d,blocked,capsule_width(Bar),prefs.get(L"position"),prefs.get(L"freeX"),prefs.get(L"freeY"),
                           fit_mode(Bar)==0?prefs.get(L"autoLimit"):0);
    fit_edges(slot,d,blocked,prefs.get(L"barCorner")!=0,prefs.get(L"barFullHeight")!=0);
    isDocked=slot.inside;isVertical=slot.vertical;
    bool inFocus=views[Focus].visible && !IsIconic(views[Focus].window) && prefs.get(L"fullscreen") && fd.monitor==d.monitor;
    bool hidden=prefs.get(L"position")!=3 && prefs.get(L"autoHide") && hidden_tray(d);
    const bool pending=!probeReady && probeStarted && now<probeStarted+900 && prefs.get(L"position")!=3;
    floating_layout();
    views[Bar].visible=prefs.get(L"bar") && !pending && !full && !inFocus && !hidden &&
        !(prefs.get(L"floatHideBar") && prefs.get(L"floating")) && (!prefs.get(L"hideIdle") || !track.title.empty());
    place(Bar,slot.rect,scale,true);
    arrange_dock(slot.inside?d.shell:nullptr,slot.rect);
    // A hidden or missing bar still gives the flyout a predictable anchor.
    bool onFloat=views[Float].visible && (flyoutOrigin==Float || !views[Bar].visible);
    auto anchor=onFloat?views[Float].rect:slot.rect;
    if(!prefs.get(L"panelLock"))customPanel=false;
    const auto& pd=display(customPanel?panelMonitor:screen_at({anchor.left,anchor.top},prefs.get(L"monitor")));
    float ph=prefs.get(L"panelCompact")?150.f:prefs.get(L"panelLyrics")?554.f:368.f;
    float pw=prefs.get(L"panelCompact")?376.f:420.f;
    float panelScale=min({pd.dpi/96.f*prefs.get(L"panelSize")/100.f,width(pd.work)/(pw+28),height(pd.work)/(ph+16)});
    int panelW=px(pw,panelScale),panelH=px(ph,panelScale);
    auto panel=customPanel?clamp_rect(box(panelBounds.left,panelBounds.top,panelW,panelH),pd.work):
        onFloat?floating_panel(pd,anchor,panelW,panelH):anchor_panel(pd,anchor,panelW,panelH);
    place(Panel,panel,panelScale,true);
    popup_layout();
    if(views[Quick].visible)quick_layout();
    if(views[Focus].visible) {
        bool fill=prefs.get(L"fullscreen")!=0;
        float z=fd.dpi/96.f;
        int w=min(px(1140,z),width(fd.work)), h=min(px(696,z),height(fd.work));
        auto region=fill?fd.area:box(fd.work.left+(width(fd.work)-w)/2,fd.work.top+(height(fd.work)-h)/2,w,h);
        if(!fill && views[Focus].shown && inside(fd.area,{views[Focus].rect.left,views[Focus].rect.top}) &&
            width(views[Focus].rect)==w && height(views[Focus].rect)==h)region=clamp_rect(views[Focus].rect,fd.work);
        place(Focus,region,min({z,width(region)/836.f,height(region)/540.f}),fill);
    }
    if(views[Settings].visible) {
        auto const& sd=views[Focus].visible?fd:d;
        auto work=sd.work;
        float z=min({sd.dpi/96.f,width(work)/864.f,height(work)/654.f});
        int w=px(836,z),h=px(636,z);
        auto r=box(work.left+(width(work)-w)/2,work.top+(height(work)-h)/2,w,h);
        if(views[Settings].shown && width(views[Settings].rect)==w && height(views[Settings].rect)==h) {
            auto previous=views[Settings].rect;
            for(auto const& m:screens)if(inside(m.area,{previous.left+10,previous.top+10})){r=clamp_rect(previous,m.work);break;}
        }
        place(Settings,r,z,true);
    }
    int game=prefs.get(L"game");
    bool showGame=game==1?playing():(game==2?!track.title.empty():(game==3 && now-lastSong<4000 && !track.title.empty()));
    views[Game].visible=full && showGame && !inFocus;
    if(views[Game].visible) {
        int w=px(float(prefs.get(L"gameWidth")),scale),h=px(prefs.get(L"gameCompact")?38.f:48.f,scale);
        int margin=px(32,scale);
        place(Game,clamp_rect(box(d.area.left+(width(d.area)-w)/2,prefs.get(L"gameTop")?d.area.top+margin:d.area.bottom-margin-h,w,h),d.area),scale,true);
        auto hwnd=views[Game].window;
        auto style=GetWindowLongPtrW(hwnd,GWL_EXSTYLE);
        auto wanted=prefs.get(L"gameControls")?(style&~WS_EX_TRANSPARENT):(style|WS_EX_TRANSPARENT);
        if(wanted!=style)SetWindowLongPtrW(hwnd,GWL_EXSTYLE,wanted);
    }
    for(auto& surface:views)if(!surface.visible && surface.shown)surface.show(false);
    if(!views[Bar].dock && views[Bar].shown && views[Bar].visible && !menuOpen &&
       !views[Panel].shown && !views[Settings].shown && (recheck || (slot.inside &&
       GetAncestor(WindowFromPoint({slot.rect.left+width(slot.rect)/2,slot.rect.top+height(slot.rect)/2}),GA_ROOT)==d.shell)))
        SetWindowPos(views[Bar].window,HWND_TOPMOST,0,0,0,0,SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|SWP_NOOWNERZORDER);
}

void App::activate(int index,bool visible) {
    if(index<0 || index>=ViewCount)return;
    if(index==Quick){menuOpen=visible;quickFocus=-1;lastActivity=now;}
    if(index==Settings && !visible)cancel_tag_drag();
    if(index==Panel)reset_panel();
    if(visible && (index==Settings || index==Focus) && panelClosing)activate(Panel,false);
    if(index==Settings && !visible) {stop_recording();searchOpen=false;searchText.clear();}
    auto& v=views[index];
    v.visible=visible;v.dirty=true;needLayout=true;
    if(index==Focus){focusInput=now;focusIdle=false;}
    if(!visible){
        if(index==Panel)customPanel=false;
        v.follow();v.show(false);
    }
    else if(v.shown && (index==Settings || index==Focus) && !quiet) {
        ShowWindow(v.window,SW_RESTORE);SetForegroundWindow(v.window);
    }
    if(index==Focus && !visible)gallery=false;
}

void App::present(int i,bool ok) {
    if(i<0 || i>=ViewCount)return;
    if(drawStart && diagnostics.enabled()){
        const auto elapsed=ticks()-drawStart;
        if(!ok || elapsed>=120)diagnostics.report(ok?diag::Fault::SlowFrame:diag::Fault::DrawFailed,elapsed,i);
        drawStart=0;
    }
    auto& v=views[i];
    if(!ok) {
        if(quiet) {exitCode=25+i;run=false;}
        v.dirty=true;
        return;
    }
    v.dirty=false;v.painted=now;
    if(idle && idleStart)++idlePaints;
    if(v.visible && !v.shown && !quiet) {
        if(i==Panel)lastActivity=ticks();
        v.show(true,i==Settings || i==Focus || i==Quick);
    }
}

void App::advance_rotation(float seconds) {
    if(sleeping || !playing() || !prefs.get(L"motion"))return;
    constexpr float turn=6.2831853f;
    const float delta=seconds*turn/prefs.get(L"spinSeconds");
    if(prefs.get(L"spin"))spin=fmodf(spin+delta,turn);
    if(prefs.get(L"islandSpin"))islandAngle=fmodf(islandAngle+delta,turn);
}

bool App::step(int delay) {
    if(!run || (frameLimit && frameNo>=frameLimit))return false;
    borrowed.clear();
    if((!quiet || idle) && delay>0 && actions.empty())
        MsgWaitForMultipleObjectsEx(0,nullptr,DWORD(delay),QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    else if(probeOnly) Sleep(35);
    MSG m{};
    for(int i=0;i<1024 && PeekMessageW(&m,nullptr,0,0,PM_REMOVE);i++) {
        if(m.message==WM_QUIT){run=false;return false;}
        TranslateMessage(&m);DispatchMessageW(&m);
    }
    Tick current=ticks();
    // DispatchMessage may be in a user-controlled native menu or dialog.
    // Count only actual update work, excluding waits and the message pump.
    const Tick work=diagnostics.enabled() && !sleeping?current:0;
    float seconds=lastFrame?min(0.2f,float(current-lastFrame)*0.001f):0;
    now=current;lastFrame=current;++frameNo;
    if(previewEnd && now>previewEnd)return false;
    if(probeOnly) {
        auto state=media.read();
        if(state->revision || now-started>7500) {
            auto list=displays();
            for(auto const& s:list)if(s.shell)++subPage;
            auto qqCount=std::count_if(state->sources.begin(),state->sources.end(),[](auto const& s){return qq_smtc(s.key,s.app);});
            std::printf("XMediaBar: GSMTC=%08x sessions=%d qqSMTC=%d displays=%zu taskbars=%d\n",
                unsigned(state->error),state->sessionCount,int(qqCount),list.size(),subPage);
            exitCode=!state->revision || FAILED(state->error)?33:0;
            return false;
        }
        return true;
    }
    // Process queued actions against the very snapshot that produced their
    // hit targets. The service verifies song and session again before acting.
    if(actions.empty()){update_media();update_tick();}
    if(!sleeping && prefs.get(L"motion"))phase=fmodf(phase+seconds,7200.f);
    advance_rotation(seconds);
    if(views[Deck].visible && !sleeping){
        float targetArm=playing()?1.f:0.f;
        if(targetArm!=armPosition){
            float stepSize=seconds*2.45f;
            armPosition=prefs.get(L"motion")?clamp(targetArm,armPosition-stepSize,armPosition+stepSize):targetArm;
            views[Deck].dirty=true;
        }
    }
    if (renderTest)render_setup();
    if (stress)stress_step();
    update_clock();
    if (!renderTest) {
        auto const& d=display(prefs.get(L"monitor"));
        Blocked result;
        if(probe.read(d,result)) {
            if(keep_probe(d,result) && (blocked.empty() || !shell_panel(d))) {
                blocked=std::move(result);probeReady=true;needLayout=true;
            } else if(blocked.empty()) {
                nextLayout=min(nextLayout,now+(probeReady?1000:250));
            }
        }
        if(!probeReady && probeStarted && now>=probeStarted+900){probeReady=true;needLayout=true;}
        if(now>=nextCheck) {
            auto fullscreen=exercise || stress?fakeFullscreen:covers(d);
            if(full!=fullscreen) {full=fullscreen;needLayout=true;}
            primaryFull=d.primary?full:(!quiet && covers(screens.front()));
            if(views[Panel].visible && !prefs.get(L"panelLock")) {
                const auto& rect=views[Panel].rect;
                const auto& pd=display(screen_at({rect.left,rect.top},prefs.get(L"monitor")));
                if(pd.monitor==d.monitor?full:!quiet && covers(pd))activate(Panel,false);
            }
            const bool wantBar=prefs.get(L"bar") && !(prefs.get(L"floating") && prefs.get(L"floatHideBar"));
            if(full || (wantBar && (prefs.get(L"autoHide") || (!probeReady && probeStarted) ||
               (isDocked && !views[Bar].dock))) || (screens.size()>1 && prefs.get(L"floating")))needLayout=true;
            if(views[Panel].shown && !prefs.get(L"panelLock") && !menuOpen && !inDialog && !quiet) {
                POINT pt{};GetCursorPos(&pt);
                if(inside(views[Panel].rect,pt) || (views[Bar].shown && inside(views[Bar].rect,pt)) ||
                   (views[Float].shown && inside(views[Float].rect,pt)))lastActivity=now;
                else if(now>=lastActivity+1800 && !views[Panel].holding && !panelClosing)panel_request(false);
            }
            nextCheck=now+300;
        }
        overlay_tick();
        fit_tick();
        photo_tick();
        if(needLayout || now>=nextLayout)layout(now>=nextLayout);
    }
    // The software renderer has already destroyed each inactive canvas.
    // Return cached free heap blocks only after large windows stay closed.
    // Never trim resident pages or interrupt a new interaction.
    if(reclaimAfter && now>=reclaimAfter && (sleeping || (actions.empty() && !inDialog &&
        (!views[Focus].visible || IsIconic(views[Focus].window)) &&
        (!views[Settings].visible || IsIconic(views[Settings].window)) &&
        !views[Panel].visible && !views[Card].dragging && !views[Bar].holding))) {
        HEAP_OPTIMIZE_RESOURCES_INFORMATION opt{HEAP_OPTIMIZE_RESOURCES_CURRENT_VERSION,0};
        HeapSetInformation(nullptr,HeapOptimizeResources,&opt,sizeof(opt));
        lastReclaim=now;reclaimAfter=0;
    }
    if(exercise)exercise_step();
    if(idle)idle_step();
#ifdef XMB_TEST_PUBLISHER
    publish_test_step(*this);
#endif
    if(prefs.dirty && now>=prefs.dirty && !prefs.save())toast(L"未能保存设置，请检查本地目录");
    if(diagnostics.enabled() && !sleeping)diagnostic_tick(work?ticks()-work:0);
    return run;
}
} // namespace mb
