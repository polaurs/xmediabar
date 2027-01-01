// Opt-in desktop tests. The menu test uses the taskbar's Toggle controls.
// Only the separate --blank-click test moves the pointer. It requires an
// idle user and a verified, unoccupied area of the primary taskbar.
#include "placement.hpp"
#include <uiautomation.h>
#include <wrl/client.h>
#include <dwmapi.h>
#include <cstdio>
using namespace mb;
using Microsoft::WRL::ComPtr;
namespace {
constexpr auto trayClass=L"Shell_TrayWnd";
struct Target {DWORD pid;HWND bar=nullptr;HWND panel=nullptr;};
BOOL CALLBACK own(HWND h,LPARAM context) {
    auto t=reinterpret_cast<Target*>(context);
    DWORD pid=0;GetWindowThreadProcessId(h,&pid);
    if(pid!=t->pid || !(GetWindowLongPtrW(h,GWL_EXSTYLE)&WS_EX_LAYERED))return TRUE;
    wchar_t name[80]{};
    if(GetWindowTextW(h,name,80)) {
        if(!wcscmp(name,L"XMediaBar") && IsWindowVisible(h))t->bar=h;
        if(!wcscmp(name,L"XMediaBar · 正在播放"))t->panel=h;
    }
    return TRUE;
}
int category(HWND h,HWND bar,HWND tray) {
    if(h==bar)return 1;
    h=GetAncestor(h,GA_ROOT);
    if(h==bar)return 1;
    if(h==tray)return 2;
    if(!h)return 0;
    wchar_t name[120]{};
    GetClassNameW(h,name,120);
    if(!wcscmp(name,L"Windows.UI.Core.CoreWindow"))return 3;
    if(!wcscmp(name,L"XamlExplorerHostIslandWindow"))return 4;
    if(!wcscmp(name,L"XFrameOverlayWindow") || !wcscmp(name,L"XFrameWindow"))return 5;
    if(!wcscmp(name,L"Windows.UI.Composition.DesktopWindowContentBridge"))return 6;
    return 9;
}
bool above(HWND first,HWND second) {
    for(int i=0;first && i<512;++i,first=GetWindow(first,GW_HWNDPREV))if(first==second)return false;
    return true;
}
struct Observation {
    RECT rect{};
    int visible=0,aboveShell=0,onTray=0,hit=0,full=0,foreground=0,cloaked=0;
    bool same(Observation const& b) const {
        return EqualRect(&rect,&b.rect) && visible==b.visible && aboveShell==b.aboveShell &&
            onTray==b.onTray && hit==b.hit && full==b.full && foreground==b.foreground && cloaked==b.cloaked;
    }
};
Observation take(HWND bar,Display const& d) {
    Observation o;
    GetWindowRect(bar,&o.rect);
    o.visible=IsWindowVisible(bar) && !IsIconic(bar);
    DwmGetWindowAttribute(bar,DWMWA_CLOAKED,&o.cloaked,sizeof(o.cloaked));
    o.aboveShell=IsChild(d.shell,bar) || above(bar,d.shell);
    auto pt=POINT{(o.rect.left+o.rect.right)/2,(o.rect.top+o.rect.bottom)/2};
    o.hit=category(WindowFromPoint(pt),bar,d.shell);
    o.onTray=inside(d.tray,pt);
    o.full=covers(d);
    o.foreground=category(GetForegroundWindow(),bar,d.shell);
    return o;
}
ComPtr<IUIAutomationTogglePattern> toggle(IUIAutomation* api,HWND taskbar,PCWSTR id) {
    ComPtr<IUIAutomationElement> root,button;
    ComPtr<IUIAutomationCondition> query;
    ComPtr<IUIAutomationTogglePattern> pattern;
    VARIANT value{};
    value.vt=VT_BSTR;value.bstrVal=SysAllocString(id);
    auto hr=api->CreatePropertyCondition(UIA_AutomationIdPropertyId,value,&query);
    VariantClear(&value);
    if(FAILED(hr) || FAILED(api->ElementFromHandle(taskbar,&root)) || !root ||
       FAILED(root->FindFirst(TreeScope_Descendants,query.Get(),&button)) || !button ||
       FAILED(button->GetCurrentPatternAs(UIA_TogglePatternId,IID_PPV_ARGS(&pattern))))return {};
    return pattern;
}
int click_empty_area(HWND bar,Display const& d,RECT const& rect) {
    TrayProbe probe;Blocked blocks;
    probe.request(d);auto until=ticks()+3000;
    while(ticks()<until && !probe.read(d,blocks))Sleep(20);
    if(!keep_probe(d,blocks) || blocks.size()<5 || d.edge!=Edge::Bottom ||
       GetSystemMetrics(SM_SWAPBUTTON) || hidden_tray(d))return 30;
    ComPtr<IUIAutomation> api;
    if(FAILED(CoCreateInstance(CLSID_CUIAutomation8,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&api))))return 31;
    for(auto id:{L"StartButton",L"SearchButton"}) {
        auto control=toggle(api.Get(),d.shell,id);
        ToggleState state=ToggleState_Indeterminate;
        if(!control || FAILED(control->get_CurrentToggleState(&state)) || state!=ToggleState_Off)return 37;
    }
    POINT pt{};HWND hit=nullptr;
    for(int x=rect.right+120;x<d.tray.right-450;x+=50) {
        pt={x,d.tray.top+height(d.tray)/2};
        if(std::any_of(blocks.begin(),blocks.end(),[&](RECT area) {InflateRect(&area,90,35);return inside(area,pt);}))continue;
        auto child=WindowFromPoint(pt);
        if(!child || GetAncestor(child,GA_ROOT)!=d.shell)continue;
        ComPtr<IUIAutomationElement> item;
        CONTROLTYPEID type=0;RECT bounds{};
        if(FAILED(api->ElementFromPoint(pt,&item)) || !item || FAILED(item->get_CurrentControlType(&type)) ||
           (type!=UIA_PaneControlTypeId && type!=UIA_GroupControlTypeId && type!=UIA_ToolBarControlTypeId &&
            type!=UIA_WindowControlTypeId && type!=UIA_CustomControlTypeId) ||
           FAILED(item->get_CurrentBoundingRectangle(&bounds)) || width(bounds)<width(d.tray)*0.7)continue;
        hit=child;break;
    }
    if(!hit)return 32;
    POINT before{};
    LASTINPUTINFO input{sizeof(input)};
    auto ready=[]{
        for(int key:{VK_LBUTTON,VK_RBUTTON,VK_MBUTTON,VK_CONTROL,VK_MENU,VK_SHIFT,VK_LWIN,VK_RWIN})
            if(GetAsyncKeyState(key)&0x8000)return false;
        return true;
    };
    if(!GetLastInputInfo(&input) || GetTickCount()-input.dwTime<1500 || !ready() || !GetCursorPos(&before))return 33;
    if(!IsChild(d.shell,bar) || !IsWindowVisible(bar) || !SetCursorPos(pt.x,pt.y))return 34;
    POINT moved{};
    auto restore=[&]{if(GetCursorPos(&moved) && moved.x==pt.x && moved.y==pt.y)SetCursorPos(before.x,before.y);};
    if(!GetCursorPos(&moved) || moved.x!=pt.x || moved.y!=pt.y || WindowFromPoint(pt)!=hit ||
       GetAncestor(hit,GA_ROOT)!=d.shell || !ready()){restore();return 35;}
    INPUT event[2]{};
    event[0].type=event[1].type=INPUT_MOUSE;
    event[0].mi.dwFlags=MOUSEEVENTF_LEFTDOWN;event[1].mi.dwFlags=MOUSEEVENTF_LEFTUP;
    auto sent=SendInput(2,event,sizeof(INPUT));
    if(sent==1)SendInput(1,event+1,sizeof(INPUT));
    Sleep(28);restore();
    std::printf("Primary button click in verified empty taskbar area (%ld,%ld), input count=%u\n",pt.x,pt.y,sent);
    return sent==2?0:36;
}
int report(HWND bar,Display const& d,bool strict,bool click) {
    ComPtr<IUIAutomation> api;
    if(FAILED(CoCreateInstance(CLSID_CUIAutomation8,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&api))))return 11;
    auto start=ticks();
    Observation previous{};
    RECT baseline{};
    int errors=0;
    TrayProbe probe;
    auto observe=[&](int ms,bool check) {
        auto end=ticks()+ms;
        int invalid=0,consecutive=0,worst=0;
        while(ticks()<end) {
            auto sample=take(bar,d);
            if(!sample.same(previous)){
                auto r=sample.rect;
                std::printf("%llu ms rect=(%ld,%ld %dx%d) visible=%d above=%d onTray=%d hit=%d full=%d foreground=%d cloaked=%d\n",
                    ticks()-start,r.left,r.top,width(r),height(r),sample.visible,sample.aboveShell,sample.onTray,sample.hit,
                    sample.full,sample.foreground,sample.cloaked);
                previous=sample;
            }
            if(check && (!sample.visible || sample.cloaked || !sample.onTray || !sample.aboveShell ||
               !EqualRect(&baseline,&sample.rect) || sample.hit!=1)) {
                ++invalid;worst=max(worst,++consecutive);
            } else consecutive=0;
            Sleep(15);
        }
        std::printf("samples outside bounds/behind shell=%d longest consecutive=%d\n",invalid,worst);
        if(strict && worst>4)++errors;
    };
    observe(500,false);baseline=previous.rect;
    if(!previous.visible || !previous.onTray || (strict && (!IsChild(d.shell,bar) || previous.hit!=1)))return 12;
    if(click) {
        auto result=click_empty_area(bar,d,baseline);
        if(result)return result;
        observe(5100,true);
        return errors?17:0;
    }
    std::printf("Hit categories: 1 own bar, 2 shell, 3 CoreWindow, 4 XAML host, 5 XFrame, 6 composition bridge, 9 other\n");
    for(auto id:{L"StartButton",L"SearchButton"}) {
        auto button=toggle(api.Get(),d.shell,id);
        ToggleState state=ToggleState_Indeterminate;
        if(!button || FAILED(button->get_CurrentToggleState(&state)) || state!=ToggleState_Off) {
            std::printf("Skipped unavailable or already open control %ls\n",id);return 13;
        }
        std::printf("Opening %ls\n",id);
        if(FAILED(button->Toggle()))return 14;
        observe(510,true);
        auto screen=displays().front();
        RECT real{};GetWindowRect(d.shell,&real);
        auto listed=screen.shell==d.shell;
        auto retained=retain_tray(screen,d);
        std::printf("While open: listed=%d retained=%d same=%d hosted=%d panel=%d geometry=(%ld,%ld %dx%d)\n",
            listed,retained,same_tray(screen,d),IsChild(d.shell,bar),shell_panel(d),real.left,real.top,width(real),height(real));
        probe.request(d);
        bool opened=SUCCEEDED(button->get_CurrentToggleState(&state)) && state==ToggleState_On;
        observe(3250,true);
        if(SUCCEEDED(button->get_CurrentToggleState(&state)) && state==ToggleState_On) {
            opened=true;
            std::printf("Closing %ls\n",id);
            if(FAILED(button->Toggle()))return 15;
        }
        Blocked blocks;
        if(probe.read(d,blocks)) {
            auto slot=capsule_slot(d,blocks,0,0,0,0);
            std::printf("While open: UIA items=%zu raw inside=%d\n",blocks.size(),slot.inside);
        }
        observe(680,true);
        if(!opened){std::printf("Control did not enter on state\n");return 16;}
    }
    return errors?17:0;
}
}
int wmain(int argc,wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Apartment apartment;
    auto screens=displays();
    auto d=screens.front();
    if(!d.shell || d.shell!=FindWindowW(trayClass,nullptr) || hidden_tray(d) || covers(d))return 3;
    PROCESS_INFORMATION child{};
    Target target{};
    bool click=argc==2 && !wcscmp(argv[1],L"--blank-click");
    bool strict=click || (argc==2 && !wcscmp(argv[1],L"--preview"));
    if(strict){
        auto exe=fs::absolute(L"build/XMediaBar.exe");
        auto command=L"\""+exe.wstring()+(click?L"\" --preview":L"\" --shell-test");
        STARTUPINFOW startup{sizeof(startup)};
        if(!CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&startup,&child))return 4;
        target.pid=child.dwProcessId;
    } else if(argc==3 && !wcscmp(argv[1],L"--observe"))target.pid=wcstoul(argv[2],nullptr,10);
    if(!target.pid)return 5;
    auto end=ticks()+3000;
    while(ticks()<end) {
        EnumWindows(own,LPARAM(&target));
        EnumChildWindows(d.shell,own,LPARAM(&target));
        if(target.bar && IsWindowVisible(target.bar))break;
        Sleep(20);
    }
    if(!target.bar)return 6;
    if(strict && target.panel)PostMessageW(target.panel,WM_CLOSE,0,0);
    int status=report(target.bar,d,strict,click);
    if(strict){
        if(WaitForSingleObject(child.hProcess,23000)!=WAIT_OBJECT_0 || IsWindow(target.bar))status=18;
        CloseHandle(child.hProcess);CloseHandle(child.hThread);
    }
    std::printf("Shell transitions: %d\n",status);
    return status;
}
