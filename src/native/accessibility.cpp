#include "desktop.hpp"
#include <uiautomation.h>
#include <wrl/client.h>

namespace mb {
using Microsoft::WRL::ComPtr;
namespace {
bool digit(wchar_t ch){return ch>=L'0' && ch<=L'9';}
std::optional<int> clock_ms(wstring_view part) {
    int fields=0;
    int64_t seconds=0;
    size_t i=0;
    while(i<part.size()) {
        auto first=i;int value=0;
        while(i<part.size() && digit(part[i])) {
            if(i-first>=4)return {};
            value=value*10+(part[i++]-L'0');
        }
        if(first==i || (fields && (value>59 || i-first!=2)) || ++fields>3)return {};
        seconds=seconds*60+value;
        if(i==part.size() || part[i]==L'.')break;
        if(part[i++]!=L':' || i==part.size())return {};
    }
    if(fields<2)return {};
    int64_t millis=seconds*1000;
    if(i<part.size()) {
        if(part[i++]!=L'.' || i==part.size() || part.size()-i>3)return {};
        int scale=100;
        for(;i<part.size();++i) {
            if(!digit(part[i]))return {};
            millis+=scale*(part[i]-L'0');scale/=10;
        }
    }
    if(millis>INT_MAX)return {};
    return int(millis);
}
wstring name_of(IUIAutomationElement* e,bool automationId=false) {
    BSTR name=nullptr;
    if(automationId)e->get_CurrentAutomationId(&name);else e->get_CurrentName(&name);
    auto result=name?clean(name,512):wstring{};
    SysFreeString(name);return result;
}
bool among(wstring_view s,std::initializer_list<PCWSTR> names) {
    return std::any_of(names.begin(),names.end(),[&](auto name){return name==s;});
}
struct Button {
    int permission=0;
    int state=-1;
};
Button identify(wstring const& name) {
    if(among(name,{L"上一首",L"上一曲",L"previous",L"previous track",L"previous song"}))return {Previous};
    if(among(name,{L"下一首",L"下一曲",L"next",L"next track",L"next song"}))return {Next};
    if(among(name,{L"播放",L"播放歌曲",L"play",L"resume",L"继续播放"}))return {Toggle,0};
    if(among(name,{L"暂停",L"暂停播放",L"pause"}))return {Toggle,1};
    if(among(name,{L"播放/暂停",L"play/pause",L"播放或暂停",L"play or pause"}))return {Toggle};
    if(among(name,{L"喜欢",L"我喜欢",L"收藏",L"收藏此歌曲",L"收藏歌曲",L"添加到喜欢",L"喜欢这首歌",L"添加到我喜欢",
                   L"添加到个人收藏",L"添加到收藏",L"like",L"like this song",L"add to favorites",L"favorite"}))return {Favorite,0};
    if(among(name,{L"取消喜欢",L"取消收藏",L"取消收藏歌曲",L"已喜欢",L"已收藏",L"移出我喜欢",L"取消对这首歌的喜欢",
                   L"从个人收藏中移除",L"从收藏中移除",L"unlike",L"unlike this song",L"remove from favorites",L"unfavorite",L"liked"}))return {Favorite,1};
    if(among(name,{L"开启随机播放",L"打开随机播放",L"enable shuffle",L"turn on shuffle"}))return {Shuffle,0};
    if(among(name,{L"关闭随机播放",L"disable shuffle",L"turn off shuffle"}))return {Shuffle,1};
    if(among(name,{L"随机播放",L"shuffle"}))return {Shuffle};
    if(among(name,{L"顺序播放",L"不重复",L"repeat off",L"repeat: off"}))return {Repeat,0};
    if(among(name,{L"单曲循环",L"重复一次",L"repeat one",L"repeat: one"}))return {Repeat,1};
    if(among(name,{L"列表循环",L"全部重复",L"repeat all",L"repeat: all"}))return {Repeat,2};
    return {};
}
bool progress_name(wstring_view name) {
    return among(name,{L"播放进度",L"播放位置",L"进度",L"歌曲进度",L"播放进度条",L"歌曲进度条",
                       L"seek",L"playback progress",L"playback position",L"seek bar",L"track position"});
}
struct Element {
    ComPtr<IUIAutomationElement> object;
    ComPtr<IUIAutomationInvokePattern> invoke;
    ComPtr<IUIAutomationTogglePattern> toggle;
    ComPtr<IUIAutomationRangeValuePattern> slider;
    int state=-1;
    double low=0,high=0,value=0;
    double fraction() const {return (value-low)/(high-low);}
};
struct Session {
    ComPtr<IUIAutomation> uia;
    ComPtr<IUIAutomationElement> root;
    PlayerWindow const& window;
    std::map<int,Element> controls;
    std::set<int> ambiguous;
    explicit Session(PlayerWindow const& w):window(w){}
    bool correct_process() const {
        DWORD pid=0;GetWindowThreadProcessId(window.hwnd,&pid);
        return pid && pid==window.pid && !window.exe.empty() && process_name(pid)==window.exe;
    }
    bool open() {
        if(!correct_process() || FAILED(CoCreateInstance(CLSID_CUIAutomation8,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&uia))))return false;
        ComPtr<IUIAutomation2> extended;
        if(SUCCEEDED(uia.As(&extended))){extended->put_ConnectionTimeout(450);extended->put_TransactionTimeout(650);}
        return SUCCEEDED(uia->ElementFromHandle(window.hwnd,&root)) && !!root;
    }
    bool matches(Track const& t) const {
        if(t.player!=window.label || t.title.empty() || !correct_process())return false;
        wchar_t text[768]{};GetWindowTextW(window.hwnd,text,int(std::size(text)));
        if(auto now=caption_track(window,text)) {
            if(lower(now->title)==lower(t.title) && (t.artist.empty() || lower(now->artist)==lower(t.artist)))return true;
            if(lower(now->artist)==lower(t.title) && !t.artist.empty() && lower(now->title)==lower(t.artist))return true;
            return false;
        }
        // A song name anywhere in a playlist is insufficient. Only consider
        // an explicitly named now-playing label if the caption has no song.
        VARIANT name{};name.vt=VT_BSTR;name.bstrVal=SysAllocString(t.title.c_str());
        ComPtr<IUIAutomationCondition> equal;
        auto hr=uia->CreatePropertyCondition(UIA_NamePropertyId,name,&equal);
        VariantClear(&name);if(FAILED(hr))return false;
        ComPtr<IUIAutomationElementArray> labels;
        if(FAILED(root->FindAll(TreeScope_Descendants,equal.Get(),&labels)) || !labels)return false;
        int count=0;if(FAILED(labels->get_Length(&count)) || count>24)return false;
        for(int i=0;i<count;++i){
            ComPtr<IUIAutomationElement> label;
            if(FAILED(labels->GetElement(i,&label)) || !label)continue;
            int pid=0;label->get_CurrentProcessId(&pid);if(DWORD(pid)!=window.pid)continue;
            if(among(lower(name_of(label.Get(),true)),{L"nowplayingtitle",L"currenttracktitle",L"nowplayingsongname",
                      L"now_playing_title",L"current_song_name",L"playbar_songname"}))return true;
        }
        return false;
    }
    template<class T> void each(CONTROLTYPEID type,int limit,T consume) {
        VARIANT v{};v.vt=VT_I4;v.lVal=type;
        ComPtr<IUIAutomationCondition> condition;
        ComPtr<IUIAutomationElementArray> elements;
        if(FAILED(uia->CreatePropertyCondition(UIA_ControlTypePropertyId,v,&condition)) ||
           FAILED(root->FindAll(TreeScope_Descendants,condition.Get(),&elements)) || !elements)return;
        int count=0;
        if(FAILED(elements->get_Length(&count)) || count<1 || count>limit)return;
        for(int i=0;i<count;++i) {
            ComPtr<IUIAutomationElement> e;
            if(FAILED(elements->GetElement(i,&e)) || !e)continue;
            int pid=0;
            if(FAILED(e->get_CurrentProcessId(&pid)) || DWORD(pid)!=window.pid)continue;
            consume(e);
        }
    }
    void add(int permission,Element e) {
        if(controls.contains(permission) || ambiguous.contains(permission)) {
            controls.erase(permission);ambiguous.insert(permission);return;
        }
        controls.emplace(permission,std::move(e));
    }
    // Only use visible, unambiguous time labels flanking the same named
    // playback control. A playlist row or a volume slider is not a clock.
    void read_split_clock(Track& t,Element const& bar,vector<ComPtr<IUIAutomationElement>> const& labels) {
        RECT r{};
        if(FAILED(bar.object->get_CurrentBoundingRectangle(&r)) || r.right<=r.left || r.bottom<=r.top)return;
        wstring left,right;
        bool conflict=false;
        auto consider=[&](auto const& e){
            RECT b{};
            if(conflict || FAILED(e->get_CurrentBoundingRectangle(&b)) || b.right<=b.left || b.bottom<=b.top)return;
            const auto height=max(r.bottom-r.top,b.bottom-b.top);
            if(std::abs((b.top-r.top)+(b.bottom-r.bottom))>height)return;
            bool before=b.right<=r.left;
            if((!before && b.left<r.right) || (before?r.left-b.right:b.left-r.right)>3*height)return;
            BOOL hidden=TRUE;
            if(FAILED(e->get_CurrentIsOffscreen(&hidden)) || hidden)return;
            auto label=name_of(e.Get());
            auto value=wstring_view(label);
            if(!before && !value.empty() && (value.front()==L'-' || value.front()==L'−'))value.remove_prefix(1);
            if(!clock_ms(value))return;
            auto& slot=before?left:right;
            if(!slot.empty() && slot!=label)conflict=true;
            slot=std::move(label);
        };
        for(auto const& e:labels)consider(e);
        if(labels.empty()) {
            // For a long playlist the bounded text scan deliberately skips
            // the list. Walk only the playback control's adjacent siblings.
            ComPtr<IUIAutomationTreeWalker> walker;
            if(FAILED(uia->get_ControlViewWalker(&walker)) || !walker)return;
            for(bool forward:{false,true}) {
                auto current=bar.object;
                for(int i=0;i<6;++i) {
                    ComPtr<IUIAutomationElement> sibling;
                    auto hr=forward?walker->GetNextSiblingElement(current.Get(),&sibling):
                                    walker->GetPreviousSiblingElement(current.Get(),&sibling);
                    if(FAILED(hr) || !sibling)break;
                    int pid=0,type=0;
                    if(FAILED(sibling->get_CurrentProcessId(&pid)) || DWORD(pid)!=window.pid)break;
                    if(SUCCEEDED(sibling->get_CurrentControlType(&type)) && type==UIA_TextControlTypeId)
                        consider(sibling);
                    current=std::move(sibling);
                }
            }
        }
        int at=0,length=0;
        if(conflict || left.empty() || right.empty() || !parse_clock_pair(left+L"/"+right,at,length))return;
        if(std::abs(length*bar.fraction()-at)>max(1750.,length*.015))return;
        t.position=at;t.duration=length;t.sampled=ticks();
    }
    void scan(Track& t,int wanted=0) {
        auto buttons=[&](ComPtr<IUIAutomationElement> const& e) {
            BOOL enabled=FALSE,offscreen=TRUE;
            e->get_CurrentIsEnabled(&enabled);e->get_CurrentIsOffscreen(&offscreen);
            if(!enabled || offscreen)return;
            auto info=identify(lower(name_of(e.Get())));
            if(!info.permission || (wanted && wanted!=info.permission))return;
            Element item;item.object=e;item.state=info.state;
            e->GetCurrentPatternAs(UIA_InvokePatternId,IID_PPV_ARGS(&item.invoke));
            if(info.permission==Favorite || info.permission==Shuffle) {
                e->GetCurrentPatternAs(UIA_TogglePatternId,IID_PPV_ARGS(&item.toggle));
                if(item.toggle){
                    ToggleState state=ToggleState_Indeterminate;
                    if(FAILED(item.toggle->get_CurrentToggleState(&state)) || state==ToggleState_Indeterminate)return;
                    item.state=state==ToggleState_On;
                }
                if(item.state<0)return;
            }
            if(!item.toggle && !item.invoke)return;
            add(info.permission,std::move(item));
        };
        if(!wanted || wanted!=Seek) {
            each(UIA_ButtonControlTypeId,192,buttons);
            if(!wanted || wanted==Shuffle || wanted==Favorite)each(UIA_CheckBoxControlTypeId,48,buttons);
        }
        bool conflict=false;
        vector<ComPtr<IUIAutomationElement>> labels;
        if(!wanted && !t.duration) {
            std::optional<std::pair<int,int>> clock;
            auto observe=[&](ComPtr<IUIAutomationElement> const& e){
                int at=0,length=0;
                auto label=name_of(e.Get());
                if(!parse_clock_pair(label,at,length)) {
                    if(label.find(L':')!=wstring::npos)labels.push_back(e);
                    return;
                }
                BOOL hidden=TRUE;
                if(FAILED(e->get_CurrentIsOffscreen(&hidden)) || hidden)return;
                if(clock && (clock->second!=length || std::abs(clock->first-at)>1250))conflict=true;
                clock={{at,length}};
            };
            each(UIA_StatusBarControlTypeId,8,observe);
            if(!clock){labels.clear();each(UIA_TextControlTypeId,80,observe);}
            if(clock && !conflict){t.position=clock->first;t.duration=clock->second;t.sampled=ticks();}
        }
        if(!wanted || wanted==Seek) {
            int count=0;
            Element bar;
            bool writable=false;
            auto progress=[&](auto const& e,bool slider){
                BOOL enabled=FALSE,offscreen=TRUE;
                e->get_CurrentIsEnabled(&enabled);e->get_CurrentIsOffscreen(&offscreen);
                if(offscreen || !progress_name(lower(name_of(e.Get()))))return;
                if(++count!=1)return;
                Element item;item.object=e;
                BOOL readonly=TRUE;
                if(FAILED(e->GetCurrentPatternAs(UIA_RangeValuePatternId,IID_PPV_ARGS(&item.slider))) || !item.slider ||
                   FAILED(item.slider->get_CurrentMinimum(&item.low)) || FAILED(item.slider->get_CurrentMaximum(&item.high)) ||
                   FAILED(item.slider->get_CurrentValue(&item.value)) || !std::isfinite(item.high-item.low) ||
                   !std::isfinite(item.value) || item.high<=item.low || item.value<item.low || item.value>item.high)return;
                writable=slider && enabled && SUCCEEDED(item.slider->get_CurrentIsReadOnly(&readonly)) && !readonly;
                bar=std::move(item);
            };
            each(UIA_SliderControlTypeId,24,[&](auto const& e){progress(e,true);});
            if(!wanted && !count)
                each(UIA_ProgressBarControlTypeId,24,[&](auto const& e){progress(e,false);});
            if(count==1 && bar.object) {
                if(!wanted && !t.duration && !conflict)read_split_clock(t,bar,labels);
                // A player can expose the fraction without allowing seeks.
                // Only use a named, unique range with a known real duration.
                if(!wanted && !t.sampled && t.duration>0 && !conflict) {
                    t.position=int(std::round(t.duration*bar.fraction()));t.sampled=ticks();
                }
                if(t.duration>0 && writable)add(Seek,std::move(bar));
            }
        }
        for(auto const& [cap,item]:controls){
            t.caps|=cap;t.desktopCaps|=cap;
            if(cap==Toggle && item.state>=0)t.playing=item.state!=0;
            if(cap==Favorite)t.favorite=item.state==1;
            if(cap==Repeat)t.repeat=item.state;
            if(cap==Shuffle)t.shuffle=item.state==1;
        }
    }
};
} // namespace

std::optional<int> parse_alignment(wstring_view text,int duration) {
    auto value=trim(text);
    std::replace(value.begin(),value.end(),L'：',L':');
    auto ms=clock_ms(value);
    if(!ms || (duration>0 && *ms>=duration) || *ms>=86400000)return {};
    return ms;
}
bool parse_clock_pair(wstring_view text,int& at,int& duration) {
    if(text.empty() || text.size()>512)return false;
    auto valid=[](wchar_t c){return digit(c) || c==L':' || c==L'.';};
    for(size_t sep=text.find(L'/');sep!=text.npos;sep=text.find(L'/',sep+1)) {
        size_t b=sep,c=sep+1;
        while(b && iswspace(text[b-1]))--b;
        while(c<text.size() && iswspace(text[c]))++c;
        bool remaining=c<text.size() && (text[c]==L'-' || text[c]==L'−');
        if(remaining)++c;
        size_t a=b,d=c;while(a && valid(text[a-1]))--a;while(d<text.size() && valid(text[d]))++d;
        auto position=clock_ms(text.substr(a,b-a)),length=clock_ms(text.substr(c,d-c));
        if(!position || !length || int64_t(*position)+*length>INT_MAX)continue;
        if(remaining)*length+=*position;
        if(!*length || *length<*position)continue;
        at=*position;duration=*length;return true;
    }
    return false;
}
bool inspect_window(PlayerWindow const& window,Track& current) {
    Session ui(window);
    if(!ui.open() || !ui.matches(current))return false;
    Track next=current;next.caps=0;next.desktopCaps=0;next.picture.reset();
    ui.scan(next);if(!ui.matches(current))return false;
    current=std::move(next);return true;
}
bool control_window(PlayerWindow const& window,Track const& from,Request const& r) {
    if(from.source!=r.target || from.title.empty() || from.identity()!=r.identity || r.control==Control::Refresh)return false;
    Session ui(window);
    if(!ui.open() || !ui.matches(from))return false;
    int wanted=1<<int(r.control);
    Track current=from;
    ui.scan(current,wanted);
    auto found=ui.controls.find(wanted);
    if(found==ui.controls.end() || !ui.matches(from))return false;
    auto& e=found->second;
    if(r.control==Control::Seek) {
        if(!e.slider || from.duration<=0)return false;
        return SUCCEEDED(e.slider->SetValue(e.low+(e.high-e.low)*clamp(double(r.value)/from.duration,0.,1.)));
    }
    if(r.control==Control::Favorite || r.control==Control::Shuffle) {
        if(e.state<0)return false;
        if((e.state!=0)==(r.value!=0))return true;
        if(e.toggle)return SUCCEEDED(e.toggle->Toggle());
    }
    if(r.control==Control::Repeat && e.state==r.value)return true;
    return e.invoke && SUCCEEDED(e.invoke->Invoke());
}
} // namespace mb
