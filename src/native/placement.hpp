#pragma once
#include "common.hpp"

namespace mb {
enum class Edge { Bottom, Top, Left, Right };
struct Display {
    HMONITOR monitor=nullptr;
    RECT area{},work{},tray{};
    HWND shell=nullptr;
    Edge edge=Edge::Bottom;
    unsigned dpi=96;
    wstring name;
    bool primary=false;
};
struct Slot {
    RECT rect{};
    bool vertical=false, inside=false;
};
using Blocked=vector<RECT>;

vector<Display> displays();
bool covers(Display const& d);
bool shell_panel(Display const& d);
bool same_tray(Display const& a,Display const& b);
bool retain_tray(Display& current,Display const& previous);
bool keep_probe(Display const& d,Blocked const& areas);
bool hidden_tray(Display const& d);
RECT clamp_rect(RECT rect,RECT bounds);
Slot capsule_slot(Display const& display,Blocked const& occupied,int logicalWidth,int position,int freeX,int freeY,int laneWidth=0);
RECT anchor_panel(Display const& display,RECT bar,int w,int h);
void fit_edges(Slot& slot,Display const& display,Blocked const& occupied,bool corner,bool fill);
RECT centered_bar(Display const& display,int mode,int logicalWidth,int distance,float open);
RECT floating_panel(Display const& display,RECT origin,int w,int h);
inline int width(RECT r){return int(r.right-r.left);}
inline int height(RECT r){return int(r.bottom-r.top);}
inline bool inside(RECT r,POINT p){return PtInRect(&r,p)!=0;}
inline RECT box(int x,int y,int w,int h){return {x,y,x+w,y+h};}
inline bool vertical(Edge edge){return edge==Edge::Left || edge==Edge::Right;}
inline int px(float value,float dpi){return int(std::round(value*dpi));}

// A new cue may interrupt the previous transition. Resume from the last
// drawn width even if the pointer held it in place through several cues.
struct WidthMotion {
    int mode=-1, span=0, goal=0, from=0;
    Tick began=0;
    int row=INT_MIN;
    uint64_t serial=0;
    bool spectrum=false,selected=false;
    bool pending() const {return mode>=0 && goal!=span;}
    void aim(int kind,int current,int wanted);
    bool advance(Tick now,bool hold,bool smooth);
};

class TrayProbe {
    struct Worker;
    shared_ptr<Worker> worker;
    std::thread thread;
public:
    TrayProbe();
    ~TrayProbe();
    void request(Display const& d);
    bool read(Display const& display,Blocked& occupied);
    void close();
};
} // namespace mb
