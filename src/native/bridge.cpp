#include "app.hpp"

// Single UI-thread boundary. Text returned to XTS is borrowed until xmb_step
// or xmb_finish. No Windows object or exception crosses the C ABI.
namespace {
using namespace mb;
struct Slice {
    wchar_t const* data;
    size_t length;
    operator wstring_view() const {return data?wstring_view(data,length):wstring_view{};}
};
std::unique_ptr<App> app;
void failed(){if(app){app->exitCode=70;app->run=false;}}
}
#define XMB extern "C" __declspec(dllexport)
XMB int xmb_boot() noexcept try {
    if(app)return 64;
    app=std::make_unique<App>();
    return app->boot();
} catch(...){failed();return 70;}
XMB bool xmb_attach(int index,uintptr_t window) noexcept try {
    return app && app->attach(index,reinterpret_cast<HWND>(window));
} catch(...){failed();return false;}
XMB bool xmb_start() noexcept try {return app && app->start();}
catch(...){failed();return false;}
XMB bool xmb_step(int delay) noexcept try {return app && app->step(clamp(delay,0,2000));}
catch(...){failed();return false;}
XMB int xmb_finish() noexcept try {
    if(!app)return 0;
    int code=app->exitCode;
    app->finish();app.reset();return code;
} catch(...){return 70;}
XMB int xmb_get(Slice key,int i) noexcept try {return app->get(key,i);}
catch(...){failed();return 0;}
XMB bool xmb_matches(Slice title,Slice detail,Slice tags) noexcept try {
    auto q=lower(trim(app->searchText));
    if(q.empty())return true;
    auto hay=lower(title)+L" "+lower(detail)+L" "+lower(tags);
    std::erase_if(q,[](auto c){return iswspace(c);});
    std::erase_if(hay,[](auto c){return iswspace(c);});
    if(hay.find(q)!=wstring::npos)return true;
    auto terms=lower(trim(app->searchText));
    for(size_t start=0;start<terms.size();) {
        auto end=terms.find_first_of(L" 　",start);
        if(hay.find(terms.substr(start,end-start))==wstring::npos)return false;
        if(end==wstring::npos)break;
        start=end+1;
    }
    return true;
} catch(...){failed();return false;}
XMB float xmb_scalar(Slice key,int i) noexcept try {return app->scalar(key,i);}
catch(...){failed();return 0;}
XMB void xmb_text(Slice key,int i,Slice* out) noexcept try {
    auto& text=app->borrowed.emplace_back(app->text(key,i));
    *out={text.data(),text.size()};
} catch(...){failed();if(out)*out={};}
XMB void xmb_set(Slice key,int value) noexcept try {app->set(key,value);}
catch(...){failed();}
XMB void xmb_command(Slice key,int value,int origin) noexcept try {
    app->command(key,value,origin);
} catch(...){failed();}
XMB bool xmb_next() noexcept try {
    while(app->run && !app->actions.empty()) {
        app->active=std::move(app->actions.front());
        app->actions.pop_front();
        auto const& a=app->active;
        if(a.binding.empty() || a.binding==app->target(a.key,a.value))return true;
        app->toast(L"操作对象已改变，请重试");
    }
    return false;
} catch(...){failed();return false;}
XMB bool xmb_begin(int i) noexcept try {
    if(!app->redraw(i))return false;
    if(app->diagnostics.enabled())app->drawStart=ticks();
    auto& v=app->views[i];
    v.hovered=v.over?v.hit(v.mx,v.my):Hit{};
    v.hits.clear();return true;
} catch(...){failed();return false;}
XMB void xmb_hit(int i,float x,float y,float w,float h,Slice key,int value) noexcept try {
    if(i<0 || i>=ViewCount || w<=0 || h<=0 || !std::isfinite(x+y+w+h))return;
    auto& v=app->views[i];auto z=v.scale;
    if(v.hits.size()<512)v.hits.push_back({{px(x,z),px(y,z),px(x+w,z),px(y+h,z)},wstring(wstring_view(key)),value,app->target(key,value)});
} catch(...){failed();}
XMB bool xmb_hover(int i,Slice key,int value) noexcept try {
    if(i<0 || i>=ViewCount)return false;
    auto& v=app->views[i];
    return v.over && v.hovered.action==wstring_view(key) && v.hovered.value==value;
} catch(...){failed();return false;}
XMB void xmb_present(int i,bool ok) noexcept try {app->present(i,ok);}
catch(...){failed();}
XMB uintptr_t xmb_dock() noexcept {
    auto const& bar=app->views[Bar];
    return bar.dragging?0:reinterpret_cast<uintptr_t>(bar.dock);
}
XMB uint8_t const* xmb_picture(uint32_t* w,uint32_t* h,size_t* serial) noexcept {
    auto const& p=app->artwork();
    if(!p || !p->width || !p->height || p->pixels.size()!=size_t(p->width)*p->height*4) {
        *w=*h=0;*serial=0;return nullptr;
    }
    *w=p->width;*h=p->height;*serial=p->serial;
    return p->pixels.data();
}
XMB uint8_t const* xmb_background(uint32_t* w,uint32_t* h,size_t* serial) noexcept {
    auto const& p=app->photo;
    if(!p || !p->width || !p->height || p->pixels.size()!=size_t(p->width)*p->height*4) {
        *w=*h=0;*serial=0;return nullptr;
    }
    *w=p->width;*h=p->height;*serial=p->serial;
    return p->pixels.data();
}
XMB bool xmb_capture(int i,void const* pixels,uint32_t width,uint32_t height) noexcept try {
    return app->capture(i,pixels,width,height);
} catch(...){failed();return false;}
