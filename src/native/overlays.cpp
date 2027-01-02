#include "app.hpp"

namespace mb {
namespace {
constexpr int notShown=-1,trayHover=-2,trackNotice=-3;
RECT at_corner(RECT work,int corner,int w,int h,float scale) {
    int margin=px(24,scale);
    return clamp_rect(box((corner&1)?work.right-w-margin:work.left+margin,
                          (corner&2)?work.bottom-h-margin:work.top+margin,w,h),work);
}
void pointer_through(Surface& v,bool enabled) {
    if(!v.window)return;
    auto current=GetWindowLongPtrW(v.window,GWL_EXSTYLE);
    auto wanted=enabled?current|WS_EX_TRANSPARENT:current&~WS_EX_TRANSPARENT;
    if(current==wanted)return;
    SetWindowLongPtrW(v.window,GWL_EXSTYLE,wanted);
    v.over=v.tracking=false;v.dirty=true;
}
}
int App::screen_at(POINT point,int fallback) const {
    for(size_t i=0;i<screens.size();++i)if(inside(screens[i].area,point))return int(i);
    return clamp(fallback,0,int(screens.size())-1);
}
void App::screen_awake(bool requested) {
    if(quiet || requested==keepingAwake)return;
    auto result=SetThreadExecutionState(requested?ES_CONTINUOUS|ES_DISPLAY_REQUIRED:ES_CONTINUOUS);
    if(result)keepingAwake=requested;
    else if(requested){prefs.set(L"focusAwake",0);toast(L"无法保持屏幕常亮");}
}
void App::notify_song() {
    end_capsule({},true);
    changeUntil=0;
    if(get(L"mode")==1 && prefs.get(L"islandOnSong") && !sleeping)islandUntil=now+3400;
    if((quiet && !exercise) || !prefs.get(L"changeCard") || views[Focus].visible || sleeping)return;
    changeUntil=now+prefs.get(L"changeSeconds")*1000;
}
void App::choose_mode(int mode) {
    if(mode<0 || mode>4)return;
    prefs.set(L"bar",1);prefs.set(L"floating",mode!=0);
    if(!mode && prefs.get(L"position")==3)prefs.set(L"position",0);
    if(mode)prefs.set(L"floatMode",mode);
    if(mode==1){islandTick=now;islandOpen=0;islandUntil=now+2300;}
    if(views[Panel].visible)activate(Panel,false);
    nextLayout=0;needLayout=true;invalidate();
}
void App::reset_panel() {
    panelTick=0;panelProgress=1.f;panelClosing=false;
    pointer_through(views[Panel],false);
}
void App::panel_request(bool open) {
    auto& v=views[Panel];
    if(!prefs.get(L"motion") || sleeping || (!open && (v.dragging || !v.visible))){
        activate(Panel,open);return;
    }
    if(v.visible && open!=panelClosing)return;
    if(open && !v.visible){
        activate(Panel,true);
        panelProgress=0.09f;
    }
    // Reversing an animation retains the last drawn opacity. The closing
    // panel must stop consuming mouse events before its last frame.
    panelClosing=!open;panelTick=now;
    pointer_through(v,panelClosing);
    v.dirty=true;needLayout=true;lastActivity=now;
}
void App::panel_tick() {
    auto& v=views[Panel];
    if(!panelTick || !v.visible)return;
    auto elapsed=now>=panelTick?min<Tick>(90,now-panelTick):0;
    panelTick=now;
    if(!prefs.get(L"motion") || sleeping)panelProgress=panelClosing?0.f:1.f;
    else panelProgress=clamp(panelProgress+elapsed*(panelClosing?-1.f/134:1.f/168),0.f,1.f);
    if(panelClosing && panelProgress<=0){activate(Panel,false);return;}
    if(!panelClosing && panelProgress>=1.f)panelTick=0;
    v.dirty=true;
}
void App::island_tick() {
    auto& v=views[Float];
    if(get(L"mode")!=1 || sleeping) {
        islandOpen=0;islandHover=0;islandUntil=0;islandTick=0;return;
    }
    // A resize or a short-lived capture can leave a queued mouse move after
    // WM_MOUSELEAVE. Renew hover only while the pointer is still over us.
    // The original move retains its short grace period for a quick crossing.
    if(v.over && !v.holding && !quiet){
        POINT p{};
        if(!GetCursorPos(&p) || !inside(v.rect,p) || WindowFromPoint(p)!=v.window){
            v.over=false;v.mx=v.my=-1000;v.dirty=true;
        }
    }
    if(v.over && !floatAway)islandHover=now+320;
    bool expand=prefs.get(L"islandAlways") || v.holding || now<islandHover || now<islandUntil ||
                (views[Panel].visible && flyoutOrigin==Float) ||
                (views[Quick].visible && quickOrigin==Float) || now<volumeEnd;
    auto delta=islandTick && now>=islandTick?min<Tick>(now-islandTick,90):0;
    islandTick=now;
    if(v.dragging)return;
    float next=clamp(islandOpen+float(delta)*(expand?1/235.f:-1/195.f),0.f,1.f);
    if(!prefs.get(L"motion"))next=expand?1.f:0.f;
    if(next!=islandOpen){islandOpen=next;needLayout=true;v.dirty=true;}
}
void App::overlay_tick() {
    panel_tick();
    island_tick();
    bool focus=views[Focus].visible && !IsIconic(views[Focus].window);
    screen_awake(focus && prefs.get(L"focusAwake") && !sleeping);
    bool automatic=prefs.get(L"cardAuto") && !prefs.get(L"card") && screens.size()>1 && primaryFull && !focus;
    if(!automatic)cardDismissed=false;
    automatic=automatic && !cardDismissed;
    if(autoCard!=automatic) {
        autoCard=automatic;
        activate(Card,automatic || prefs.get(L"card")!=0);
    }
    if(capsule_tick()){
        pointer_through(views[Peek],true);
        return;
    }
    if(views[Panel].visible || focus || sleeping || menuOpen || track.title.empty()){
        changeUntil=0;hoverOrigin=notShown;peekUntil=0;
    }
    if(!views[Peek].visible && !prefs.get(L"peekBar") && !prefs.get(L"peekTray") &&
       !changeUntil && !prefs.get(L"floatAvoid") && !floatAway)return;
    if(!quiet && now<nextPointer)return;
    nextPointer=now+65;
    POINT cursor{};
    bool haveCursor=!quiet && GetCursorPos(&cursor);
    auto& floating=views[Float];
    bool avoid=prefs.get(L"floatAvoid") && floating.visible && !floating.holding && haveCursor && inside(floating.rect,cursor);
    if(avoid!=floatAway) {
        floatAway=avoid;pointer_through(floating,avoid);floating.dirty=true;
    }
    const bool allow=!sleeping && !menuOpen && !views[Panel].visible && !focus && !track.title.empty();
    int candidate=notShown;
    if(allow && prefs.get(L"peekBar")) {
        for(int i:{Bar,Float}){
            if(i==Float && get(L"mode")==1)continue;
            auto const& v=views[i];
            if(v.visible && v.over && !v.holding && !v.dragging && (quiet || (haveCursor && inside(v.rect,cursor))))candidate=i;
        }
    }
    if(allow && candidate==notShown && prefs.get(L"peekTray") && tray.hWnd && haveCursor) {
        NOTIFYICONIDENTIFIER id{};id.cbSize=sizeof(id);id.hWnd=tray.hWnd;id.uID=tray.uID;
        if(SUCCEEDED(Shell_NotifyIconGetRect(&id,&trayAnchor)) && inside(trayAnchor,cursor))candidate=trayHover;
    }
    if(candidate!=hoverOrigin){hoverOrigin=candidate;hoverStart=now;}
    if(changeUntil<=now)changeUntil=0;
    int choice=notShown;
    if(candidate!=notShown && now-hoverStart>=unsigned(prefs.get(L"peekDelay"))) {
        choice=candidate;peekUntil=now+300;
    } else if(allow && peekOrigin!=trackNotice && now<peekUntil)choice=peekOrigin;
    else if(allow && changeUntil)choice=trackNotice;
    if(choice!=peekOrigin) {
        peekOrigin=choice;activate(Peek,choice!=notShown);
        pointer_through(views[Peek],true);
    }
}

int App::fit_mode(int index) const {
    if(index==Bar)return prefs.get(L"width")?-1:0;
    if(index!=Float || !prefs.get(L"fitFloat"))return -1;
    int mode=get(L"mode");
    return mode>=1 && mode<=3?mode:-1;
}
bool App::hold_width(int index) const {
    auto const& v=views[index];
    return v.holding || v.dragging || v.over || menuOpen || now<volumeEnd ||
        (views[Panel].visible && flyoutOrigin==index && !customPanel) ||
        (index==Float && (floatAway || (get(L"mode")==1 && islandOpen>0)));
}
int App::capsule_width(int index) const {
    int mode=fit_mode(index);
    auto const& fit=views[index].fit;
    int kind=index==Bar?0:get(L"mode");
    int fixed=prefs.get(kind==0?L"width":kind==1?L"islandWidth":kind==2?L"lowerWidth":L"floatWidth");
    if(mode<0)return fixed;
    int fallback=fixed?fixed:336;
    return min(prefs.get(L"autoLimit"),fit.mode==mode?fit.span:fallback);
}
void App::fit_target(int index,int wanted) {
    const int mode=fit_mode(index);
    if(mode<0 || wanted<=0)return;
    auto& v=views[index];
    auto& fit=v.fit;
    int current=clamp(int(std::round(width(v.rect)/v.scale)),96,820);
    if(mode==1 && islandOpen>0)current=capsule_width(index);
    fit.aim(mode,current,clamp(wanted,96,prefs.get(L"autoLimit")));
    fit.row=row;fit.serial=documentSerial;fit.spectrum=get(L"capturing")!=0;fit.selected=!track.source.empty();
}
void App::fit_tick() {
    const bool smooth=prefs.get(L"smoothWidth") && prefs.get(L"motion");
    for(int index:{Bar,Float}) {
        auto& v=views[index];
        auto& fit=v.fit;
        if(!v.visible || fit.mode!=fit_mode(index) || (index==Bar && isVertical)) {fit={};continue;}
        if(fit.advance(now,hold_width(index),smooth))needLayout=true;
    }
}

void App::floating_layout() {
    auto& v=views[Float];
    if(!prefs.get(L"floating")){v.visible=false;return;}
    int mode=get(L"mode");
    int x=prefs.get(mode==4?L"orbX":L"floatX"),y=prefs.get(mode==4?L"orbY":L"floatY");
    auto const& d=display(mode>=3?screen_at({x,y},prefs.get(L"floatScreen")):prefs.get(L"floatScreen"));
    bool same=d.monitor==display(prefs.get(L"monitor")).monitor;
    bool focus=views[Focus].visible && !IsIconic(views[Focus].window) && prefs.get(L"fullscreen") &&
               d.monitor==display(prefs.get(L"focusMonitor")).monitor;
    v.visible=!focus && (!prefs.get(L"hideIdle") || !track.title.empty()) &&
        !(same?full:(!quiet && covers(d)));
    if(!v.visible)return;
    float z=d.dpi/96.f;
    if(mode==4){
        int size=min({width(d.work),height(d.work),px(float(prefs.get(L"orbSize")),z)});
        if(x==-131072 || y==-131072){
            x=prefs.get(L"orbSide")?d.work.right-px(18,z)-size:d.work.left+px(18,z);
            y=d.work.top+(height(d.work)-size)/2;
        }
        v.place(clamp_rect(box(x,y,size,size),d.work),z,prefs.get(L"floatTop")!=0);return;
    }
    if(mode==1 || mode==2) {
        auto r=centered_bar(d,mode,capsule_width(Float),
            prefs.get(mode==1?L"islandTop":L"lowerDistance"),scalar(L"island"));
        v.place(r,z,prefs.get(L"floatTop")!=0);return;
    }
    int w=min(width(d.work),px(float(capsule_width(Float)),z)),h=px(44,z);
    if(x==-131072 || y==-131072){x=d.work.left+(width(d.work)-w)/2;y=d.work.top+px(24,z);}
    v.place(clamp_rect(box(x,y,w,h),d.work),z,prefs.get(L"floatTop")!=0);
}
void App::popup_layout() {
    auto& peek=views[Peek];
    if(peek.visible && capsulePress.hint!=NoHint && capsulePress.origin>=0){
        auto const& source=views[capsulePress.origin];
        auto const& d=display(screen_at(source.previous,0));
        float z=min({d.dpi/96.f,width(d.work)/284.f,height(d.work)/96.f});
        peek.place(floating_panel(d,source.rect,px(272,z),px(76,z)),z,true);
    } else if(peek.visible) {
        const bool isNotice=peekOrigin==trackNotice;
        const bool nearCapsule=isNotice && prefs.get(L"changeNear") && (views[Bar].visible || views[Float].visible);
        const bool onFloat=peekOrigin==Float || (nearCapsule && views[Float].visible);
        RECT anchor=peekOrigin==trayHover?trayAnchor:views[onFloat?Float:Bar].rect;
        auto const& d=display(isNotice && !nearCapsule?prefs.get(L"changeScreen"):screen_at({anchor.left,anchor.top},0));
        float z=min({d.dpi/96.f,width(d.work)/342.f,height(d.work)/134.f});
        int w=px(324,z),h=px(118,z);
        RECT pos=isNotice && !nearCapsule?at_corner(d.work,prefs.get(L"changeCorner"),w,h,z):
            onFloat || (nearCapsule && !isDocked)?floating_panel(d,anchor,w,h):anchor_panel(d,anchor,w,h);
        if(isNotice && views[Card].visible) {
            RECT overlap{};
            if(IntersectRect(&overlap,&pos,&views[Card].rect))pos=at_corner(d.work,prefs.get(L"changeCorner")^1,w,h,z);
        }
        if(isNotice && (d.monitor==display(prefs.get(L"monitor")).monitor?full:!quiet && covers(d))) {
            peek.visible=false;peekOrigin=notShown;changeUntil=0;
        }
        else peek.place(pos,z,true);
    }
    auto& deck=views[Deck];
    pointer_through(deck,prefs.get(L"deckPass")!=0);
    if(deck.visible){
        int dx=prefs.get(L"deckX"),dy=prefs.get(L"deckY");
        auto const& monitor=display(screen_at({dx,dy},prefs.get(L"deckScreen")));
        float scale=min({monitor.dpi/96.f*(prefs.get(L"deckSize")/100.f),width(monitor.work)/412.f,height(monitor.work)/544.f});
        int dw=px(412,scale),dh=px(544,scale);
        RECT bounds=dx==-131072 || dy==-131072?at_corner(monitor.work,0,dw,dh,scale):
            clamp_rect(box(dx,dy,dw,dh),monitor.work);
        deck.place(bounds,scale,prefs.get(L"deckTop")!=0);
    }
    auto& card=views[Card];
    pointer_through(card,prefs.get(L"cardPass")!=0);
    if(!card.visible)return;
    int x=prefs.get(L"cardX"),y=prefs.get(L"cardY");
    int index=screen_at({x,y},prefs.get(L"monitor"));
    if(autoCard)index=1;
    auto const& d=display(index);
    const float dh=prefs.get(L"compact")?150.f:478.f;
    float z=min({d.dpi/96.f*(prefs.get(L"cardSize")/100.f),width(d.work)/380.f,height(d.work)/dh});
    int w=px(376,z),h=px(dh,z);
    RECT area=(autoCard || x==-131072 || y==-131072)?
        at_corner(d.work,prefs.get(L"cardCorner"),w,h,z):clamp_rect(box(x,y,w,h),d.work);
    card.place(area,z,autoCard || prefs.get(L"pin")!=0);
}
} // namespace mb
