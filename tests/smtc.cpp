// Interactive-desktop integration test. Never send to an existing player.
// A temporary local window advertises a synthetic, silent, uniquely named session.
#include "common.hpp"
#include "players.hpp"
#include <shellapi.h>
#include <shobjidl.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Storage.Streams.h>
#include <SystemMediaTransportControlsInterop.h>
#include <cstdio>

namespace wm=winrt::Windows::Media;
namespace ws=winrt::Windows::Storage::Streams;
namespace wf=winrt::Windows::Foundation;
using SMTC=wm::SystemMediaTransportControls;
using Button=wm::SystemMediaTransportControlsButton;
using namespace mb;

// In this suite there must be no fallback other than the synthetic session.
namespace mb {
struct Players::Worker {};
Players::Players()=default;
Players::~Players()=default;
void Players::configure(Options const&) {}
void Players::observe(Track const&) {}
void Players::queue(Request const&,Track const&) { std::abort(); }
shared_ptr<const DesktopState> Players::read() const { return make_shared<DesktopState>(); }
void Players::close() {}
bool supports_favorite(wstring_view) { return false; }
}

template<class P> static bool pump(P pred, DWORD timeout=5000) {
    Tick start=ticks();
    do {
        MSG msg{};
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        if (pred()) return true;
        Sleep(20);
    } while (ticks()-start<timeout);
    return false;
}

static int test(SMTC const& s, bool passive, ws::RandomAccessStreamReference const& deferred=nullptr, bool lateControls=false) {
    Options opts;
    opts.allowOther=true; opts.desktop=false; opts.pinned=L"test-not-selected";
    MediaService client;
    client.start(opts);
    if (!pump([&] { return client.read()->revision>0; })) return 2;
    auto st=client.read();
    std::printf("GSMTC %08x sessions=%d\n",unsigned(st->error),st->sessionCount);
    if (FAILED(st->error)) return 3;
    if (passive) return 0;
    auto received=std::make_shared<std::atomic<int>>(-1);
    auto seek=std::make_shared<std::atomic<int>>(-1);
    auto rb=s.ButtonPressed(winrt::auto_revoke,[received](auto const&,auto const& args) { received->store(int(args.Button())); });
    SMTC::PlaybackPositionChangeRequested_revoker rs;
    auto enableSeek=[&]{
        rs=s.PlaybackPositionChangeRequested(winrt::auto_revoke,[seek](auto const&,auto const& args) {
            seek->store(int(args.RequestedPlaybackPosition().count()/10000));
        });
    };
    if(!lateControls)enableSeek();
    auto mode=std::make_shared<std::atomic<int>>(-1);
    auto shuffled=std::make_shared<std::atomic<int>>(-1);
    auto rm=s.AutoRepeatModeChangeRequested(winrt::auto_revoke,[mode](auto const&,auto const& args) { mode->store(int(args.RequestedAutoRepeatMode())); });
    auto rh=s.ShuffleEnabledChangeRequested(winrt::auto_revoke,[shuffled](auto const&,auto const& args) { shuffled->store(int(args.RequestedShuffleEnabled())); });
    s.AutoRepeatMode(wm::MediaPlaybackAutoRepeatMode::None);
    s.ShuffleEnabled(false);
    auto isFixture=[&](Source const& item) {
        auto id=lower(item.app);
        return id==(deferred?L"xmediabar.test.lateimage":lateControls?L"xmediabar.test.latecontrols":L"xmediabar.test.fixture") ||
               id.ends_with(L"\\xmbfixture.exe") || id==L"xmbfixture.exe";
    };
    wstring key;
    if (!pump([&] {
        auto state=client.read();
        for(auto const& item:state->sources) if (isFixture(item)) { key=item.key; return true; }
        return false;
    })) return 4;
    opts.pinned=key;
    client.configure(opts);
    if (!pump([&] {
        const auto t=client.read()->track;
        return t.source==key && t.title==L"XMB fixture 金" && t.artist==L"Test only";
    })) return 5;
    auto t=client.read()->track;
    if(lateControls){
        if(t.caps&Seek)return 26;
        enableSeek();
    }
    if(deferred){
        auto revision=client.read()->revision;
        if(t.picture || !pump([&]{return client.read()->revision>revision;},1400))return 24;
        if(client.read()->track.picture)return 25;
        // The first two metadata snapshots have no image. The publisher
        // supplies one for the same track, with no title/artist change.
        auto display=s.DisplayUpdater();
        display.Thumbnail(deferred);
        display.Update();
    }
    // The system can publish the control flags after the title, timeline
    // and image. Require every capability that will actually be exercised,
    // in one snapshot of the same session and recording, within five seconds.
    constexpr int expected=Toggle|Next|Previous|Seek|Repeat|Shuffle;
    auto ready=[](Track const& current){
        return current.picture && current.duration==180000 && current.position==12000 &&
               (current.caps&expected)==expected;
    };
    if(!ready(t)){
        auto start=ticks();
        auto initial=t.caps;
        bool found=pump([&]{
            const auto current=client.read()->track;
            if(current.source!=key || current.identity()!=t.identity())return false;
            t=current;return ready(t);
        });
        std::printf("own deferred snapshot=%d image=%d caps=%d->%d latency=%llu ms\n",int(found),!!t.picture,initial,t.caps,ticks()-start);
    }
    std::printf("own metadata=ok duration=%d position=%d caps=%d picture=%d\n",t.duration,t.position,t.caps,!!t.picture);
    if(!ready(t))return 6;
    auto command=[&](Control c, int v=0) {
        client.queue({c,v,key,t.identity()});
    };
    client.queue({Control::Next,0,L"stale",t.identity()});
    client.queue({Control::Next,0,key,L"stale-track"});
    if (!pump([&] {return client.read()->notified!=0;}) || received->load()!=-1) return 7;
    command(Control::Toggle);
    if (!pump([&] {return received->load()==int(Button::Play);} )) return 8;
    s.PlaybackStatus(wm::MediaPlaybackStatus::Playing);
    if (!pump([&]{ return client.read()->track.playing; })) return 9;
    command(Control::Toggle);
    if (!pump([&]{return received->load()==int(Button::Pause);} )) return 10;
    s.PlaybackStatus(wm::MediaPlaybackStatus::Paused);
    command(Control::Next);
    if (!pump([&]{return received->load()==int(Button::Next);} )) return 11;
    command(Control::Previous);
    if (!pump([&]{return received->load()==int(Button::Previous);} )) return 12;
    command(Control::Seek,66000);
    if (!pump([&]{return seek->load()==66000;} )) return 13;
    command(Control::Repeat,1);
    if (!pump([&]{return mode->load()==1;} )) return 16;
    command(Control::Shuffle,1);
    if (!pump([&]{return shuffled->load()==1;} )) return 17;
    s.DisplayUpdater().MusicProperties().Title(L"XMB fixture 月");
    s.DisplayUpdater().Update();
    if (!pump([&]{return client.read()->track.title==L"XMB fixture 月";})) return 14;
    opts.pinned=L"disconnected";
    client.configure(opts);
    if (!pump([&]{return client.read()->track.source.empty();})) return 15;
    std::puts("stale guards, play, pause, next, previous, seek, repeat, shuffle, track change, disconnect ok");
    client.close();
    return 0;
}

// A real manager is torn down and rebuilt while only our silent publisher
// continues playing. Desktop adapters in this test are inert stubs above.
static int restart_test(SMTC const& s) {
    Options opts;
    opts.allowOther=true;opts.desktop=true;opts.pinned=L"fixture/not-selected";
    MediaService before;
    before.start(opts);
    auto select=[&] {
        auto state=before.read();
        for(auto const& item:state->sources) {
            auto name=lower(item.app);
            if(name==L"xmediabar.test.cloudmusic.restart" || name==L"xmbcloudmusicclockfixture.exe" ||
               name==lower(exe_path().wstring())){opts.pinned=item.key;return true;}
        }
        return false;
    };
    if(!pump(select))return 40;
    before.configure(opts);
    if(!pump([&] {
        auto t=before.read()->track;
        return t.title==L"XMB fixture 金" && t.playing && t.can_align() && t.uncertainStart;
    }))return 41;
    auto original=before.read()->track;
    if(!before.read()->fields.readAt || before.read()->fields.timeline.raw!=0 ||
       before.read()->fields.timeline.duration!=0 || before.read()->fields.seek ||
       before.read()->diagnosticSample.raw!=-1)return 50;
    before.duration_hint(original,325000);
    if(!pump([&]{return before.read()->track.duration==325000;}))return 42;
    before.queue({Control::AlignLyrics,323000,original.source,original.identity(),ticks()});
    if(!pump([&]{return before.read()->track.anchor==ClockAnchor::Manual;}))return 43;
    auto saved=ClockResume::capture(before.read()->track,ticks());
    if(!saved.at)return 44;
    before.close();
    if(!pump([&]{return ticks()>=saved.at+2450;}))return 45;
    MediaService after;
    after.start(opts,saved);
    if(!pump([&]{return after.read()->track.anchor==ClockAnchor::Restart;}))return 46;
    after.duration_hint(original,325000);
    if(!pump([&]{return after.read()->track.duration==325000;}))return 47;
    auto next=after.read()->track;
    auto predicted=int((saved.position+next.sampled-saved.at)%325000);
    if(next.identity()!=original.identity() || next.uncertainStart || (next.caps&Seek) ||
       std::abs(next.position-predicted)>40)return 48;
    auto display=s.DisplayUpdater();
    display.MusicProperties().Title(L"XMB replacement");display.Update();
    if(!pump([&]{auto t=after.read()->track;return t.title==L"XMB replacement" &&
        t.position<2500 && !t.duration && t.anchor==ClockAnchor::TrackChange;}))return 49;
    auto newSong=after.read()->track;
    after.queue({Control::AlignLyrics,79000,newSong.source,newSong.identity(),ticks(),259800});
    if(!pump([&]{auto t=after.read()->track;return t.anchor==ClockAnchor::Manual &&
        t.durationSource==DurationSource::Manual && t.duration==259800 && t.position>=79000 && !(t.caps&Seek);}))return 51;
    after.close();
    std::puts("SMTC restart passed: two independent media workers, crossed 5:25 boundary, dropped clock on song change.");

    // This is our own running SMTC publisher. Inject only gap timestamps
    // into the public service input, using the real monotonic clock and the
    // exact same asynchronous reads used while the app is playing.
    MediaService live;
    live.start(opts);
    if(!pump([&]{auto t=live.read()->track;return t.title==newSong.title &&
        t.observe_cycles() && !t.duration && t.anchor==ClockAnchor::Joined;}))return 52;
    const auto begin=ticks();
    for(int i=0;i<3;++i) {
        const Tick edge=begin+300+31000*i;
        if(!pump([&]{return ticks()>=edge;},34000))return 53;
        live.activity(newSong,{begin,edge,true},24500);
        if(!pump([&] {
            auto t=live.read()->track;
            if(t.title!=newSong.title || (t.caps&Seek) || t.reported_duration())return false;
            if(!i)return t.sampled>=edge && !t.duration && t.uncertainStart;
            if(t.anchoredAt!=edge || t.time(ticks())>2000)return false;
            return i==1?t.anchor==ClockAnchor::CycleCandidate && t.uncertainStart && !t.duration:
                t.anchor==ClockAnchor::AudioCycle && !t.uncertainStart && t.duration==31000;
        }))return 54+i;
    }
    display.MusicProperties().Title(L"XMB subsequent");display.Update();
    if(!pump([&]{auto t=live.read()->track;return t.title==L"XMB subsequent" &&
        !t.duration && !t.cycleMs && t.anchor==ClockAnchor::TrackChange;}))return 57;
    live.close();
    std::puts("SMTC empty timeline: first pair realigned lyrics, two complete periods confirmed duration, next song clean.");
    return 0;
}

int wmain(int argc, wchar_t** argv) {
    try {
        winrt::init_apartment();
        if (argc>1 && wstring_view(argv[1])==L"--passive") return test(nullptr,true);
        bool delay=argc==2 && wstring_view(argv[1])==L"--delayed-image";
        bool lateControls=argc==2 && wstring_view(argv[1])==L"--delayed-controls";
        bool restart=argc==2 && wstring_view(argv[1])==L"--clock-restart";
        if (!restart && !delay && !lateControls && (argc!=2 || wstring_view(argv[1])!=L"--own-session")) return 64;
        SetCurrentProcessExplicitAppUserModelID(restart?L"XMediaBar.Test.CloudMusic.Restart":delay?L"XMediaBar.Test.LateImage":lateControls?L"XMediaBar.Test.LateControls":L"XMediaBar.Test.Fixture");
        HWND h=CreateWindowW(L"STATIC",L"XMediaBar Test",WS_OVERLAPPEDWINDOW,0,0,160,90,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        if (!h) return 1;
        auto interop=winrt::get_activation_factory<SMTC,ISystemMediaTransportControlsInterop>();
        SMTC s{nullptr};
        winrt::check_hresult(interop->GetForWindow(h,winrt::guid_of<SMTC>(),winrt::put_abi(s)));
        s.IsEnabled(true); s.IsPlayEnabled(true); s.IsPauseEnabled(true);
        s.IsPreviousEnabled(true); s.IsNextEnabled(true);
        auto display=s.DisplayUpdater();
        display.Type(wm::MediaPlaybackType::Music);
        display.MusicProperties().Title(L"XMB fixture 金");
        display.MusicProperties().Artist(L"Test only");
        display.MusicProperties().AlbumTitle(L"XMediaBar test");
        auto pic=sample_picture(0);
        auto temp=exe_path().parent_path()/L"fixture"/L"image.png";
        if (!save_png(temp,pic->pixels.data(),pic->width,pic->height)) return 21;
        ws::InMemoryRandomAccessStream buffer;
        ws::DataWriter writer(buffer);
        auto bytes=read_file(temp);
        writer.WriteBytes(bytes);
        writer.StoreAsync().get();
        writer.DetachStream();
        buffer.Seek(0);
        auto cover=ws::RandomAccessStreamReference::CreateFromStream(buffer);
        if(!delay)display.Thumbnail(cover);
        display.Update();
        wm::SystemMediaTransportControlsTimelineProperties tl;
        tl.StartTime(0s); tl.MinSeekTime(0s); tl.EndTime(restart?0s:180s); tl.MaxSeekTime(restart?0s:180s); tl.Position(restart?0s:12s);
        s.UpdateTimelineProperties(tl);
        s.PlaybackStatus(restart?wm::MediaPlaybackStatus::Playing:wm::MediaPlaybackStatus::Paused);
        int code=restart?restart_test(s):delay?test(s,false,cover):test(s,false,nullptr,lateControls);
        s.PlaybackStatus(wm::MediaPlaybackStatus::Closed);
        s.IsEnabled(false);
        DestroyWindow(h);
        std::printf("fixture exit=%d\n",code);
        return code;
    } catch (winrt::hresult_error const& e) {
        std::printf("fixture error=%08x\n",unsigned(e.code().value));
        return 20;
    }
}
