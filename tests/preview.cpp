// Optional desktop smoke test. Match only our demo's own HWNDs (including
// its dock). No screenshots, foreground changes or simulated hardware input.
#include <windows.h>
#include <psapi.h>
#include <filesystem>
#include <cstdio>
#include <string>
#include <array>
#include "placement.hpp"
namespace {
bool occupied(){
    auto monitors=mb::displays();
    return !monitors.empty() && mb::covers(monitors.front());
}
struct DemoWindows {
    DWORD pid=0;
    HWND bar=nullptr,panel=nullptr,dock=nullptr,independent=nullptr,floating=nullptr,peek=nullptr;
    int count=0;
};
BOOL CALLBACK own(HWND h,LPARAM state) {
    auto& s=*reinterpret_cast<DemoWindows*>(state);
    DWORD pid=0;GetWindowThreadProcessId(h,&pid);
    if(pid!=s.pid || !(GetWindowLongPtrW(h,GWL_EXSTYLE)&WS_EX_LAYERED))return TRUE;
    wchar_t title[80]{};
    if(!GetWindowTextW(h,title,80))return TRUE;
    const std::wstring_view name(title);
    if(!name.starts_with(L"XMediaBar"))return TRUE;
    if(GetWindowLongPtrW(h,GWL_STYLE)&WS_CHILD) {
        if(name==L"XMediaBar" && IsWindowVisible(h))s.dock=h;
        return TRUE;
    }
    ++s.count;
    if(name==L"XMediaBar")s.bar=s.independent=h;
    if(name==L"XMediaBar · 正在播放")s.panel=h;
    if(name==L"XMediaBar · 悬浮胶囊")s.floating=h;
    if(name==L"XMediaBar · 播放预览")s.peek=h;
    return TRUE;
}
bool styled(HWND h) {
    RECT r{};
    auto flags=GetWindowLongPtrW(h,GWL_EXSTYLE);
    auto wanted=WS_EX_NOACTIVATE|WS_EX_LAYERED;
    if(!(GetWindowLongPtrW(h,GWL_STYLE)&WS_CHILD))wanted|=WS_EX_TOOLWINDOW|WS_EX_TOPMOST;
    return h && IsWindowVisible(h) && !IsIconic(h) && (flags&wanted)==wanted &&
        GetWindowRect(h,&r) && r.right>r.left && r.bottom>r.top && MonitorFromRect(&r,MONITOR_DEFAULTTONULL);
}
bool message(HWND h,DWORD mine,UINT msg,WPARAM wp=0,LPARAM lp=0) {
    DWORD pid=0;
    if(!h || !GetWindowThreadProcessId(h,&pid) || mine!=pid)return false;
    DWORD_PTR result=0;
    return !!SendMessageTimeoutW(h,msg,wp,lp,SMTO_ABORTIFHUNG|SMTO_ERRORONEXIT,1000,&result);
}
uint64_t cpu(HANDLE process) {
    FILETIME created{},finished{},system{},user{};
    if(!GetProcessTimes(process,&created,&finished,&system,&user))return 0;
    auto time=[](FILETIME t){return (uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;};
    return time(system)+time(user);
}
bool until(auto test,ULONGLONG ms=1300) {
    auto end=GetTickCount64()+ms;
    do { if(test())return true;Sleep(20); } while(GetTickCount64()<end);
    return false;
}
}
int check_position(DemoWindows& s,bool island) {
    RECT r{};
    MONITORINFO info{sizeof(info)};
    if(!GetWindowRect(s.floating,&r) || !GetMonitorInfoW(MonitorFromRect(&r,MONITOR_DEFAULTTONULL),&info))return 20;
    const auto& area=info.rcMonitor;
    const auto& work=info.rcWork;
    int dpi=GetDpiForWindow(s.floating);
    auto px=[&](int value){return MulDiv(value,dpi,96);};
    auto measured=[&](int w,int h) {
        if(!styled(s.floating) || !GetWindowRect(s.floating,&r) || IsWindowVisible(s.independent) || s.dock)return false;
        if(r.top<work.top || r.bottom>work.bottom || r.left<work.left || r.right>work.right)return false;
        const int across=r.right-r.left;
        const bool open=island && h==134;
        if(std::abs(r.left+r.right-area.left-area.right)>1 || r.bottom-r.top!=px(h))return false;
        if(across<px(w) || across>px(open?548:500))return false;
        if(island)return r.top==work.top+px(12);
        return std::abs((r.top+r.bottom)/2-area.bottom+MulDiv(area.bottom-area.top,16,100))<=1;
    };
    if(!until([&]{return island?measured(354,134):measured(276,66);},1900))return 21;
    std::printf("%s display=%ldx%ld DPI=%d rect=(%ld,%ld %ldx%ld) center=(%ld,%ld) taskbar duplicate=0\n",
        island?"Island":"Lower",area.right-area.left,area.bottom-area.top,dpi,r.left,r.top,r.right-r.left,r.bottom-r.top,
        (r.left+r.right)/2,(r.top+r.bottom)/2);
    if(island){
        if(!until([&]{return measured(164,48);},4750))return 22;
        std::printf("Collapsed at %ld,%ld %ldx%ld\n",r.left,r.top,r.right-r.left,r.bottom-r.top);
        // Dispatch an ordinary hover to the test HWND only. Do not move the desktop pointer.
        if(!message(s.floating,s.pid,WM_MOUSEMOVE,0,MAKELPARAM(px(52),px(21))) ||
           !until([&]{return measured(354,134);},1200))return 23;
    }
    auto point=MAKELPARAM(px(island?35:24),px(26));
    RECT panel{};
    if(!message(s.floating,s.pid,WM_LBUTTONDOWN,MK_LBUTTON,point) ||
       !message(s.floating,s.pid,WM_LBUTTONUP,0,point) ||
       !until([&]{return styled(s.panel) && GetWindowRect(s.panel,&panel);}))return 24;
    std::printf("Panel %s at %ld,%ld %ldx%ld\n",island?"below":"above",panel.left,panel.top,panel.right-panel.left,panel.bottom-panel.top);
    if(panel.top<work.top || panel.bottom>work.bottom || (island?panel.top<=r.bottom:panel.bottom>=r.top))return 25;
    if(!message(s.panel,s.pid,WM_CLOSE) || !until([&]{return !IsWindowVisible(s.panel);}) ||
       !message(s.floating,s.pid,WM_MOUSELEAVE))return 26;
    if(island){
        const auto start=GetTickCount64();
        bool collapsed=until([&]{return measured(164,48);},1500);
        std::printf("After closing flyout: %llu ms, visible=%d width=%ld height=%ld top=%ld\n",
            GetTickCount64()-start,int(IsWindowVisible(s.floating)),r.right-r.left,r.bottom-r.top,r.top);
        if(!collapsed)return 27;
    }
    const auto end=GetTickCount64()+(island?850:5100);
    int smallest=INT_MAX,largest=0;
    int samples=0;
    while(GetTickCount64()<end) {
        if(island?!measured(164,48):!measured(276,66))return 28;
        smallest=std::min(smallest,int(r.right-r.left));
        largest=std::max(largest,int(r.right-r.left));
        ++samples;Sleep(23);
    }
    std::printf("%d centered samples, width %d..%d, non-activating and visible\n",samples,smallest,largest);
    if(!island && largest-smallest<px(5))return 29;
    return 0;
}
int preview(int mode) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(occupied()){
        std::puts("Preview deferred. Fullscreen suppression active before launch.");
        return 77;
    }
    auto file=std::filesystem::absolute(L"build/XMediaBar.exe");
    auto cmd=L"\""+file.wstring()+L"\" --preview";
    if(mode)cmd+=mode==1?L" --island":L" --lower";
    STARTUPINFOW start{sizeof(start)};
    PROCESS_INFORMATION child{};
    if(!CreateProcessW(file.c_str(),cmd.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&start,&child))return 10;
    DemoWindows s{child.dwProcessId};
    auto boot=GetTickCount64();
    int flags=-1;
    bool ready=until([&] {
        s={child.dwProcessId};EnumThreadWindows(child.dwThreadId,own,LPARAM(&s));
        if(auto parent=FindWindowW(L"Shell_TrayWnd",nullptr))EnumChildWindows(parent,own,LPARAM(&s));
        if(s.dock)s.bar=s.dock;
        int changes=styled(s.bar)+2*styled(s.panel)+4*int(IsWindowVisible(s.panel))+8*int(s.dock!=nullptr)+16*styled(s.floating);
        if(changes!=flags){
            flags=changes;
            std::printf("demo +%llu ms: own=%d bar=%d dock=%d flyout=%d extended=%lx floating=%d\n",
                GetTickCount64()-boot,s.count,int(styled(s.bar)),int(s.dock!=nullptr),int(IsWindowVisible(s.panel)),
                DWORD(GetWindowLongPtrW(s.panel,GWL_EXSTYLE)),int(styled(s.floating)));
        }
        return s.count==10 && (mode?styled(s.floating) && !IsWindowVisible(s.panel):styled(s.panel) && styled(s.bar));
    },3000);
    std::printf("Preview: own windows=%d bar=%d panel=%d\n",s.count,int(styled(s.bar)),int(styled(s.panel)));
    int result=0;
    if(!ready)result=occupied()?77:11;
    else if(mode)result=check_position(s,mode==1);
    else {
        RECT r{};GetWindowRect(s.bar,&r);
        std::printf("Capsule shown: %ldx%ld at %u DPI, %s without activation\n",r.right-r.left,r.bottom-r.top,GetDpiForWindow(s.bar),s.dock?"docked":"overlay");
        // --preview is always a self-contained time-limited demo. Pause it
        // and exercise the UI via its own controls, never via hardware keys.
        if(!message(s.bar,s.pid,WM_MBUTTONUP) || !message(s.panel,s.pid,WM_CLOSE) ||
           !until([&]{return !IsWindowVisible(s.panel);}))result=12;
        if(!result) {
            auto left=MAKELPARAM(7,(r.bottom-r.top)/2);
            if(!message(s.bar,s.pid,WM_LBUTTONDOWN,MK_LBUTTON,left) ||
               !message(s.bar,s.pid,WM_LBUTTONUP,0,left) ||
               !until([&]{return styled(s.panel);}) || !message(s.panel,s.pid,WM_CLOSE) ||
               !until([&]{return !IsWindowVisible(s.panel);}))result=13;
        }
        if(!result) {
            if(!message(s.bar,s.pid,WM_MOUSELEAVE))result=13;
            Sleep(2250);
            auto before=GetTickCount64(),first=cpu(child.hProcess);
            if(WaitForSingleObject(child.hProcess,4000)!=WAIT_TIMEOUT || !styled(s.bar))result=14;
            auto span=GetTickCount64()-before;
            double run=(cpu(child.hProcess)-first)/10000.;
            double privateSet=-1;
#if defined(NTDDI_WIN10_CU) && NTDDI_VERSION >= NTDDI_WIN10_CU
            PROCESS_MEMORY_COUNTERS_EX2 counters{};
            if(K32GetProcessMemoryInfo(child.hProcess,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),sizeof(counters))
                && counters.cb>=sizeof(counters) && counters.PrivateWorkingSetSize)
                privateSet=counters.PrivateWorkingSetSize/1048576.;
#endif
            std::printf("Paused on desktop after flyout closed: %llu ms cpu=%.3f ms (%.3f%% one core) private-WS=%.2f MiB\n",
                span,run,run*100/span,privateSet);
            if(s.dock && s.independent) {
                // Use the settled paused width for the round trip. The
                // original playing window contains the live meter too.
                if(!GetWindowRect(s.dock,&r))result=16;
                auto startPoint=MAKELPARAM(8,20);
                auto moved=MAKELPARAM(8,-100);
                if(!message(s.dock,s.pid,WM_LBUTTONDOWN,MK_LBUTTON,startPoint) ||
                   !message(s.dock,s.pid,WM_MOUSEMOVE,MK_LBUTTON,moved) ||
                   !message(s.independent,s.pid,WM_LBUTTONUP,0,startPoint) ||
                   !until([&]{return !IsWindow(s.dock) && styled(s.independent);}))result=16;
                RECT dest{};
                if(!GetWindowRect(s.independent,&dest) || dest.top!=r.top-120)result=17;
                std::printf("Drag to floating bar: %ld -> %ld, dock disposed=%d\n",r.top,dest.top,!IsWindow(s.dock));
                if(!result){
                    auto back=MAKELPARAM(8,20+r.top-dest.top);
                    auto ownBar=FindWindowW(L"Shell_TrayWnd",nullptr);
                    s.dock=nullptr;
                    if(!message(s.independent,s.pid,WM_LBUTTONDOWN,MK_LBUTTON,startPoint) ||
                       !until([&]{return styled(s.peek) && (GetWindowLongPtrW(s.peek,GWL_EXSTYLE)&WS_EX_TRANSPARENT);}) ||
                       !message(s.independent,s.pid,WM_MOUSEMOVE,MK_LBUTTON,back) ||
                       !message(s.independent,s.pid,WM_LBUTTONUP,0,startPoint) ||
                       !until([&]{
                            if(ownBar)EnumChildWindows(ownBar,own,LPARAM(&s));
                            return styled(s.dock) && !IsWindowVisible(s.independent) && !IsWindowVisible(s.peek);
                       }))result=18;
                    RECT restored{};
                    if(!result && (!GetWindowRect(s.dock,&restored) || !EqualRect(&r,&restored)))result=19;
                    std::printf("Hold and return: taskbar=%d overlay=%d hint=%d restored=%d\n",int(styled(s.dock)),
                        int(IsWindowVisible(s.independent)),int(IsWindowVisible(s.peek)),int(EqualRect(&r,&restored)));
                }
            }
        }
    }
    if(result && occupied())std::puts("Fullscreen suppression active after failed check.");
    DWORD status=STILL_ACTIVE;
    if(WaitForSingleObject(child.hProcess,14000)!=WAIT_OBJECT_0 ||
        !GetExitCodeProcess(child.hProcess,&status) || status!=0)result=15;
    CloseHandle(child.hProcess);CloseHandle(child.hThread);
    std::printf("Preview: lifecycle=%d automatic exit=%lu\n",result,status);
    return result;
}
int wmain(int argc,wchar_t** argv) {
    if(argc==1)return preview(0);
    if(argc==2 && std::wstring_view(argv[1])==L"--island")return preview(1);
    if(argc==2 && std::wstring_view(argv[1])==L"--positions") {
        int lower=preview(2);
        int island=preview(1);
        return lower?lower:island;
    }
    return 64;
}
