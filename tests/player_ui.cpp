// Public UI Automation patterns against this test's own fully transparent,
// non-activating controls. No desktop enumeration or third-party players.
#include "desktop.hpp"
#include <commctrl.h>
#include <cstdio>

using namespace mb;
namespace {
std::atomic<bool> done=false;
std::atomic<int> nextCount=0;
HWND heart=nullptr,extra=nullptr,timeline=nullptr;
constexpr UINT addDuplicate=WM_APP+9,changeTitle=WM_APP+10;
LRESULT CALLBACK test_proc(HWND window,UINT message,WPARAM wp,LPARAM lp) {
    if(message==WM_COMMAND && LOWORD(wp)==11 && HIWORD(wp)==BN_CLICKED){++nextCount;return 0;}
    if(message==addDuplicate){ShowWindow(extra,SW_SHOWNOACTIVATE);return 0;}
    if(message==changeTitle){SetWindowTextW(window,L"Next test - Studio");return 0;}
    return DefWindowProcW(window,message,wp,lp);
}
template<class P>bool wait_for(P predicate) {
    auto until=ticks()+1600;
    while(ticks()<until) {if(predicate())return true;Sleep(15);}
    return false;
}
#define CHECK(c) do {++n;if(!(c)){std::fprintf(stderr,"FAIL player_ui:%d %s (caps=%d time=%d/%d)\n",__LINE__,#c,track.caps,track.position,track.duration);return 1;}}while(0)
int test(HWND h) {
    Apartment thread;
    auto pid=GetCurrentProcessId();int n=0;
    PlayerWindow w{h,pid,process_name(pid),L"UI Test"};
    Track track;track.player=w.label;track.app=w.exe;track.source=L"smtc/test";
    track.title=L"UI test";track.artist=L"Studio";
    CHECK(inspect_window(w,track));
    CHECK(track.playing && (track.caps&(Toggle|Previous|Next|Favorite))==(Toggle|Previous|Next|Favorite));
    CHECK(track.position==25000 && track.duration==180000);
    CHECK(!track.favorite && (track.caps&Shuffle) && !track.shuffle);
    auto change=[&](Control op,int value){return control_window(w,track,{op,value,track.source,track.identity()});};
    CHECK(!control_window(w,track,{Control::Next,0,L"other",track.identity()}));
    CHECK(!control_window(w,track,{Control::Next,0,track.source,L"obsolete"}));
    CHECK(!nextCount);
    CHECK(change(Control::Next,0) && wait_for([]{return nextCount==1;}));
    CHECK(change(Control::Favorite,1) && wait_for([]{return SendMessageW(heart,BM_GETCHECK,0,0)==BST_CHECKED;}));
    CHECK(inspect_window(w,track) && track.favorite);
    CHECK(change(Control::Favorite,1) && SendMessageW(heart,BM_GETCHECK,0,0)==BST_CHECKED);
    CHECK(change(Control::Favorite,0) && wait_for([]{return SendMessageW(heart,BM_GETCHECK,0,0)==BST_UNCHECKED;}));
    CHECK(change(Control::Shuffle,1) && wait_for([&]{return inspect_window(w,track) && track.shuffle;}));
    CHECK((track.caps&Seek)!=0 && change(Control::Seek,90000));
    CHECK(wait_for([]{return SendMessageW(timeline,TBM_GETPOS,0,0)==50;}));
    SendMessageW(h,addDuplicate,0,0);
    CHECK(inspect_window(w,track) && !(track.caps&Next) && !change(Control::Next,0));
    SendMessageW(h,changeTitle,0,0);
    CHECK(!inspect_window(w,track) && !change(Control::Favorite,1) && nextCount==1);
    std::printf("UI Automation on own window: %d checks, clock, play state, slider, heart, shuffle, stale and ambiguity guards\n",n);
    return 0;
}
}
int wmain(int argc,wchar_t** argv) {
    if(argc!=2 || wstring_view(argv[1])!=L"--own-window")return 64;
    Apartment thread(true);
    auto instance=GetModuleHandleW(nullptr);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_BAR_CLASSES|ICC_STANDARD_CLASSES};InitCommonControlsEx(&init);
    WNDCLASSW wc{};wc.hInstance=instance;wc.lpfnWndProc=test_proc;wc.lpszClassName=L"XMediaBarFixtureUI";
    if(!RegisterClassW(&wc))return 2;
    auto h=CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,wc.lpszClassName,
          L"UI test - Studio",WS_POPUP,5,5,480,290,nullptr,nullptr,instance,nullptr);
    if(!h || !SetLayeredWindowAttributes(h,0,0,LWA_ALPHA))return 3;
    auto add=[&](PCWSTR type,PCWSTR label,int id,int y,DWORD style=0,bool visible=true){
        return CreateWindowExW(0,type,label,WS_CHILD|(visible?WS_VISIBLE:0)|style,4,y,220,29,h,
            reinterpret_cast<HMENU>(INT_PTR(id)),instance,nullptr);
    };
    add(L"BUTTON",L"Previous",10,1);
    add(L"BUTTON",L"Next",11,34);
    add(L"BUTTON",L"Pause",12,67);
    heart=add(L"BUTTON",L"喜欢",13,100,BS_AUTOCHECKBOX);
    add(L"BUTTON",L"Shuffle",14,133,BS_AUTOCHECKBOX);
    add(L"STATIC",L"0:25 / 3:00",15,166);
    // A native trackbar inherits its accessible name from the preceding
    // static control in the dialog's tab order, not from its window text.
    add(L"STATIC",L"Seek",18,196);
    timeline=add(TRACKBAR_CLASSW,L"",16,225,TBS_HORZ|WS_TABSTOP);
    SendMessageW(timeline,TBM_SETRANGE,FALSE,MAKELPARAM(0,100));
    SendMessageW(timeline,TBM_SETPOS,FALSE,14);
    extra=add(L"BUTTON",L"Next",17,255,0,false);
    if(!heart || !timeline || !extra)return 4;
    ShowWindow(h,SW_SHOWNOACTIVATE);UpdateWindow(h);
    int code=99;
    std::thread worker([&]{code=test(h);done=true;});
    auto deadline=ticks()+20000;
    while(!done) {
        MSG m{};
        while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}
        if(ticks()>deadline)ExitProcess(5);
        MsgWaitForMultipleObjects(0,nullptr,FALSE,10,QS_ALLINPUT);
    }
    worker.join();DestroyWindow(h);UnregisterClassW(wc.lpszClassName,instance);
    return code;
}
