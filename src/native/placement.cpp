#include "placement.hpp"
#include <shellapi.h>
#include <shellscalingapi.h>
#include <dwmapi.h>
#include <wrl/client.h>
#include <uiautomation.h>

namespace mb {
using Microsoft::WRL::ComPtr;
namespace {
wstring class_name(HWND h) {
    wchar_t name[128]{};
    GetClassNameW(h,name,128);
    return name;
}
void fallback_tray(Display& d) {
    auto a=d.area, w=d.work;
    if(w.top>a.top)d.tray={a.left,a.top,a.right,w.top};
    else if(w.left>a.left)d.tray={a.left,a.top,w.left,a.bottom};
    else if(w.right<a.right)d.tray={w.right,a.top,a.right,a.bottom};
    else d.tray={a.left,max(w.bottom,a.bottom-LONG(MulDiv(48,d.dpi,96))),a.right,a.bottom};
}
Blocked probe(Display const& d) {
    Blocked ranges;
    if(!IsWindow(d.shell))return ranges;
    auto append=[&](RECT child) {
        RECT intersection;
        if (!IntersectRect(&intersection,&d.tray,&child))return;
        int span=vertical(d.edge)?height(intersection):width(intersection);
        int all=vertical(d.edge)?height(d.tray):width(d.tray);
        if(span>=6 && span<all*0.67)ranges.push_back(intersection);
    };
    if(auto tray=FindWindowExW(d.shell,nullptr,L"TrayNotifyWnd",nullptr)) {
        RECT r{};if(GetWindowRect(tray,&r))append(r);
    }
    ComPtr<IUIAutomation> uia;
    if(FAILED(CoCreateInstance(CLSID_CUIAutomation8,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&uia)))) return ranges;
    ComPtr<IUIAutomation2> fast;
    if(SUCCEEDED(uia.As(&fast))){fast->put_ConnectionTimeout(550);fast->put_TransactionTimeout(900);}
    ComPtr<IUIAutomationElement> root;
    ComPtr<IUIAutomationCacheRequest> cache;
    if(FAILED(uia->ElementFromHandle(d.shell,&root)) || !root ||
       FAILED(uia->CreateCacheRequest(&cache)))return ranges;
    cache->AddProperty(UIA_BoundingRectanglePropertyId);
    cache->AddProperty(UIA_ControlTypePropertyId);
    cache->AddProperty(UIA_ProcessIdPropertyId);
    cache->AddProperty(UIA_IsOffscreenPropertyId);
    cache->put_AutomationElementMode(AutomationElementMode_None);
    ComPtr<IUIAutomationCondition> condition;
    if(FAILED(uia->CreateTrueCondition(&condition)))return ranges;
    ComPtr<IUIAutomationElementArray> all;
    if(FAILED(root->FindAllBuildCache(TreeScope_Descendants,condition.Get(),cache.Get(),&all)) || !all)return ranges;
    int count=0;all->get_Length(&count);
    for(int i=0;i<min(count,1000);++i) {
        ComPtr<IUIAutomationElement> el;
        if(FAILED(all->GetElement(i,&el)) || !el)continue;
        int pid=0;
        if(SUCCEEDED(el->get_CachedProcessId(&pid)) && DWORD(pid)==GetCurrentProcessId())continue;
        CONTROLTYPEID type=0;BOOL offscreen=TRUE;RECT rect{};
        if(FAILED(el->get_CachedControlType(&type)) || FAILED(el->get_CachedIsOffscreen(&offscreen)) || offscreen ||
           FAILED(el->get_CachedBoundingRectangle(&rect)))continue;
        switch(type) {
            case UIA_ButtonControlTypeId:case UIA_ListItemControlTypeId:case UIA_EditControlTypeId:
            case UIA_SplitButtonControlTypeId:case UIA_MenuItemControlTypeId:case UIA_CheckBoxControlTypeId:
            case UIA_TextControlTypeId:case UIA_ImageControlTypeId:case UIA_ComboBoxControlTypeId:
                append(rect);break;
        }
    }
    return ranges;
}
} // namespace

vector<Display> displays() {
    vector<Display> screens;
    EnumDisplayMonitors(nullptr,nullptr,[](HMONITOR monitor,HDC,LPRECT,LPARAM arg)->BOOL {
        auto& out=*reinterpret_cast<vector<Display>*>(arg);
        MONITORINFOEXW info{}; info.cbSize=sizeof(info);
        if (!GetMonitorInfoW(monitor,&info))return TRUE;
        Display d;
        d.monitor=monitor;d.area=info.rcMonitor;d.work=info.rcWork;d.name=info.szDevice;
        d.primary=(info.dwFlags&MONITORINFOF_PRIMARY)!=0;
        UINT x=96,y=96;
        if(SUCCEEDED(GetDpiForMonitor(monitor,MDT_EFFECTIVE_DPI,&x,&y)))d.dpi=clamp(x,48u,768u);
        out.push_back(d);return TRUE;
    },reinterpret_cast<LPARAM>(&screens));
    if (screens.empty()) {
        Display d;d.area=box(0,0,max(640,GetSystemMetrics(SM_CXSCREEN)),max(480,GetSystemMetrics(SM_CYSCREEN)));
        d.primary=true;d.work=d.area;screens.push_back(d);
    }
    std::sort(screens.begin(),screens.end(),[](auto const& a,auto const& b){
        return a.primary!=b.primary?a.primary>b.primary:a.name<b.name;
    });
    // EnumWindows can omit an elevated shell surface during Start/Search.
    // Look up the two taskbar classes directly, without enumerating apps.
    for(auto name:{L"Shell_TrayWnd",L"Shell_SecondaryTrayWnd"}) {
        HWND h=nullptr;
        for(size_t n=0;n<64;++n) {
            h=FindWindowExW(nullptr,h,name,nullptr);
            if(!h)break;
            HMONITOR target=MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST);
            RECT r{};
            if(!GetWindowRect(h,&r) || IsRectEmpty(&r))continue;
            for(auto& d:screens)if(d.monitor==target && !d.shell) {
                d.tray=r;d.shell=h;break;
            }
        }
    }
    for(auto& d:screens) {
        if(!d.shell)fallback_tray(d);
        if(width(d.tray)<height(d.tray))d.edge=d.tray.left<=d.area.left+8?Edge::Left:Edge::Right;
        else d.edge=d.tray.top<=d.area.top+8?Edge::Top:Edge::Bottom;
    }
    return screens;
}

bool same_tray(Display const& a,Display const& b) {
    return a.shell==b.shell && a.monitor==b.monitor && a.edge==b.edge && a.dpi==b.dpi &&
        EqualRect(&a.area,&b.area) && EqualRect(&a.tray,&b.tray);
}
bool retain_tray(Display& current,Display const& previous) {
    // A missing enumeration is not a taskbar restart. Reuse only a window
    // whose class, display, dimensions, position and DPI are still valid.
    if(current.shell || !previous.shell || current.monitor!=previous.monitor ||
       current.dpi!=previous.dpi || !EqualRect(&current.area,&previous.area))return false;
    RECT actual{};
    if(!GetWindowRect(previous.shell,&actual) || !EqualRect(&actual,&previous.tray) ||
       MonitorFromWindow(previous.shell,MONITOR_DEFAULTTONULL)!=current.monitor)return false;
    auto name=class_name(previous.shell);
    if(name!=L"Shell_TrayWnd" && name!=L"Shell_SecondaryTrayWnd")return false;
    current.shell=previous.shell;current.tray=actual;current.edge=previous.edge;
    return true;
}
// A tray-only or empty accessibility tree is not evidence that the other
// buttons moved. Explorer can publish one transiently while opening flyouts.
bool keep_probe(Display const& d,Blocked const& areas) {
    const bool v=vertical(d.edge);
    const int gap=max(3,MulDiv(6,d.dpi,96));
    int start=(v?d.tray.top:d.tray.left)+gap,finish=(v?d.tray.bottom:d.tray.right)-gap;
    for(auto const& area:areas) {
        RECT clip{};
        if(IntersectRect(&clip,&area,&d.tray) &&
           (v?clip.top:clip.left)<start+int((finish-start)*0.78))return true;
    }
    return false;
}
bool shell_panel(Display const& d) {
    HWND h=GetForegroundWindow();
    if(!h || !IsWindowVisible(h) || IsIconic(h) || MonitorFromWindow(h,MONITOR_DEFAULTTONULL)!=d.monitor)return false;
    if(h==d.shell)return true;
    auto name=class_name(h);
    if(name!=L"Windows.UI.Core.CoreWindow" && name!=L"XamlExplorerHostIslandWindow" &&
       name!=L"Windows.UI.Composition.DesktopWindowContentBridge" && name!=L"DesktopWindowXamlSource")return false;
    DWORD cloaked=0;
    if(SUCCEEDED(DwmGetWindowAttribute(h,DWMWA_CLOAKED,&cloaked,sizeof(cloaked))) && cloaked)return false;
    DWORD pid=0;GetWindowThreadProcessId(h,&pid);
    HANDLE p=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!p)return false;
    wchar_t path[1024]{};DWORD length=DWORD(std::size(path));
    bool ok=QueryFullProcessImageNameW(p,0,path,&length)!=FALSE;CloseHandle(p);
    if(!ok)return false;
    auto exe=lower(fs::path(path).filename().wstring());
    return exe==L"startmenuexperiencehost.exe" || exe==L"searchhost.exe" || exe==L"searchapp.exe" ||
           exe==L"searchui.exe" || exe==L"shellexperiencehost.exe" || exe==L"shellhost.exe";
}
bool covers(Display const& d) {
    HWND h=GetForegroundWindow();
    if(!h || !IsWindowVisible(h) || IsIconic(h) || h==GetDesktopWindow() || h==GetShellWindow())return false;
    DWORD owner=0;GetWindowThreadProcessId(h,&owner);
    if(owner==GetCurrentProcessId())return false;
    auto name=class_name(h);
    if(name==L"Progman" || name==L"WorkerW" || name==L"Shell_TrayWnd" || name==L"Shell_SecondaryTrayWnd")return false;
    RECT r{};
    if(!GetClientRect(h,&r))return false;
    MapWindowPoints(h,nullptr,reinterpret_cast<POINT*>(&r),2);
    return r.left<=d.area.left+2 && r.top<=d.area.top+2 && r.right>=d.area.right-2 &&
           r.bottom>=d.area.bottom-2 && !shell_panel(d);
}
bool hidden_tray(Display const& d) {
    if (!d.shell)return false;
    RECT r{},overlap{};
    if(!IsWindowVisible(d.shell) || !GetWindowRect(d.shell,&r) || !IntersectRect(&overlap,&r,&d.area))return true;
    return (vertical(d.edge)?width(overlap):height(overlap)) < 5;
}

RECT clamp_rect(RECT r,RECT bounds) {
    int w=clamp(width(r),1,max(1,width(bounds))), h=clamp(height(r),1,max(1,height(bounds)));
    return box(clamp<int>(r.left,bounds.left,max(bounds.left,bounds.right-w)),
               clamp<int>(r.top,bounds.top,max(bounds.top,bounds.bottom-h)),w,h);
}
void WidthMotion::aim(int kind,int current,int wanted) {
    if(mode!=kind){mode=kind;span=from=goal=current;began=0;}
    if(goal!=wanted){from=span;goal=wanted;began=0;}
}
bool WidthMotion::advance(Tick now,bool hold,bool smooth) {
    if(!pending())return false;
    if(hold){began=0;from=span;return false;}
    if(!began || now<began)began=now;
    const int old=span;
    const float duration=clamp(124.f+std::abs(goal-from)*0.38f,138.f,265.f);
    const float t=smooth?min(1.f,float(now-began)/duration):1.f;
    span=from+int(std::round((goal-from)*t*t*(3-2*t)));
    if(t>=1)span=goal;
    return old!=span;
}

Slot capsule_slot(Display const& d,Blocked const& blocked,int logicalWidth,int position,int freeX,int freeY,int laneWidth) {
    bool v=vertical(d.edge);
    float dpi=d.dpi/96.f;
    int gap=max(3,px(6,dpi));
    int full=px(float(logicalWidth?logicalWidth:336),dpi);
    int h=px(40,dpi);
    if(position==3)return {clamp_rect(box(freeX,freeY,full,h),d.area),false,false};
    const auto r=d.tray;
    int start=(v?r.top:r.left)+gap, finish=(v?r.bottom:r.right)-gap;
    int thickness=v?width(r):height(r);
    h=min(h,max(0,thickness-px(6,dpi)));
    // Choose the same safe interval for every line. Shrink inside it, never
    // change sides simply because the next line fits another opening.
    int desired=v?h:laneWidth?px(float(laneWidth),dpi):full;
    vector<std::pair<int,int>> occupied;
    for(auto const& b:blocked) {
        RECT clip{};
        if(!IntersectRect(&clip,&b,&r))continue;
        int from=(v?clip.top:clip.left), to=(v?clip.bottom:clip.right);
        occupied.emplace_back(from-gap,to+gap);
    }
    // Reserve the notification area if Windows doesn't expose individual tray items.
    if (finish>start)occupied.emplace_back(finish-min(px(174,dpi),(finish-start)/4),finish);
    std::sort(occupied.begin(),occupied.end());
    int left=0,right=0,best=-1,cursor=start;
    auto consider=[&](int a,int b) {
        int room=b-a;
        if(room<min(desired,px(150,dpi)))return;
        int quality=min(room,desired)*4;
        if(position==1)quality-=a-start;
        else if(position==2)quality-=finish-b;
        else quality+=(a==start ? px(32,dpi):0);
        if(quality>best || right==left){left=a;right=b;best=quality;}
    };
    for(auto [a,b]:occupied){consider(cursor,min(a,finish));cursor=max(cursor,b);}
    consider(cursor,finish);
    if(d.shell && h>=px(25,dpi) && keep_probe(d,blocked) && right>left) {
        int span=min(v?desired:full,right-left);
        int at=(position==2 || (position==0 && left!=start))?right-span:left;
        RECT fit=v?box(r.left+(thickness-h)/2,at,h,span):box(at,r.top+(thickness-h)/2,span,h);
        return {fit,v,true};
    }
    // A stale or incomplete accessibility tree must not cover a shell button.
    int fullHeight=px(40,dpi);
    int x=position==2?d.work.right-full-gap:d.work.left+gap;
    int y=d.edge==Edge::Top?d.work.top+gap:d.work.bottom-fullHeight-gap;
    if(d.edge==Edge::Right)x=d.work.right-full-gap;
    return {clamp_rect(box(x,y,full,fullHeight),d.work),false,false};
}

void fit_edges(Slot& slot,Display const& d,Blocked const& areas,bool corner,bool fill) {
    if(!slot.inside || (!corner && !fill))return;
    auto r=slot.rect;
    int gap=max(3,MulDiv(6,d.dpi,96));
    if(fill) {
        if(slot.vertical){r.left=d.tray.left;r.right=d.tray.right;}
        else if(height(d.tray)<=MulDiv(84,d.dpi,96)){r.top=d.tray.top;r.bottom=d.tray.bottom;}
    }
    if(corner && slot.vertical) {
        if(r.top-d.tray.top<=gap)OffsetRect(&r,0,d.tray.top-r.top);
        else if(d.tray.bottom-r.bottom<=gap)OffsetRect(&r,0,d.tray.bottom-r.bottom);
    } else if(corner) {
        if(r.left-d.tray.left<=gap)OffsetRect(&r,d.tray.left-r.left,0);
        else if(d.tray.right-r.right<=gap)OffsetRect(&r,d.tray.right-r.right,0);
    }
    RECT overlap{};
    for(auto const& area:areas)if(IntersectRect(&overlap,&area,&r))return;
    slot.rect=r;
}
RECT centered_bar(Display const& d,int mode,int logicalWidth,int distance,float open) {
    const bool top=mode==1;
    float z=d.dpi/96.f;
    float w=float(logicalWidth),h=66;
    if(top) {
        // Keep the upper edge anchored throughout an expand/collapse.
        float t=clamp(open,0.f,1.f);
        w+=(max(354.f,w+48)-w)*t;h=48+86*t;
    }
    int across=px(w,z),down=px(h,z);
    int x=d.area.left+(width(d.area)-across)/2;
    int y=top?d.work.top+px(float(distance),z):d.area.bottom-MulDiv(height(d.area),distance,100)-down/2;
    return clamp_rect(box(x,y,across,down),d.work);
}
RECT floating_panel(Display const& d,RECT origin,int w,int h) {
    int gap=MulDiv(9,d.dpi,96);
    int above=origin.top-d.work.top,below=d.work.bottom-origin.bottom;
    int y=above>=below?origin.top-gap-h:origin.bottom+gap;
    return clamp_rect(box(origin.left+(width(origin)-w)/2,y,w,h),d.work);
}
RECT anchor_panel(Display const& d,RECT bar,int w,int h) {
    int gap=MulDiv(10,d.dpi,96);
    int x=bar.left+(width(bar)-w)/2, y=bar.top-gap-h;
    if(vertical(d.edge)) {
        x=d.edge==Edge::Left?bar.right+gap:bar.left-gap-w;
        y=bar.top+(height(bar)-h)/2;
    } else if(d.edge==Edge::Top || (y<d.work.top && bar.bottom+h+gap<=d.work.bottom)) y=bar.bottom+gap;
    return clamp_rect(box(x,y,w,h),d.work);
}

struct TrayProbe::Worker {
    std::mutex mutex;
    std::condition_variable cv;
    bool stop=false, pending=false,ready=false;
    Display request,result;
    Blocked occupied;
    void run() {
        Apartment apartment;
        while(true) {
            Display d;
            { std::unique_lock lock(mutex);cv.wait(lock,[&]{return stop||pending;});
              if(stop)return;pending=false;d=request; }
            Blocked areas;
            try{areas=probe(d);}catch(...){}
            std::lock_guard lock(mutex);
            result=d;occupied=std::move(areas);ready=true;
        }
    }
};
TrayProbe::TrayProbe():worker(make_shared<Worker>()){}
TrayProbe::~TrayProbe(){close();}
void TrayProbe::request(Display const& d) {
    if(!d.shell)return;
    if(!thread.joinable())thread=std::thread([p=worker]{p->run();});
    std::lock_guard lock(worker->mutex);worker->request=d;worker->pending=true;worker->cv.notify_one();
}
bool TrayProbe::read(Display const& d,Blocked& out) {
    std::lock_guard lock(worker->mutex);
    if(!worker->ready)return false;
    worker->ready=false;
    if(!same_tray(d,worker->result))return false;
    out=worker->occupied;return true;
}
void TrayProbe::close() {
    {std::lock_guard lock(worker->mutex);worker->stop=true;worker->cv.notify_one();}
    if(thread.joinable())thread.join();
}
} // namespace mb
