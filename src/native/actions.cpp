#include "app.hpp"
#include "desktop.hpp"
#include <shobjidl.h>
#include <commdlg.h>
#include <wrl.h>

namespace mb {
namespace {
template<class T> bool has(vector<T> const& a,int index) {
    return index>=0 && index<int(a.size());
}
struct ClockInput {
    int duration,position;
    Tick confirmed=0;
    bool canSetLength=false,hasManual=false,overdue=false;
    std::optional<int> manualDuration{};
};
INT_PTR CALLBACK clock_dialog(HWND window,UINT message,WPARAM wp,LPARAM lp) {
    if(message==WM_INITDIALOG) {
        SetWindowLongPtrW(window,DWLP_USER,lp);
        auto& input=*reinterpret_cast<ClockInput*>(lp);
        auto status=input.overdue?wstring(L"进度未知，请参考播放器显示的时间"):L"打开时的估计进度  "+format_time(input.position);
        if(input.duration)status+=L" / "+format_time(input.duration);
        SetDlgItemTextW(window,1002,status.c_str());
        SendDlgItemMessageW(window,1001,EM_SETLIMITTEXT,16,0);
        SendDlgItemMessageW(window,1003,EM_SETLIMITTEXT,16,0);
        if(!input.canSetLength) {
            SetDlgItemTextW(window,1003,format_time(input.duration).c_str());
            EnableWindow(GetDlgItem(window,1003),FALSE);
            SetDlgItemTextW(window,1004,L"跟随播放器");
        } else if(input.hasManual) {
            auto text=format_time(input.duration);
            if(auto part=input.duration%1000)text+=L"."+std::to_wstring(part+1000).substr(1);
            SetDlgItemTextW(window,1003,text.c_str());
            SetDlgItemTextW(window,1004,L"留空可取消手动时长");
        }
        SetFocus(GetDlgItem(window,1001));return FALSE;
    }
    if(message==WM_CLOSE || (message==WM_COMMAND && LOWORD(wp)==IDCANCEL)){
        EndDialog(window,IDCANCEL);return TRUE;
    }
    if(message!=WM_COMMAND || LOWORD(wp)!=IDOK)return FALSE;
    auto& input=*reinterpret_cast<ClockInput*>(GetWindowLongPtrW(window,DWLP_USER));
    wchar_t text[18]{};
    std::optional<int> length;
    if(input.canSetLength) {
        GetDlgItemTextW(window,1003,text,int(std::size(text)));
        if(!trim(text).empty()) {
            length=parse_alignment(text,0);
            if(!length || *length<1000) {
                SetDlgItemTextW(window,1002,L"请按 分:秒 输入总时长，或留空。");
                SendDlgItemMessageW(window,1003,EM_SETSEL,0,-1);
                SetFocus(GetDlgItem(window,1003));return TRUE;
            }
        } else if(input.hasManual)length=0;
    }
    GetDlgItemTextW(window,1001,text,int(std::size(text)));
    if(auto value=parse_alignment(text,length.value_or(input.duration))){
        input.manualDuration=length;
        input.position=*value;input.confirmed=ticks();EndDialog(window,IDOK);
    } else {
        SetDlgItemTextW(window,1002,L"请按 分:秒 输入，不能超过或等于歌曲时长。");
        SendDlgItemMessageW(window,1001,EM_SETSEL,0,-1);
        SetFocus(GetDlgItem(window,1001));
    }
    return TRUE;
}
}
void App::set(wstring_view key,int value) {
    if(key==L"fitBar" || key==L"fitOverlay"){fit_target(key==L"fitBar"?Bar:Float,value);return;}
    if(key==L"page" || key==L"subPage" || key==L"searchOpen" || key==L"sourceOrder")cancel_tag_drag();
    if(key==L"dockFailed"){drop_dock(true);needLayout=true;return;}
    if(key==L"released") {
        if(value<0 || value>=ViewCount)return;
        auto& v=views[value];
        v.painted=0;v.dirty=true;v.hits.clear();v.hovered={};
        if((value==Focus || value==Settings || value==Panel || value==Card || value==Deck) && !renderTest)
            reclaimAfter=max(now+1500,lastReclaim?lastReclaim+12000:Tick(0));
        return;
    }
    if(key==L"page") {
        stop_recording();searchOpen=false;searchIndex=0;searchText.clear();
        page=clamp(value,0,9);subPage=0;
    }
    else if(key==L"searchOpen") {
        stop_recording();searchOpen=value!=0;searchIndex=0;searchText.clear();
        if(searchOpen && !quiet)SetFocus(views[Settings].window);
    }
    else if(key==L"searchIndex")searchIndex=clamp(value,0,127);
    else if(key==L"subPage"){
        subPage=clamp(value,0,page==0?8:page==1?7:page==2?6:5);
        if(page==8 && subPage==3)refresh_reports();
    }
    else if(key==L"glassSample")glassSample=clamp(value,0,2);
    else if(key==L"sampleLight")sampleLight=value!=0;
    else if(key==L"telemetry") {
        if(quiet || demo || !persist || prefs.root.empty()){toast(L"退出演示后可启用本地诊断");return;}
        if(!prefs.set(key,value==1))return;
        configure_diagnostics();
        if(!prefs.save()) {
            prefs.set(key,0);diagnostics.stop();
            toast(L"本次诊断已关闭，设置保存失败，请检查本地目录");
        }
        media.configure(prefs.options());
        refresh_reports();
    }
    else if(key==L"gallery"){gallery=value!=0;focusInput=now;focusIdle=false;}
    else if(key==L"galleryPage")galleryPage=clamp(value,0,2);
    else if(key==L"sourcePage")sourcePage=clamp(value,0,max(0,(get(L"sources")-1)/5));
    else if(key==L"mixPage")mixPage=clamp(value,0,max(0,(int(mix.sessions.size())-1)/4));
    else if(key==L"devicePage")devicePage=clamp(value,0,max(0,(int(mix.devices.size())-1)/3));
    else if(key==L"songPage")songPage=clamp(value,0,max(0,(int(prefs.tracks.size())-1)/7));
    else if(key==L"folderPage")folderPage=clamp(value,0,max(0,(int(prefs.folders.size())-1)/5));
    else if(key==L"choicePage")choicePage=clamp(value,0,catalog?max(0,(int(catalog->choices.size())-1)/5):0);
    else if(key==L"plainRow")plainRow=max(0,value);
    else if(key==L"offset" && !identity.empty()) {
        song.offset=clamp(value,-600000,600000);song.calibrated=true;prefs.remember(track,song);
    } else if(key==L"playerOffset" && !playerKey.empty()){
        prefs.calibrate_player(playerKey,value);
    } else if(key==L"startup" || key==L"watchPlayer") {
        int mode=key==L"watchPlayer"?value:value?link::direct:link::off;
        if(mode!=link::off && mode!=link::direct && !link::valid(mode))return;
        if(quiet || demo || !persist)toast(L"静音演示不会更改启动项");
        else if(set_startup(mode)){
            startupMode=mode;
            toast(mode==link::off?L"已关闭自动启动":mode==link::direct?L"已设置为登录时启动":L"已开启联动，登录后将等待播放器");
        } else {
            startupMode=link::current(exe_path().parent_path());
            toast(startupMode==link::other?L"已有其他版本的启动项，未覆盖":L"无法保存，请检查路径长度和联动组件");
        }
    } else {
        if(key==L"card" && !value && autoCard){
            autoCard=false;cardDismissed=true;activate(Card,false);return;
        }
        if(key==L"scene" || (key==L"focusShuffle" && value)){
            if(prefs.set(L"photoActive",0))invalidate();
        }
        if(key==L"photoActive" && value){
            if(!prefs.get(L"photoSaved"))return;
            photoError=false;prefs.set(L"focusShuffle",0);
        }
        const bool priorityChange=key==L"sourceOrder" || key==L"preferPlayer";
        const int previousSetting=priorityChange?lyric_setting():0;
        if(key==L"islandWidth" || key==L"lowerWidth" || key==L"floatWidth"){
            if(prefs.set(L"fitFloat",0)){needLayout=true;invalidate();}
        }
        if(!prefs.set(key,value))return;
        if(key==L"floatScreen"){prefs.set(L"floatX",-131072);prefs.set(L"floatY",-131072);}
        if(key==L"floatScreen" || key==L"orbSide"){prefs.set(L"orbX",-131072);prefs.set(L"orbY",-131072);}
        if(key==L"cardCorner"){prefs.set(L"cardX",-131072);prefs.set(L"cardY",-131072);}
        if(key==L"changeCard"){changeUntil=0;if(value)prefs.set(L"notify",0);}
        if(key==L"notify" && value){changeUntil=0;prefs.set(L"changeCard",0);}
        if(key==L"other" || key==L"desktop" || key==L"cloudQueue" || key==L"beefweb" || key==L"lx") {
            if(!demo)media.configure(prefs.options());
        }
        if(key==L"hotkeys")register_keys();
        if(key==L"trayClick" && tray.hWnd && !quiet) {
            auto tip=tray;tip.uFlags=NIF_TIP;
            wcscpy_s(tip.szTip,value?L"XMediaBar · 左键展开，右键菜单":L"XMediaBar · 右键菜单");
            Shell_NotifyIconW(NIM_MODIFY,&tip);
        }
        if(key==L"updateAuto")updateAfter=0;
        if(priorityChange)priority_changed(previousSetting);
        if(key==L"cloudArt" || key==L"localArt" || key==L"embedded")reload_art();
        if(key==L"embedded" || key==L"lx" || key==L"lyricCache")reload_lyrics(false);
        if(key==L"card")activate(Card,value!=0);
        if(key==L"deck")activate(Deck,value!=0);
        if(key==L"deckScreen"){prefs.set(L"deckX",-131072);prefs.set(L"deckY",-131072);}
        if(key==L"floating" || key==L"floatHideBar" || key==L"bar"){
            if(key==L"floatHideBar" && !value)prefs.set(L"bar",1);
            nextLayout=0;
        }
        if(key==L"monitor" || key==L"position") {
            if(key==L"monitor"){probeReady=false;blocked.clear();probeStarted=0;}
            dockRetry=0;nextLayout=0;
        }
        if(key==L"focusMonitor" || key==L"fullscreen")views[Focus].rect={};
        if(key==L"game" || key==L"gameCompact" || key==L"gameControls")nextCheck=0;
        needLayout=true;
    }
    invalidate();
}
void App::transport(Control op,int value) {
    if(op==Control::Refresh) {
        if(!demo) {
            media.configure(prefs.options());
            media.queue({op,0,{},{}});
            toast(L"正在重连媒体源");
        }
        nextLayout=0;return;
    }
    if(op==Control::Favorite && track.player==L"Spotify" && spotifyState.linked) {
        if(spotify_ready() && !spotifyState.working) {
            spotify.request(Spotify::Save,value);
            spotifyState=spotify.read();
            toast(L"正在同步 Spotify 音乐库");
        } else toast(L"请在媒体源 → Spotify 确认本机和播放状态");
        return;
    }
    if(op==Control::Favorite && !identity.empty() && !(track.caps&Favorite)) {
        song.heart=!song.heart;prefs.remember(track,song);
        toast(song.heart?L"已加入本地喜欢":L"已从本地喜欢移除");return;
    }
    if(track.source.empty()){toast(L"请先选择媒体源");return;}
    int permission=1<<int(op);
    if(!(track.caps&permission)){toast(L"播放器未开放此操作");return;}
    if(op==Control::Seek) {
        if(track.duration<=0)return;
        value=clamp(value,0,track.duration);
        for(auto& v:views)if(v.browseRow>=0)v.follow();
        requestedSeek=value;seekEnd=now+1200;
    }
    if(demo) {
        switch(op) {
            case Control::Toggle:
                track.position=track.time(now);track.sampled=now;
                demoPlaying=track.playing=!track.playing;break;
            case Control::Previous:demo_track(demoIndex-1);break;
            case Control::Next:demo_track(demoIndex+1);break;
            case Control::Repeat:track.repeat=clamp(value,0,2);break;
            case Control::Shuffle:track.shuffle=value!=0;break;
            case Control::Seek:track.position=value;track.sampled=now;break;
            default:break;
        }
    } else media.queue({op,value,track.source,identity});
    invalidate();
}

void App::adjust(int index,int value,AudioCommand::Kind kind) {
    if(index<0)index=current_audio()?mix.selected:-1;
    if(!has(mix.sessions,index)){toast(L"未找到对应的应用音量，请检查合成器");return;}
    auto& s=mix.sessions[index];
    if(!demo)audio.queue({kind,s.key,value});
    if(kind==AudioCommand::Mute)s.muted=!s.muted;
    else s.volume=clamp((kind==AudioCommand::Set?0:s.volume)+value,0,100);
    if(current_audio() && mix.selected==index){
        volume=s.volume;volumeEnd=now+1280;volumeDelta=value;
    }
    invalidate();
}
void App::output(int index) {
    if(!has(mix.devices,index))return;
    auto& d=mix.devices[index];
    if(demo || quiet){toast(L"静音演示不会更改系统音频输出");return;}
    if(!d.current)audio.queue({AudioCommand::Output,d.id,0});
}

void App::dialog(wstring_view kind) {
    if(quiet || inDialog)return;
    bool folder=kind==L"folder",art=kind==L"artFile";
    bool manifest=kind==L"updateLocal",backgroundFile=kind==L"photoPick";
    if(backgroundFile && photoTask.valid()){toast(L"正在载入图片");return;}
    if(!folder && !manifest && !backgroundFile && identity.empty()){toast(L"请选择一首歌曲");return;}
    if(demo && folder){toast(L"可在退出演示后配置匹配目录");return;}
    Microsoft::WRL::ComPtr<IFileOpenDialog> pick;
    if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&pick)))) {
        toast(L"无法打开文件选择器");return;
    }
    DWORD flags=0;pick->GetOptions(&flags);
    flags|=FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST|FOS_DONTADDTORECENT|FOS_NOCHANGEDIR;
    if(folder)flags|=FOS_PICKFOLDERS;
    else {
        COMDLG_FILTERSPEC list[]={{L"歌词、字幕与文本",L"*.lrc;*.spl;*.yrc;*.qrc;*.ttml;*.xml;*.srt;*.vtt;*.txt"},
            {L"读取本地音频中的歌词标签",L"*.mp3;*.flac;*.m4a;*.ogg;*.oga;*.opus;*.wma;*.wav"}};
        COMDLG_FILTERSPEC pictures[]={{L"本地图片",L"*.png;*.jpg;*.jpeg;*.webp;*.bmp"}};
        COMDLG_FILTERSPEC release[]={{L"XMediaBar 发布清单",L"XMediaBar-win-x64.json;*.json"}};
        COMDLG_FILTERSPEC backgrounds[]={{L"本地背景 · 最大 20 MiB",L"*.jpg;*.jpeg;*.png;*.webp"}};
        pick->SetFileTypes(manifest||backgroundFile||art?1:2,manifest?release:backgroundFile?backgrounds:art?pictures:list);
        flags|=FOS_FILEMUSTEXIST;
    }
    pick->SetOptions(flags);
    pick->SetTitle(backgroundFile?L"选择专注背景":manifest?L"选择与 MSI 或 ZIP 同目录的发布清单":folder?L"选择本地歌词与封面目录":art?L"为当前歌曲选择封面":L"为当前歌曲选择歌词");
    HWND owner=views[Settings].shown?views[Settings].window:views[Focus].shown?views[Focus].window:nullptr;
    inDialog=true;
    auto result=pick->Show(owner);
    inDialog=false;lastActivity=ticks();
    if(FAILED(result))return;
    Microsoft::WRL::ComPtr<IShellItem> item;
    PWSTR path=nullptr;
    if(FAILED(pick->GetResult(&item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH,&path)) || !path)return;
    wstring chosen=path;CoTaskMemFree(path);
    if(backgroundFile){
        if(!local_path(chosen))toast(L"请选择本机图片");
        else load_photo(chosen);
        return;
    }
    if(manifest) {
        if(updates.start(UpdateAction::Local,chosen)){updateInfo=updates.read();invalidate();}
        return;
    }
    if(!demo && !folder){
        auto current=media.read();
        if(!current || current->track.source!=track.source || current->track.identity()!=identity) {
            toast(L"歌曲已更换，请重新选择");return;
        }
    }
    if(folder) {
        if(!prefs.add_folder(std::move(chosen))){toast(L"请添加新的本机目录，最多 16 项");return;}
        set(L"folderPage",int(prefs.folders.size()-1)/5);reload_art();
    }
    else if(art) {song.cover=std::move(chosen);prefs.remember(track,song);reload_art();return;}
    else {song.file=std::move(chosen);prefs.remember(track,song);prefs.select_match(identity,{});}
    reload_lyrics(true);
}

void App::reset_positions() {
    for(auto key:{L"monitor",L"position",L"focusMonitor",L"width"})prefs.set(key,0);
    prefs.set(L"cardX",-131072);prefs.set(L"cardY",-131072);
    prefs.set(L"floatX",-131072);prefs.set(L"floatY",-131072);
    prefs.set(L"orbX",-131072);prefs.set(L"orbY",-131072);
    prefs.set(L"deckX",-131072);prefs.set(L"deckY",-131072);prefs.set(L"deckScreen",0);
    prefs.set(L"deckLock",0);prefs.set(L"deckPass",0);
    for(auto key:{L"floatScreen",L"floating",L"floatAvoid",L"cardPass",L"cardLock",L"floatLock",L"barLock"})prefs.set(key,0);
    prefs.set(L"floatHideBar",1);prefs.set(L"islandTop",12);prefs.set(L"lowerDistance",16);
    prefs.set(L"cardCorner",3);prefs.set(L"changeScreen",0);
    if(views[Panel].visible)activate(Panel,false);
    customPanel=false;cardDismissed=false;
    prefs.set(L"bar",1);prefs.set(L"hideIdle",0);
    views[Settings].rect={};views[Focus].rect={};
    nextLayout=0;needLayout=true;toast(L"已恢复窗口位置");
}
void App::command(wstring_view key,int value,int origin) {
    lastActivity=now;
    if(key==L"quit" || key==L"pauseLink"){
        rearmOnExit=key==L"quit" && !quiet && !demo && persist && link::valid(startupMode);
        run=false;return;
    }
    if(key==L"sync") {
        if(needLayout && !renderTest)layout(nextLayout==0);
        update_clock();return;
    }
    if(key==L"quickMore"){context(origin,quickPoint);return;}
    if(key.starts_with(L"diag")) {diagnostic_action(key,value);return;}
    if(key==L"show") {
        if(value==Panel)flyoutOrigin=origin;
        if(value==Panel && !quiet)panel_request(true);
        else activate(value,true);
    }
    else if(key==L"mode")choose_mode(value);
    else if(key==L"effectSample")effectSample=clamp(value,1,8);
    else if(key==L"sourceScope" || key==L"sourceTag" || key==L"sourceMove"){
        const int previousSetting=lyric_setting();
        auto before=prefs.priority;
        auto& priority=prefs.priority;
        if(key==L"sourceScope"){
            if(value<0 || value>2)return;
            priority.scope=value;
        } else if(key==L"sourceTag"){
            int id=priority.item(value);
            if(id<0)return;
            priority.checked^=1<<id;
        } else if(value<0 || value>=9 || !priority.move(value/3,value%3))return;
        if(priority==before)return;
        prefs.changed();
        priority_changed(previousSetting);
    }
    else if(key==L"restoreFloat") {
        prefs.set(L"floatX",-131072);prefs.set(L"floatY",-131072);needLayout=true;
    }
    else if(key==L"orbEdge"){
        prefs.set(L"orbX",-131072);prefs.set(L"orbY",-131072);prefs.set(L"orbSide",value);needLayout=true;
    }
    else if(key==L"noticeTest"){
        if(track.title.empty())toast(L"播放歌曲或打开静音演示后即可预览");
        else {changeUntil=now+prefs.get(L"changeSeconds")*1000;needLayout=true;}
    }
    else if(key==L"restoreInput"){
        prefs.set(L"cardPass",0);prefs.set(L"floatAvoid",0);prefs.set(L"deckPass",0);needLayout=true;
        toast(L"已恢复所有悬浮窗口的鼠标交互");
    }
    else if(key==L"componentUp" || key==L"componentDown") {
        prefs.move_component(value,value+(key==L"componentUp"?-1:1));
    } else if(key==L"componentReset"){
        prefs.components=defaultComponents;prefs.changed();
        for(auto flag:{L"barCover",L"barText",L"barSpectrum",L"barButtons"})prefs.set(flag,1);
        for(auto flag:{L"barHeart",L"barVolume",L"barDevice",L"hoverButtons"})prefs.set(flag,0);
    }
    else if(key==L"openPlayer") {
        if(quiet || demo || !prefs.get(L"desktop"))toast(L"请先退出演示并打开桌面适配");
        else if(!reveal_player(track))toast(L"无法确认唯一的同曲播放器窗口");
    }
    else if(key==L"checkCover")check_cover();
    else if(key==L"recordKey" && value>=0 && value<5) {
        if(shortcutIndex==value)stop_recording();
        else {
            shortcutIndex=value;register_keys();
            if(!quiet)SetFocus(views[Settings].window);
        }
    }
    else if(key==L"defaultKeys")change_shortcuts(defaultKeys);
    else if(key.starts_with(L"spotify"))spotify_action(key);
    else if(key.starts_with(L"spw"))spw_action(key);
    else if(key.starts_with(L"update"))update_action(key);
    else if(key==L"hide"){
        if(value==Panel && !quiet)panel_request(false);
        else activate(value,false);
    }
    else if(key==L"minimize" && (origin==Settings || origin==Focus)){
        if(!quiet)ShowWindow(views[origin].window,SW_MINIMIZE);
    } else if(key==L"resetPosition")reset_positions();
    else if(key==L"toggle")transport(Control::Toggle,0);
    else if(key==L"prev")transport(Control::Previous,0);
    else if(key==L"next")transport(Control::Next,0);
    else if(key==L"repeat")transport(Control::Repeat,value);
    else if(key==L"shuffle")transport(Control::Shuffle,value);
    else if(key==L"heart")transport(Control::Favorite,value);
    else if(key==L"savedHeart" && value>=0 && value<int(prefs.tracks.size())) {
        auto it=std::next(prefs.tracks.begin(),value);
        it->second.heart=!it->second.heart;
        if(it->first==identity)song.heart=it->second.heart;
        if(it->second.empty())prefs.tracks.erase(it);
        prefs.changed();set(L"songPage",songPage);
    }
    else if(key==L"bookmark") {
        if(!identity.empty()) {
            song.heart=!song.heart;prefs.remember(track,song);
            toast(song.heart?L"已标记为本地喜欢":L"已移除本地标记");
        }
    } else if(key==L"refresh")transport(Control::Refresh,0);
    else if(key==L"seekPercent")transport(Control::Seek,int(int64_t(track.duration)*clamp(value,0,10000)/10000));
    else if((key==L"browse" || key==L"follow") && (origin==Panel || origin==Card || origin==Focus)) {
        auto& v=views[origin];
        auto doc=document();
        if(key==L"follow" || !doc) {v.follow();return;}
        const int base=v.browseRow>=0?v.browseRow:max(0,row);
        const int next=clamp(base+clamp(value,-20000,20000),0,int(doc->lines.size())-1);
        if(doc->timed) {
            v.browseRow=next;v.browseUntil=now+5500;v.dirty=true;
        } else {plainRow=next;invalidate();}
    }
    else if(key==L"alignClock") {
        if(!get(L"canAlign") || inDialog || quiet || origin<0 || origin>=ViewCount)return;
        ClockInput input{track.duration,position};
        input.canSetLength=!track.reported_duration();
        input.hasManual=track.durationSource==DurationSource::Manual;
        input.overdue=waitingForClock;
        auto source=track.source,id=identity;
        inDialog=true;
        auto answer=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(103),views[origin].window,
                                    clock_dialog,reinterpret_cast<LPARAM>(&input));
        inDialog=false;lastActivity=ticks();
        if(answer==-1)toast(L"无法打开本地进度校准窗口");
        if(answer!=IDOK)return;
        media.queue({Control::AlignLyrics,input.position,source,id,input.confirmed,input.manualDuration});
        for(auto& v:views)v.follow();
    }
    else if(key==L"alignLyrics") {
        auto doc=document();
        if(!get(L"canAlign") || !doc || !doc->timed || !doc->at(value))return;
        int start=bounded_ms(int64_t(doc->at(value)->start)-doc->offset-lyric_offset());
        if(track.duration && start>=track.duration){toast(L"这句已超出歌曲时长");return;}
        media.queue({Control::AlignLyrics,start,track.source,identity,ticks()});
        for(auto& v:views)v.follow();
    }
    else if(key==L"jump") {
        auto doc=document();
        if(doc && doc->at(value)) {
            if(doc->timed)transport(Control::Seek,bounded_ms(int64_t(doc->at(value)->start)-doc->offset-lyric_offset()));
            else plainRow=value;
        }
    } else if(key==L"volume")adjust(-1,value,AudioCommand::Adjust);
    else if(key==L"mixDrag" && value>=0)adjust(value/10001-1,(value%10001+50)/100,AudioCommand::Set);
    else if(key==L"mute")adjust(value,0,AudioCommand::Mute);
    else if(key==L"device")output(value);
    else if(key==L"source" && !demo) {
        if(value==-2)prefs.pinned=QQSessionPin;
        else if(value<0)prefs.pinned.clear();
        else if(snapshot && has(snapshot->sources,value))prefs.pinned=snapshot->sources[value].key;
        else return;
        prefs.changed();media.configure(prefs.options());
        toast(prefs.pinned.empty()?L"已恢复自动跟随":L"已固定媒体源");
    } else if(key==L"fontPick" && !quiet && !inDialog) {
        LOGFONTW logFont{};
        wcsncpy_s(logFont.lfFaceName,prefs.textFamily.empty()?L"Microsoft YaHei UI":prefs.textFamily.c_str(),_TRUNCATE);
        logFont.lfCharSet=DEFAULT_CHARSET;logFont.lfHeight=-18;
        CHOOSEFONTW pick{sizeof(pick)};
        pick.hwndOwner=views[Settings].window;pick.lpLogFont=&logFont;
        pick.Flags=CF_SCREENFONTS|CF_TTONLY|CF_NOVERTFONTS|CF_FORCEFONTEXIST|CF_INITTOLOGFONTSTRUCT|CF_NOSIZESEL|CF_NOSTYLESEL;
        inDialog=true;auto chosen=ChooseFontW(&pick);inDialog=false;lastActivity=ticks();
        if(chosen && logFont.lfFaceName[0] && logFont.lfFaceName[0]!=L'@'){
            prefs.textFamily=logFont.lfFaceName;prefs.changed();
        } else if(!chosen && CommDlgExtendedError())toast(L"系统字体选择窗口无法打开");
    } else if(key==L"fontReset") {
        prefs.textFamily.clear();prefs.changed();
        for(auto option:{L"fontScale",L"captionScale",L"focusFont"})prefs.set(option,100);
    } else if(key==L"photoRemove"){
        if(photoTask.valid()){toast(L"正在载入图片，请稍后再试");return;}
        if(!demo && !quiet && persist && !forget_picture(prefs.root)){toast(L"无法移除背景副本");return;}
        prefs.set(L"photoSaved",0);prefs.set(L"photoActive",0);photo.reset();photoError=false;
    } else if(key==L"file" || key==L"folder" || key==L"artFile" || key==L"photoPick")dialog(key);
    else if(key==L"resetArt"){song.cover.clear();prefs.remember(track,song);reload_art();}
    else if(key==L"removeFolder" || key==L"moveFolder" || key==L"scanFolders") {
        if(key==L"scanFolders")prefs.catalog.reset();
        else if(!prefs.edit_folder(value,key==L"removeFolder"))return;
        set(L"folderPage",key==L"moveFolder"?(value-1)/5:folderPage);
        reload_lyrics(false);reload_art();
        if(key==L"removeFolder")toast(L"已解除目录关联，原文件保留");
        if(key==L"scanFolders")toast(L"已刷新目录，下次查找会重新索引");
    }
    else if(key==L"resetFile"){
        song.file.clear();prefs.remember(track,song);prefs.select_match(identity,{});reload_lyrics(false);
        toast(L"已恢复自动匹配");
    }
    else if(key==L"findMatches")lookup_lyrics();
    else if(key==L"pasteQQ")paste_qq_link();
    else if(key==L"applyMatch")apply_choice(value);
    else if(key==L"purgeLyrics") {
        if(!persist || demo || quiet || prefs.root.empty())toast(L"演示不会清除本机缓存");
        else {
            LyricQuery q;q.track=track;q.track.picture.reset();q.purge=true;
            q.cacheDir=prefs.root/L"lyrics";lyricService.submit(std::move(q));
        }
    }
    else if(key==L"retry")reload_lyrics(true);
    else if(key==L"followOffset" && !identity.empty()){
        song.offset=0;song.calibrated=false;prefs.remember(track,song);
    }
    else if(key==L"sound" && !quiet)ShellExecuteW(nullptr,L"open",L"ms-settings:sound",nullptr,nullptr,SW_SHOWNORMAL);
    else if(!quiet && (key==L"identify" || key==L"projectHome" || key==L"melosHome")) {
        const auto url=key==L"projectHome"?L"https://github.com/polaurs/xmediabar":
                       key==L"melosHome"?L"https://github.com/Yourkaikai/Melos":
                       L"https://www.shazam.com/";
        auto result=ShellExecuteW(nullptr,L"open",url,nullptr,nullptr,SW_SHOWNORMAL);
        if(INT_PTR(result)<=32)toast(L"无法打开默认浏览器");
    }
    else if((key==L"demo" && !demo) || (key==L"live" && demo)) {
        if(quiet || previewEnd)return;
        if(photoTask.valid()){toast(L"请等待背景图片载入完成");return;}
        photo.reset();photoError=false;
        stop_recording();searchOpen=false;searchText.clear();
        if(!demo) {
            diagnostics.stop();reports={};reportIndex=0;
            prefs.save();livePrefs=prefs;demo=true;prefs=Preferences{};prefs.temporary=true;
            media.configure(Options{false,false,false,false,L"demo/none"});
            updates.close();updateInfo={};
            spotify.close();spotifyState={};spotifyClient.clear();spw_reset();
            audio.watch({},0,false);
            lyricService.submit({});
            identity.clear();demoPlaying=true;demo_track(0);sourceStatus=L"静音演示";
        } else {
            if(!claim_instance()){toast(L"已有实例正在连接播放器，请使用该实例");return;}
            demo=false;persist=true;
            if(livePrefs) {prefs=std::move(*livePrefs);livePrefs.reset();}
            else {prefs=Preferences{};prefs.root=data_root();prefs.load();}
            startupMode=link::current(exe_path().parent_path());
            identity.clear();playerKey.clear();track={};song={};mix={};lyrics.reset();snapshot.reset();reset_choices();reload_art();
            configure_diagnostics();
            sourceStatus=L"正在连接播放器…";media.start(prefs.options());spotify.start(prefs.root);
            if(page==8 && subPage==3)refresh_reports();
        }
        autoCard=false;cardDismissed=false;changeUntil=0;customPanel=false;
        activate(Deck,prefs.get(L"deck")!=0);
        activate(Card,prefs.get(L"card")!=0);register_keys();nextLayout=0;volumeEnd=0;noticeEnd=0;
    }
    if(needLayout && !renderTest)layout(nextLayout==0);
    update_clock();invalidate();
}
} // namespace mb
