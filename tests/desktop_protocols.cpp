// An in-process COM object and a message-only window. No active desktop
// objects, registered player class or shared mapping are opened by this test.
#include "desktop.hpp"
#include <commctrl.h>
#include <cstdio>

using namespace mb;
namespace {
struct Dispatch final : IDispatch {
    ULONG refs=1;
    int mode=0,writes=0,position=2;
    bool shuffle=false,allow=true,reject=false;
    wstring title=L"Unit";
    static inline const vector<wstring> keys={L"CurrentTrack",L"CurrentPlaylist",L"Name",L"Artist",L"Album",
        L"Duration",L"PlayerPosition",L"PlayerState",L"CanSetShuffle",L"CanSetSongRepeat",L"SongRepeat",L"Shuffle",
        L"PreviousTrack",L"NextTrack",L"PlayPause"};
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** ptr) override {
        if(!ptr)return E_POINTER;
        if(iid==IID_IUnknown || iid==IID_IDispatch){*ptr=static_cast<IDispatch*>(this);AddRef();return S_OK;}
        *ptr=nullptr;return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override{return ++refs;}
    ULONG STDMETHODCALLTYPE Release() override{return --refs;}
    HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT* n) override{*n=0;return S_OK;}
    HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT,LCID,ITypeInfo**) override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID,LPOLESTR* s,UINT n,LCID,DISPID* id) override {
        if(n!=1)return E_INVALIDARG;
        for(size_t i=0;i<keys.size();i++)if(keys[i]==*s){*id=DISPID(i);return S_OK;}
        return DISP_E_UNKNOWNNAME;
    }
    HRESULT STDMETHODCALLTYPE Invoke(DISPID id,REFIID,LCID,WORD flags,DISPPARAMS* p,VARIANT* out,EXCEPINFO*,UINT*) override {
        auto const& key=keys.at(id);
        auto boolean=[&](bool b){out->vt=VT_BOOL;out->boolVal=b?VARIANT_TRUE:VARIANT_FALSE;return S_OK;};
        auto number=[&](int n){out->vt=VT_I4;out->lVal=n;return S_OK;};
        if(flags==DISPATCH_PROPERTYPUT) {
            if(p->cNamedArgs!=1 || p->cArgs!=1 || *p->rgdispidNamedArgs!=DISPID_PROPERTYPUT)return DISP_E_PARAMNOTFOUND;
            auto& value=p->rgvarg[0];++writes;
            if(reject)return S_OK;
            if(key==L"SongRepeat" && value.vt==VT_I4)mode=value.lVal;
            else if(key==L"Shuffle" && value.vt==VT_BOOL)shuffle=value.boolVal==VARIANT_TRUE;
            else if(key==L"PlayerPosition" && value.vt==VT_I4)position=value.lVal;
            else return DISP_E_TYPEMISMATCH;
            return S_OK;
        }
        if(p->cNamedArgs)return DISP_E_NONAMEDARGS;
        if(flags==DISPATCH_METHOD) {
            if(key.starts_with(L"CanSet")) {
                if(p->cArgs!=1 || p->rgvarg[0].vt!=VT_DISPATCH || p->rgvarg[0].pdispVal!=this)return E_INVALIDARG;
                return boolean(allow);
            }
            if(!p->cArgs && (key==L"PlayPause" || key==L"PreviousTrack" || key==L"NextTrack")){++writes;return S_OK;}
            return DISP_E_MEMBERNOTFOUND;
        }
        if(flags!=DISPATCH_PROPERTYGET || !out || p->cArgs)return E_INVALIDARG;
        if(key==L"CurrentTrack" || key==L"CurrentPlaylist"){
            out->vt=VT_DISPATCH;out->pdispVal=this;AddRef();return S_OK;
        }
        if(key==L"Artist" || key==L"Album" || key==L"Name"){
            out->vt=VT_BSTR;out->bstrVal=SysAllocString(key==L"Name"?title.c_str():key.c_str());return S_OK;
        }
        if(key==L"Duration")return number(120);
        if(key==L"PlayerPosition")return number(position);
        if(key==L"PlayerState")return number(1);
        if(key==L"SongRepeat")return number(mode);
        if(key==L"Shuffle")return boolean(shuffle);
        return DISP_E_MEMBERNOTFOUND;
    }
};
struct Remote {
    int state=2,position=7000,repeat=0,shuffle=0,writes=0;
    bool badId=false,reject=false;
    vector<uint8_t> image;
};
LRESULT CALLBACK remote(HWND window,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR ref) {
    auto& r=*reinterpret_cast<Remote*>(ref);
    if(msg==WM_USER+0x77) {
        if(wp==0x40)return r.state;
        if(wp==0x30)return 120000;
        if(wp==0x20)return r.position;
        if(wp==0x70)return r.repeat;
        if(wp==0x80)return r.shuffle;
        if(wp==0x71 || wp==0x81 || wp==0x21) {
            ++r.writes;if(r.reject)return 0;
            if(wp==0x71)r.repeat=int(lp);
            if(wp==0x81)r.shuffle=int(lp);
            if(wp==0x21)r.position=int(lp);
            return TRUE;
        }
    }
    if(msg==WM_USER+0x75) {
        if(wp==29) {
            COPYDATASTRUCT reply{r.badId?0u:0x41495043u,DWORD(r.image.size()),r.image.data()};
            return SendMessageW(reinterpret_cast<HWND>(lp),WM_COPYDATA,WPARAM(window),LPARAM(&reply));
        }
        if(wp==17 || wp==18 || wp==14){++r.writes;return TRUE;}
    }
    return DefSubclassProc(window,msg,wp,lp);
}
}
#define CHECK(c) do {++checks;if(!(c)){std::fprintf(stderr,"FAIL native adapter:%d %s\n",__LINE__,#c);return 1;}}while(0)
int main() {
    Apartment com;
    int checks=0;
    Dispatch list;
    auto t=itunes_session(&list);
    CHECK(t && t->playing && t->caps==63 && t->duration==120000 && t->position==2000 && list.refs==1);
    auto action=[&](Control type,int value){
        Request r{type,value,t->source,t->identity()};
        return itunes_session(&list,&r).has_value();
    };
    CHECK(action(Control::Repeat,1) && list.mode==1);
    CHECK(action(Control::Repeat,2) && list.mode==2);
    CHECK(action(Control::Shuffle,1) && list.shuffle);
    CHECK(action(Control::Shuffle,1) && list.writes==3);
    CHECK(action(Control::Seek,7831) && list.position==7);
    CHECK(action(Control::Previous,0) && action(Control::Toggle,0) && action(Control::Next,0));
    list.allow=false;
    auto readonly=itunes_session(&list);
    CHECK(readonly && readonly->shuffle && readonly->repeat==2 && !(readonly->caps&(Repeat|Shuffle)));
    CHECK(!action(Control::Repeat,0) && !action(Control::Shuffle,0) && list.writes==7);
    list.allow=true;list.reject=true;
    CHECK(!action(Control::Repeat,0) && list.writes==8);
    list.title=L"Changed";
    CHECK(!action(Control::Next,0) && list.writes==8 && list.refs==1);

    std::array<uint8_t,2048> data{};data[60]=2;data[88]='X';data[90]='T';
    Remote player;
    player.image=read_file(exe_path().parent_path()/L"fixtures"/L"generated.png");
    CHECK(!player.image.empty());
    auto w=CreateWindowExW(0,L"STATIC",nullptr,0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    CHECK(w && SetWindowSubclass(w,remote,1,DWORD_PTR(&player)));
    auto music=aimp_transport(w,data);
    CHECK(music && music->title==L"XT" && music->playing && music->caps==63 && music->duration==120000 && music->position==7000);
    auto send=[&](Control type,int value) {
        Request r{type,value,music->source,music->identity()};
        return aimp_transport(w,data,&r).has_value();
    };
    CHECK(send(Control::Repeat,1) && player.repeat==1);
    CHECK(!send(Control::Repeat,2) && player.repeat==1 && player.writes==1);
    CHECK(send(Control::Shuffle,1) && player.shuffle==1 && player.writes==2);
    CHECK(send(Control::Shuffle,1) && player.writes==2);
    CHECK(send(Control::Seek,14652) && player.position==14652);
    CHECK(send(Control::Next,0) && send(Control::Previous,0) && send(Control::Toggle,0) && player.writes==6);
    player.reject=true;
    CHECK(!send(Control::Repeat,0) && player.writes==7);
    CHECK(aimp_art(w));
    player.badId=true;CHECK(!aimp_art(w));
    data[88]='Y';CHECK(!send(Control::Previous,0) && player.writes==7);
    player.state=0;CHECK(!aimp_transport(w,data));
    RemoveWindowSubclass(w,remote,1);DestroyWindow(w);
    std::printf("iTunes COM and AIMP Remote SDK, synthetic playlist and HWND: %d passed\n",checks);
    return 0;
}
