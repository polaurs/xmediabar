#include "app.hpp"
#include <windowsx.h>
#include <dbt.h>
#include <powrprof.h>
#include <dwmapi.h>
#include <shlobj.h>

namespace mb {
Hit Surface::hit(int x,int y) const {
    for(auto it=hits.rbegin();it!=hits.rend();++it)
        if (inside(it->rect,{x,y})) return *it;
    return {};
}
void Surface::place(RECT r,float dpi,bool onTop) {
    if (!window || dragging)return;
    if (!EqualRect(&rect,&r) || scale!=dpi || top!=onTop) {
        rect=r;scale=dpi;top=onTop;dirty=true;
        SetWindowPos(window,top?HWND_TOPMOST:HWND_NOTOPMOST,r.left,r.top,width(r),height(r),
                     SWP_NOACTIVATE|SWP_NOOWNERZORDER);
    }
}
void Surface::show(bool value,bool activate) {
    if(!window)return;
    if(shown!=value) {
        shown=value;
        if(dock && !dragging)ShowWindow(window,SW_HIDE);
        ShowWindow(receiver(),value?(activate?SW_SHOWNORMAL:SW_SHOWNOACTIVATE):SW_HIDE);
        if(!value) {
            tracking=over=false;mx=my=-1000;hits.clear();holding=dragging=false;
            // Drop the compositor's last full-size image while hidden.
            auto flags=GetWindowLongPtrW(window,GWL_EXSTYLE);
            if((flags&WS_EX_LAYERED) && width(rect)>512) {
                SetWindowLongPtrW(window,GWL_EXSTYLE,flags&~WS_EX_LAYERED);
                SetWindowLongPtrW(window,GWL_EXSTYLE,flags);
            }
        }
    }
    if(value && activate) {
        SetForegroundWindow(window);
        SetFocus(window);
    }
}
bool Surface::hover(wstring_view key,int value) const {
    if(!over)return false;
    const auto target=hit(mx,my);
    return target.action==key && target.value==value;
}
namespace {
LRESULT CALLBACK view_proc(HWND window,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR index,DWORD_PTR data) {
    auto app=reinterpret_cast<App*>(data);
    if (msg==WM_NCDESTROY) {
        RemoveWindowSubclass(window,view_proc,index);
        if(window==app->views[Bar].dock) {
            auto& bar=app->views[Bar];
            bar.dock=nullptr;bar.shown=false;bar.dirty=true;
            bar.tracking=bar.holding=bar.dragging=bar.over=false;
            app->needLayout=true;app->nextLayout=0;
        }
        return DefSubclassProc(window,msg,wp,lp);
    }
    try {return app->message(int(index-1),msg,wp,lp,window);}
    catch(...){return DefSubclassProc(window,msg,wp,lp);}
}
int fraction(Hit const& h,int x) {
    return clamp(int((int64_t(x)-h.rect.left)*10000/max(1,width(h.rect))),0,10000);
}
bool draggable(Hit const& h) {
    return h.action.empty() || h.action==L"panel" || h.action==L"drag" || h.action==L"art" ||
           h.action==L"barPress" || h.action==L"openPlayer";
}
}
void detach_window(HWND w,int i) { RemoveWindowSubclass(w,view_proc,UINT_PTR(i+1)); }
void App::drop_dock(bool failed) {
    auto& v=views[Bar];
    if(failed)dockRetry=now+5000;
    if(!v.dock)return;
    if(capsulePress.origin==Bar)end_capsule({},true);
    auto child=std::exchange(v.dock,nullptr);
    if(GetWindowThreadProcessId(child,nullptr)==GetCurrentThreadId()) {
        detach_window(child,Bar);
        DestroyWindow(child);
    }
    v.shown=IsWindowVisible(v.window)!=FALSE;
    v.tracking=v.holding=v.over=false;v.mx=v.my=-1000;v.dirty=true;
}

// The taskbar is raised above ordinary topmost windows during Start and
// Search. Render one more copy of our completed frame as our own child HWND.
// No existing Explorer window is moved, reparented, subclassed or restyled.
void App::arrange_dock(HWND parent,RECT rect) {
    auto& v=views[Bar];
    if(v.dragging || quiet)return;
    if(v.dock && (!parent || GetParent(v.dock)!=parent))drop_dock();
    if(!parent || !v.visible || now<dockRetry || !IsWindow(parent))return;
    RECT local=rect;
    MapWindowPoints(nullptr,parent,reinterpret_cast<POINT*>(&local),2);
    if(!v.dock) {
        if(IsHungAppWindow(parent)){dockRetry=now+1500;return;}
        WNDCLASSW wc{};wc.hInstance=GetModuleHandleW(nullptr);
        wc.lpszClassName=L"XMediaBar.Dock.1";wc.lpfnWndProc=DefWindowProcW;
        wc.hCursor=LoadCursorW(nullptr,IDC_HAND);
        if(!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS){dockRetry=now+5000;return;}
        auto child=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_NOPARENTNOTIFY|WS_EX_LAYERED,
            wc.lpszClassName,L"XMediaBar",WS_CHILD|WS_CLIPSIBLINGS,
            local.left,local.top,width(local),height(local),parent,nullptr,wc.hInstance,nullptr);
        if(!child || !SetWindowSubclass(child,view_proc,UINT_PTR(Bar+1),reinterpret_cast<DWORD_PTR>(this))) {
            if(child)DestroyWindow(child);
            dockRetry=now+5000;return;
        }
        v.dock=child;v.shown=false;v.dirty=true;v.tracking=v.over=false;
    }
    RECT actual{};
    if(!GetWindowRect(v.dock,&actual)){drop_dock(true);return;}
    bool moved=!EqualRect(&actual,&rect);
    if(moved || GetWindow(v.dock,GW_HWNDPREV)) {
        if(!SetWindowPos(v.dock,HWND_TOP,local.left,local.top,width(local),height(local),
                         SWP_NOACTIVATE|SWP_NOOWNERZORDER)){drop_dock(true);return;}
        if(moved)v.dirty=true;
    }
    if(!IsWindowVisible(v.dock) && IsWindowVisible(parent)){v.shown=false;v.dirty=true;}
}
bool App::attach(int index,HWND h) {
    if(index<0 || index>=ViewCount || !IsWindow(h) || views[index].window)return false;
    auto& v=views[index];v.window=h;
    if(!SetWindowSubclass(h,view_proc,UINT_PTR(index+1),reinterpret_cast<DWORD_PTR>(this)))return false;
    // Layered-window creation belongs to xframe.win.overlay. The host
    // installs only the media app's message policy and shell integrations.
    if(icon) {
        SendMessageW(h,WM_SETICON,ICON_SMALL,reinterpret_cast<LPARAM>(icon));
        SendMessageW(h,WM_SETICON,ICON_BIG,reinterpret_cast<LPARAM>(icon));
    }
    if(index==Bar && !quiet) {
        taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
        showMessage=RegisterWindowMessageW(L"XMediaBar.Show.1");
        power=RegisterPowerSettingNotification(h,&GUID_CONSOLE_DISPLAY_STATE,DEVICE_NOTIFY_WINDOW_HANDLE);
    }
    return true;
}
void App::read_theme() {
    if(quiet)return;
    auto value=[](PCWSTR property,int initial){
        DWORD data=0,bytes=sizeof(data);
        if(RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            property,RRF_RT_REG_DWORD,nullptr,&data,&bytes)!=ERROR_SUCCESS)return initial;
        return int(data);
    };
    systemLight=value(L"SystemUsesLightTheme",0)!=0;
    systemTransparent=value(L"EnableTransparency",1)!=0;
    DWORD color=0;BOOL opaque=FALSE;
    if(SUCCEEDED(DwmGetColorizationColor(&color,&opaque)))systemColor=color&0xffffff;
    invalidate();
}
void App::tray_icon(bool add) {
    if(quiet)return;
    if(add) {
        tray={};
        tray.cbSize=sizeof(tray);tray.hWnd=views[Bar].window;tray.uID=1;
        tray.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP;
        tray.uCallbackMessage=TrayMessage;
        tray.hIcon=icon?icon:LoadIconW(nullptr,IDI_APPLICATION);
        wcscpy_s(tray.szTip,prefs.get(L"trayClick")?L"XMediaBar · 左键展开，右键菜单":L"XMediaBar · 右键菜单");
        if(!Shell_NotifyIconW(NIM_ADD,&tray))Shell_NotifyIconW(NIM_MODIFY,&tray);
    } else if(tray.hWnd) {
        Shell_NotifyIconW(NIM_DELETE,&tray);tray={};
    }
}
void App::register_keys() {
    auto h=views[Bar].window;
    if(hotkeys) {
        for(int i=0;i<5;i++)UnregisterHotKey(h,500+i);
        hotkeys=false;
    }
    if(quiet || demo || shortcutIndex>=0 || !prefs.get(L"hotkeys"))return;
    for(int i=0;i<5;i++) {
        auto key=prefs.shortcuts[i];
        if(!RegisterHotKey(h,500+i,(key>>8)|MOD_NOREPEAT,key&255)) {
            for(int j=0;j<i;++j)UnregisterHotKey(h,500+j);
            prefs.set(L"hotkeys",0);
            toast(L"快捷键被占用，未启用全局快捷键");return;
        }
    }
    hotkeys=true;
}
// A non-modal XFrame tool window allows live material changes while the
// player keeps repainting. The native menu remains available through More
// and from the tray, including when every capsule is hidden or click-through.
void App::show_quick(int origin,POINT at) {
    if((origin!=Bar && origin!=Float) || (quiet && !exercise) || inDialog)return;
    if(views[Quick].visible){activate(Quick,false);return;}
    if(menuOpen)return;
    quickPoint=at;quickOrigin=origin;
    activate(Quick,true);
    quick_layout();
    if(views[Peek].visible)activate(Peek,false);
}
void App::quick_layout() {
    auto& menu=views[Quick];
    auto& source=views[quickOrigin];
    if(!source.visible || sleeping){activate(Quick,false);return;}
    auto const& d=display(screen_at(quickPoint,prefs.get(L"monitor")));
    // The pointer may already be over a button when the hover animation
    // finishes. Reserve the expanded island's space from the first frame
    // so resizing its topmost window cannot cover the first menu row.
    auto r=source.rect;
    int available=height(d.work);
    if(quickOrigin==Float && get(L"mode")==1) {
        r=centered_bar(d,1,capsule_width(Float),prefs.get(L"islandTop"),1.f);
        const int room=max(r.top-d.work.top,d.work.bottom-r.bottom);
        if(room>0)available=room;
    }
    const float z=min({d.dpi/96.f,width(d.work)/368.f,available/452.f});
    const int w=px(352,z),h=px(436,z),gap=px(7,z);
    int x=quickPoint.x-w/2;
    int y=r.top-gap-h;
    if(y<d.work.top && d.work.bottom-r.bottom>r.top-d.work.top)y=r.bottom+gap;
    if(quickOrigin==Bar && isVertical) {
        x=d.edge==Edge::Left?r.right+gap:r.left-w-gap;
        y=quickPoint.y-h/2;
    }
    menu.place(clamp_rect(box(x,y,w,h),d.work),z,true);
}
void App::quick_key(WPARAM key) {
    auto& v=views[Quick];
    if(key==VK_ESCAPE){activate(Quick,false);return;}
    const int count=int(v.hits.size());
    if(!count)return;
    if(key==VK_RETURN || key==VK_SPACE) {
        if(quickFocus>=0 && quickFocus<count) {
            auto hit=v.hits[quickFocus];
            if(hit.binding==target(hit.action,hit.value))post(hit.action,hit.value,Quick);
        }
        return;
    }
    if(key!=VK_UP && key!=VK_DOWN && key!=VK_LEFT && key!=VK_RIGHT && key!=VK_TAB)return;
    const bool back=key==VK_UP || key==VK_LEFT || (key==VK_TAB && (GetKeyState(VK_SHIFT)&0x8000));
    if(quickFocus<0 || quickFocus>=count)quickFocus=back?count-1:0;
    else quickFocus=(quickFocus+(back?-1:1)+count)%count;
    auto const& box=v.hits[quickFocus].rect;
    v.mx=(box.left+box.right)/2;v.my=(box.top+box.bottom)/2;v.over=true;v.dirty=true;
}

void App::context(int origin,POINT pt) {
    if(menuOpen || quiet)return;
    HMENU menu=CreatePopupMenu();
    if(!menu)return;
    vector<Action> list;
    auto add=[&](wstring label,wstring name,int value=0,bool checked=false,bool enabled=true) {
        auto binding=target(name,value);
        list.push_back({std::move(name),value,origin,std::move(binding)});
        AppendMenuW(menu,MF_STRING|(checked?MF_CHECKED:0)|(enabled?0:MF_GRAYED),UINT_PTR(list.size()),label.c_str());
    };
    auto sep=[&]{AppendMenuW(menu,MF_SEPARATOR,0,nullptr);};
    add(L"展开音乐面板",L"panel",0,views[Panel].visible);
    for(int n=0;n<5;++n) {
        constexpr PCWSTR modes[]={L"任务栏模式",L"顶部灵动岛",L"下方居中",L"自由悬浮",L"悬浮球"};
        add(modes[n],L"mode",n,get(L"mode")==n);
    }
    if(prefs.get(L"floating"))add(L"同时显示任务栏胶囊",L"floatHideBar",-10000,!prefs.get(L"floatHideBar"));
    else add(L"显示任务栏胶囊",L"bar",0,prefs.get(L"bar")!=0);
    add(L"悬浮位置与样式…",L"settings",9);
    sep();
    add(L"独立桌面卡片",L"card",0,views[Card].visible);
    add(L"黑胶唱机",L"deck",-10000,views[Deck].visible);
    if(prefs.get(L"cardPass") || prefs.get(L"floatAvoid") || prefs.get(L"deckPass"))add(L"恢复鼠标交互",L"restoreInput");
    add(L"专注模式",L"focus",0,views[Focus].visible);
    add(L"游戏模式",L"toggleGame",0,prefs.get(L"game")!=0);
    sep();
    add(L"上一首",L"prev",0,false,(track.caps&Previous)!=0);
    add(track.playing?L"暂停":L"播放",L"toggle",0,false,(track.caps&Toggle)!=0);
    add(L"下一首",L"next",0,false,(track.caps&Next)!=0);
    sep();
    add(L"切换媒体源…",L"settings",1);
    add(L"找不到歌名？查看连接指引…",L"guide");
    add(L"选择本地歌词…",L"file",0,false,!identity.empty());
    if(get(L"canAlign"))add(L"校准本地进度…",L"alignClock");
    if(diagnostics.enabled() && !identity.empty())add(L"标记歌词错位",L"diagMark");
    add(L"听歌识曲 · 打开 Shazam 网页…",L"identify");
    add(L"音量合成器…",L"settings",3);
    add(L"恢复窗口位置",L"resetPosition");
    add(L"设置…",L"settings",0);
    if(demo)add(L"静音演示 · 返回真实媒体",L"live");
    else add(L"静音演示",L"demo");
    sep();
    if(!demo && link::valid(startupMode)){
        add(L"退出并暂停本次联动",L"pauseLink");
        add(L"退出，等待播放器下次启动",L"quit");
    }else add(L"退出 XMediaBar",L"quit");
    menuOpen=true;
    HWND owner=views[origin].window;
    SetForegroundWindow(owner);
    int selected=TrackPopupMenuEx(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON|TPM_NONOTIFY,pt.x,pt.y,owner,nullptr);
    PostMessageW(owner,WM_NULL,0,0);
    DestroyMenu(menu);
    menuOpen=false;
    if(selected>0 && selected<=int(list.size()))actions.push_back(list[selected-1]);
}

void App::handle_wheel(int index,int delta,bool shift) {
    if(!delta)return;
    if(index==Settings && searchOpen){post(L"searchMove",-delta,index);return;}
    if(index==Settings){post(L"scroll",delta,index);return;}
    if(index==Focus && gallery){post(L"scenes",delta>0?-1:1,index);return;}
    if(!prefs.get(shift?L"shiftWheel":L"plainWheel"))return;
    if(shift)post(delta>0?L"prev":L"next",0,index);
    else post(L"volumeWheel",delta,index);
}
LRESULT App::message(int index,UINT msg,WPARAM wp,LPARAM lp,HWND sender) {
    auto& v=views[index];HWND h=sender?sender:v.window;
    if(views[Quick].visible) {
        if(index==Quick) {
            if((msg==WM_ACTIVATE && LOWORD(wp)==WA_INACTIVE) || msg==WM_CANCELMODE || msg==WM_RBUTTONUP) {
                activate(Quick,false);return 0;
            }
            if(msg==WM_KEYDOWN){quick_key(wp);return 0;}
            if(msg==WM_MOUSEMOVE)quickFocus=-1;
            if(msg==WM_MOUSEWHEEL || msg==WM_MBUTTONUP)return 0;
        } else if(msg==WM_LBUTTONDOWN || msg==WM_RBUTTONDOWN || msg==WM_MBUTTONDOWN ||
                  msg==WM_DISPLAYCHANGE || msg==WM_POWERBROADCAST || msg==TrayMessage)activate(Quick,false);
    }
    if(capsulePress.origin>=0){
        if(msg==WM_KEYDOWN && wp==VK_ESCAPE){end_capsule({},true);return 0;}
        if(msg==WM_DISPLAYCHANGE || msg==WM_RBUTTONDOWN || msg==WM_LBUTTONDOWN ||
           (msg==WM_POWERBROADCAST && wp==PBT_APMSUSPEND))end_capsule({},true);
    }
    if(index==Settings && settings_input(msg,wp,lp))return 0;
    if(index==Bar) {
        if(h==v.window && (msg==WM_SETTINGCHANGE || msg==WM_THEMECHANGED || msg==WM_DWMCOLORIZATIONCOLORCHANGED))
            read_theme();
        if(taskbarCreated && msg==taskbarCreated){tray_icon(true);nextLayout=0;return 0;}
        if(showMessage && msg==showMessage){post(L"settings",0);return 0;}
        if(msg==TrayMessage) {
            if(lp==WM_LBUTTONUP && prefs.get(L"trayClick"))post(L"panel");
            if(lp==WM_RBUTTONUP || lp==WM_CONTEXTMENU){POINT pt{};GetCursorPos(&pt);context(Bar,pt);}
            return 0;
        }
        if(msg==WM_HOTKEY && wp>=500 && wp<505) {
            const wchar_t* action[]={L"toggle",L"prev",L"next",L"focus",L"panel"};
            post(action[wp-500]);return 0;
        }
    }
    if(msg==WM_DISPLAYCHANGE || msg==WM_DPICHANGED || msg==WM_SETTINGCHANGE || msg==WM_DEVICECHANGE) {
        needLayout=true;nextLayout=0;v.dirty=true;
        if(msg==WM_DPICHANGED)return 0;
    }
    switch(msg) {
        case WM_SIZE:
            v.dirty=true;
            if(index==Focus)needLayout=true;
            break;
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:{PAINTSTRUCT ps{};BeginPaint(h,&ps);EndPaint(h,&ps);v.dirty=true;return 0;}
        case WM_POWERBROADCAST:
            if(wp==PBT_POWERSETTINGCHANGE && lp) {
                auto setting=reinterpret_cast<POWERBROADCAST_SETTING*>(lp);
                if(setting->PowerSetting==GUID_CONSOLE_DISPLAY_STATE && setting->DataLength>=1)sleeping=setting->Data[0]==0;
            }
            if(wp==PBT_APMSUSPEND)sleeping=true;
            if(wp==PBT_APMRESUMEAUTOMATIC || wp==PBT_APMRESUMESUSPEND){sleeping=false;nextLayout=0;post(L"refresh");}
            if(!sleeping){invalidate();needLayout=true;}
            return TRUE;
        case WM_QUERYENDSESSION:return TRUE;
        case WM_ENDSESSION:if(wp){prefs.save();rearmOnExit=false;run=false;}return 0;
        case WM_CLOSE:post(L"close",0,index);return 0;
        case WM_MOUSEACTIVATE:
            if(index!=Settings && index!=Focus && index!=Quick)return MA_NOACTIVATE;
            break;
        case WM_KEYDOWN:{
            if(lp&(1LL<<30))return 0;
            lastInput=ticks();v.dirty=true;
            if(index==Focus)focusInput=lastInput;
            if(wp==VK_ESCAPE)post(L"close",0,index);
            else if(wp==VK_SPACE)post(L"toggle",0,index);
            else if(wp==VK_LEFT)post(L"prev",0,index);
            else if(wp==VK_RIGHT)post(L"next",0,index);
            else if(wp==VK_F11 && index==Focus)post(L"fullscreen",0,index);
            else if(wp=='F')post(L"focus",0,index);
            else if(wp=='G' && index==Focus)post(L"gallery",0,index);
            else if(wp==VK_UP || wp==VK_DOWN)handle_wheel(index,wp==VK_UP?1:-1,false);
            return 0;
        }
        case WM_SETCURSOR:
            if(LOWORD(lp)==HTCLIENT) {
                auto id=v.hit(v.mx,v.my).action;
                SetCursor(LoadCursorW(nullptr,id.empty() || id==L"drag"?IDC_ARROW:IDC_HAND));
                return TRUE;
            }
            break;
        case WM_MOUSELEAVE:v.over=false;v.tracking=false;v.dirty=true;v.mx=v.my=-1000;return 0;
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:{
            v.mx=GET_X_LPARAM(lp);v.my=GET_Y_LPARAM(lp);
            v.over=true;v.dirty=true;
            lastInput=ticks();
            if(index==Focus){
                if(focusIdle && !quiet)SetCursor(LoadCursorW(nullptr,IDC_ARROW));
                focusInput=lastInput;focusIdle=false;
            }
            // A quick crossing can deliver both mouse messages in the same
            // pump iteration. Keep the hover alive through the animation.
            if(index==Float && get(L"mode")==1 && !floatAway)islandHover=lastInput+320;
            if(!v.tracking && !quiet) {
                TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,h,0};v.tracking=TrackMouseEvent(&t)!=0;
            }
            POINT p{v.mx,v.my};ClientToScreen(h,&p);
            if(msg==WM_LBUTTONDOWN) {
                v.scrolling=false;v.dragRows=0;
                v.pressed=v.hit(v.mx,v.my);v.holding=true;v.down=p;v.previous=p;v.initial=v.rect;
                if(!v.pressed.binding.empty() && v.pressed.binding!=target(v.pressed.action,v.pressed.value)){
                    v.pressed={};v.holding=false;toast(L"列表已更新，请重新选择");return 0;
                }
                if((index==Bar || index==Float) && draggable(v.pressed) && !prefs.get(index==Bar?L"barLock":L"floatLock")){
                    capsulePress.origin=index;capsulePress.started=lastInput;
                    hoverOrigin=peekOrigin=-1;peekUntil=changeUntil=0;
                    if(views[Peek].visible)activate(Peek,false);
                }
                if(!quiet)SetCapture(h);
                if(v.pressed.action==L"seek")draftSeek=fraction(v.pressed,v.mx);
                if(v.pressed.action==L"range")post(L"range",v.pressed.value*10001+fraction(v.pressed,v.mx),index);
                if(v.pressed.action==L"mixSet")post(L"mixDrag",(v.pressed.value+1)*10001+fraction(v.pressed,v.mx),index);
                return 0;
            }
            if(!v.holding)return 0;
            if(!v.pressed.binding.empty() && v.pressed.binding!=target(v.pressed.action,v.pressed.value)){
                if(capsulePress.origin==index)end_capsule({},true);
                v.holding=false;v.pressed={};draftSeek=-1;
                if(GetCapture()==h)ReleaseCapture();
                toast(L"操作对象已改变，请重试");return 0;
            }
            if(msg==WM_MOUSEMOVE) {
                int dx=p.x-v.down.x,dy=p.y-v.down.y;
                if(v.pressed.action==L"jump" || v.pressed.action==L"lyricPad") {
                    if(std::abs(dy)>max(4,px(5,v.scale)))v.scrolling=true;
                    if(v.scrolling) {
                        int gap=px(40,v.scale);
                        for(auto const& hit:v.hits)if(hit.action==L"lyricPad") {gap=px(float(hit.value),v.scale);break;}
                        int lines=int(std::round(-double(dy)/max(8,gap)));
                        if(lines!=v.dragRows)post(L"browse",lines-v.dragRows,index);
                        v.dragRows=lines;
                    }
                    return 0;
                }
                if(v.pressed.action==L"seek")draftSeek=fraction(v.pressed,v.mx);
                if(v.pressed.action==L"range")post(L"range",v.pressed.value*10001+fraction(v.pressed,v.mx),index);
                if(v.pressed.action==L"mixSet" && std::abs(p.x-v.previous.x)>=3)
                    post(L"mixDrag",(v.pressed.value+1)*10001+fraction(v.pressed,v.mx),index);
                if(draggable(v.pressed) && index!=Quick && index!=Game && index!=Peek && !(index==Bar && prefs.get(L"barLock")) &&
                   !(index==Float && prefs.get(L"floatLock")) && !(index==Deck && prefs.get(L"deckLock")) &&
                   !(index==Card && (prefs.get(L"cardLock") || autoCard)) &&
                   !(index==Focus && prefs.get(L"fullscreen")) &&
                   (v.dragging || std::abs(dx)>4 || std::abs(dy)>4)) {
                    v.dragging=true;v.rect=v.initial;OffsetRect(&v.rect,dx,dy);
                    // Keep screen coordinates and move the independent copy
                    // while the pointer crosses out of the taskbar.
                    if(h==v.dock) {
                        ShowWindow(v.window,SW_SHOWNOACTIVATE);
                        SetCapture(v.window);
                        if(!v.dragging || GetCapture()!=v.window){end_capsule({},true);return 0;}
                        ShowWindow(h,SW_HIDE);
                        v.tracking=false;
                    }
                    SetWindowPos(v.window,nullptr,v.rect.left,v.rect.top,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
                }
                v.previous=p;
                return 0;
            }
            auto press=v.pressed;
            if(capsulePress.origin==index && end_capsule(p,false))return 0;
            v.holding=false;
            if(v.scrolling || press.action==L"lyricPad") {
                if(v.browseRow>=0)v.browseUntil=ticks()+5500;
                v.scrolling=false;
            } else if(v.dragging) {
                v.dragging=false;
                if(index==Card) {prefs.set(L"cardX",v.rect.left);prefs.set(L"cardY",v.rect.top);}
                if(index==Deck) {
                    prefs.set(L"deckScreen",screen_at(p,0));prefs.set(L"deckX",v.rect.left);prefs.set(L"deckY",v.rect.top);
                }
                if(index==Panel && prefs.get(L"panelLock")) {
                    customPanel=true;panelBounds=v.rect;panelMonitor=screen_at(p,0);
                } else if(index==Panel) {
                    prefs.set(L"cardX",v.rect.left);prefs.set(L"cardY",v.rect.top);
                    prefs.set(L"card",1);activate(Panel,false);activate(Card,true);
                }
                if(index==Focus) {
                    for(size_t i=0;i<screens.size();++i)if(inside(screens[i].area,p))prefs.set(L"focusMonitor",int(i));
                }
                needLayout=true;
            } else if(press.action==L"seek") {
                post(L"seekPercent",fraction(press,v.mx),index);draftSeek=-1;
            } else if(press.action==L"mixSet") {
                post(L"mixDrag",(press.value+1)*10001+fraction(press,v.mx),index);
            } else if(press.action==L"range") {
                post(L"range",press.value*10001+fraction(press,v.mx),index);
            } else if(!press.action.empty() && inside(press.rect,{v.mx,v.my})) post(press.action,press.value,index);
            else if(press.action.empty() && index==Bar)post(L"panel",0,index);
            if(GetCapture()==h)ReleaseCapture();
            return 0;
        }
        case WM_CAPTURECHANGED:case WM_CANCELMODE:
            if(msg==WM_CAPTURECHANGED && v.dragging && h==v.dock && reinterpret_cast<HWND>(lp)==v.window)return 0;
            if(capsulePress.origin==index){end_capsule({},true);return 0;}
            if(v.holding){v.holding=false;v.dragging=false;draftSeek=-1;needLayout=true;}
            break;
        // This host consumes both button-up messages. Own the downs too:
        // forwarding only the downs makes the XTS window capture the mouse
        // without ever seeing a release, even after Quick has taken focus.
        case WM_RBUTTONDOWN:case WM_MBUTTONDOWN:return 0;
        case WM_RBUTTONUP:{
            if(wp&MK_SHIFT){post(L"settings",index==Float?9:0,index);return 0;}
            POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)}; ClientToScreen(h,&p);
            if(index==Bar || index==Float)show_quick(index,p);
            else if(index!=Quick)context(index,p);
            return 0;
        }
        case WM_MBUTTONUP:if(prefs.get(L"middleClick"))post(L"toggle",0,index);return 0;
        case WM_MOUSEWHEEL:{
            if(index==Focus)focusInput=ticks();
            // Accumulate high resolution wheels instead of dropping small events.
            static int carry[ViewCount][3]{};
            bool shift=(GET_KEYSTATE_WPARAM(wp)&MK_SHIFT)!=0;
            bool lyricsArea=false;
            if(!shift && (index==Panel || index==Card || (index==Focus && !gallery))) {
                POINT point{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
                ScreenToClient(h,&point);
                for(auto const& hit:v.hits)if(hit.action==L"lyricPad" && inside(hit.rect,point)) {
                    lyricsArea=true;break;
                }
            }
            int& pending=carry[index][lyricsArea?2:shift?1:0];
            if(!lyricsArea && index!=Settings && !(index==Focus && gallery) &&
               !prefs.get(shift?L"shiftWheel":L"plainWheel")){pending=0;return 0;}
            pending+=GET_WHEEL_DELTA_WPARAM(wp);
            int steps=pending/WHEEL_DELTA;
            pending%=WHEEL_DELTA;
            if(lyricsArea) {
                if(steps)post(L"browse",-steps,index);
            } else handle_wheel(index,steps,shift);
            return 0;
        }
    }
    return DefSubclassProc(h,msg,wp,lp);
}
} // namespace mb
