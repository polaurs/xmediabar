#include "diagnostics.hpp"
#include <cstdio>

using namespace mb;
using namespace mb::diag;
static int checks=0;
#define CHECK(c) do { ++checks; if(!(c)) { std::fprintf(stderr,"diagnostic test %d: %s\n",__LINE__,#c); return 1; } } while(0)

static string field(string const& text,string const& key) {
    auto start=text.find("\n"+key+"=");
    if(start==text.npos)return {};
    start+=key.size()+2;
    return text.substr(start,text.find('\n',start)-start);
}
static string latest(fs::path const& root) {
    auto index=list(root);
    return index.files.empty()?string{}:read(root,index.files.front());
}
int main() try {
    const auto root=exe_path().parent_path()/(L"diag-test-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(ticks()));
    const auto dir=root/L"diagnostics";
    CHECK(!fs::exists(root));
    auto doc=make_shared<Lyrics>();
    doc->source=L"C:\\PrivateFolder\\PrivateSong.lrc";
    doc->lines.push_back({0,4900,L"PrivateWords",L"PrivateTranslation",L"PrivateRoman",{{0,2300,0,5}}});
    Track t;
    t.title=L"PrivateTitle";t.artist=L"PrivateArtist";t.album=L"PrivateAlbum";
    t.app=L"C:\\SecretApps\\PrivateProfile.exe";t.source=L"smtc/PrivateApp";t.player=L"PrivateUser";
    t.playing=true;t.duration=205000;
    Recorder r;
    Tick now=500;
    uint64_t rev=1;
    auto frame=[&](int pos,bool waiting=false,bool preview=false,bool plugin=false,bool stale=false){
        if(!stale)++rev;
        auto id=t.identity();
        TimelineSample sample=t.localClock?TimelineSample{0,0,INT64_MAX,0}:TimelineSample{pos,t.duration,0,int64_t(rev)};
        r.observe({now,rev,id,t,waiting?nullptr:doc,sample,pos,pos+80,2,80,144,waiting,preview,plugin,false});
    };
    auto flush=[&](){return r.result(true).value_or(false);};
    CHECK(!r.enabled() && !r.start({}) && !r.start(L"relative"));
    frame(205000);
    CHECK(!r.report(Fault::LyricMismatch) && !r.report(Fault::UiStall,500));
    CHECK(!fs::exists(root) && !list(root).error && list(root).files.empty() && !fs::exists(root));
    CHECK(r.start(root) && r.enabled());
    // Normal track changes and confirmed repeat-one wraps are never events.
    t.repeatKnown=true;t.repeat=1;
    for(int i=0;i<130;i++){
        if(i==80)t.title=L"PrivateTitleB";
        frame((i*5000)%205000);
        now+=5000;
    }
    CHECK(!r.result(true).has_value() && !fs::exists(dir));
    CHECK(r.report(Fault::LyricMismatch) && flush());
    auto first=latest(root);
    CHECK(!first.empty() && first.find("event=lyric_mismatch")!=first.npos);
    CHECK(first.find("Private")==first.npos && first.find("SecretApps")==first.npos && first.find("C:\\")==first.npos);
    CHECK(first.find(utf8(t.identity()))==first.npos && first.find("changes=1")!=first.npos);
    CHECK(first.find("model=")!=first.npos && first.find("private_mib=")!=first.npos && first.find("dpi=144")!=first.npos);
    auto hash=field(first,"track_hmac_sha256"),words=field(first,"lyrics_hmac_sha256");
    CHECK(hash.size()==64 && words.size()==64 && hash!=words && field(first,"previous_track_hmac_sha256")!=hash);
    CHECK(field(first,"previous_lyrics_hmac_sha256")==words);
    CHECK(r.report(Fault::SlowFrame,311,4) && flush());
    CHECK(!r.report(Fault::SlowFrame,921,4)); // rate limit one category, not other categories
    auto second=latest(root);
    CHECK(second.find("event=slow_frame elapsed_ms=311 view=4")!=second.npos);
    CHECK(field(second,"track_hmac_sha256")==hash && field(second,"lyrics_hmac_sha256")==words);
    doc=make_shared<Lyrics>(*doc);doc->lines[0].words[0].end++;
    frame(43000);
    CHECK(r.report(Fault::DrawFailed,80,1) && flush());
    CHECK(field(latest(root),"lyrics_hmac_sha256")!=words);
    CHECK(field(latest(root),"track_hmac_sha256")==hash);
    r.stop();
    CHECK(!r.enabled() && !r.report(Fault::DrawFailed));
    CHECK(list(root).files.size()==3);
    CHECK(r.start(root));
    frame(0);CHECK(r.report(Fault::LyricMismatch) && flush());
    CHECK(field(latest(root),"track_hmac_sha256")!=hash); // keys don't persist
    t.title.clear();frame(0);
    CHECK(!r.report(Fault::LyricMismatch));
    t.title=L"PrivateTitle";t.localClock=true;t.repeat=0;t.repeatKnown=false;
    t.player=L"网易云音乐";
    t.anchor=ClockAnchor::Joined;t.anchoredAt=now;t.uncertainStart=true;
    frame(0);now+=7999;frame(7999);
    CHECK(!r.result(true).has_value());
    now+=1;frame(8000);
    CHECK(flush() && latest(root).find("event=missing_clock")!=string::npos);
    CHECK(latest(root).find("clock_anchor=joined anchor_age_ms=8000 uncertain_start=1")!=string::npos);
    now+=62000;frame(70000);
    CHECK(!r.result(true).has_value());
    t.anchor=ClockAnchor::Restart;t.anchoredAt=now;t.uncertainStart=false;
    ++t.estimatedLoops;now+=135400;frame(400);
    CHECK(flush() && latest(root).find("event=estimated_loop")!=string::npos);
    CHECK(latest(root).find("clock_anchor=restart anchor_age_ms=135400 uncertain_start=0")!=string::npos);
    t.localClock=false;
    now+=1000;frame(205000,false,true);
    now+=4600;frame(205000,false,true);
    CHECK(!r.result(true).has_value()); // intentional seek preview
    now+=1000;frame(205000);
    now+=3600;frame(205000);
    CHECK(flush() && latest(root).find("event=stuck_at_end")!=string::npos);
    now+=500;frame(0,true);
    now+=6400;frame(6400,true);
    CHECK(flush() && latest(root).find("event=slow_lyrics")!=string::npos);
    now+=9500;frame(15900,false,false,false,true);
    CHECK(flush() && latest(root).find("event=media_timeout")!=string::npos);
    Usage u;
    CHECK(u.pressure()==Fault::Count);
    u.cpu=92;CHECK(u.pressure()==Fault::HighCpu);
    u.privateMiB=720;CHECK(u.pressure()==Fault::HighMemory);
    u.gdi=8070;CHECK(u.pressure()==Fault::GuiHandles);
    r.stop();
    auto index=list(root);
    CHECK(!index.error && index.files.size()==9 && index.bytes<budget);
    CHECK(clear(root) && list(root).files.empty());

    // A late attach with no duration should leave one numeric snapshot when
    // playback runs past the timed lyrics, even without an unrelated slow frame.
    t.duration=0;t.localClock=true;t.uncertainStart=true;t.anchor=ClockAnchor::Joined;
    doc=make_shared<Lyrics>(*doc);
    for(int at:{60000,190000,232900})doc->lines.push_back({at,at+5000,L"PrivateWords"});
    CHECK(r.start(root));frame(1000);now+=9000;frame(10000);
    CHECK(flush() && clear(root));
    now+=267819;frame(277819);
    CHECK(!r.result(true).has_value());
    now+=1;frame(277820,false,true);
    CHECK(!r.result(true).has_value());
    now+=1;frame(277821,false,false,true);
    CHECK(!r.result(true).has_value());
    now+=1;frame(277822);
    CHECK(flush() && latest(root).find("event=past_last_cue elapsed_ms=45002")!=string::npos);
    CHECK(latest(root).find("last_cue_ms=232900")!=string::npos && latest(root).find("Private")==string::npos);
    now+=371000;frame(648516);
    CHECK(!r.result(true).has_value() && list(root).files.size()==1);
    t.anchor=ClockAnchor::CycleCandidate;t.cycleMs=259797;now+=250;frame(300);
    CHECK(r.report(Fault::LyricMismatch) && flush());
    CHECK(latest(root).find("clock_anchor=cycle_candidate")!=string::npos &&
          latest(root).find("uncertain_start=1 cycle_ms=259797")!=string::npos);
    t.duration=259640;t.durationSource=DurationSource::NetEaseQueue;
    t.anchor=ClockAnchor::AudioCycle;t.uncertainStart=false;now+=1200;frame(1500);
    CHECK(r.report(Fault::LyricMismatch) && flush());
    auto aligned=latest(root);
    CHECK(aligned.find("duration_source=netease_queue")!=string::npos &&
          aligned.find("clock_anchor=audio_cycle")!=string::npos &&
          aligned.find("uncertain_start=0")!=string::npos &&
          aligned.find("Private")==string::npos && aligned.find("playingList")==string::npos);
    now+=62000;t.gapAt=now-220;t.gapMs=3200;frame(60300);
    CHECK(flush() && latest(root).find("event=audio_gap elapsed_ms=3200")!=string::npos);
    CHECK(latest(root).find("audio_gap_ms=3200 gap_age_ms=220")!=string::npos);
    CHECK(latest(root).find("Private")==string::npos);
    now+=61000;frame(121300);
    CHECK(!r.result(true).has_value());
    r.stop();CHECK(clear(root));
    CHECK(r.start(root));frame(121300);
    CHECK(!r.result(true).has_value() && r.report(Fault::LyricMismatch) && flush());
    CHECK(latest(root).find("audio_gap_ms=")==string::npos); // no backfill on opt-in
    r.stop();CHECK(clear(root));

    // Exactly the configured decimal byte ceiling. No temporary duplicate
    // and no deletion of files outside the application-owned name pattern.
    CHECK(!save(root,Fault::Count,first) && !save(root,Fault::SlowFrame,"raw text"));
    CHECK(!save(root,Fault::UiStall,"XMediaBar diagnostic v1\n"+string(maxReport,'0')+"\n"));
    auto foreign=dir/L"keep.txt";
    CHECK(write_atomic(foreign,"unrelated"));
    fs::resize_file(foreign,budget-first.size()-second.size());
    CHECK(save(root,Fault::LyricMismatch,first) && save(root,Fault::SlowFrame,second));
    index=list(root);
    CHECK(index.bytes==budget && index.files.size()==2 && latest(root)==second);
    CHECK(save(root,Fault::UiStall,first));
    auto rotated=list(root);
    CHECK(rotated.bytes<=budget && rotated.files.size()==2 && latest(root)==first);
    CHECK(read(root,index.files.back()).empty() && read(root,index.files.front())==second);
    auto out=root/L"selected.txt";
    CHECK(!export_text(root,dir/L"copy.txt",first) && !export_text(root,root/L"bad.log",first));
    CHECK(export_text(root,out,first) && !export_text(root,out,second));
    auto bytes=read_file(out);
    CHECK(string(bytes.begin(),bytes.end())==first);
    CHECK(clear(root) && fs::exists(foreign) && fs::exists(out));
    fs::resize_file(foreign,budget);
    CHECK(!save(root,Fault::UiStall,first) && list(root).bytes==budget);
    fs::remove(foreign);
    CHECK(save(root,Fault::LyricMismatch,first));
    auto file=list(root).files.front();
    auto managed=fs::directory_iterator(dir)->path();
    auto alias=root/L"alias.txt";
    std::error_code error;
    fs::create_hard_link(managed,alias,error);
    if(!error){
        CHECK(read(root,file).empty());
        fs::remove(alias);
    } else {
        CHECK(error.value()==ERROR_ACCESS_DENIED || error.value()==ERROR_NOT_SUPPORTED);
        std::puts("Hard-link fixture unavailable on this volume or sandbox.");
    }
    CHECK(read(root,file)==first);
    CHECK(clear(root));
    fs::remove(out);fs::remove(dir);fs::remove(root);
    std::printf("Local diagnostics: %d checks passed (opt-in, anomaly detection, HMAC, retention, export and clear)\n",checks);
    return 0;
} catch(std::exception const& e) {
    std::fprintf(stderr,"diagnostic test failed after %d checks: %s\n",checks,e.what());
    return 2;
}
