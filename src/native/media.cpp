#include "common.hpp"
#include "players.hpp"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>

namespace mb {
namespace wmc = winrt::Windows::Media::Control;
namespace media = winrt::Windows::Media;
namespace streams = winrt::Windows::Storage::Streams;
using Manager = wmc::GlobalSystemMediaTransportControlsSessionManager;
using Session = wmc::GlobalSystemMediaTransportControlsSession;
using Status = wmc::GlobalSystemMediaTransportControlsSessionPlaybackStatus;
using Mode = media::MediaPlaybackAutoRepeatMode;

template<class Operation> static auto wait_result(Operation const& op, unsigned ms = 1800) {
    if (op.wait_for(std::chrono::milliseconds(ms)) == winrt::Windows::Foundation::AsyncStatus::Started) {
        op.Cancel();
        throw winrt::hresult_error(HRESULT_FROM_WIN32(ERROR_TIMEOUT));
    }
    return op.GetResults();
}

static shared_ptr<const Picture> thumbnail(streams::IRandomAccessStreamReference const& ref) {
    if (!ref) return {};
    auto stream=wait_result(ref.OpenReadAsync(),1500);
    auto bytes=stream.Size();
    if (!bytes || bytes>16*1024*1024) return {};
    if(stream.Position())stream.Seek(0);
    streams::DataReader reader(stream);
    uint32_t n=wait_result(reader.LoadAsync(uint32_t(bytes)),1400);
    if (n!=bytes) return {};
    vector<uint8_t> data(n);
    reader.ReadBytes(data);
    return decode_image(data);
}

static void transport_state(Session const& s, Track& t,SessionFields& fields) {
    auto playback = s.GetPlaybackInfo();
    if (!playback) return;
    t.playing=playback.PlaybackStatus()==Status::Playing;
    t.rate=1;
    if (auto rate=playback.PlaybackRate()) {
        double speed=rate.Value();
        if (std::isfinite(speed) && speed>0 && speed<=16) {
            t.rate=speed;fields.rateMilli=int(std::round(speed*1000));
        }
    }
    if (auto mode=playback.AutoRepeatMode()) { fields.repeat=t.repeat=int(mode.Value());t.repeatKnown=true; }
    if (auto shuffle=playback.IsShuffleActive()) { t.shuffle=shuffle.Value();fields.shuffle=int(t.shuffle); }
    auto ctrl=playback.Controls();
    if (!ctrl) return;
    t.caps = 0;
    if (ctrl.IsPlayPauseToggleEnabled() || (t.playing?ctrl.IsPauseEnabled():ctrl.IsPlayEnabled())) t.caps|=Toggle;
    if (ctrl.IsPreviousEnabled()) t.caps|=Previous;
    if (ctrl.IsNextEnabled()) t.caps|=Next;
    if (ctrl.IsPlaybackPositionEnabled()) {t.caps|=Seek;fields.seek=true;}
    if (ctrl.IsRepeatEnabled()) t.caps|=Repeat;
    if (ctrl.IsShuffleEnabled()) t.caps|=Shuffle;
}

static TimelineSample read_timeline(Session const& s) {
    auto data=s.GetTimelineProperties();
    if (!data) return {};
    const int64_t start=data.StartTime().count()/10000;
    const int64_t end=data.EndTime().count()/10000;
    const int64_t pos=data.Position().count()/10000;
    const auto stamp=data.LastUpdatedTime().time_since_epoch().count();
    TimelineSample sample{(pos>=start && pos-start<=INT_MAX)?int(pos-start):-1,
                          (end>start && end-start<=INT_MAX)?int(end-start):0,
                          winrt::clock::now().time_since_epoch().count()/10000-stamp/10000,stamp};
    if(!sample.duration && !start && sample.raw>=0)try {
        const auto limit=data.MaxSeekTime().count()/10000;
        if(!data.MinSeekTime().count() && limit>=1000 && limit<=24*60*60*1000 && limit>=sample.raw)
            sample.seekLimit=int(limit);
    } catch (...) { /* A missing seek range must not discard Position. */ }
    return sample;
}

static bool send(Session const& s, Request const& r, Track const& t) {
    auto info=s.GetPlaybackInfo();
    if (!info) return false;
    auto c=info.Controls();
    if (!c) return false;
    switch (r.control) {
        case Control::Toggle:
            if (info.PlaybackStatus()==Status::Playing && c.IsPauseEnabled())
                return wait_result(s.TryPauseAsync());
            if (info.PlaybackStatus()!=Status::Playing && c.IsPlayEnabled())
                return wait_result(s.TryPlayAsync());
            return c.IsPlayPauseToggleEnabled() && wait_result(s.TryTogglePlayPauseAsync());
        case Control::Next: return c.IsNextEnabled() && wait_result(s.TrySkipNextAsync());
        case Control::Previous: return c.IsPreviousEnabled() && wait_result(s.TrySkipPreviousAsync());
        case Control::Seek: {
            if (!c.IsPlaybackPositionEnabled() || t.duration<=0) return false;
            auto line=s.GetTimelineProperties();
            if (!line) return false;
            const auto start=line.StartTime().count();
            const auto end=line.EndTime().count();
            if (end<=start || end/10000-start/10000>INT_MAX) return false;
            int64_t pos=start+int64_t(clamp(r.value,0,t.duration))*10000;
            auto lo=line.MinSeekTime().count(), hi=line.MaxSeekTime().count();
            if (hi>lo) pos=clamp(pos,lo,hi);
            return wait_result(s.TryChangePlaybackPositionAsync(clamp(pos,start,end)));
        }
        case Control::Shuffle: return c.IsShuffleEnabled() && wait_result(s.TryChangeShuffleActiveAsync(r.value!=0));
        case Control::Repeat: return c.IsRepeatEnabled() && r.value>=0 && r.value<=2 &&
            wait_result(s.TryChangeAutoRepeatModeAsync(static_cast<Mode>(r.value)));
        default: return false;
    }
}

struct MediaService::Worker {
    std::thread thread;
    shared_ptr<Wake> wake=make_shared<Wake>();
    mutable std::mutex mutex;
    Options options;
    std::deque<Request> commands;
    shared_ptr<const MediaState> published=make_shared<MediaState>();
    MediaState state;
    Players desktop;
    PlaybackClock clock;
    ClockResume restart, reconnect;
    PlayerProcess cloudOwner;
    ActivityPulse pendingPulse;
    int pulseLastCue=0;
    wstring pulseSource,pulseIdentity;
    wstring hintSource, hintIdentity;
    int hintLength=0;
    int duration_for(Track const& next) {
        std::lock_guard lock(mutex);
        return hintLength && hintSource==next.source && hintIdentity==next.identity()?hintLength:0;
    }
    Tick readAt=0;
    Tick retryCoverAt=0;
    unsigned coverAttempts=0;
    void cover_retry(bool complete){
        retryCoverAt=0;
        if(complete){coverAttempts=0;return;}
        constexpr Tick delays[]={320,950,2100};
        if(coverAttempts<std::size(delays))retryCoverAt=ticks()+delays[coverAttempts++];
    }
    Manager manager{nullptr};
    Session active{nullptr};
    Manager::SessionsChanged_revoker sessionsChanged;
    Manager::CurrentSessionChanged_revoker currentChanged;
    Session::PlaybackInfoChanged_revoker playbackChanged;
    Session::TimelinePropertiesChanged_revoker timelineChanged;
    Session::MediaPropertiesChanged_revoker metadataChanged;

    void publish() {
        state.revision++;
        auto copy=make_shared<MediaState>(state);
        std::lock_guard lock(mutex);
        published=std::move(copy);
    }
    void notify(wstring value) {
        state.notice=std::move(value);
        state.notified=ticks();
    }
    void bind(Session const& session) {
        // Re-enumerating the manager discards COM objects and all seek state.
        // A short same-song gap need not discard a local lyric calibration.
        if(active && !state.track.title.empty())reconnect=ClockResume::capture(state.track,ticks());
        playbackChanged.revoke(); timelineChanged.revoke(); metadataChanged.revoke();
        cover_retry(true);
        clock={};
        active=session;
        if (!session) return;
        try {
            playbackChanged=session.PlaybackInfoChanged(winrt::auto_revoke,[w=wake](auto const&,auto const&) { w->signal(2); });
            timelineChanged=session.TimelinePropertiesChanged(winrt::auto_revoke,[w=wake](auto const&,auto const&) { w->signal(4); });
            metadataChanged=session.MediaPropertiesChanged(winrt::auto_revoke,[w=wake](auto const&,auto const&) { w->signal(8); });
        } catch (...) { /* bounded periodic reads cover players without notifications */ }
    }
    void disconnect() {
        bind(nullptr);
        sessionsChanged.revoke(); currentChanged.revoke(); manager=nullptr;
    }
    void connect() {
        manager=wait_result(Manager::RequestAsync(),4000);
        sessionsChanged=manager.SessionsChanged(winrt::auto_revoke,[w=wake](auto const&,auto const&) { w->signal(1); });
        currentChanged=manager.CurrentSessionChanged(winrt::auto_revoke,[w=wake](auto const&,auto const&) { w->signal(1); });
    }
    void update(Options const& config, uint32_t flags) {
        state.diagnosticSample={};state.fields={};
        vector<Source> items;
        vector<Session> controls;
        vector<const Track*> external;
        auto adapters=desktop.read();
        if (adapters->notified > state.notified) { state.notice=adapters->notice; state.notified=adapters->notified; }
        wstring current;
        std::map<wstring,int> seen;
        state.sessionCount=0;
        state.error=S_OK;
        try {
            if (!manager) connect();
            auto sessions=manager.GetSessions();
            auto selected=manager.GetCurrentSession();
            state.sessionCount=int(sessions.Size());
            for (auto const& s:sessions) {
                try {
                    const auto app=clean(s.SourceAppUserModelId().c_str(),512);
                    auto provider=describe(app);
                    if (!provider.music && !config.allowOther) continue;
                    auto info=s.GetPlaybackInfo();
                    if (!info) continue;
                    if(provider.name==L"MyPlayerGO") {
                        auto type=info.PlaybackType();
                        if(type && type.Value()==media::MediaPlaybackType::Video)continue;
                    }
                    bool playing=info.PlaybackStatus()==Status::Playing;
                    const auto base=L"smtc/"+lower(app);
                    int n=++seen[base];
                    const wstring suffix=n>1?L" · "+std::to_wstring(n):L"";
                    Source item{base+suffix,app,provider.name+suffix,playing,provider.browser,provider.music};
                    if (selected && selected==s) current=item.key;
                    items.push_back(item);
                    controls.push_back(s);
                    external.push_back(nullptr);
                } catch (...) { /* stale OS session, continue enumerating others */ }
            }
        } catch (winrt::hresult_error const& e) {
            state.error=e.code().value;
            disconnect();
        }
        for (auto const& t:adapters->tracks) {
            if((t.source==L"lx" && !config.lx) || (t.source==L"beefweb" && !config.beefweb) ||
               (t.source!=L"lx" && t.source!=L"beefweb" && !config.desktop))continue;
            const bool duplicate=std::any_of(items.begin(),items.end(),[&](Source const& i){return i.display==t.player;});
            if (duplicate && t.source.starts_with(L"title/")) continue;
            auto display=t.player;
            if(duplicate)display+=t.source==L"itunes"?L" · COM":L" · Remote";
            items.push_back({t.source,t.app,std::move(display),t.playing,false,true});
            controls.emplace_back(nullptr);
            external.push_back(&t);
        }
        int index=select_source(items,current,state.track.source,config);
        state.sources=std::move(items);
        state.pinned=config.pinned;
        state.status.clear();
        if (index<0) {
            desktop.observe({});
            if (active) bind(nullptr);
            if(SUCCEEDED(state.error)){reconnect={};cloudOwner={};} // the previous player went away
            clock={};
            state.track={};
            if(config.pinned==QQSessionPin)state.status=L"等待 QQ 音乐开启 SMTC 并播放歌曲";
            else if (!config.pinned.empty()) state.status=L"所选播放器已离线";
            else if (FAILED(state.error)) state.status=L"无法读取媒体会话 · "+format_error(state.error);
            else if (state.sessionCount) state.status=L"选择媒体源或在音乐软件中开启 SMTC";
            else state.status=L"等待播放器开始播放";
            return;
        }
        if (external[index]) {
            desktop.observe({});
            if (active) bind(nullptr);
            restart={};reconnect={};cloudOwner={};
            auto next=*external[index];
            const auto now=ticks();
            if(next.source.starts_with(L"title/")) {
                TimelineSample sample;
                if(next.sampled && next.sampled<=now)
                    sample={next.position,next.duration,int64_t(now-next.sampled),int64_t(next.sampled)};
                clock.apply(next,state.track,sample,nullptr,now,duration_for(next));
            } else clock={};
            state.track=std::move(next);
            return;
        }
        auto s=controls[index];
        auto const& item=state.sources[index];
        const bool cloud=config.desktop && item.display==L"网易云音乐";
        if(!cloud)cloudOwner={};
        const bool replaced=cloud && cloudOwner.replaced_by(adapters->cloudProcess);
        const bool changed=replaced || state.track.source!=item.key || !active || active!=s;
        if (changed) bind(s);
        // Even a surviving SMTC proxy may now belong to a new process.
        // Discard both old anchors and re-read that process's metadata.
        if(replaced){restart={};reconnect={};}
        Track next;
        next.source=item.key; next.app=item.app; next.player=item.display;
        next.playing=item.playing;
        if (!changed && state.track.source==item.key) {
            next.title=state.track.title; next.artist=state.track.artist;
            next.album=state.track.album; next.picture=state.track.picture;
        }
        transport_state(s,next,state.fields);
        bool retryCover=retryCoverAt && ticks()>=retryCoverAt;
        if(retryCover)retryCoverAt=0;
        if (changed || !readAt || next.title.empty() || retryCover || (flags&(8|16)) || ticks()-readAt>=7000) {
            bool loaded=false;
            try {
                auto props=wait_result(s.TryGetMediaPropertiesAsync());
                if (props) {
                    auto prev=next.identity();
                    next.title=clean(props.Title().c_str());
                    next.artist=clean(props.Artist().c_str());
                    next.album=clean(props.AlbumTitle().c_str());
                    wstring subtitle,albumArtist;
                    try { if(qq_smtc(next.source,next.app))subtitle=props.Subtitle().c_str(); } catch (...) {}
                    try { albumArtist=props.AlbumArtist().c_str(); } catch (...) {}
                    normalize_metadata(next,subtitle,albumArtist);
                    loaded=true;
                    const bool newTrack=prev!=next.identity();
                    if (newTrack || next.title.empty()){next.picture.reset();cover_retry(true);}
                    if (!next.title.empty() && (!next.picture || newTrack || (flags&8))) {
                        try { if (auto pic=thumbnail(props.Thumbnail())) next.picture=std::move(pic); }
                        catch (...) { /* display initials while artwork is unavailable */ }
                        // Some publishers expose text before the thumbnail stream is ready.
                        // Poll the same session only, with a finite budget and no UI-thread wait.
                        if(next.picture || !retryCoverAt)cover_retry(next.picture!=nullptr);
                    }
                    readAt=ticks();
                }
            } catch (...) {}
            if(!loaded) {
                if(retryCover)cover_retry(false);
                state.status=L"播放器暂未返回曲目信息";
                if(changed || !readAt || (flags&8)) {
                    next.title.clear();next.album.clear();next.artist.clear();next.picture.reset();
                }
            }
        }
        TimelineSample sample;
        try { sample=read_timeline(s); } catch (...) {}
        state.fields.timeline=sample;state.fields.readAt=ticks();
        if(next.player!=L"网易云音乐" && !qq_smtc(next.source,next.app))sample.seekLimit=0;
        sample.republished=!changed && (flags&8) && !next.title.empty();
        if(config.diagnostics)state.diagnosticSample=sample;
        // Advertise only the current native range to the desktop observer.
        // Otherwise a retained duration could prevent a new clock read.
        next.duration=sample.duration;
        if(!next.duration)next.caps&=~Seek;
        Track const* observed=nullptr;
        if(config.desktop && supports_favorite(next.player) && !next.title.empty()) {
            desktop.observe(next);
            if(auto const& r=adapters->observed; r && r->source==next.source && r->identity()==next.identity() &&
               (!r->sampled || ticks()-r->sampled<5500)) {
                next.desktopCaps=r->desktopCaps & ~next.caps;
                if(next.desktopCaps&Favorite)next.favorite=r->favorite;
                if(next.desktopCaps&Shuffle)next.shuffle=r->shuffle;
                if(next.desktopCaps&Repeat){next.repeat=r->repeat;next.repeatKnown=true;}
                observed=&*r;
            }
        } else desktop.observe({});
        const Tick now=ticks();
        // CloudMusic can briefly clear the title while updating its cover.
        // Do not display stale text, but retain a short-lived timing candidate.
        if(!changed && next.title.empty() && !state.track.title.empty())
            reconnect=ClockResume::capture(state.track,now);
        const int queueMs=config.desktop && config.cloudQueue && seen[L"smtc/"+lower(item.app)]==1 && adapters->queueDuration &&
            adapters->queueSource==next.source && adapters->queueIdentity==next.identity()?adapters->queueDuration:0;
        clock.apply(next,state.track,sample,observed,now,duration_for(next),queueMs);
        if((restart.at || reconnect.at || (flags&16)) && !next.title.empty()) {
            // Consume only once. A live range, a desktop clock, a different
            // track or an ambiguous second session always wins over a handoff.
            const bool only=std::count_if(state.sources.begin(),state.sources.end(),[&](Source const& source){
                return source.key.starts_with(L"smtc/") && source.app==next.app;
            })==1;
            if(only && !sample.duration && sample.raw<=0) {
                if(reconnect.at) {
                    // The desktop worker may still have a pre-restart snapshot.
                    // Recheck the previous owner before transferring its clock.
                    if(!cloudOwner.pid || cloudOwner.still_running())
                        reconnect.restore(next,now,ClockAnchor::Reconnect);
                } else if(config.desktop && restart.at)restart.restore(next,now,ClockAnchor::Restart);
                if((flags&16) && config.desktop && state.status.empty()) {
                    std::lock_guard lock(mutex);
                    if(next.source==pulseSource && next.identity()==pulseIdentity)
                        clock.on_activity(next,pendingPulse,now,pulseLastCue);
                }
            }
            restart={};reconnect={};
        }
        state.track=std::move(next);
    }

    void execute(Request const& r) {
        if (r.control==Control::Refresh) { disconnect(); readAt=0; return; }
        if (r.target.empty() || r.target!=state.track.source ||
            (!r.identity.empty() && r.identity!=state.track.identity())) {
            notify(L"媒体源或歌曲已更换，操作已取消");
            return;
        }
        if(r.control==Control::AlignLyrics) {
            // This only moves our estimated lyric clock. Never forward it to a player.
            const Tick now=ticks();
            const Tick delay=r.issuedAt && now>=r.issuedAt?now-r.issuedAt:0;
            int position=r.value;
            if(state.track.playing && delay<=5000)position=bounded_ms(int64_t(position)+int64_t(double(delay)*state.track.rate));
            notify(delay<=5000 && clock.align(state.track,position,now,r.manualDuration)?
                   L"本地歌词已对齐，播放器进度未变":L"播放器进度已更新，请重试");
            return;
        }
        int capability=1<<int(r.control);
        if(!(state.track.caps&capability)){notify(L"播放器未开放此操作");return;}
        if (!active || (state.track.desktopCaps&capability)) {
            desktop.queue(r,state.track);
            return;
        }
        try {
            if (!send(active,r,state.track)) notify(L"播放器不支持此操作");
            else {
                if(r.control==Control::Seek)clock.seek(r.value,ticks());
                wake->signal(r.control==Control::Next || r.control==Control::Previous ? 8 : 4);
            }
        } catch (...) {
            notify(L"播放器未响应，请重新连接");
            disconnect();
        }
    }
    void run() {
        try {
            winrt::init_apartment();
            uint32_t flags=1;
            while (!wake->stop) {
                Options config;
                std::deque<Request> pending;
                {
                    std::lock_guard lock(mutex);
                    config=options; pending.swap(commands);
                }
                try {
                    // Re-read song metadata on a command even when the
                    // client's SMTC change event has not arrived yet.
                    if(!pending.empty())readAt=0;
                    update(config,flags);
                    if (!pending.empty()) {
                        for (auto const& cmd:pending) {
                            if (wake->stop) break;
                            execute(cmd);
                        }
                    }
                } catch (...) {
                    disconnect();
                    state.track={};
                    state.error=E_FAIL;
                    state.status=L"媒体会话已断开，正在重连";
                }
                publish();
                if (!pending.empty()) readAt=0;
                unsigned delay=FAILED(state.error)?4500:(state.track.playing?950:1700);
                if(active && !state.track.title.empty() && clock.gaps && clock.gaps<=2)
                    delay=clock.gaps==1?200:600;
                if(retryCoverAt){
                    auto now=ticks();
                    delay=unsigned(min<Tick>(delay,retryCoverAt>now?retryCoverAt-now:1));
                }
                flags=wake->wait(delay);
            }
            disconnect();
            winrt::uninit_apartment();
        } catch (...) {
            state.error=E_FAIL; state.status=L"Windows 媒体服务不可用"; publish();
        }
    }
};

MediaService::MediaService():worker(std::make_unique<Worker>()) {}
MediaService::~MediaService(){close();}
void MediaService::start(Options const& config,ClockResume resume) {
    configure(config);
    if (!worker->thread.joinable()) {
        worker->restart=resume;
        worker->thread=std::thread([w=worker.get()] { w->run(); });
    }
}
void MediaService::configure(Options const& config) {
    worker->desktop.configure(config);
    { std::lock_guard lock(worker->mutex); worker->options=config; }
    worker->wake->signal(1);
}
void MediaService::duration_hint(Track const& track,int length) {
    auto id=track.identity();
    if(length && (id.empty() || (!track.source.starts_with(L"smtc/") && !track.source.starts_with(L"title/"))))return;
    {
        std::lock_guard lock(worker->mutex);
        if(!length && !worker->hintLength)return;
        if(worker->hintSource==track.source && worker->hintIdentity==id && worker->hintLength==length)return;
        worker->hintSource=track.source;worker->hintIdentity=std::move(id);
        worker->hintLength=length;
    }
    worker->wake->signal(4);
}
void MediaService::queue(Request r) {
    {
        std::lock_guard lock(worker->mutex);
        auto& q=worker->commands;
        if (r.control==Control::Seek && !q.empty() && q.back().control==Control::Seek) q.pop_back();
        if (q.size()<16) q.push_back(std::move(r));
    }
    worker->wake->signal();
}
void MediaService::activity(Track const& track,ActivityPulse pulse,int lastCue) {
    {
        std::lock_guard lock(worker->mutex);
        worker->pendingPulse=pulse;
        worker->pulseLastCue=lastCue;
        worker->pulseSource=track.source;worker->pulseIdentity=track.identity();
    }
    worker->wake->signal(16);
}
shared_ptr<const MediaState> MediaService::read() const {
    std::lock_guard lock(worker->mutex);
    return worker->published;
}
void MediaService::close() {
    worker->wake->finish();
    if (worker->thread.joinable()) worker->thread.join();
    worker->desktop.close();
}
} // namespace mb
