#include "diagnostics.hpp"
#include "xmb_build.h"
#include <bcrypt.h>
#include <psapi.h>
#include <sstream>
#include <stdexcept>

namespace mb::diag {
namespace {
struct Cause { const char* name;PCWSTR title; };
constexpr Cause causes[]={
    {"lyric_mismatch",L"用户标记歌词错位"},{"missing_clock",L"播放器时间轴缺失"},
    {"estimated_loop",L"未上报循环，已推算回卷"},{"stuck_at_end",L"播放进度停在曲尾"},
    {"slow_lyrics",L"歌词加载缓慢"},{"media_timeout",L"媒体会话长时间未响应"},
    {"slow_frame",L"绘制耗时过长"},{"draw_failed",L"窗口绘制失败"},
    {"ui_stall",L"界面卡顿"},{"high_cpu",L"进程 CPU 持续偏高"},
    {"high_memory",L"进程内存偏高"},{"gui_handles",L"图形句柄过多"},
    {"past_last_cue",L"缺少时长且已超出末句"},{"audio_gap",L"本地估时已扣除音频中断"}
};
static_assert(std::size(causes)==size_t(Fault::Count));
using Key=std::array<UCHAR,32>;

// A fresh key per enabled session permits equality checks inside a report
// without exporting a persistent track ID, a filename or any lyric text.
class Digest {
    BCRYPT_HASH_HANDLE hash=nullptr;
    void bytes(const void* data,size_t n) {
        if(n>MAXDWORD || (n && BCryptHashData(hash,(PUCHAR)data,ULONG(n),0)<0))throw std::runtime_error("hash");
    }
public:
    explicit Digest(Key const& key) {
        if(BCryptCreateHash(BCRYPT_HMAC_SHA256_ALG_HANDLE,&hash,nullptr,0,(PUCHAR)key.data(),ULONG(key.size()),0)<0)
            throw std::runtime_error("hash");
    }
    Digest(const Digest&)=delete;
    ~Digest(){if(hash)BCryptDestroyHash(hash);}
    void add(int n){bytes(&n,sizeof(n));}
    void add(wstring_view text){add(int(text.size()));bytes(text.data(),text.size()*sizeof(wchar_t));}
    string finish() {
        Key digest{};
        if(BCryptFinishHash(hash,digest.data(),ULONG(digest.size()),0)<0)throw std::runtime_error("hash");
        constexpr auto hex="0123456789abcdef";
        string out;
        for(auto byte:digest){out+=hex[byte>>4];out+=hex[byte&15];}
        return out;
    }
};
string track_hash(Key const& key,wstring_view track) {
    if(track.empty())return "-";
    Digest hash(key);hash.add(L"track-v1");hash.add(track);
    return hash.finish();
}
string lyric_hash(Key const& key,shared_ptr<const Lyrics> const& lyrics) {
    if(!lyrics || lyrics->lines.empty())return "-";
    Digest hash(key);
    hash.add(L"lyrics-v1");hash.add(lyrics->timed);hash.add(lyrics->offset);hash.add(lyrics->declaredDuration);
    for(auto const& line:lyrics->lines) {
        hash.add(line.start);hash.add(line.end);
        hash.add(line.text);hash.add(line.translation);hash.add(line.roman);hash.add(int(line.words.size()));
        for(auto const& part:line.words){hash.add(part.start);hash.add(part.end);hash.add(part.offset);hash.add(part.length);}
    }
    return hash.finish();
}

string machine_field(PCWSTR path,PCWSTR field) {
    wchar_t value[96]{};DWORD size=sizeof(value);
    if(RegGetValueW(HKEY_LOCAL_MACHINE,path,field,RRF_RT_REG_SZ,nullptr,value,&size)!=ERROR_SUCCESS)return "-";
    wstring text=trim(value);
    if(text.empty() || text.size()>80 || text.find_first_of(L"\\/:@=\r\n\t")!=wstring::npos)return "-";
    for(wchar_t c:text)if(c<32 || c==127)return "-";
    return utf8(text);
}
void environment(std::ostream& out) {
    constexpr auto bios=L"HARDWARE\\DESCRIPTION\\System\\BIOS";
    constexpr auto os=L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    MEMORYSTATUSEX mem{sizeof(mem)};GlobalMemoryStatusEx(&mem);
    out<<"app="<<utf8(XMB_VERSION)<<" windows_x64="<<machine_field(os,L"CurrentBuildNumber")
       <<" logical_cpu="<<GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)<<" ram_gib="<<((mem.ullTotalPhys+(1ull<<29))>>30)<<"\n"
       <<"manufacturer="<<machine_field(bios,L"SystemManufacturer")<<"\nmodel="<<machine_field(bios,L"SystemProductName")<<"\n";
}
uint64_t time_value(FILETIME time){return uint64_t(time.dwHighDateTime)<<32|time.dwLowDateTime;}
struct Meter {
    Tick last=0;
    uint64_t cpu=0;
    Usage usage;
    void sample(Tick now) {
        auto process=GetCurrentProcess();
        FILETIME created{},exit{},kernel{},user{};
        if(GetProcessTimes(process,&created,&exit,&kernel,&user)) {
            auto current=time_value(kernel)+time_value(user);
            if(last && now>last && current>=cpu)usage.cpu=bounded_ms((current-cpu)/(now-last)/100);
            cpu=current;
        }
        PROCESS_MEMORY_COUNTERS_EX mem{};
        if(K32GetProcessMemoryInfo(process,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&mem),sizeof(mem))) {
            usage.privateMiB=int(mem.PrivateUsage>>20);usage.workingMiB=int(mem.WorkingSetSize>>20);
        }
        usage.gdi=int(GetGuiResources(process,GR_GDIOBJECTS));usage.user=int(GetGuiResources(process,GR_USEROBJECTS));
        last=now;
    }
};
const char* player(Track const& t) {
    if(t.source.empty())return "none";
    if(t.player.starts_with(L"网易云音乐"))return "netease";
    if(t.player.starts_with(L"QQ 音乐"))return "qq";
    if(t.player==L"Spotify")return "spotify";
    return t.source.starts_with(L"smtc/")?"other_smtc":"other_desktop";
}
const char* provider(Frame const& f) {
    if(!f.lyrics)return "none";
    if(f.plugin)return "spw";
    if(f.localFile)return "local";
    auto const& source=f.lyrics->source;
    if(source.starts_with(L"网易云"))return "netease";
    if(source.starts_with(L"QQ"))return "qq";
    if(source.starts_with(L"LRCLIB"))return "lrclib";
    return "other";
}
struct Point {
    Tick at=0;
    int raw=-1,duration=0,age=-1,position=0,length=0,lyric=0,row=-1;
    bool playing=false,republished=false;
};
struct Snapshot {
    Key key{};
    wstring previous,current;
    shared_ptr<const Lyrics> lyrics;
    std::shared_future<string> previousDigest;
    std::string_view source="none";
    const char* lyricSource="none";
    DurationSource lengthSource=DurationSource::Player;
    int repeat=-1,offset=0,dpi=96,rate=1000,seekLimit=0;
    bool local=false,uncertain=false;
    ClockAnchor anchor=ClockAnchor::None;
    Tick anchoredAt=0;
    Tick gapAt=0;
    unsigned gapMs=0;
    int cycleMs=0;
    unsigned loops=0,switches=0;
    Tick changed=0,now=0;
    Usage usage;
    std::deque<Point> history;
    Point latest{};
    ~Snapshot(){SecureZeroMemory(key.data(),key.size());}

    string format(Fault reason,Tick elapsed,int view) const {
        std::ostringstream out;
        out<<"XMediaBar diagnostic v1\n"<<"event="<<causes[int(reason)].name<<" elapsed_ms="<<elapsed<<" view="<<view<<"\n";
        environment(out);
        out<<"dpi="<<dpi<<" cpu_pct_one_core="<<usage.cpu<<" private_mib="<<usage.privateMiB
           <<" working_mib="<<usage.workingMiB<<" gdi="<<usage.gdi<<" user="<<usage.user<<"\n";
        out<<"player="<<source<<" lyric_provider="<<lyricSource<<" changes="<<switches
           <<" since_change_ms="<<(changed?now-changed:0)<<"\n";
        out<<"track_hmac_sha256="<<track_hash(key,current)<<"\nlyrics_hmac_sha256="<<lyric_hash(key,lyrics)<<"\n";
        if(!previous.empty())out<<"previous_track_hmac_sha256="<<track_hash(key,previous)
                                <<"\nprevious_lyrics_hmac_sha256="<<(previousDigest.valid()?previousDigest.get():"-")<<"\n";
        constexpr const char* duration[]={"player","desktop","metadata","seek_limit","observed_cycle","manual","netease_queue"};
        static_assert(std::size(duration)==size_t(DurationSource::NetEaseQueue)+1);
        out<<"duration_source="<<(latest.length?duration[int(lengthSource)]:"unknown")<<" seek_limit_ms="<<seekLimit<<" local_clock="<<local
           <<" repeat="<<repeat<<" estimated_loops="<<loops<<" rate_x1000="<<rate<<"\n";
        constexpr const char* anchors[]={"none","joined","track_change","player","desktop","replay","manual","restart","reconnect","audio_cycle","cycle_candidate"};
        static_assert(std::size(anchors)==size_t(ClockAnchor::CycleCandidate)+1);
        out<<"clock_anchor="<<anchors[int(anchor)]<<" anchor_age_ms="<<(anchoredAt && now>=anchoredAt?now-anchoredAt:0)
           <<" uncertain_start="<<uncertain<<" cycle_ms="<<cycleMs<<"\n";
        if(gapMs)out<<"audio_gap_ms="<<gapMs<<" gap_age_ms="<<(now-gapAt)<<"\n";
        out<<"offset_ms="<<offset<<" file_offset_ms="<<(lyrics?lyrics->offset:0)
           <<" lines="<<(lyrics?lyrics->lines.size():0)<<" timed="<<(lyrics && lyrics->timed)
           <<" last_cue_ms="<<(lyrics?lyrics->cycle_cue():0)<<"\n";
        out<<"ago_ms raw_ms end_ms age_ms pos_ms length_ms lyric_ms row playing republished\n";
        auto row=[&](Point const& p){out<<now-p.at<<' '<<p.raw<<' '<<p.duration<<' '<<p.age<<' '<<p.position<<' '
            <<p.length<<' '<<p.lyric<<' '<<p.row<<' '<<p.playing<<' '<<p.republished<<"\n";};
        for(auto const& p:history)if(p.at!=latest.at)row(p);
        row(latest);
        return out.str();
    }
};
}
PCWSTR label(Fault reason){return unsigned(reason)<std::size(causes)?causes[int(reason)].title:L"未知记录";}
Fault Usage::pressure() const {
    if(gdi>=8000 || user>=8000)return Fault::GuiHandles;
    if(privateMiB>=512)return Fault::HighMemory;
    if(cpu>=85)return Fault::HighCpu;
    return Fault::Count;
}
struct Recorder::Session {
    fs::path root;
    Snapshot data;
    Meter meter;
    std::array<Tick,size_t(Fault::Count)> last{};
    Tick endSince=0,missingSince=0,waitingSince=0,published=0,since=0;
    uint64_t revision=0;
    Fault pressure=Fault::Count;
    bool missingReported=false,slowReported=false,pastReported=false;
    std::shared_future<string> hashing;
    void remember_previous() {
        data.previous=std::move(data.current);
        data.previousDigest={};
        // Release the previous document as soon as its digest is available.
        // Never block the UI or queue a playlist while tracks change rapidly.
        if(!data.lyrics || (hashing.valid() && hashing.wait_for(0s)!=std::future_status::ready))return;
        try {
            hashing=std::async(std::launch::async,[key=data.key,doc=std::move(data.lyrics)]() mutable {
                string digest="-";
                try { digest=lyric_hash(key,doc); } catch(...) {}
                SecureZeroMemory(key.data(),key.size());
                doc.reset();
                return digest;
            }).share();
            data.previousDigest=hashing;
        } catch(...) {}
    }
};

Recorder::Recorder()=default;
Recorder::~Recorder(){stop();}
bool Recorder::start(fs::path const& root) try {
    stop();
    if(!root.is_absolute())return false;
    auto s=std::make_unique<Session>();
    s->root=root;
    auto& key=s->data.key;
    if(BCryptGenRandom(nullptr,key.data(),ULONG(key.size()),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0)return false;
    session=std::move(s);
    return true;
} catch(...){return false;}
void Recorder::stop() {
    session.reset();
    result(true);
}
std::optional<bool> Recorder::result(bool wait) try {
    if(!pending.valid() || (!wait && pending.wait_for(0s)!=std::future_status::ready))return {};
    return pending.get();
} catch(...){return false;}

bool Recorder::report(Fault reason,Tick elapsed,int view) try {
    if(!session || unsigned(reason)>=size_t(Fault::Count) || pending.valid())return false;
    auto& s=*session;auto& data=s.data;
    auto& last=s.last[size_t(reason)];
    if(reason==Fault::LyricMismatch) {
        if(data.current.empty())return false;
    } else if(last && data.now<last+60000)return false;
    last=data.now;
    pending=std::async(std::launch::async,[root=s.root,data,reason,elapsed,view]{
        return save(root,reason,data.format(reason,elapsed,view));
    });
    return true;
} catch(...){return false;}

void Recorder::observe(Frame const& f) {
    if(!session)return;
    auto& s=*session;auto& d=s.data;
    auto const& t=f.track;
    const Tick now=f.now;
    if(!s.since)s.since=now;
    const bool gap=t.gapAt>=s.since && t.gapAt<=now && t.gapMs>0 && t.localClock;
    const bool corrected=gap && t.gapAt!=d.gapAt && now-t.gapAt<=6000;
    d.gapAt=gap?t.gapAt:0;
    d.gapMs=gap?t.gapMs:0;
    bool changed=d.current!=f.identity || d.source!=player(t);
    if(changed) {
        if(!d.current.empty())s.remember_previous();
        if(!d.previous.empty() && !f.identity.empty())++d.switches;
        d.current=f.identity;d.changed=now;d.source=player(t);d.loops=t.estimatedLoops;
        d.history.clear();
        s.missingSince=s.waitingSince=s.endSince=0;s.missingReported=s.slowReported=s.pastReported=false;
        s.published=now;
    }
    if(f.identity.empty() && d.changed && now>=d.changed+10000){
        d.previous.clear();d.previousDigest={};
    }
    d.now=now;
    if(s.revision!=f.revision){s.revision=f.revision;s.published=now;}
    const bool loop=t.estimatedLoops>d.loops;
    d.loops=t.estimatedLoops;
    d.repeat=(t.repeatKnown || t.repeat || (t.caps&Repeat))?t.repeat:-1;
    d.rate=int(clamp(t.rate,0.,16.)*1000);
    d.lyrics=f.lyrics;d.lyricSource=provider(f);
    d.offset=f.offset;d.dpi=f.dpi;d.lengthSource=t.durationSource;d.local=t.localClock;
    d.anchor=t.anchor;d.anchoredAt=t.anchoredAt;d.uncertain=t.uncertainStart;
    d.cycleMs=t.cycleMs;
    auto const& m=f.timeline;
    d.seekLimit=m.seekLimit;
    // Keep only the last few seconds of numbers in RAM, never a play log.
    Point point{now,m.raw,m.duration,m.age>=0 && m.age<=86400000?int(m.age):-1,
        f.position,t.duration,f.lyricTime,f.row,t.playing,m.republished};
    if(d.history.empty() || loop || now>=d.history.back().at+1000 || d.history.back().playing!=t.playing ||
       (m.republished && !d.history.back().republished)) {
        d.history.push_back(point);
        if(d.history.size()>10)d.history.pop_front();
    }
    d.latest=point;
    if(!s.meter.last || now>=s.meter.last+5000) {
        s.meter.sample(now);d.usage=s.meter.usage;
        auto pressure=d.usage.pressure();
        if(pressure!=Fault::Count && pressure==s.pressure)report(pressure);
        s.pressure=pressure;
    }
    const bool playing=t.playing && !f.preview && !f.plugin && !f.identity.empty();
    auto sustained=[now](bool bad,Tick& start,Tick limit){
        if(!bad){start=0;return false;}
        if(!start)start=now;
        return now-start>=limit;
    };
    if(corrected && playing)report(Fault::AudioGap,t.gapMs);
    if(loop && playing)report(Fault::InferredLoop);
    if(sustained(playing && t.duration>0 && f.position>=t.duration,s.endSince,3500))
        report(Fault::AtEnd,now-s.endSince);
    if(playing && s.published && now>=s.published+8000)report(Fault::MediaTimeout,now-s.published);
    if(!f.waiting)s.slowReported=false;
    if(sustained(f.waiting && !f.identity.empty(),s.waitingSince,6000) && !s.slowReported)
        s.slowReported=report(Fault::SlowLyrics,now-s.waitingSince);
    if(!t.localClock)s.missingReported=false;
    if(sustained(playing && t.localClock && m.raw<=0 && !m.duration,s.missingSince,8000) && !s.missingReported)
        s.missingReported=report(Fault::MissingClock,now-s.missingSince);
    if(!f.preview && !f.plugin) {
        if(!f.lyrics || !f.lyrics->past_local_lyrics(t,f.lyricTime))s.pastReported=false;
        else if(playing && !s.pastReported)
            s.pastReported=report(Fault::PastLastCue,Tick(f.lyricTime-f.lyrics->cycle_cue()));
    }
}
}
