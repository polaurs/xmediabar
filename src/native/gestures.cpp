#include "app.hpp"

namespace mb {
App::DropHint App::drop_at(POINT p) const {
    auto const& press=capsulePress;
    if(press.origin<0)return NoHint;
    auto const& v=views[press.origin];
    if(!v.dragging)return press.held?HoldHint:NoHint;
    auto target=screen_at(p,0);
    auto const& d=display(target);
    if(!inside(d.area,p))return NoHint;
    if(prefs.get(L"dragBack") && (exercise || (d.shell && IsWindow(d.shell) && !hidden_tray(d))) &&
       inside(d.tray,p))return DockHint;
    if(press.held && prefs.get(L"dragFocus") && inside(d.work,p) && p.y<d.work.top+px(50,d.dpi/96.f) &&
       (v.down.y-p.y>px(18,v.scale) || target!=screen_at(v.down,0)))return FocusHint;
    return target==screen_at(v.down,0)?MoveHint:ScreenHint;
}
bool App::capsule_tick() {
    auto& press=capsulePress;
    if(press.origin<0)return false;
    auto& v=views[press.origin];
    if(!v.visible || !v.holding || sleeping || menuOpen || prefs.get(press.origin==Bar?L"barLock":L"floatLock") ||
       (!quiet && (GetCapture()!=v.receiver() || (GetAsyncKeyState(VK_ESCAPE)&0x8000)))){
        end_capsule({},true);return false;
    }
    if(!v.dragging && now>=press.started+480 && (prefs.get(L"holdDrag") || prefs.get(L"dragFocus")))press.held=true;
    auto hint=drop_at(v.previous);
    if(!press.held || !prefs.get(L"holdDrag"))hint=NoHint;
    // Keep the cursor-transparent preview exclusive while a capsule is grabbed.
    if(hint!=press.hint || views[Peek].visible!=(hint!=NoHint)){
        press.hint=hint;
        activate(Peek,hint!=NoHint);
    }
    if(hint!=NoHint && v.dragging)needLayout=true;
    return true;
}
bool App::end_capsule(POINT p,bool cancel) {
    if(capsulePress.origin<0)return false;
    int index=capsulePress.origin;
    auto& v=views[index];
    auto hint=cancel?NoHint:drop_at(p);
    bool consumed=cancel || v.dragging || (capsulePress.held && prefs.get(L"holdDrag"));
    bool moved=v.dragging;
    capsulePress={};
    if(views[Peek].visible)activate(Peek,false);
    peekOrigin=hoverOrigin=-1;peekUntil=changeUntil=0;
    if(!consumed)return false;
    auto captured=v.receiver();
    v.holding=v.dragging=false;v.pressed={};v.dirty=true;
    v.over=v.tracking=false;v.mx=v.my=-1000;
    if(captured && GetCapture()==captured)ReleaseCapture();
    if(moved && v.dock){
        // A drag temporarily used the independent window. Never leave two
        // copies visible if the pointer is released over Explorer or cancelled.
        ShowWindow(v.window,SW_HIDE);v.shown=false;
    }
    needLayout=true;
    if(!moved || hint==NoHint)return true;
    int monitor=screen_at(p,0);
    auto const& d=display(monitor);
    if(hint==FocusHint){
        set(L"focusMonitor",monitor);post(L"openFocus",0,index);
        return true;
    }
    if(hint==DockHint){
        if(index==Bar && prefs.get(L"position")!=3 && prefs.get(L"monitor")==monitor)return true;
        set(L"monitor",monitor);set(L"position",0);
        if(index==Float)choose_mode(0);
        nextCheck=0;
        return true;
    }
    // Preserve the grab point across mixed-DPI monitors. Keep the saved top
    // left corner on the target display, even at a negative screen origin.
    const float ratio=d.dpi/(96.f*v.scale);
    int x=p.x-int(std::round((v.down.x-v.initial.left)*ratio));
    int y=p.y-int(std::round((v.down.y-v.initial.top)*ratio));
    if(index==Bar){
        set(L"monitor",monitor);set(L"position",3);
        prefs.set(L"freeX",x);prefs.set(L"freeY",y);nextCheck=0;
    } else {
        prefs.set(L"floatScreen",monitor);
        bool orb=get(L"mode")==4;
        if(!orb){
            prefs.set(L"floatMode",3);prefs.set(L"floatWidth",int(width(v.rect)/v.scale+0.5f));
        }
        prefs.set(orb?L"orbX":L"floatX",max<int>(x,d.work.left));
        prefs.set(orb?L"orbY":L"floatY",max<int>(y,d.work.top));
    }
    return true;
}
} // namespace mb
