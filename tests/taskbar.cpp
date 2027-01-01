// Read only monitor, taskbar and accessibility geometry. No window names,
// UI text, controls or screen content leave the desktop.
#include "placement.hpp"
#include <cstdio>

using namespace mb;
int main(){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Apartment thread;
    auto list=displays();
    size_t checked=0,docked=0;
    for(auto const& d:list) {
        if(!d.shell)continue;
        TrayProbe tray;Blocked occupied;
        tray.request(d);
        auto deadline=ticks()+4000;bool ready=false;
        while(ticks()<deadline){
            if(tray.read(d,occupied)){ready=true;break;}
            Sleep(15);
        }
        tray.close();if(!ready){std::fprintf(stderr,"Timed out waiting for shell bounds\n");return 2;}
        auto slot=capsule_slot(d,occupied,0,0,0,0);
        int hits=0;
        for(auto const& other:occupied){RECT overlap{};if(IntersectRect(&overlap,&slot.rect,&other))++hits;}
        const char* edge=d.edge==Edge::Left?"left":d.edge==Edge::Right?"right":d.edge==Edge::Top?"top":"bottom";
        std::printf("Desktop %zu: edge=%s dpi=%u tray=%dx%d occupied=%zu autoHidden=%d slot=%dx%d docked=%d overlaps=%d\n",
            checked+1,edge,d.dpi,width(d.tray),height(d.tray),occupied.size(),hidden_tray(d),
            width(slot.rect),height(slot.rect),slot.inside,hits);
        auto panel=anchor_panel(d,slot.rect,px(420,d.dpi/96.f),px(554,d.dpi/96.f));
        auto fits=[](RECT r,RECT bounds){return r.top>=bounds.top && r.bottom<=bounds.bottom &&
            r.left>=bounds.left && r.right<=bounds.right && width(r)>0 && height(r)>0;};
        if(!fits(panel,d.work) || !fits(slot.rect,slot.inside?d.tray:d.work) || (slot.inside && hits))return 3;
        ++checked;if(slot.inside)++docked;
    }
    std::printf("Shell placement: %zu actual taskbars, %zu docked, %zu work-area fallbacks\n",checked,docked,checked-docked);
    return checked?0:4;
}
