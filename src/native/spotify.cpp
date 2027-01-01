#include "spotify.hpp"
#include "json.hpp"

namespace mb {
namespace {
bool usable(wstring_view s,size_t maxLen=4096) {
    return !s.empty() && s.size()<=maxLen && std::all_of(s.begin(),s.end(),[](auto c){return c>32 && c<127;});
}
}
struct Spotify::Worker {
    struct Job {
        Action action=Check;
        int value=0;
        wstring client;
        uint64_t song=0;
        wstring uri;
    };
    // Only the worker thread owns the tokens and calls the Web API. The UI
    // receives a projection for the current local SMTC song, never tokens.
    fs::path path;
    Wake wake;
    std::thread thread;
    std::atomic<bool> cancel=false;
    std::mutex mutex;
    std::optional<Job> pending;
    SpotifyStatus status;
    Track playing;
    uint64_t serial=0;
    Tick inspectAt=0;
    wstring confirmedUri,candidateId;

    wstring client,refresh,device,deviceName,access;
    Tick expires=0,cooldown=0;
    bool authorized=false;
    explicit Worker(fs::path root):path(std::move(root)/L"spotify.bin"){}
    ~Worker(){cancel=true;wake.finish();if(thread.joinable())thread.join();}
    void launch(){thread=std::thread([this]{loop();});}
    void open() {
        auto data=oauth::unprotect(path);
        if(data.empty())return;
        Json saved{nullptr};
        if(!Json::TryParse(data,saved))return;
        auto id=str(saved,L"client"),token=str(saved,L"refresh");
        if(!spotify_client(id) || !usable(token))return;
        client=std::move(id);refresh=std::move(token);authorized=true;
        auto binding=str(saved,L"device");
        if(usable(binding,256)){
            device=std::move(binding);deviceName=clean(str(saved,L"label"),96);
        }
    }
    bool remember() {
        Json saved;
        put(saved,L"client",client);put(saved,L"refresh",refresh);
        put(saved,L"device",device);put(saved,L"label",deviceName);
        return oauth::protect(path,saved.Stringify().c_str());
    }
    void sync(wstring message) {
        // Called from the worker with mutex held.
        status.device=deviceName;status.linked=authorized;status.info=std::move(message);
        status.working=false;++status.revision;
    }
    void invalidate() {
        status.ready=false;status.favorite=false;
        status.source.clear();status.identity.clear();confirmedUri.clear();candidateId.clear();status.candidate.clear();
    }
    wstring error(Response const& r) {
        if(r.status==429) {
            cooldown=ticks()+1000ULL*clamp<DWORD>(r.retryAfter?r.retryAfter:60,1,86400);
            return L"Spotify 请求过多，请稍后再试";
        }
        if(r.status==401 || r.status==400) {
            expires=0;
            return L"授权已过期或应用配置有误，请重新授权";
        }
        if(r.status==403)return L"Spotify 拒绝访问，请检查应用权限和账号资格";
        return !r.status?L"未连接到 Spotify，请检查网络":L"Spotify 服务暂时不可用";
    }
    wstring tokens(Response const& r,wstring_view id,bool fresh) {
        if(!r)return error(r);
        auto json=parse_json(r.text());
        auto key=str(json,L"access_token"),renew=str(json,L"refresh_token");
        auto ttl=number(json,L"expires_in");
        if(!usable(key,8192) || ttl<30 || ttl>86400 || lower(str(json,L"token_type"))!=L"bearer" ||
            ((fresh || !renew.empty()) && !usable(renew)))return L"授权响应不完整，请检查权限";
        if(cancel)return L"已取消";
        if(fresh){device.clear();deviceName.clear();client=id;}
        access=std::move(key);expires=ticks()+uint64_t(ttl*1000)-15000;
        authorized=true;
        if(!renew.empty()){
            refresh=std::move(renew);
            if(!remember())return L"已连接，但无法保存授权。退出后请重新授权";
        }
        return {};
    }
    wstring ensure() {
        if(ticks()<expires && !access.empty())return {};
        return tokens(oauth::exchange(L"grant_type=refresh_token&client_id="+client+
            L"&refresh_token="+url_part(refresh)),client,false);
    }
    bool valid(Job const& j) {
        std::lock_guard lock(mutex);
        return !cancel && !wake.stop && serial==j.song && !playing.source.empty();
    }
    wstring perform(Job const& j,Track const& t) {
        if(j.action==Clear) {
            authorized=false;expires=0;cooldown=0;
            access.clear();refresh.clear();client.clear();device.clear();deviceName.clear();
            std::error_code ec;fs::remove(path,ec);
            return ec?L"本次已断开，未能删除本地授权文件":L"本地授权已清除。可在 Spotify 账号中撤销应用权限";
        }
        if(ticks()<cooldown)return L"Spotify 限流，请稍后再试";
        if(j.action==Authorize) {
            auto grant=oauth::authorize(j.client,cancel);
            if(!grant || cancel)return L"未完成授权，请检查浏览器、回调地址和本机端口";
            auto result=tokens(oauth::exchange(L"grant_type=authorization_code&code="+grant->code+
                L"&client_id="+j.client+L"&redirect_uri="+url_part(SpotifyRedirect)+
                L"&code_verifier="+url_part(grant->verifier)),j.client,true);
            return result.empty()?L"已授权，请在此电脑播放 Spotify 并绑定本机":result;
        }
        if(!authorized)return L"请先授权 Spotify";
        if(t.source.empty())return L"请先选择 Spotify 桌面端并播放一首歌";
        if(device.empty() && j.action!=Bind && j.action!=Inspect)return L"请先绑定本机";
        auto err=ensure();
        if(!err.empty())return err;
        if(!valid(j))return L"曲目已更换";
        auto player=oauth::player(access);
        if(!player)return error(player);
        auto current=spotify_current(player.text(),t);
        if(!current || !usable(current->device,256) || !valid(j))
            return L"当前 Spotify 设备或曲目与本机不匹配";
        if(j.action==Inspect) {
            std::lock_guard lock(mutex);
            if(cancel || j.song!=serial || current->name.empty())return L"无法识别此设备";
            candidateId=current->device;status.candidate=current->name;
            return L"请确认下方名称与本机 Spotify 设备名一致，再确认绑定";
        }
        if(j.action==Bind) {
            if(j.client.empty() || current->device!=j.client || !valid(j))return L"设备已改变，请重新检查";
            device=current->device;
            deviceName=current->name.empty()?L"桌面播放器":current->name;
            if(!remember())return L"已绑定，但本地存储失败，下次需要重新绑定";
        }
        if(device!=current->device)return L"活跃设备已改变，未同步收藏";
        if(j.action==Save) {
            // Never replay a write on an HTTP error. A subsequent read is
            // required to confirm mutations, even after an accepted PUT.
            if(j.uri!=current->uri || !valid(j))return L"歌曲已改变，未更改收藏";
            auto saved=oauth::library(access,j.uri,j.value!=0);
            if(!saved)return error(saved);
        }
        if(!valid(j))return L"曲目已更换";
        auto contains=oauth::library(access,current->uri);
        if(!contains)return error(contains);
        auto favorite=spotify_saved(contains.text());
        if(!favorite)return L"未能读取 Spotify 收藏状态";
        std::lock_guard lock(mutex);
        if(cancel || serial!=j.song)return L"曲目已更换";
        status.identity=t.identity();status.source=t.source;
        status.favorite=*favorite;status.ready=true;confirmedUri=current->uri;
        if(j.action==Save && *favorite!=(j.value!=0))return L"Spotify 尚未确认更改，请稍后刷新";
        return *favorite?L"已在 Spotify 音乐库中":L"当前歌曲还没有加入 Spotify 音乐库";
    }
    void loop() {
        Apartment apartment;
        try{open();}catch(...){}
        {
            std::lock_guard lock(mutex);
            sync(authorized?(device.empty()?L"请先绑定本机":L"等待 Spotify 桌面端"):L"尚未授权");
            if(pending)status.working=true;
            if(authorized && !device.empty() && !playing.source.empty())inspectAt=ticks()+650;
        }
        while(!wake.stop) {
            Job job;
            Track t;
            unsigned wait=30000;
            bool work=false;
            {
                std::lock_guard lock(mutex);
                if(!pending && authorized && !device.empty() && !playing.source.empty() && inspectAt) {
                    auto now=ticks();
                    if(now>=inspectAt)pending=Job{Check,0,{},serial,{}};
                    else wait=unsigned(min<Tick>(wait,inspectAt-now));
                }
                if(pending) {
                    job=std::move(*pending);pending.reset();work=true;t=playing;
                    status.working=true;
                    status.info=job.action==Authorize?L"请在浏览器中完成授权，最多等待两分钟":L"正在处理…";
                    invalidate();
                    ++status.revision;
                    if(job.song==serial)inspectAt=0;
                }
            }
            if(!work){wake.wait(wait);continue;}
            wstring message;
            try {if(!cancel && !wake.stop)message=perform(job,t);}
            catch(...){message=L"Spotify 服务响应异常";}
            {
                std::lock_guard lock(mutex);
                if(cancel)message=L"已取消";
                if(cancel)invalidate();
                if(job.song!=serial && job.action!=Authorize && job.action!=Clear)message=L"曲目已更换";
                sync(std::move(message));
                if(!wake.stop)cancel=false;
            }
        }
    }
};
Spotify::Spotify()=default;
Spotify::~Spotify()=default;
void Spotify::start(fs::path root) {
    if(worker || root.empty())return;
    auto next=std::make_unique<Worker>(std::move(root));next->launch();worker=std::move(next);
}
void Spotify::close(){worker.reset();}
SpotifyStatus Spotify::read() {
    if(!worker)return {};
    std::lock_guard lock(worker->mutex);
    return worker->status;
}
void Spotify::watch(Track const& t) {
    if(!worker)return;
    auto& w=*worker;
    std::lock_guard lock(w.mutex);
    bool use=t.player==L"Spotify" && t.source.starts_with(L"smtc/") && !t.title.empty() && !t.artist.empty();
    if(!use && w.playing.source.empty())return;
    if(use && w.playing.source==t.source && w.playing.title==t.title && w.playing.artist==t.artist &&
       w.playing.album==t.album && w.playing.duration==t.duration)return;
    ++w.serial;w.invalidate();++w.status.revision;
    w.playing=use?t:Track{};w.playing.picture.reset();
    if(!w.status.working && w.status.linked)w.status.info=!use?L"等待 Spotify 桌面端":
        w.status.device.empty()?L"请先绑定本机":L"正在匹配歌曲…";
    w.inspectAt=use?ticks()+800:0;w.wake.signal();
}
void Spotify::request(Action what,int value,wstring client) {
    if(!worker || (what==Authorize && !spotify_client(client)))return;
    auto& w=*worker;
    std::lock_guard lock(w.mutex);
    if(what==Cancel){if(w.status.working || w.pending)w.cancel=true;w.wake.signal();return;}
    if(what==Bind){if(w.candidateId.empty())return;client=w.candidateId;}
    if(w.status.working || w.pending || (what==Save && (!w.status.ready || w.confirmedUri.empty())))return;
    w.pending=Worker::Job{what,value,std::move(client),w.serial,w.confirmedUri};
    w.status.working=true;++w.status.revision;
    w.wake.signal();
}
} // namespace mb
