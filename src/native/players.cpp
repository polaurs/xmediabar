#include "players.hpp"
#include "artwork.hpp"
#include "desktop.hpp"
#include "json.hpp"
#include "http.hpp"
#include <cstdio>

namespace mb {
namespace {
struct FoobarModes {
    bool modern=false;
    int current=-1, normal=-1, track=-1, list=-1, shuffle=-1;
};
FoobarModes order(Json const& player) {
    FoobarModes out;
    auto modes=array(player,L"playbackModes");
    out.current=int(clamp(number(player,L"playbackMode",-1),-1.,128.));
    if (auto a=array(player,L"options")) for (auto const& entry:a) {
        if (entry.ValueType()!=js::JsonValueType::Object) continue;
        auto option=entry.GetObject();
        if (str(option,L"id")!=L"playbackOrder") continue;
        modes=array(option,L"enumNames");
        out.current=int(clamp(number(option,L"value",-1),-1.,128.));
        out.modern=true;
        break;
    }
    if (modes) for (uint32_t i=0; i<min(modes.Size(),128u); ++i) {
        auto mode=lower(modes.GetStringAt(i).c_str());
        auto has=[&](const wchar_t* s) { return mode.find(s)!=wstring::npos; };
        if (has(L"default") || has(L"默认") || has(L"顺序")) out.normal=i;
        else if (has(L"repeat (track") || has(L"单曲") || has(L"重复 (音轨")) out.track=i;
        else if (has(L"repeat (playlist") || has(L"列表循环") || has(L"重复 (播放列表")) out.list=i;
        else if (has(L"shuffle (tracks") || has(L"随机") || (out.shuffle<0 && has(L"random"))) out.shuffle=i;
    }
    return out;
}
wstring seconds(int value) {
    wchar_t text[48];
    swprintf_s(text,L"%d.%03d",max(0,value)/1000,max(0,value)%1000);
    return text;
}
constexpr auto beefQuery=L"/api/player?columns=%25title%25,%5B%25artist%25%5D,%5B%25album%25%5D";
constexpr auto lxQuery=L"/status?filter=status,name,singer,albumName,duration,progress,playbackRate,collect";
bool control_loopback(Request const& r,std::atomic<bool> const& stop) {
    bool lx=r.target==L"lx";
    auto data=request(lx?Endpoint::Lx:Endpoint::Beefweb,lx?lxQuery:beefQuery,{},1024*1024,&stop);
    if (!data) return false;
    auto current=lx?parse_lx(data.text()):parse_beefweb(data.text());
    if (!current || current->identity()!=r.identity || !(current->caps&(1<<int(r.control))) || stop) return false;
    if (lx) {
        wstring path;
        switch(r.control) {
            case Control::Previous:path=L"/skip-prev";break;
            case Control::Next:path=L"/skip-next";break;
            case Control::Toggle:path=current->playing?L"/pause":L"/play";break;
            case Control::Seek:path=L"/seek?offset="+seconds(clamp(r.value,0,current->duration));break;
            case Control::Favorite:{
                if(r.value!=0 && r.value!=1)return false;
                const bool wanted=r.value!=0;
                if(current->favorite==wanted)return true;
                if(!request(Endpoint::Lx,wanted?L"/collect":L"/uncollect",{},65536,&stop))return false;
                // This operation is asynchronous in the client. Poll status
                // briefly and only retry reads. Never resend a mutation.
                for(int attempt=0;attempt<5 && !stop;++attempt) {
                    if(attempt)Sleep(40*attempt);
                    auto reply=request(Endpoint::Lx,lxQuery,{},256*1024,&stop);
                    auto fresh=reply?parse_lx(reply.text()):std::nullopt;
                    if(!fresh || fresh->identity()!=r.identity || !(fresh->caps&Favorite))return false;
                    if(fresh->favorite==wanted)return true;
                }
                return false;
            }
            default:return false;
        }
        return !!request(Endpoint::Lx,path,{},65536,&stop);
    }
    wstring path=L"/api/player";
    string payload;
    switch(r.control) {
        case Control::Previous:path+=L"/previous";break;
        case Control::Next:path+=L"/next";break;
        case Control::Toggle:path+=L"/play-pause";break;
        case Control::Seek:payload="{\"position\":"+utf8(seconds(clamp(r.value,0,current->duration)))+"}";break;
        case Control::Repeat:
        case Control::Shuffle:{
            auto m=order(object(parse_json(data.text()),L"player"));
            int selected=r.control==Control::Shuffle?(r.value?m.shuffle:m.normal):(r.value==1?m.track:(r.value==2?m.list:m.normal));
            if (selected<0) return false;
            auto value=std::to_string(selected);
            payload=m.modern?"{\"options\":[{\"id\":\"playbackOrder\",\"value\":"+value+"}]}":"{\"playbackMode\":"+value+"}";
            break;
        }
        default:return false;
    }
    return !!request(Endpoint::Beefweb,path,payload,1024*1024,&stop);
}

} // namespace

std::optional<Track> parse_beefweb(string const& body) {
    try {
        auto root=parse_json(body);
        auto p=object(root,L"player");
        if (!p) p=root;
        auto item=object(p,L"activeItem");
        auto cols=array(item,L"columns");
        if (!cols || !cols.Size()) return {};
        Track t;
        auto col=[&](unsigned i) {return i<cols.Size()?clean(cols.GetStringAt(i).c_str()):wstring{};};
        t.title=col(0); t.artist=col(1); t.album=col(2);
        if (t.title.empty()) return {};
        t.duration=ms(number(item,L"duration")); t.position=ms(number(item,L"position"));
        t.playing=lower(str(p,L"playbackState"))==L"playing"; t.sampled=ticks();
        t.caps=Toggle|Previous|Next|(t.duration?Seek:0);
        auto m=order(p);
        if (m.normal>=0 && m.current>=0) {
            if (m.track>=0 && m.list>=0) t.caps|=Repeat;
            if (m.shuffle>=0) t.caps|=Shuffle;
            t.shuffle=m.current==m.shuffle;
            t.repeat=m.current==m.track?1:(m.current==m.list?2:0);
        }
        t.app=L"foobar2000.exe"; t.source=L"beefweb"; t.player=L"foobar2000 · BeefWeb";
        return t;
    } catch (...) {return {};}
}
std::optional<Track> parse_lx(string const& body) {
    try {
        auto root=parse_json(body);
        auto state=lower(str(root,L"status"));
        if (state!=L"playing" && state!=L"paused") return {};
        Track t;
        t.title=clean(str(root,L"name")); t.artist=clean(str(root,L"singer")); t.album=clean(str(root,L"albumName"));
        if (t.title.empty()) return {};
        t.duration=ms(number(root,L"duration"));t.position=ms(number(root,L"progress"));
        t.rate=clamp(number(root,L"playbackRate",1),0.1,4.);
        t.playing=state==L"playing";t.sampled=ticks();
        t.caps=Toggle|Previous|Next|(t.duration?Seek:0);
        auto favorite=root.GetNamedValue(L"collect",nullptr);
        if(favorite && favorite.ValueType()==js::JsonValueType::Boolean) {
            t.favorite=favorite.GetBoolean();t.caps|=Favorite;
        }
        t.app=L"lx-music-desktop.exe"; t.source=L"lx"; t.player=L"洛雪音乐 · OpenAPI";
        return t;
    } catch (...) {return {};}
}

struct Players::Worker {
    shared_ptr<Wake> wake=make_shared<Wake>();
    std::thread thread;
    mutable std::mutex mutex;
    Options config;
    Track interested;
    std::deque<std::pair<Request,Track>> queue;
    shared_ptr<const DesktopState> published=make_shared<DesktopState>();
    shared_ptr<const Picture> cover;
    wstring artKey;
    Tick lastArt=0;
    shared_ptr<const Picture> lxCover;
    wstring lxKey;
    Tick lastLxArt=0;
    wstring aimpKey;
    shared_ptr<const Picture> aimpCover;
    Tick lastAimpArt=0;
    void run() {
        Apartment apartment;
        DesktopState state;
        CloudQueue cloud;
        while (!wake->stop) {
            Options local;
            Track observed;
            std::deque<std::pair<Request,Track>> actions;
            {std::lock_guard lock(mutex);local=config;observed=interested;actions.swap(queue);}
            state.tracks.clear();state.observed.reset();state.cloudProcess={};
            cloud.refresh(state,observed,local,ticks());
            try {
                vector<PlayerWindow> windows=local.desktop?player_windows():vector<PlayerWindow>{};
                if(observed.player==L"网易云音乐" && observed.source.starts_with(L"smtc/"))
                    state.cloudProcess=cloud_process(windows);
                HWND aimpWindow=local.desktop?FindWindowW(L"AIMP2_RemoteInfo",nullptr):nullptr;
                for (auto const& [r,t]:actions) {
                    if(wake->stop) break;
                    bool ok=false;
                    if ((local.lx && r.target==L"lx") || (local.beefweb && r.target==L"beefweb")) ok=control_loopback(r,wake->stop);
                    else if (r.target==L"aimp" && aimpWindow) ok=aimp(aimpWindow,&r).has_value();
                    else if (local.desktop && t.source==L"itunes") ok=itunes_track(&r).has_value();
                    else if (local.desktop) for(auto const& w:windows) {
                        if (w.label==t.player && control_window(w,t,r)) {ok=true;break;}
                    }
                    state.notice=ok ? L"已向播放器发送请求" : L"歌曲已改变，或播放器没有可确认的控件";
                    if(r.target==L"lx" && r.control==Control::Favorite)
                        state.notice=ok?(r.value?L"洛雪音乐已收藏":L"洛雪音乐已取消收藏"):L"未确认洛雪收藏状态，请检查播放页";
                    state.notified=ticks();
                }
                if (local.beefweb) {
                    auto response=request(Endpoint::Beefweb,beefQuery,{},1024*1024,&wake->stop);
                    auto track=response?parse_beefweb(response.text()):std::nullopt;
                    if (track) {
                        auto key=track->identity();
                        if (key!=artKey || (!cover && ticks()-lastArt>30000)) {
                            artKey=key;
                            lastArt=ticks();
                            auto r=request(Endpoint::Beefweb,L"/api/artwork/current",{},8*1024*1024,&wake->stop);
                            cover.reset();
                            if(r && !wake->stop) {
                                auto verify=request(Endpoint::Beefweb,beefQuery,{},1024*1024,&wake->stop);
                                auto latest=verify?parse_beefweb(verify.text()):std::nullopt;
                                if(latest && latest->identity()==key)cover=decode_image(r.bytes);
                                else if(latest)track=std::move(latest);
                            }
                        }
                        track->picture=cover;
                        state.tracks.push_back(*track);
                    }
                }
                if (local.lx) {
                    auto response=request(Endpoint::Lx,lxQuery,{},1024*1024,&wake->stop);
                    if (response) if (auto t=parse_lx(response.text())) {
                        auto key=t->identity();
                        if(key!=lxKey || (!lxCover && ticks()-lastLxArt>60000)) {
                            lxKey=key;lastLxArt=ticks();lxCover.reset();
                            auto art=request(Endpoint::Lx,wstring(lxQuery)+L",picUrl",{},8*1024*1024,&wake->stop);
                            if(art) {
                                auto text=art.text();auto same=parse_lx(text);
                                if(same && same->identity()==key)lxCover=data_art(str(parse_json(text),L"picUrl"));
                            }
                        }
                        t->picture=lxCover;state.tracks.push_back(*t);
                    }
                }
                if(!local.beefweb){artKey.clear();cover.reset();}
                if(!local.lx){lxKey.clear();lxCover.reset();}
                auto currentAimp=aimpWindow?aimp(aimpWindow):std::nullopt;
                if(currentAimp) {
                    const auto key=currentAimp->identity();
                    if(key!=aimpKey || (!aimpCover && ticks()-lastAimpArt>30000)) {
                        aimpKey=key;lastAimpArt=ticks();aimpCover.reset();
                        auto picture=aimp_art(aimpWindow);
                        if(picture && !wake->stop) {
                            currentAimp=aimp(aimpWindow);
                            if(currentAimp && currentAimp->identity()==key)aimpCover=std::move(picture);
                        }
                    }
                    if(currentAimp) {currentAimp->picture=aimpCover;state.tracks.push_back(*currentAimp);}
                } else {aimpKey.clear();aimpCover.reset();}
                std::set<wstring> seen;
                for (auto const& w:windows) {
                    if(wake->stop)break;
                    if(!observed.source.empty() && w.label==observed.player) {
                        // Some players also own a mini window with the same
                        // song title but no clock. Do not let it mask a
                        // readable time in the main window.
                        if(!state.observed || !state.observed->sampled) {
                            auto candidate=observed;
                            if(inspect_window(w,candidate) && (!state.observed || candidate.sampled))
                                state.observed=std::move(candidate);
                        }
                        continue;
                    }
                    if(seen.contains(w.label)) continue;
                    if (w.label==L"iTunes") {
                        if(auto t=itunes_track()){state.tracks.push_back(*t);seen.insert(w.label);}
                    } else if(auto t=desktop_track(w)){state.tracks.push_back(*t);seen.insert(w.label);}
                }
            } catch (...) { /* A disappearing optional provider must not stop SMTC. */ }
            auto next=make_shared<DesktopState>(state);
            { std::lock_guard lock(mutex);published=next; }
            bool playing=std::any_of(state.tracks.begin(),state.tracks.end(),[](auto const& t){return t.playing;});
            wake->wait(playing?850:!observed.source.empty()?1600:state.tracks.empty()?4500:1800);
        }
    }
};
Players::Players():worker(std::make_unique<Worker>()) {}
Players::~Players(){close();}
void Players::configure(Options const& opts) {
    { std::lock_guard lock(worker->mutex); worker->config=opts;if(!opts.desktop)worker->interested={}; }
    if ((opts.desktop||opts.beefweb||opts.lx) && !worker->thread.joinable())
        worker->thread=std::thread([p=worker.get()]{p->run();});
    worker->wake->signal();
}
void Players::observe(Track const& track) {
    std::lock_guard lock(worker->mutex);
    auto& last=worker->interested;
    if(last.source==track.source && last.title==track.title && last.artist==track.artist &&
       last.album==track.album && last.duration==track.duration)return;
    last=track;last.picture.reset();last.caps=0;last.desktopCaps=0;
    last.position=0;last.sampled=0;
    worker->wake->signal();
}
void Players::queue(Request const& request,Track const& track) {
    {std::lock_guard lock(worker->mutex); if(worker->queue.size()<8) worker->queue.emplace_back(request,track);}
    worker->wake->signal();
}
shared_ptr<const DesktopState> Players::read() const {
    std::lock_guard lock(worker->mutex);
    return worker->published;
}
void Players::close() {
    worker->wake->finish();
    if(worker->thread.joinable()) worker->thread.join();
}
} // namespace mb
