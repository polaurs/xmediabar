#include "app.hpp"
#include <imm.h>
#include <windowsx.h>

namespace mb {
void App::stop_recording() {
    if(shortcutIndex<0)return;
    shortcutIndex=-1;register_keys();views[Settings].dirty=true;
}
void App::change_shortcuts(Chords const& proposed) {
    std::set<unsigned> unique;
    for(auto code:proposed) {
        if(!valid_chord(code)){toast(L"使用 Ctrl 或 Alt 加字母、数字、方向键、空格或 F1–F11");return;}
        if(!unique.insert(code).second){toast(L"与另一个操作重复，请换一个组合键");return;}
    }
    auto previous=prefs.shortcuts;
    bool enabled=prefs.get(L"hotkeys") && !quiet && !demo;
    shortcutIndex=-1;prefs.shortcuts=proposed;
    register_keys();
    if(enabled && !hotkeys){
        prefs.shortcuts=previous;prefs.set(L"hotkeys",1);register_keys();
        toast(hotkeys?L"该快捷键被占用，已恢复原来的组合":L"快捷键被占用，请重新设置");
    } else {
        prefs.changed();toast(L"快捷键已更新");
    }
    invalidate();
}
void App::cancel_tag_drag() {
    auto& v=views[Settings];
    if(!tagDrag.active() && !(v.holding && v.pressed.action==L"sourceTag"))return;
    tagDrag={};v.holding=false;v.pressed={};v.dirty=true;
    if(v.window && GetCapture()==v.window)ReleaseCapture();
}
bool App::settings_input(UINT msg,WPARAM wp,LPARAM lp) {
    auto& tags=views[Settings];
    if(tags.holding && tags.pressed.action==L"sourceTag"){
        if(msg==WM_CANCELMODE || msg==WM_CAPTURECHANGED || msg==WM_KILLFOCUS || msg==WM_DISPLAYCHANGE ||
           msg==WM_DPICHANGED || msg==WM_RBUTTONDOWN || (msg==WM_KEYDOWN && wp==VK_ESCAPE)){
            cancel_tag_drag();
            return msg==WM_KEYDOWN || msg==WM_RBUTTONDOWN;
        }
        if(msg==WM_MOUSEWHEEL)return true;
        if(msg==WM_MOUSEMOVE || msg==WM_LBUTTONUP){
            auto const& hit=tags.pressed;
            if(hit.binding!=target(hit.action,hit.value) || (msg==WM_MOUSEMOVE && !(wp&MK_LBUTTON))){
                cancel_tag_drag();return true;
            }
            POINT pos{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            POINT start=tags.down;ScreenToClient(tags.window,&start);
            auto dx=pos.x-start.x,dy=pos.y-start.y;
            if(tagDrag.active() || max(std::abs(dx),std::abs(dy))>=px(5,tags.scale)){
                tagDrag.from=hit.value;tagDrag.to=-1;tagDrag.offset=dx/tags.scale;
                tags.mx=pos.x;tags.my=pos.y;tags.dirty=true;
                // Keep the original hit rectangles stable as the labels shift.
                RECT tagBounds=hit.rect;
                for(auto const& slot:tags.hits)if(slot.action==L"sourceTag")UnionRect(&tagBounds,&tagBounds,&slot.rect);
                InflateRect(&tagBounds,px(10,tags.scale),px(12,tags.scale));
                if(inside(tagBounds,pos)) {
                    auto best=LONG_MAX;
                    for(auto const& slot:tags.hits)if(slot.action==L"sourceTag"){
                        auto distance=std::abs(pos.x-(slot.rect.left+slot.rect.right)/2);
                        if(distance<best){best=distance;tagDrag.to=slot.value;}
                    }
                }
                if(msg==WM_LBUTTONUP){
                    if(tagDrag.to>=0 && tagDrag.from!=tagDrag.to)post(L"sourceMove",3*tagDrag.from+tagDrag.to,Settings);
                    cancel_tag_drag();
                } else if(!quiet)SetCursor(LoadCursorW(nullptr,tagDrag.to>=0?IDC_SIZEWE:IDC_NO));
                return true;
            }
        }
    }
    if(msg==WM_KILLFOCUS && shortcutIndex>=0){stop_recording();return false;}
    if(msg==WM_IME_STARTCOMPOSITION && searchOpen) {
        auto& v=views[Settings];
        if(auto ime=ImmGetContext(v.window)){
            COMPOSITIONFORM form{};form.dwStyle=CFS_POINT;
            form.ptCurrentPos={px(505,v.scale),px(53,v.scale)};
            ImmSetCompositionWindow(ime,&form);ImmReleaseContext(v.window,ime);
        }
        return false;
    }
    if((msg==WM_CHAR || msg==WM_IME_CHAR) && searchOpen) {
        if(wp==VK_BACK) {
            if(!searchText.empty()){
                auto c=searchText.back();searchText.pop_back();
                if(IS_LOW_SURROGATE(c) && !searchText.empty() && IS_HIGH_SURROGATE(searchText.back()))searchText.pop_back();
            }
        } else if(wp>=32 && wp!=127 && wp<=65535 && searchText.size()<64) {
            searchText+=wchar_t(wp);
        } else return true;
        searchIndex=0;views[Settings].dirty=true;lastInput=ticks();return true;
    }
    if(msg!=WM_KEYDOWN && msg!=WM_SYSKEYDOWN)return false;
    auto pressed=[](int key){return (GetKeyState(key)&0x8000)!=0;};
    bool ctrl=pressed(VK_CONTROL),alt=pressed(VK_MENU);
    if(alt && wp==VK_F4)return false;
    if(shortcutIndex>=0){
        if(wp==VK_ESCAPE){stop_recording();return true;}
        if(wp==VK_SHIFT || wp==VK_CONTROL || wp==VK_MENU || wp==VK_LWIN || wp==VK_RWIN || (lp&(1LL<<30)))return true;
        unsigned mask=(ctrl?MOD_CONTROL:0)|(alt?MOD_ALT:0)|(pressed(VK_SHIFT)?MOD_SHIFT:0);
        if(wp>255 || pressed(VK_LWIN) || pressed(VK_RWIN)){toast(L"请换其他组合键");return true;}
        auto proposed=prefs.shortcuts;proposed[shortcutIndex]=chord(unsigned(wp),mask);
        change_shortcuts(proposed);return true;
    }
    if(wp=='F' && ctrl && !alt){set(L"searchOpen",1);return true;}
    if(!searchOpen)return false;
    if(wp==VK_ESCAPE)set(L"searchOpen",0);
    else if(wp==VK_UP || wp==VK_DOWN)post(L"searchMove",wp==VK_UP?-1:1,Settings);
    else if(wp==VK_PRIOR || wp==VK_NEXT)post(L"searchMove",wp==VK_PRIOR?-7:7,Settings);
    else if(wp==VK_RETURN && !(lp&(1LL<<30)))post(L"searchEnter",0,Settings);
    else if(wp==VK_DELETE){searchText.clear();searchIndex=0;views[Settings].dirty=true;}
    // The message loop has already called TranslateMessage. Let the standard
    // IME window handle composition and never trigger a transport shortcut.
    return wp!=VK_PROCESSKEY;
}
void App::check_cover() {
    auto const& bar=views[Bar];
    if(!prefs.get(L"bar")){toast(L"任务栏胶囊已关闭，请先开启显示",3800);return;}
    if(!bar.visible || (!quiet && !bar.shown)){
        toast(full?L"全屏应用正在隐藏普通胶囊":L"胶囊已自动隐藏，请检查任务栏和空闲设置",3800);return;
    }
    if(quiet){toast(L"隐藏测试窗口不检查其他桌面窗口");return;}
    int usable=0,sameApp=0,external=0;
    auto const& r=bar.rect;
    for(int i=1;i<=5;++i) {
        POINT p{r.left+width(r)*i/6,r.top+height(r)/2};
        auto actual=WindowFromPoint(p);
        if(bar.dock && actual==bar.dock){++usable;continue;}
        auto hit=GetAncestor(actual,GA_ROOT);
        if(!hit)continue;
        DWORD pid=0;GetWindowThreadProcessId(hit,&pid);
        if(hit==bar.window)++usable;
        else if(pid==GetCurrentProcessId())++sameApp;
        else ++external;
    }
    if(external>0)toast(usable?L"部分区域被其他窗口遮挡，可调整位置":L"胶囊被其他窗口遮挡，请收起对应浮窗",4500);
    else if(sameApp>0)toast(L"本应用的窗口挡住了胶囊，请移开后再检查",4200);
    else if(usable==5)toast(L"胶囊的五个检查点都能接收点击",3400);
    else toast(L"暂时无法确认，可尝试恢复窗口位置",3600);
}
} // namespace mb
