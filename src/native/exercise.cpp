#include "app.hpp"
#include <cstdio>
#include <psapi.h>

// Only used in --exercise, --idle-test and --stress. All windows are hidden and all input
// goes to our own HWNDs. There is no SendInput, active player or desktop capture.
namespace mb {
void App::exercise_step() {
    auto require=[&](bool ok,char const* message) {
        if(!ok && run) {
            std::fprintf(stderr,"UI check %d failed: %s\n",frameNo,message);
            exitCode=80;run=false;
        }
    };
    auto click=[&](int i,PCWSTR name,int value=0,float fraction=0.5f) {
        auto& v=views[i];
        if(!v.visible || v.hits.empty()){require(false,"missing or invisible surface");return;}
        for(auto const& h:v.hits)if(h.action==name && h.value==value) {
            int x=h.rect.left+int(width(h.rect)*fraction);
            int y=(h.rect.top+h.rect.bottom)/2;
            auto hit=v.hit(x,y);
            if(hit.action!=name || hit.value!=value) {
                std::fprintf(stderr,"Hit %ls intercepted by %ls\n",name,hit.action.c_str());
                require(false,"overlapping hit targets");return;
            }
            SendMessageW(v.window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));
            SendMessageW(v.window,WM_LBUTTONUP,0,MAKELPARAM(x,y));
            return;
        }
        std::fprintf(stderr,"No target %ls(%d) on window %d (%zu hits)\n",name,value,i,v.hits.size());
        require(false,"missing target");
    };
    auto key=[&](int i,WPARAM code){SendMessageW(views[i].window,WM_KEYDOWN,code,0);};
    auto type=[&](wstring_view text){for(auto ch:text)SendMessageW(views[Settings].window,WM_CHAR,ch,0);};
    auto wheel=[&](int i,int dir,int flags=0) {
        SendMessageW(views[i].window,WM_MOUSEWHEEL,MAKEWPARAM(flags,dir*WHEEL_DELTA),0);
    };
    auto lyricWheel=[&](int i,int units) {
        auto& v=views[i];
        for(auto const& hit:v.hits)if(hit.action==L"lyricPad") {
            POINT p{(hit.rect.left+hit.rect.right)/2,(hit.rect.top+hit.rect.bottom)/2};
            ClientToScreen(v.window,&p);
            SendMessageW(v.window,WM_MOUSEWHEEL,MAKEWPARAM(0,units),MAKELPARAM(p.x,p.y));
            return;
        }
        require(false,"lyric scroll area");
    };
    auto pageClick=[&](int n){click(Settings,L"page",n);};
    auto tag=[&](UINT msg,int slot,int offset=0) {
        auto& s=views[Settings];
        for(auto const& h:s.hits)if(h.action==L"sourceTag" && h.value==slot){
            auto point=MAKELPARAM((h.rect.left+h.rect.right)/2,(h.rect.top+h.rect.bottom)/2+offset);
            SendMessageW(s.window,msg,msg==WM_LBUTTONUP?0:MK_LBUTTON,point);return;
        }
        require(false,"missing priority tag");
    };
    auto leave=[&](int i){SendMessageW(views[i].window,WM_MOUSELEAVE,0,0);};
    auto tickIsland=[&](){islandTick=now-90;};
    auto grab=[&](int i,bool hold=true){
        auto& v=views[i];
        int x=px(10,v.scale),y=height(v.rect)/2;
        SendMessageW(v.window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));
        require(v.holding && capsulePress.origin==i,"start capsule press");
        if(hold)capsulePress.started=now-600;
    };
    auto dragTo=[&](int i,int x,int y,bool drop=false){
        auto h=views[i].window;POINT pos{x,y};ScreenToClient(h,&pos);
        SendMessageW(h,drop?WM_LBUTTONUP:WM_MOUSEMOVE,drop?0:MK_LBUTTON,MAKELPARAM(pos.x,pos.y));
    };
    auto& floating=views[Float];
    auto& panel=views[Panel];
    auto& pill=views[Bar];
    auto& quick=views[Quick];
    auto rightClick=[&](int index,WPARAM keys=0){
        auto& v=views[index];
        auto center=MAKELPARAM(width(v.rect)/2,height(v.rect)/2);
        SendMessageW(v.window,WM_RBUTTONDOWN,keys|MK_RBUTTON,center);
        SendMessageW(v.window,WM_RBUTTONUP,keys,center);
    };
    auto through=[&](int i){return (GetWindowLongPtrW(views[i].window,GWL_EXSTYLE)&WS_EX_TRANSPARENT)!=0;};
    switch(frameNo) {
        case 1:require(demo && quiet && !persist && document() && track.playing,"isolated startup");break;
        case 2:click(Bar,L"panel",0,0.08f);break;
        case 3:click(Panel,L"toggle");break;
        case 4:require(!track.playing,"pause");wheel(Bar,1);break;
        case 5:require(volume==70,"volume wheel");wheel(Bar,1,MK_SHIFT);break;
        case 6:require(demoIndex==2,"shift+wheel");click(Panel,L"next");break;
        case 7:require(demoIndex==0,"next");click(Panel,L"heart");break;
        case 8:require(song.heart && prefs.tracks.size()==1,"local heart");click(Panel,L"repeat");break;
        case 9:require(track.repeat==1,"repeat");click(Panel,L"shuffle");break;
        case 10:require(track.shuffle,"shuffle");click(Panel,L"seek",0,0.5f);break;
        case 11:require(std::abs(position-36000)<300,"progress drag");click(Panel,L"jump",5);break;
        case 12:require(position==30000,"lyric jump");click(Panel,L"mixSet",-1,0.25f);break;
        case 13:require(std::abs(volume-25)<=1,"volume slider");click(Panel,L"mute",-1);break;
        case 14:require(get(L"muted"),"mute");click(Panel,L"settings",2);break;
        case 15:require(page==2 && !views[Panel].visible,"open lyrics settings");click(Settings,L"offset",100);break;
        case 16:require(song.offset==100 && lyricTime==30100,"positive offset");click(Settings,L"language",2);break;
        case 17:require(prefs.get(L"language")==2,"lyrics language");pageClick(0);break;
        case 18:click(Settings,L"range",0,0.5f);break;
        case 19:require(prefs.get(L"width")==384 && width(views[Bar].rect)==384,"width");click(Settings,L"monitor");break;
        case 20:require(views[Bar].rect.left<0 && views[Bar].scale==1.5f,"left display at 150 percent");click(Settings,L"card",-10000);break;
        case 21:require(views[Card].visible && views[Card].rect.left<0,"card on another monitor");click(Card,L"pin");break;
        case 22:require(!views[Card].top,"unpin");click(Card,L"compact");break;
        case 23:require(prefs.get(L"compact") && height(views[Card].rect)==225,"compact layout");click(Card,L"close");break;
        case 24:require(!views[Card].visible && !prefs.get(L"card"),"close card");click(Settings,L"resetPosition");break;
        case 25:require(!prefs.get(L"monitor") && views[Bar].rect.left>=0,"reset monitor");click(Settings,L"subPage",1);break;
        case 26:click(Settings,L"theme",2);break;
        case 27:require(prefs.get(L"theme")==2,"theme");pageClick(4);break;
        case 28:click(Settings,L"openGallery");break;
        case 29:require(gallery && views[Focus].visible && !views[Settings].visible,"focus gallery");wheel(Focus,-1);break;
        case 30:require(galleryPage==1,"gallery scroll");click(Focus,L"scenes",1);break;
        case 31:require(galleryPage==2,"gallery advance");click(Focus,L"chooseScene",28);break;
        case 32:require(!gallery && prefs.get(L"scene")==28,"last scene");click(Focus,L"nextScene",1);break;
        case 33:require(prefs.get(L"scene")==0,"scene loop");key(Focus,VK_F11);break;
        case 34:require(prefs.get(L"fullscreen") && !views[Bar].visible && width(views[Focus].rect)==1280,"fullscreen");click(Focus,L"focusMonitor");break;
        case 35:require(views[Bar].visible && views[Focus].rect.left<0 && width(views[Focus].rect)==1920,"focus monitor");key(Focus,'G');break;
        case 36:require(gallery,"G");key(Focus,VK_ESCAPE);break;
        case 37:require(!gallery && views[Focus].visible,"escape gallery");key(Focus,VK_ESCAPE);break;
        case 38:require(!views[Focus].visible,"escape focus");key(Bar,VK_RIGHT);break;
        case 39:require(!song.offset && !song.heart && demoIndex==1,"new track state");key(Bar,VK_LEFT);break;
        case 40:require(song.offset==100 && song.heart && demoIndex==0,"restored per-song state");post(L"settings",3);break;
        case 41:click(Settings,L"mixSet",0,0.75f);break;
        case 42:require(volume==75,"mixer by index");click(Settings,L"subPage",1);break;
        case 43:click(Settings,L"device",0);break;
        case 44:require(mix.devices[0].current && !notice.empty(),"isolated output");pageClick(5);break;
        case 45:click(Settings,L"game",2);break;
        case 46:
            click(Settings,L"gameControls",-10000);
            // Let the temporary mixer overlay expire before testing controls.
            volumeEnd=0;fakeFullscreen=true;full=true;needLayout=true;nextCheck=0;
            break;
        case 47:require(full && !views[Bar].visible && views[Game].visible,"fullscreen pause rule");click(Game,L"toggle");break;
        case 48:require(track.playing,"overlay play");click(Settings,L"game",3);lastSong=now-5000;break;
        case 49:require(!views[Game].visible,"four second timeout");key(Settings,VK_RIGHT);nextCheck=0;break;
        case 50:require(views[Game].visible,"four second notification");fakeFullscreen=false;nextCheck=0;break;
        case 51:require(views[Bar].visible && !views[Game].visible,"restore bar");key(Settings,VK_ESCAPE);break;
        case 52:require(!views[Settings].visible,"close settings");click(Bar,L"panel",0,0.08f);break;
        case 53:{
            auto& v=views[Panel];
            require(v.visible,"panel before drag");
            SendMessageW(v.window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(225,35));
            SendMessageW(v.window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(285,65));
            SendMessageW(v.window,WM_LBUTTONUP,0,MAKELPARAM(225,35));
            break;
        }
        case 54:require(views[Card].visible && !views[Panel].visible,"detach flyout");post(L"settings",0);break;
        case 55:click(Settings,L"searchOpen",1);break;
        case 56:require(searchOpen,"search opened");type(L"点不动");break;
        case 57:require(searchText==L"点不动","search text");click(Settings,L"searchPick",0);break;
        case 58:require(!searchOpen && page==0 && !notice.empty(),"obstruction diagnostic");click(Settings,L"searchOpen",1);break;
        case 59:type(L"sPoTifY");key(Settings,VK_RETURN);break;
        case 60:require(!searchOpen && page==1 && subPage==2,"case-insensitive Spotify jump");click(Settings,L"searchOpen",1);break;
        case 61:type(L"歌词");key(Settings,VK_DOWN);break;
        case 62:require(searchIndex==1,"search down");key(Settings,VK_RETURN);break;
        case 63:require(!searchOpen && page==2 && subPage==2,"second lyric result");click(Settings,L"findMatches");break;
        case 64:require(!searching && !catalog,"demo query isolation");pageClick(6);break;
        case 65:click(Settings,L"recordKey",0);break;
        case 66:require(shortcutIndex==0 && !hotkeys,"record without global registration");key(Settings,VK_ESCAPE);break;
        case 67:{
            require(shortcutIndex==-1 && views[Settings].visible,"cancel recording");
            Chords pair=defaultKeys;pair[0]=pair[1];change_shortcuts(pair);
            require(prefs.shortcuts==defaultKeys,"duplicate hotkey rejected");
            pair[0]=chord('Q',MOD_CONTROL|MOD_SHIFT);change_shortcuts(pair);
            break;
        }
        case 68:require(text(L"shortcut",0)==L"Ctrl + Shift + Q","user hotkey");click(Settings,L"defaultKeys");break;
        case 69:require(prefs.shortcuts==defaultKeys,"hotkey reset");pageClick(3);break;
        case 70:{
            auto& v=views[Settings];
            auto it=std::find_if(v.hits.begin(),v.hits.end(),[](auto const& h){return h.action==L"mute" && h.value==0;});
            require(it!=v.hits.end(),"mixer mute hit");
            if(!run)return;
            auto point=MAKELPARAM((it->rect.left+it->rect.right)/2,(it->rect.top+it->rect.bottom)/2);
            SendMessageW(v.window,WM_LBUTTONDOWN,MK_LBUTTON,point);
            auto id=mix.sessions[0].key;
            mix.sessions[0].key=L"replacement-session";
            SendMessageW(v.window,WM_LBUTTONUP,0,point);
            require(actions.empty() && !v.holding,"stale mixer press rejected");
            mix.sessions[0].key=id;
            break;
        }
        case 71:pageClick(0);break;
        case 72:click(Settings,L"subPage",2);break;
        case 73:require(subPage==2 && artwork() && text(L"artSize").size()>3,"cover details");click(Settings,L"searchOpen",1);break;
        case 74:type(L"X测试");type(L"\b");require(searchText==L"X测","backspace");key(Settings,VK_ESCAPE);break;
        case 75:
            require(!searchOpen && views[Settings].visible,"escape search");
            post(L"guide",0,Bar);break;
        case 76:require(page==1 && subPage==3,"source guide from tray");click(Settings,L"subPage",4);break;
        case 77:require(subPage==4,"local player help");wheel(Settings,-1);break;
        case 78:require(subPage==5,"streaming player help");wheel(Settings,-1);break;
        case 79:require(subPage==5,"guide wheel bound");click(Settings,L"subPage",0);break;
        case 80:require(!subPage && !text(L"capability").empty(),"return from guide");click(Settings,L"subPage",3);break;
        case 81:require(subPage==3,"source guide tab");click(Settings,L"subPage",1);break;
        case 82:require(subPage==1,"guide link to options");
            activate(Settings,false);activate(Panel,true);
            demoPlaying=false;demo_track(1);track.position=19000;song.offset=0;update_clock();
            mix.sessions[0].volume=volume=50;
            break;
        case 83:require(row==3 && !track.playing,"lyrics browsing fixture");lyricWheel(Panel,-60);break;
        case 84:require(views[Panel].browseRow<0,"high-resolution wheel fraction");lyricWheel(Panel,-420);break;
        case 85:require(views[Panel].browseRow==7 && row==3 && position==19000 && volume==50 &&
            views[Card].browseRow<0 && text(L"cueTime",7)==format_time(42000),"preview independent of live lyrics");
            click(Panel,L"follow");break;
        case 86:require(views[Panel].browseRow<0 && position==19000,"return without seek");lyricWheel(Panel,-1200);break;
        case 87:require(views[Panel].browseRow==11,"clamp at last line");click(Panel,L"jump",11);break;
        case 88:{
            require(row==11 && position==66000 && views[Panel].browseRow<0,"seek from preview");
            auto& v=views[Panel];
            for(auto const& hit:v.hits)if(hit.action==L"jump" && hit.value==11) {
                int x=(hit.rect.left+hit.rect.right)/2,y=(hit.rect.top+hit.rect.bottom)/2;
                SendMessageW(v.window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));
                y+=px(98,v.scale);
                SendMessageW(v.window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x,y));
                SendMessageW(v.window,WM_LBUTTONUP,0,MAKELPARAM(x,y));break;
            }
            break;
        }
        case 89:require(views[Panel].browseRow<11 && views[Panel].browseRow>=0 && position==66000 &&
            !views[Panel].dragging && views[Panel].visible,"drag lyrics without moving window or seeking");
            views[Panel].browseUntil=now;break;
        case 90:require(views[Panel].browseRow<0,"restore after timeout");lyricWheel(Panel,120);break;
        case 91:require(views[Panel].browseRow==10,"preview before track change");demo_track(2);break;
        case 92:{
            require(views[Panel].browseRow<0,"track invalidates preview");
            auto plain=make_shared<LyricResult>(*lyrics);plain->doc.timed=false;lyrics=plain;invalidate();
            lyricWheel(Panel,-360);break;
        }
        case 93:require(row==3 && plainRow==3 && views[Panel].browseRow<0 && position==0,"untimed lyric scroll");break;
        case 94:SendMessageW(views[Bar].window,WM_POWERBROADCAST,PBT_APMSUSPEND,0);break;
        case 95:
            require(sleeping && !views[Panel].painted && !views[Bar].painted && views[Panel].hits.empty(),"sleep releases canvases");
            SendMessageW(views[Bar].window,WM_POWERBROADCAST,PBT_APMRESUMEAUTOMATIC,0);break;
        case 96:
            require(!sleeping && views[Panel].painted && views[Bar].painted && !views[Panel].hits.empty(),"wake repaints paused song");
            activate(Panel,false);activate(Settings,true);set(L"page",8);break;
        case 97:
            // Exercise both About links without launching a browser in quiet mode.
            click(Settings,L"projectHome");click(Settings,L"melosHome");
            click(Settings,L"subPage",1);break;
        case 98:require(page==8 && subPage==1 && !updateInfo.working && !updateInfo.installable(),"offline updates view");
            click(Settings,L"updateLocal");break;
        case 99:require(!updateInfo.working && !inDialog,"hidden UI does not launch installer or picker");
            for(int i=0;i<6;++i)require(prefs.add_folder(L"C:\\Xmb synthetic\\"+std::to_wstring(i)),"folder fixture");
            pageClick(2);break;
        case 100:click(Settings,L"subPage",1);break;
        case 101:click(Settings,L"subPage",3);break;
        case 102:require(subPage==3 && get(L"folders")==6,"folder settings");click(Settings,L"folderPage",1);break;
        case 103:require(folderPage==1,"second page");click(Settings,L"moveFolder",5);break;
        case 104:require(folderPage==0 && text(L"folderPath",4)==L"C:\\Xmb synthetic\\5","move priority across pages");
            click(Settings,L"removeFolder",4);click(Settings,L"removeFolder",4);break;
        case 105:require(get(L"folders")==5 && text(L"folderPath",4)==L"C:\\Xmb synthetic\\4","discard outdated folder click");
            click(Settings,L"scanFolders");break;
        case 106:require(!prefs.catalog,"refresh index on demand");
            click(Settings,L"subPage",4);break;
        case 107:require(subPage==4 && !text(L"spwStatus").empty(),"SPW help");click(Settings,L"spwSetup");break;
        case 108:require(!spw.active() && !inDialog && !prefs.get(L"spwEnabled"),"no plugin or prompts in test");
            pageClick(0);break;
        case 109:click(Settings,L"subPage",3);break;
        case 110:require(subPage==3 && get(L"component")==0,"component page");click(Settings,L"componentDown",0);break;
        case 111:require(get(L"component")==1 && get(L"component",1)==0,"move cover after text");
            click(Settings,L"barHeart",-10000);click(Settings,L"barDevice",-10000);click(Settings,L"barVolume",-10000);
            set(L"width",500);volumeEnd=0;break;
        case 112:require(get(L"barHeart") && get(L"barDevice") && get(L"barVolume"),"independent controls");
            click(Bar,L"showOutput");break;
        case 113:require(page==3 && subPage==1,"open output from capsule");pageClick(0);break;
        case 114:click(Settings,L"subPage",4);break;
        case 115:click(Settings,L"barShape",1);click(Settings,L"barSecond",1);
            click(Settings,L"range",7,0.5f);click(Settings,L"barItalic",-10000);break;
        case 116:require(get(L"barShape")==1 && get(L"barSecond")==1 && get(L"barItalic") && get(L"barArtSize")==88,
                         "art and dual line options");click(Settings,L"subPage",5);break;
        case 117:click(Settings,L"tapProgress",-10000);click(Settings,L"barZones",1);break;
        case 118:click(Settings,L"barTapArt",1);click(Bar,L"seek",0,0.5f);break;
        case 119:require(std::abs(position-36000)<250 && get(L"barTapArt")==1,"capsule seek and zone mapping");click(Bar,L"barPress",1);break;
        case 120:require(views[Focus].visible,"art focus");key(Focus,VK_ESCAPE);click(Settings,L"subPage",3);break;
        case 121:click(Settings,L"componentReset");break;
        case 122:require(prefs.components==defaultComponents && !get(L"barHeart") && !get(L"barDevice"),"restore order");
            set(L"card",0);set(L"barZones",0);set(L"barTap",0);set(L"motion",1);set(L"game",0);
            click(Settings,L"searchOpen",1);break;
        case 123:type(L"灵动岛");key(Settings,VK_RETURN);break;
        case 124:require(!searchOpen && page==9 && !subPage && get(L"mode")==0,"find capsule modes");
            // Fixed-width positioning contract. Automatic sizing has its own
            // cue transitions and pointer/drag cases below.
            set(L"fitFloat",0);
            click(Settings,L"mode",2);break;
        case 125:require(get(L"mode")==2 && floating.visible && !views[Bar].visible && floating.top,"lower only");
            require(floating.rect.left==485 && floating.rect.top==639 && height(floating.rect)==66,"lower at 84 percent");
            click(Settings,L"floatScreen");break;
        case 126:require(floating.scale==1.5f && floating.rect.left==-1193 && floating.rect.top==959,"lower secondary display");
            click(Float,L"panel",0,0.30f);break;
        case 127:require(panel.visible && panel.rect.left<0 && panel.rect.bottom<floating.rect.top,"panel above secondary capsule");
            fakeFullscreen=true;nextCheck=0;break;
        case 128:require(full && panel.visible && floating.visible,"main fullscreen keeps secondary panel");
            fakeFullscreen=false;nextCheck=0;click(Panel,L"panelCompact",-10000);break;
        case 129:require(height(panel.rect)==225 && width(panel.rect)==564,"compact floating panel");
            click(Panel,L"panelCompact",-10000);break;
        case 130:click(Panel,L"panelLock");break;
        case 131:{
            require(get(L"panelLock"),"pin panel");
            auto pos=MAKELPARAM(362,53);
            SendMessageW(panel.window,WM_LBUTTONDOWN,MK_LBUTTON,pos);
            SendMessageW(panel.window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(430,83));
            SendMessageW(panel.window,WM_LBUTTONUP,0,pos);break;
        }
        case 132:require(customPanel && panel.visible && !views[Card].visible,"drag pinned panel without detaching");
            click(Panel,L"close");break;
        case 133:require(!panel.visible && !customPanel,"custom position expires");
            click(Settings,L"range",14,0.5f);break;
        case 134:require(get(L"lowerDistance")==23 && floating.rect.top==875,"live lower height");
            click(Settings,L"range",15,0.5f);break;
        case 135:require(width(floating.rect)==726 && floating.rect.left==-1323,"live lower width");
            click(Settings,L"floatHideBar",-10000);break;
        case 136:require(floating.visible && views[Bar].visible,"two independent capsules");
            click(Settings,L"floatScreen");click(Settings,L"mode",1);leave(Float);tickIsland();break;
        case 137:require(floating.rect.top==12 && islandOpen<1,"island transition starts at fixed top");
            require(get(L"islandSpin") && get(L"spinSeconds")==18,"initial island disc settings");
            click(Settings,L"islandSpin",-10000);click(Settings,L"range",8,0.f);
            tickIsland();island_tick();tickIsland();break;
        case 138:
            require(!get(L"islandSpin") && get(L"spinSeconds")==3,"island rotation toggle and speed");
            click(Settings,L"islandSpin",-10000);tickIsland();break;
        case 139:require(islandOpen==1 && width(floating.rect)==354 && height(floating.rect)==134,"expanded island");
            click(Float,L"toggle");break;
        case 140:{
            require(track.playing && get(L"islandSpin"),"island playback");
            const auto oldSpin=prefs.get(L"spin");
            prefs.set(L"spin",0);spin=0;islandAngle=0;advance_rotation(0.75f);
            require(!spin && std::abs(islandAngle-1.5707963f)<0.0001f,"independent island quarter turn");
            const float saved=islandAngle;
            prefs.set(L"motion",0);advance_rotation(0.5f);prefs.set(L"motion",1);
            require(islandAngle==saved,"motion off freezes cover");
            prefs.set(L"islandSpin",0);prefs.set(L"spin",1);advance_rotation(0.5f);
            require(islandAngle==saved && spin>0,"separate cover switches");
            prefs.set(L"islandSpin",1);prefs.set(L"spin",oldSpin);prefs.set(L"spinSeconds",18);
            click(Float,L"toggle");leave(Float);islandHover=0;islandUntil=0;tickIsland();break;
        }
        case 141:{
            require(!track.playing && islandOpen>0 && islandOpen<1 && floating.rect.top==12,"smooth paused collapse");
            const float saved=islandAngle;advance_rotation(1.5f);
            require(saved==islandAngle,"pause freezes the current angle");tickIsland();break;
        }
        case 142:tickIsland();break;
        case 143:require(!islandOpen && width(floating.rect)==220 && height(floating.rect)==48,"paused small island");
            SendMessageW(floating.window,WM_MOUSEMOVE,0,MAKELPARAM(54,21));tickIsland();break;
        case 144:require(islandOpen>0,"hover expands");tickIsland();break;
        case 145:tickIsland();break;
        case 146:require(islandOpen==1,"hovered controls");click(Float,L"next");break;
        case 147:require(islandUntil>now+2500,"song change keeps island open");leave(Float);
            click(Float,L"panel",0,0.08f);break;
        case 148:require(panel.visible && panel.rect.top>floating.rect.bottom,"panel below island");click(Panel,L"close");break;
        case 149:click(Settings,L"range",16,0.f);click(Settings,L"islandAlways",-10000);break;
        case 150:require(!get(L"islandTop") && !floating.rect.top && get(L"islandAlways"),"island at top edge");
            click(Settings,L"mode",3);break;
        case 151:require(get(L"mode")==3 && width(floating.rect)==380 && height(floating.rect)==44,"free floating style");
            click(Settings,L"floatTop",-10000);click(Settings,L"floatLock",-10000);break;
        case 152:require(!floating.top && get(L"floatLock"),"float pin and lock");
            click(Settings,L"subPage",1);break;
        case 153:click(Settings,L"peekBar",-10000);leave(Bar);
            SendMessageW(floating.window,WM_MOUSEMOVE,0,MAKELPARAM(65,21));break;
        case 154:require(hoverOrigin==Float && !views[Peek].visible,"hover delay");hoverStart=now-600;break;
        case 155:require(views[Peek].visible && through(Peek) && views[Peek].rect.top>floating.rect.bottom,"preview follows capsule");
            leave(Float);peekUntil=0;click(Settings,L"changeCard",-10000);click(Settings,L"changeScreen");break;
        case 156:require(!views[Peek].visible && get(L"changeCard") && !get(L"notify"),"hover end and exclusive hint");
            key(Float,VK_RIGHT);break;
        case 157:require(views[Peek].visible && views[Peek].rect.left<0 && through(Peek),"secondary change card");
            changeUntil=0;click(Settings,L"subPage",2);break;
        case 158:require(!views[Peek].visible,"preview timed out");
            click(Settings,L"card",-10000);click(Settings,L"cardPass",-10000);break;
        case 159:require(through(Card) && views[Card].visible,"card click through");click(Settings,L"restoreInput");break;
        case 160:require(!through(Card) && !get(L"cardPass"),"recover input");click(Settings,L"card",-10000);
            click(Settings,L"cardAuto",-10000);fakeFullscreen=true;nextCheck=0;break;
        case 161:require(autoCard && views[Card].visible && views[Card].rect.left<0 && !get(L"card"),"automatic card");
            break;
        case 162:click(Card,L"close");break;
        case 163:require(!views[Card].visible && cardDismissed,"dismiss until fullscreen ends");
            fakeFullscreen=false;nextCheck=0;click(Settings,L"subPage",3);break;
        case 164:require(!cardDismissed && floating.visible,"ordinary windows restored");
            click(Settings,L"panelLyrics",-10000);click(Settings,L"range",13,0.5f);break;
        case 165:require(!get(L"panelLyrics") && get(L"panelSize")==113,"panel preferences");
            click(Settings,L"subPage",0);break;
        case 166:click(Settings,L"mode",0);break;
        case 167:require(!floating.visible && views[Bar].visible && !get(L"mode"),"return to taskbar");
            click(Settings,L"resetPosition");break;
        case 168:require(get(L"floatHideBar") && get(L"lowerDistance")==16 && get(L"islandTop")==12,"reset overlay defaults");
            click(Settings,L"mode",4);break;
        case 169:require(get(L"mode")==4 && floating.visible && width(floating.rect)==72 && floating.rect.left==1190,"floating orb");
            click(Settings,L"orbEdge",0);break;
        case 170:require(floating.rect.left==18,"orb left edge");
            click(Settings,L"range",18,0.5f);break;
        case 171:require(width(floating.rect)==85 && height(floating.rect)==85,"orb size");click(Float,L"panel");break;
        case 172:require(panel.visible && flyoutOrigin==Float,"orb opens playback panel");
            click(Panel,L"close");rightClick(Float,MK_SHIFT);break;
        case 173:require(page==9 && !subPage,"shift right click opens placement settings");
            click(Settings,L"subPage",4);break;
        case 174:click(Settings,L"deck",-10000);break;
        case 175:require(views[Deck].visible && width(views[Deck].rect)==412 && views[Deck].top,"independent turntable");
            click(Deck,L"deckTop",-10000);click(Settings,L"deckScreen");break;
        case 176:require(!views[Deck].top && width(views[Deck].rect)==618 && views[Deck].rect.left<0,"deck target DPI");
            click(Settings,L"deckPass",-10000);click(Settings,L"deckMaterial",2);break;
        case 177:require(through(Deck) && get(L"deckMaterial")==2,"turntable material and mouse pass through");
            click(Settings,L"restoreInput");break;
        case 178:require(!through(Deck) && !track.playing,"turntable input restored");click(Deck,L"barPress",2);break;
        case 179:require(track.playing,"click platter to play");click(Deck,L"seek",0,0.75f);break;
        case 180:require(std::abs(position-int(track.duration*0.75))<300,"deck seek");click(Deck,L"settings",3);break;
        case 181:require(page==3,"deck audio shortcut");click(Deck,L"deckSettings");break;
        case 182:require(page==9 && subPage==4,"deck settings shortcut");click(Deck,L"close");break;
        case 183:require(!views[Deck].visible && !get(L"deck") && floating.visible,"close turntable independently");
            pageClick(2);break;
        case 184:click(Settings,L"subPage",5);break;
        case 185:require(subPage==5,"font preview");prefs.textFamily=L"Consolas";
            click(Settings,L"range",20,0.999f);click(Settings,L"range",3,0.999f);click(Settings,L"range",4,0.999f);break;
        case 186:require(get(L"fontScale")>=298 && get(L"focusFont")>=298 && get(L"captionScale")>=298 &&
                         text(L"textFamily")==L"Consolas","display scales");click(Settings,L"fontReset");break;
        case 187:require(get(L"fontScale")==100 && get(L"focusFont")==100 && get(L"captionScale")==100 &&
                         prefs.textFamily.empty(),"font defaults");
            photo=sample_picture(2);prefs.set(L"photoSaved",1);pageClick(4);break;
        case 188:click(Settings,L"subPage",1);break;
        case 189:click(Settings,L"photoActive",-10000);click(Settings,L"focusRows",1);click(Settings,L"range",21,0.5f);break;
        case 190:require(get(L"photoActive") && !get(L"focusShuffle") && get(L"focusRows")==1 && get(L"photoShade")==50,
                         "personal image settings");set(L"fullscreen",1);click(Settings,L"openFocus");break;
        case 191:require(views[Focus].visible && !focusIdle,"active focus");focusInput=now-3500;break;
        case 192:require(focusIdle,"control timeout");break;
        case 193:{
            auto& v=views[Focus];
            require(std::none_of(v.hits.begin(),v.hits.end(),[](Hit const& h){return h.action==L"seek";}),"no invisible seek area");
            SendMessageW(v.window,WM_MOUSEMOVE,0,MAKELPARAM(44,230));break;
        }
        case 194:require(!focusIdle,"controls wake on motion");click(Focus,L"seek",0,0.4f);break;
        case 195:require(std::abs(position-int(track.duration*0.4))<300,"restored seek");key(Focus,'G');break;
        case 196:require(gallery,"open gallery after photo");set(L"galleryPage",2);break;
        case 197:click(Focus,L"chooseScene",28);break;
        case 198:require(!get(L"photoActive") && get(L"photoSaved"),"retained photo while using native scene");
            key(Focus,'G');break;
        case 199:click(Focus,L"choosePhoto");break;
        case 200:require(get(L"photoActive") && !gallery,"back to photo");key(Focus,VK_ESCAPE);post(L"settings",4);break;
        case 201:click(Settings,L"subPage",1);break;
        case 202:click(Settings,L"photoRemove");break;
        case 203:require(!get(L"photoSaved") && !get(L"photoActive") && !photo,"remove isolated photo");
            pageClick(1);break;
        case 204:click(Settings,L"subPage",6);break;
        case 205:require(page==1 && subPage==6 && !get(L"qqSelected") && !get(L"qqSessions"),"QQ SMTC guide");
            click(Settings,L"sourceOrder",7);break;
        case 206:require(prefs.get(L"sourceOrder")==7 && !track_provider(7,track),"do not send other sessions");
            click(Settings,L"lyricTab",1);break;
        case 207:require(page==2 && subPage==1 && get(L"sourceScope")==1,"QQ lyric options");click(Settings,L"sourceScope",2);break;
        case 208:require(prefs.get(L"sourceOrder")==6,"QQ only");click(Settings,L"sourceTag",1);click(Settings,L"sourceTag",2);break;
        case 209:require(prefs.get(L"sourceOrder")==5,"QQ first");click(Settings,L"sourceScope",0);break;
        case 210:require(!prefs.get(L"sourceOrder"),"disable online lyrics");
            pageClick(8);break;
        case 211:click(Settings,L"subPage",2);break;
        case 212:require(subPage==2 && get(L"watchCount")==18 && text(L"watchName",2)==L"QQ 音乐","link choices");
            click(Settings,L"watchPlayer",2);break;
        case 213:require(startupMode==link::off && !rearmOnExit,"demo ignores startup changes");
            click(Settings,L"watchPlayer",18);break;
        case 214:require(startupMode==link::off,"last player in list");click(Settings,L"watchPlayer",-1);break;
        case 215:require(startupMode==link::off && !rearmOnExit,"login disabled in demo");
            pageClick(2);break;
        case 216:click(Settings,L"subPage",1);break;
        case 217:require(prefs.priority.tags==L"QNL" && prefs.priority.checked==7 && !get(L"sourceOrder"),"offline keeps checked sources");
            tag(WM_LBUTTONDOWN,2);tag(WM_MOUSEMOVE,0);break;
        case 218:require(tagDrag.from==2 && tagDrag.to==0 && prefs.priority.tags==L"QNL","preview without committing");
            tag(WM_LBUTTONUP,0);break;
        case 219:require(!tagDrag.active() && !get(L"sourceOrder") && prefs.priority.tags==L"LQN","reorder without enabling network");
            click(Settings,L"sourceScope",1);break;
        case 220:require(qq_scope(get(L"sourceOrder")) && !track_provider(get(L"sourceOrder"),track),"keep QQ-only scope after move");
            tag(WM_LBUTTONDOWN,0);tag(WM_MOUSEMOVE,2);tag(WM_LBUTTONUP,2);break;
        case 221:require(prefs.priority.tags==L"QNL" && qq_scope(get(L"sourceOrder")),"drag first to last in scoped mode");
            tag(WM_LBUTTONDOWN,0);tag(WM_MOUSEMOVE,2);key(Settings,VK_ESCAPE);tag(WM_LBUTTONUP,2);break;
        case 222:require(prefs.priority.tags==L"QNL" && !tagDrag.active() && views[Settings].visible,"escape cancels drag only");
            tag(WM_LBUTTONDOWN,1);tag(WM_MOUSEMOVE,0);tag(WM_LBUTTONUP,0,94);break;
        case 223:require(prefs.priority.tags==L"QNL" && prefs.priority.checked==7,"outside row cancels");
            tag(WM_LBUTTONDOWN,1);tag(WM_MOUSEMOVE,0);SendMessageW(views[Settings].window,WM_CAPTURECHANGED,0,0);tag(WM_LBUTTONUP,0);break;
        case 224:require(!tagDrag.active() && prefs.priority.tags==L"QNL","capture lost cancels");
            tag(WM_LBUTTONDOWN,1);tag(WM_MOUSEMOVE,0);tag(WM_MOUSEMOVE,1);tag(WM_LBUTTONUP,1);break;
        case 225:require(prefs.priority.checked==7,"drag back does not toggle");
            click(Settings,L"sourceTag",0);click(Settings,L"sourceTag",1);click(Settings,L"sourceTag",2);break;
        case 226:require(!prefs.priority.checked && !get(L"sourceOrder"),"no requests for empty selection");
            tag(WM_LBUTTONDOWN,0);tag(WM_MOUSEMOVE,1);tag(WM_LBUTTONUP,1);break;
        case 227:require(prefs.priority.tags==L"NQL" && !prefs.priority.checked,"unchecked tag retains slot");
            click(Settings,L"sourceTag",0);click(Settings,L"sourceTag",1);click(Settings,L"sourceScope",2);break;
        case 228:require(lyric_order(get(L"sourceOrder"))==L"NQ","checked tags in visual order");
            click(Settings,L"sourceScope",0);break;
        case 229:require(!get(L"sourceOrder"),"go offline");
            pageClick(0);break;
        case 230:click(Settings,L"subPage",6);break;
        case 231:require(page==0 && subPage==6,"capsule gesture settings");
            for(auto field:{L"trayClick",L"plainWheel",L"shiftWheel",L"middleClick",L"dragBack",L"holdDrag",L"dragFocus"})
                click(Settings,field,-10000);
            break;
        case 232:wheel(Bar,1);wheel(Bar,1,MK_SHIFT);
            SendMessageW(pill.window,WM_MBUTTONDOWN,MK_MBUTTON,0);SendMessageW(pill.window,WM_MBUTTONUP,0,0);
            require(actions.empty() && !get(L"trayClick") && !get(L"dragBack") && !get(L"holdDrag") && !get(L"dragFocus"),
                "independent gesture switches");
            set(L"barLock",0);set(L"floatLock",0);set(L"floatAvoid",0);set(L"floatScreen",0);
            set(L"peekBar",0);set(L"changeCard",0);set(L"floatHideBar",1);choose_mode(2);break;
        case 233:grab(Float);break;
        case 234:require(!views[Peek].visible && !capsulePress.held,"hold disabled");
            dragTo(Float,680,775);dragTo(Float,680,775,true);break;
        case 235:require(get(L"mode")==3 && !views[Bar].visible,"drop on taskbar with docking disabled");
            for(auto field:{L"trayClick",L"plainWheel",L"shiftWheel",L"middleClick",L"dragBack",L"holdDrag",L"dragFocus"})
                click(Settings,field,-10000);
            choose_mode(2);break;
        case 236:grab(Float);break;
        case 237:require(capsulePress.hint==HoldHint && views[Peek].visible && through(Peek),"hold preview");
            dragTo(Float,640,770);break;
        case 238:require(capsulePress.hint==DockHint && views[Peek].rect.bottom<=752,"dock hint above taskbar");
            dragTo(Float,640,770,true);break;
        case 239:require(get(L"mode")==0 && !get(L"position") && !views[Peek].visible && views[Bar].visible,"dock restored");
            grab(Bar,false);dragTo(Bar,-880,366);dragTo(Bar,-880,366,true);break;
        case 240:require(get(L"monitor")==1 && get(L"position")==3 && views[Bar].rect.left<0 && views[Bar].scale==1.5f,
                "quick cross-screen drag keeps bar under pointer");
            grab(Bar);break;
        case 241:dragTo(Bar,550,20);break;
        case 242:require(capsulePress.hint==FocusHint && views[Peek].rect.top>20,"focus destination below top edge");
            key(Bar,VK_ESCAPE);break;
        case 243:require(!capsulePress.held && !views[Peek].visible && views[Bar].rect.left<0,"escape restores origin");
            grab(Bar,false);dragTo(Bar,480,771);dragTo(Bar,480,771,true);break;
        case 244:require(!get(L"monitor") && !get(L"position"),"quick drag back to other taskbar");
            choose_mode(2);break;
        case 245:grab(Float);break;
        case 246:dragTo(Float,-540,574);break;
        case 247:require(capsulePress.hint==ScreenHint && views[Peek].scale==1.5f,"cross-screen preview");
            SendMessageW(floating.window,WM_CANCELMODE,0,0);break;
        case 248:require(!views[Peek].visible && get(L"mode")==2 && !floating.dragging,"capture cancelled");
            grab(Float);break;
        case 249:dragTo(Float,-860,14);break;
        case 250:require(capsulePress.hint==FocusHint && through(Peek),"top on left screen");
            dragTo(Float,-860,14,true);break;
        case 251:require(views[Focus].visible && views[Focus].rect.left<0 && get(L"focusMonitor")==1 && get(L"mode")==2,
                "enter focus while preserving capsule");key(Focus,VK_ESCAPE);break;
        case 252:require(!views[Focus].visible && floating.visible && !views[Peek].visible,"return from focus");
            set(L"changeCard",1);set(L"changeNear",1);notify_song();break;
        case 253:require(views[Peek].visible && views[Peek].rect.bottom<floating.rect.top && views[Peek].rect.left>0,"change follows lower capsule");
            choose_mode(1);break;
        case 254:require(views[Peek].visible && views[Peek].rect.top>floating.rect.bottom,"change follows island");
            choose_mode(2);set(L"changeCard",0);break;
        case 255:grab(Float);break;
        case 256:require(capsulePress.held,"long press without moving");
            dragTo(Float,floating.down.x,floating.down.y,true);
            require(actions.empty() && !views[Peek].visible,"no accidental click on hold");break;
        case 257:{
            prefs.set(L"motion",1);activate(Panel,false);panel_request(true);
            require(get(L"requested",Panel) && panelProgress>0 && panelProgress<0.2f,"flyout starts translucent");
            for(int i=0;i<30;++i){
                panelTick=now-43;panel_tick();
                const auto alpha=scalar(L"panelOpacity");
                panel_request(false);
                require(alpha==scalar(L"panelOpacity") && !get(L"requested",Panel) && through(Panel),"close from current opacity");
                panelTick=now-25;panel_tick();
                const auto closing=scalar(L"panelOpacity");
                require(closing<alpha && closing>0 && panel.visible,"partial close");
                panel_request(true);
                require(scalar(L"panelOpacity")==closing && !through(Panel) && get(L"requested",Panel),"reopen without flashing");
            }
            panelTick=now-90;panel_tick();panelTick=now-90;panel_tick();
            require(!panelTick && scalar(L"panelOpacity")==1.f && panel.visible,"finish flyout animation");break;
        }
        case 258:panel_request(false);panelTick=now-90;panel_tick();
            require(through(Panel) && panel.visible,"closing panel passes clicks through");
            panelTick=now-90;break;
        case 259:require(!panel.visible && !panelTick && !through(Panel),"release flyout resources after closing");
            prefs.set(L"motion",0);panel_request(true);require(!panelTick && panel.visible,"immediate open with motion off");
            panel_request(false);require(!panel.visible,"immediate close with motion off");break;
        case 260:demoPlaying=false;demo_track(2);song={};prefs.remember(track,song);
            track.position=18000;requestedSeek=-1;post(L"settings",2);break;
        case 261:click(Settings,L"subPage",6);break;
        case 262:require(!song.has_offset() && !get(L"offset") && get(L"hasPlayer"),"initial calibration");
            click(Settings,L"playerOffset",1000);break;
        case 263:require(lyricTime==19000 && !get(L"fixedOffset") && get(L"offset")==1000,"inherited offset");
            click(Settings,L"offset",-100);break;
        case 264:require(lyricTime==18900 && get(L"fixedOffset") && song.offset==900,"single offset replaces default");
            click(Settings,L"playerOffset",-100);break;
        case 265:require(get(L"playerOffset")==900 && lyricTime==18900,"no double offset");
            click(Settings,L"offset",0);break;
        case 266:require(get(L"fixedOffset") && lyricTime==18000,"explicit zero overrides player");demo_track(0);break;
        case 267:demo_track(2);break;
        case 268:require(!lyric_offset() && song.has_offset(),"zero survives track change");click(Settings,L"followOffset");break;
        case 269:require(lyric_offset()==900 && !song.has_offset(),"follow player");
            post(L"jump",3,Panel);break;
        case 270:require(document() && cue(0) && row==3 && lyricTime==document()->at(3)->start &&
                track.position==document()->at(3)->start-900,"jump inverts calibration");
            click(Settings,L"playerOffset",0);break;
        case 271:require(!lyric_offset() && prefs.playerOffsets.empty(),"clear player default");click(Settings,L"subPage",0);break;
        case 272:require(!get(L"focusWords"),"lyric visuals must be opt-in");click(Settings,L"searchOpen",1);break;
        case 273:type(L"歌词联动");key(Settings,VK_RETURN);break;
        case 274:require(!searchOpen && page==4 && subPage==2,"lyric effects search");click(Settings,L"focusWords",2);break;
        case 275:click(Settings,L"focusStrength",2);break;
        case 276:click(Settings,L"effectSample",8);break;
        case 277:require(effectSample==8 && get(L"focusStrength")==2 && get(L"focusWords")==2,"preview selection");
            prefs.set(L"motion",1);prefs.set(L"fullscreen",0);click(Settings,L"openFocus");break;
        case 278:{
            require(views[Focus].visible && !gallery,"open focus from word effects");
            auto test=make_shared<LyricResult>();
            test->doc.identity=identity;
            test->doc.lines={{0,5000,L"预览咖啡",L"rain",L"",{{0,2000,0,2},{2000,5000,2,2}}},
                             {5000,9000,L"第二页",L"SNOW",L"",{}},{9000,13000,L"结束",L"",L"",{}}};
            lyrics=test;++documentSerial;track.position=1999;requestedSeek=-1;update_clock();
            require(!get(L"focusEffect") && !scalar(L"effectStrength"),"before timed word");
            track.position=2000;update_clock();
            require(get(L"focusEffect")==1 && scalar(L"effectTime")==0,"word boundary");
            track.position=3200;update_clock();
            require(get(L"focusEffect")==1 && scalar(L"effectStrength")==1,"full accent");
            break;
        }
        case 279:require(!track.playing && get(L"focusEffect")==1 && lyricTime==3200,"pause freezes accent");
            track.position=4999;update_clock();require(scalar(L"effectStrength")<0.01f,"fade out");
            track.position=5000;update_clock();require(get(L"focusEffect")==4,"translation fallback");
            prefs.set(L"focusWords",1);update_clock();require(!get(L"focusEffect"),"translation disabled");
            track.position=3100;update_clock();require(get(L"focusEffect")==1,"seek backward");
            gallery=true;update_clock();require(!get(L"focusEffect"),"gallery excludes effect");
            gallery=false;prefs.set(L"motion",0);update_clock();require(!get(L"focusEffect"),"motion disabled");
            prefs.set(L"motion",1);update_clock();require(get(L"focusEffect")==1,"restore visual");break;
        case 280:{
            auto test=make_shared<LyricResult>(*lyrics);
            test->doc.lines[0].text=L"预览海浪";lyrics=test;++documentSerial;update_clock();
            require(get(L"focusEffect")==6,"document replaced at same row");
            auto plain=make_shared<LyricResult>(*lyrics);plain->doc.timed=false;lyrics=plain;++documentSerial;update_clock();
            require(!get(L"focusEffect"),"exclude plain text");demo_track(0);update_clock();
            require(!get(L"focusEffect"),"track change");key(Focus,VK_ESCAPE);break;
        }
        case 281:post(L"settings",2);break;
        case 282:click(Settings,L"searchOpen",1);break;
        case 283:type(L"同平台");key(Settings,VK_RETURN);break;
        case 284:require(page==2 && subPage==1 && !get(L"preferPlayer"),"same platform opt-in");
            prefs.priority={L"LQN",7,LyricPriority::All};
            track.source=L"smtc/cloudmusic.exe";track.app=L"CloudMusic.exe";
            track.player=describe(track.app).name;on_track(true);break;
        case 285:require(lyric_order(lyric_setting())==L"LQN" && preferred_source()==-1,"default respects tags");
            click(Settings,L"preferPlayer",-10000);break;
        case 286:{
            require(preferred_source()==1 && lyric_order(lyric_setting())==L"NLQ" && lyric_order(get(L"sourceOrder"))==L"LQN","promote NetEase");
            const auto oldId=identity;const auto serial=documentSerial;
            track.source=L"smtc/qqmusic.exe";track.app=L"QQMusic.exe";track.player=describe(track.app).name;
            on_track(true);
            require(oldId==identity && documentSerial>serial && preferred_source()==0 && lyric_order(lyric_setting())==L"QLN",
                "same title on different players");break;
        }
        case 287:click(Settings,L"sourceTag",1);break;
        case 288:require(preferred_source()==-1 && lyric_order(lyric_setting())==L"LN","unchecked player stays unchecked");
            click(Settings,L"sourceScope",1);break;
        case 289:require(qq_scope(lyric_setting()) && track_provider(lyric_setting(),track),"eligible SMTC");
            track.source=L"title/qqmusic.exe";on_track(true);break;
        case 290:require(!track_provider(lyric_setting(),track),"scope blocks window titles");
            click(Settings,L"sourceTag",1);break;
        case 291:require(!track_provider(lyric_setting(),track) && preferred_source()==-1,"no widening after enable");
            click(Settings,L"sourceScope",2);break;
        case 292:require(preferred_source()==0 && lyric_order(lyric_setting())==L"QLN","eligible title in all players");
            click(Settings,L"preferPlayer",-10000);break;
        case 293:require(preferred_source()==-1 && prefs.priority.tags==L"LQN" && lyric_order(lyric_setting())==L"LQN","restore saved order");
            demo_track(0);break;
        case 294:click(Settings,L"page",8);break;
        case 295:click(Settings,L"subPage",3);break;
        case 296:
            require(page==8 && subPage==3 && !get(L"telemetry") && !diagnostics.enabled(),"diagnostics opt-in only");
            set(L"telemetry",1);diagnostic_action(L"diagMark",0);
            require(!get(L"telemetry") && !diagnostics.enabled() && reports.files.empty(),"demo does not collect");
            set(L"searchOpen",1);searchText=L"遥测";break;
        case 297:click(Settings,L"searchPick",41);break;
        case 298:require(!searchOpen && page==8 && subPage==3,"find local diagnostics");break;
        case 299:{
            require(prefs.temporary && demo && quiet && !single,"keep the new cases isolated");
            prefs=Preferences{};prefs.temporary=true;
            for(int i:{Focus,Card,Panel,Deck})activate(i,false);
            for(int i:{Bar,Float})SendMessageW(views[i].window,WM_MOUSELEAVE,0,0);
            fakeFullscreen=full=false;volumeEnd=noticeEnd=0;
            demoPlaying=true;demo_track(0);choose_mode(0);set(L"smoothWidth",0);
            set(L"page",0);set(L"subPage",7);break;
        }
        case 300:
            require(!page && subPage==7 && !get(L"width"),"appearance destination and auto default");
            click(Settings,L"finish",0);click(Settings,L"sampleLight",1);click(Settings,L"glassSample",2);break;
        case 301:
            require(!get(L"barGlass") && sampleLight && glassSample==2 && playing(),"preview does not pause the player");
            click(Settings,L"finish",2);click(Settings,L"glassSample",0);click(Settings,L"widthMode",1);break;
        case 302:
            require(get(L"barGlass") && get(L"barFinish")==2 && get(L"width")==336,"cover tint and fixed size");
            click(Settings,L"range",0,0.5f);break;
        case 303:
            require(get(L"width")==384 && width(pill.rect)==384,"live fixed-width slider");
            click(Settings,L"widthMode",0);break;
        case 304:
            require(!get(L"width") && get(L"lastWidth")==384,"preserve fixed width");
            click(Settings,L"inspectPart",2);break;
        case 305:
            require(subPage==8,"frequency preview deep-link");
            require(get(L"waveCover") && get(L"waveColor",0)==int(artwork()->waveColors.dark[0]),"cover band colors");
            click(Settings,L"waveCover",-10000);
            click(Settings,L"edgeStyle",2);click(Settings,L"waveStyle",2);click(Settings,L"mirror",-10000);break;
        case 306:
            require(get(L"edgeStyle")==2 && get(L"waveStyle")==2 && get(L"mirror"),"continuous mirrored waveform");
            require(!get(L"waveCover") && get(L"waveColor",0)==int(WavePalette{}.dark[0]),"fixed colors");
            click(Settings,L"waveCover",-10000);
            click(Settings,L"range",22,0.5f);click(Settings,L"range",23,0.5f);break;
        case 307:
            require(get(L"edgePower")==55 && get(L"waveHeight")==95,"light and amplitude slider routing");
            require(get(L"waveCover") && get(L"waveColor",5)==int(artwork()->waveColors.light[2]),"light high band color");
            click(Settings,L"waveStyle",0);rightClick(Bar);break;
        case 308:
            require(quick.visible && menuOpen && quick.rect.bottom<=screens[0].work.bottom && !get(L"waveStyle"),"open quick panel above taskbar");
            click(Quick,L"finish",3);click(Quick,L"barHeart",-10000);click(Quick,L"edgeGlow",-10000);break;
        case 309:
            require(quick.visible && get(L"barFinish")==3 && get(L"barHeart") && !get(L"edgeGlow"),"live quick switches");
            click(Quick,L"widthMode",1);click(Quick,L"quickSpectrum");break;
        case 310:
            require(get(L"width")==384 && !get(L"barSpectrum") && get(L"spectrum")==1,"quick width and independent visibility");
            key(Quick,VK_TAB);require(quickFocus==0,"keyboard focuses first tile");
            key(Quick,VK_ESCAPE);require(!quick.visible && !menuOpen,"dismiss with Escape");rightClick(Bar);break;
        case 311:click(Quick,L"panel");break;
        case 312:
            require(!quick.visible && !menuOpen && panel.visible && flyoutOrigin==Bar,"use original anchor after menu");
            activate(Panel,false);set(L"spectrum",0);rightClick(Bar);break;
        case 313:click(Quick,L"quickSpectrum");break;
        case 314:
            require(!quick.visible && !page && subPage==8 && !get(L"spectrum"),"disabled capture stays disabled");
            set(L"searchOpen",1);searchText=L"玻璃光效";break;
        case 315:key(Settings,VK_RETURN);break;
        case 316:
            require(!searchOpen && page==0 && subPage==8,"find edge lighting");
            set(L"searchOpen",1);searchText=L"自适应歌词宽度";break;
        case 317:key(Settings,VK_RETURN);break;
        case 318:{
            require(!searchOpen && page==0 && subPage==7,"find automatic lyric width");
            auto doc=make_shared<LyricResult>();doc->doc.identity=identity;
            doc->doc.lines={{0,4000,L"短句",L"",L"",{}},
                {4000,8000,L"一行很长的测试文字用来确认胶囊不会越过设定宽度和任务栏的可用区域",L"",L"",{}},
                {8000,12000,L"Mixed 宽度测试 12345",L"",L"",{}}};
            lyrics=doc;++documentSerial;
            track.position=1200;track.sampled=now;track.playing=demoPlaying=false;
            set(L"width",0);set(L"autoLimit",410);set(L"barHeart",0);set(L"twoLines",0);
            set(L"spectrum",1);set(L"barSpectrum",1);set(L"edgeGlow",1);
            update_clock();break;
        }
        case 319:
            require(row==0 && width(pill.rect)>=180 && width(pill.rect)<275,"short cue uses measured content");
            SendMessageW(pill.window,WM_MOUSEMOVE,0,MAKELPARAM(32,18));
            track.position=5200;update_clock();break;
        case 320:
            require(row==1 && pill.fit.goal==410 && width(pill.rect)<275,"hold under pointer despite a long cue");
            SendMessageW(pill.window,WM_MOUSELEAVE,0,0);break;
        case 321:
            require(width(pill.rect)==410,"bounded long line after mouse leaves");
            track.position=9100;update_clock();break;
        case 322:
            require(row==2 && width(pill.rect)>240 && width(pill.rect)<410,"mixed glyph advances");
            set(L"width",345);track.position=1200;update_clock();break;
        case 323:
            require(width(pill.rect)==345,"fixed width unchanged on cue switch");
            set(L"width",0);set(L"floatScreen",1);set(L"floatHideBar",0);
            choose_mode(2);layout(false);break;
        case 324:
            require(floating.visible && pill.visible && floating.scale==1.5f && floating.fit.mode==2,"dual displays size independently");
            require(std::abs(floating.rect.left+floating.rect.right+1920)<=1 && width(floating.rect)<550,"short lower line centered");
            track.position=5400;update_clock();break;
        case 325:
            require(width(pill.rect)==410 && width(floating.rect)==615 &&
                    std::abs(floating.rect.left+floating.rect.right+1920)<=1,"long line at 100 and 150 percent");
            rightClick(Float);break;
        case 326:
            require(quickOrigin==Float && quick.visible && quick.scale==1.5f && quick.rect.left>=-1920 &&
                    quick.rect.right<=0 && quick.rect.bottom<=floating.rect.top,"quick placement on second screen");
            click(Quick,L"fitFloat",-10000);break;
        case 327:
            require(!get(L"fitFloat") && width(floating.rect)==465 && width(pill.rect)==410,"separate float width");
            click(Quick,L"mode",1);break;
        case 328:
            require(get(L"mode")==1 && !quick.visible && !menuOpen,"switch to island from quick panel");
            islandUntil=islandHover=0;islandOpen=0;set(L"fitFloat",1);
            track.position=1000;update_clock();break;
        case 329:
            require(width(floating.rect)==246 && height(floating.rect)==72 && floating.rect.top==18,"collapsed island floor");
            track.position=5100;update_clock();break;
        case 330:
            require(width(floating.rect)==615 && floating.rect.top==18 && std::abs(floating.rect.left+floating.rect.right+1920)<=1,
                    "long island cue center and vertical anchor");
            rightClick(Float);break;
        case 331:
            require(quick.visible && quick.rect.top>=floating.rect.bottom,"island menu opens below it");
            SendMessageW(quick.window,WM_ACTIVATE,WA_INACTIVE,0);
            require(!quick.visible && !menuOpen,"dismiss on lost activation");
            choose_mode(3);set(L"floatWidth",372);layout(false);break;
        case 332:
            require(!get(L"fitFloat") && width(floating.rect)==558,"float slider restores a fixed width");
            set(L"fitFloat",1);track.position=100;update_clock();break;
        case 333:
            require(floating.fit.mode==3 && width(floating.rect)<465 && width(pill.rect)<275,"floating row adapts after re-enable");
            rightClick(Float);break;
        case 334:click(Quick,L"studio",7);break;
        case 335:
            require(!page && subPage==7 && !quick.visible && views[Settings].visible,"appearance opens from floating shortcut");
            pageClick(1);break;
        case 336:click(Settings,L"subPage",7);break;
        case 337:
            require(page==1 && subPage==7 && !get(L"liveSMTC"),"no fabricated session in demo");
            click(Settings,L"subPage",1);break;
        case 338:
            require(subPage==1 && get(L"desktop") && get(L"cloudQueue"),"desktop duration preference");
            click(Settings,L"cloudQueue",-10000);break;
        case 339:
            require(!get(L"cloudQueue") && get(L"desktop"),"disable queue separately");
            click(Settings,L"desktop",-10000);break;
        case 340:
            require(!get(L"desktop"),"disable desktop");
            click(Settings,L"desktop",-10000);break;
        case 341:
            require(get(L"desktop") && !get(L"cloudQueue"),"respect per-source duration preference");
            click(Settings,L"cloudQueue",-10000);break;
        case 342:
            require(get(L"cloudQueue") && !prefs.options().cloudQueue,"demo never reads the real playlist");
            activate(Settings,false);activate(Panel,false);
            set(L"floatScreen",1);set(L"motion",1);set(L"islandAlways",0);set(L"edgeGlow",0);
            choose_mode(1);leave(Float);islandHover=islandUntil=volumeEnd=0;layout(false);
            // Fast right-click before the expand animation even starts.
            rightClick(Float);quick.initial=quick.rect;tickIsland();break;
        case 343:
        case 344:
        case 345:
            require(quick.visible && menuOpen && EqualRect(&quick.initial,&quick.rect),"stationary island shortcut during expansion");
            if(frameNo<345){tickIsland();break;}
            require(islandOpen==1 && quick.rect.top>floating.rect.bottom,"island stays open under its menu");
            click(Quick,L"edgeGlow",-10000);break;
        case 346:{
            require(quick.visible && get(L"edgeGlow"),"island live toggle");
            // Hover expires between button down and up. Release at the
            // original screen point even if the layout changes underneath.
            auto target=std::find_if(quick.hits.begin(),quick.hits.end(),[](auto const& h){return h.action==L"panel";});
            if(target==quick.hits.end()){require(false,"island panel target");break;}
            auto hit=target->rect;
            auto p=MAKELPARAM((hit.left+hit.right)/2,(hit.top+hit.bottom)/2);
            SendMessageW(quick.window,WM_MOUSEMOVE,0,p);
            SendMessageW(quick.window,WM_LBUTTONDOWN,MK_LBUTTON,p);
            leave(Float);islandHover=islandUntil=volumeEnd=0;tickIsland();break;
        }
        case 347:
        case 348:
        case 349:{
            require(quick.holding && quick.visible && EqualRect(&quick.initial,&quick.rect),"stationary menu while pressed");
            if(frameNo<349){tickIsland();break;}
            auto p=quick.down;ScreenToClient(quick.window,&p);
            SendMessageW(quick.window,WM_LBUTTONUP,0,MAKELPARAM(p.x,p.y));break;
        }
        case 350:
            require(!quick.visible && !menuOpen && panel.visible && flyoutOrigin==Float,"island shortcut opens the music panel");
            activate(Panel,false);rightClick(Float);leave(Float);islandHover=islandUntil=0;
            set(L"motion",0);break;
        case 351:
            require(quick.visible && islandOpen==1 && quick.rect.top>floating.rect.bottom,"no motion keeps island menu stable");
            key(Quick,VK_ESCAPE);break;
        case 352:
            require(!quick.visible && !menuOpen && !islandOpen,"escape restores normal island collapse");
            rightClick(Bar);break;
        case 353:
            require(quick.visible && quickOrigin==Bar && !islandOpen,"taskbar menu does not pin the island");
            key(Quick,VK_ESCAPE);
            // Primary screen, both capsules, short work area and a normal
            // hover. Keep the top row clickable when the island grows.
            screens[0].work.bottom=520;
            set(L"floatScreen",0);set(L"floatHideBar",0);set(L"motion",1);set(L"fitFloat",1);
            set(L"islandTop",12);layout(false);
            SendMessageW(floating.window,WM_MOUSEMOVE,0,MAKELPARAM(32,18));
            rightClick(Float);leave(Float);quick.initial=quick.rect;tickIsland();break;
        case 354:
        case 355:
        case 356:
            require(floating.visible && pill.visible && quick.visible && EqualRect(&quick.initial,&quick.rect),
                    "short screen and two capsules keep the island menu stationary");
            if(frameNo<356){tickIsland();break;}
            require(islandOpen==1 && quick.rect.top>=floating.rect.bottom && quick.rect.bottom<=screens[0].work.bottom,
                    "no overlap with expanded island on a short screen");
            click(Quick,L"fitFloat",-10000);click(Quick,L"edgeGlow",-10000);break;
        case 357:
            require(!get(L"fitFloat") && !get(L"edgeGlow") && quick.visible && EqualRect(&quick.initial,&quick.rect),
                    "two island live controls on a short screen");
            set(L"barHeart",0);set(L"barGlass",1);
            click(Quick,L"finish",0);click(Quick,L"barHeart",-10000);break;
        case 358:
            require(quick.visible && !get(L"barGlass") && get(L"barHeart"),"island transparent finish and heart");
            click(Quick,L"finish",1);break;
        case 359:
        case 360:
        case 361:
            require(quick.visible && get(L"barGlass") && get(L"barFinish")==frameNo-358 &&
                    EqualRect(&quick.initial,&quick.rect),"island live material change");
            if(frameNo<361){click(Quick,L"finish",frameNo-357);break;}
            click(Quick,L"studio",7);break;
        case 362:
            require(!quick.visible && !menuOpen && views[Settings].visible && !page && subPage==7,
                    "appearance from the island menu");
            activate(Settings,false);rightClick(Float);break;
        case 363:
            require(quick.visible && menuOpen && quickOrigin==Float,"reopen island menu after settings");
            click(Quick,L"mode",2);break;
        case 364:
            require(get(L"mode")==2 && !quick.visible && !menuOpen,"switch island to lower mode");
            require(prefs.temporary && demo && quiet && !tray.hWnd && !hotkeys && !single,"external effects");
            if(run)std::printf("XMediaBar %d hidden UI steps passed (%d windows, 2 simulated displays, 100/150%% DPI)\n",frameNo,ViewCount);
            run=false;break;
    }
}
namespace {
struct Memory {
    SIZE_T committed=0, resident=0;
    double privateSet=-1;
    bool sample() {
        const auto proc=GetCurrentProcess();
#if defined(NTDDI_WIN10_CU) && NTDDI_VERSION >= NTDDI_WIN10_CU
        PROCESS_MEMORY_COUNTERS_EX2 info{};
        if(K32GetProcessMemoryInfo(proc,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&info),sizeof(info)) &&
                info.cb>=sizeof(info) && info.PrivateWorkingSetSize) {
            committed=info.PrivateUsage;resident=info.WorkingSetSize;
            privateSet=info.PrivateWorkingSetSize/1048576.;
            return true;
        }
#endif
        PROCESS_MEMORY_COUNTERS_EX legacy{};
        if(!K32GetProcessMemoryInfo(proc,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&legacy),sizeof(legacy)))return false;
        committed=legacy.PrivateUsage;resident=legacy.WorkingSetSize;
        return true;
    }
};
bool cpu_time(uint64_t& units) {
    FILETIME created{},finished{},kernel{},user{};
    if(!GetProcessTimes(GetCurrentProcess(),&created,&finished,&kernel,&user))return false;
    auto ticks=[](FILETIME t){return uint64_t(t.dwHighDateTime)<<32 | t.dwLowDateTime;};
    units=ticks(kernel)+ticks(user);
    return true;
}
}
// Exercise the normal message wait with a paused demo and a single composited
// capsule. No taskbar polling, media discovery, audio endpoints or network.
void App::idle_step() {
    if(!idleStart) {
        if(now-started<1200)return;
        if(!views[Bar].visible || !views[Bar].painted || track.playing || !cpu_time(idleCpu)){
            exitCode=83;run=false;return;
        }
        idleStart=now;idleAt=frameNo;
        return;
    }
    const auto ms=now-idleStart;
    if(ms<6000)return;
    run=false;
    Memory mem;
    uint64_t cpu=0;
    if(!cpu_time(cpu) || cpu<idleCpu || !mem.sample()) {exitCode=84;return;}
    const double cpuMs=(cpu-idleCpu)/10000.;
    std::printf("paused hidden capsule: elapsed=%llu ms loops=%d redraws=%d cpu=%.3f ms (%.3f%% of one core) private-WS=%.2f MiB total-WS=%.2f MiB private-commit=%.2f MiB\n",
        ms,frameNo-idleAt,idlePaints,cpuMs,cpuMs*100/ms,mem.privateSet,mem.resident/1048576.,mem.committed/1048576.);
    // Catch a disabled wait or a permanent invalidation, without enforcing a
    // machine-dependent RAM/CPU budget when running alongside other tests.
    if(idlePaints>3 || frameNo-idleAt>int(ms/15))exitCode=85;
}
void App::stress_step() {
    constexpr int warm=130, rounds=780;
    if(frameNo==21) {
        views[Panel].visible=true;views[Card].visible=true;views[Focus].visible=true;
        prefs.set(L"motion",1);needLayout=true;
    }
    if(frameNo==rounds+1) {
        for(int i=Panel;i<ViewCount;i++)activate(i,false);
        track.playing=false;
    }
    prefs.set(L"scene",frameNo%29);
    gallery=frameNo%71<2;galleryPage=(frameNo/71)%3;
    track.position=frameNo*197%72000;track.sampled=now;
    phase=frameNo*0.051f;spin=frameNo*0.09f;
    invalidate();
    if(frameNo==rounds+16) {
        if(!reclaimAfter || views[Panel].painted || views[Focus].painted || views[Card].painted)exitCode=86;
        // This diagnostic runs without a wall-clock wait between frames.
        reclaimAfter=now;
    }
    if(frameNo==20 || frameNo==warm || frameNo==rounds || frameNo==rounds+12 || frameNo==rounds+25) {
        Memory perf;
        auto self=GetCurrentProcess();
        auto gdi=GetGuiResources(self,GR_GDIOBJECTS);
        auto ui=GetGuiResources(self,GR_USEROBJECTS);
        if(!perf.sample()) {
            exitCode=81;run=false;return;
        }
        std::printf("stress frames=%d private-commit=%.2f MiB private-WS=%.2f MiB GDI=%lu USER=%lu elapsed=%llu ms\n",
            frameNo,perf.committed/1048576.,perf.privateSet,gdi,ui,now-started);
        if(frameNo==warm)warmBytes=perf.committed;
        else if(frameNo==rounds) {
            if(perf.committed>warmBytes+32*1024*1024 || gdi>250 || ui>180)exitCode=82;
        }
        if(frameNo==rounds+25){
            if(!lastReclaim || reclaimAfter || gdi>60 || ui>60)exitCode=87;
            run=false;
        }
    }
}
} // namespace mb
