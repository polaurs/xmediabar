#pragma once
#include <windows.h>
#include <objbase.h>
#include <roapi.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace mb {
using std::wstring;
using std::wstring_view;
using std::string;
using std::vector;
using std::shared_ptr;
using std::make_shared;
using std::min;
using std::max;
using std::clamp;
using namespace std::chrono_literals;
namespace fs = std::filesystem;
using Tick = uint64_t;
inline Tick ticks() { return GetTickCount64(); }
inline int bounded_ms(int64_t ms) { return int(clamp<int64_t>(ms, 0, INT_MAX)); }

wstring wide(std::string_view bytes, unsigned page = CP_UTF8);
string utf8(wstring_view s);
wstring lower(wstring_view s);
wstring trim(wstring_view s);
wstring clean(wstring_view s, size_t limit = 256);
wstring filename(wstring_view name);
wstring hex_id(wstring_view name);
wstring format_time(int ms);
wstring format_error(HRESULT hr);
wstring decode_text(std::span<const uint8_t> bytes);
vector<uint8_t> read_file(fs::path const& file, size_t cap = 4 * 1024 * 1024);
bool write_atomic(fs::path const& file, std::string_view bytes);
wstring url_part(wstring_view value);
fs::path exe_path();

struct Apartment {
    HRESULT hr;
    // Keep the UI apartment alive until all workers using WinRT factories
    // have joined. Each worker also needs its own initialized apartment.
    explicit Apartment(bool sta = false) : hr(RoInitialize(sta ? RO_INIT_SINGLETHREADED : RO_INIT_MULTITHREADED)) {}
    ~Apartment() { if (SUCCEEDED(hr)) RoUninitialize(); }
    Apartment(Apartment const&) = delete;
};

struct WavePalette {
    // Low, mid, high. Also used when there is no chromatic cover to sample.
    std::array<uint32_t,3> dark{0xb98bff,0xff879a,0x4bebff};
    std::array<uint32_t,3> light{0x6931c1,0xc92858,0x006b92};
};
struct Picture {
    uint32_t width = 0, height = 0;
    uint32_t tone = 0x75d6bc;
    size_t serial = 0;
    vector<uint8_t> pixels;
    WavePalette waveColors;
};
shared_ptr<const Picture> decode_image(std::span<const uint8_t> data, int maxSide = 640);
struct PhotoResult {
    shared_ptr<const Picture> image;
    wstring error;
};
// Empty import path reloads our own private copy. Empty root is memory-only.
PhotoResult focus_picture(fs::path const& root,fs::path const& import);
bool forget_picture(fs::path const& root);
bool save_png(fs::path const& path, const void* pixels, int width, int height);
shared_ptr<const Picture> sample_picture(int index);

struct Wake {
    std::mutex mutex;
    std::condition_variable cv;
    std::atomic<bool> stop{false};
    std::atomic<uint32_t> reasons{0};
    void signal(uint32_t flag = 1) {
        {std::lock_guard lock(mutex);reasons.fetch_or(flag);}
        cv.notify_one();
    }
    void finish() { stop = true; signal(); }
    uint32_t wait(unsigned ms) {
        std::unique_lock lock(mutex);
        cv.wait_for(lock,std::chrono::milliseconds(ms),[&] { return stop || reasons.load(); });
        return reasons.exchange(0);
    }
};

struct Source {
    wstring key, app, display;
    bool playing = false, browser = false, music = false;
};
enum Permission : int { Toggle = 1, Previous = 2, Next = 4, Seek = 8, Repeat = 16, Shuffle = 32, Favorite = 64 };
enum class DurationSource { Player, Desktop, Metadata, SeekLimit, ObservedCycle, Manual, NetEaseQueue };
// The position can keep advancing locally long after its original anchor.
// Keep the two concepts separate so an inferred lap never proves a start time.
enum class ClockAnchor { None, Joined, TrackChange, Player, Desktop, Replay, Manual, Restart, Reconnect, AudioCycle, CycleCandidate };
struct ActivityPulse {
    Tick session=0, resumed=0;
    bool brief=false;
    unsigned gapMs=0;
    static constexpr unsigned cycleLimit=1600, gapLimit=15000;
    // Elapsed wall time includes system sleep. Long pauses are only
    // usable when the awake clock independently agrees with that interval.
    static unsigned interval(Tick start,Tick end,Tick awake) {
        if(!start || end<=start)return 0;
        const auto span=end-start;
        if(span<15 || span>gapLimit)return 0;
        if(span>cycleLimit && (awake>span?awake-span:span-awake)>125)return 0;
        return unsigned(span);
    }
};
struct Track {
    wstring source, app, player, title, artist, album;
    int duration = 0, position = 0;
    Tick sampled = 0;
    double rate = 1;
    bool playing = false, shuffle = false, favorite = false;
    int repeat = 0, caps = 0, desktopCaps = 0;
    shared_ptr<const Picture> picture;
    DurationSource durationSource = DurationSource::Player;
    // SMTC may omit AutoRepeatMode altogether. An unavailable mode is
    // different from a player explicitly reporting "repeat off".
    bool repeatKnown=false, localClock=false;
    uint32_t estimatedLoops=0;
    ClockAnchor anchor=ClockAnchor::None;
    bool uncertainStart=false;
    Tick anchoredAt=0;
    int cycleMs=0;
    Tick gapAt=0;
    unsigned gapMs=0;
    bool can_align() const { return localClock && !(caps&Seek) && !title.empty(); }
    bool observe_audio() const {
        return can_align() && playing && player==L"网易云音乐" && source.starts_with(L"smtc/") &&
            (!duration || duration>=30000) && durationSource!=DurationSource::SeekLimit;
    }
    bool observe_cycles() const {
        return observe_audio() && (repeat==1 || (!repeatKnown && !repeat && !(caps&Repeat)));
    }
    bool infer_loop() const {
        return localClock && !repeatKnown && !repeat && !(caps&Repeat) &&
            duration>0 && durationSource!=DurationSource::SeekLimit;
    }
    bool repeating_locally() const {
        return infer_loop() && (estimatedLoops || anchor==ClockAnchor::AudioCycle ||
            durationSource==DurationSource::ObservedCycle);
    }
    int reported_duration() const {
        return durationSource==DurationSource::Player || durationSource==DurationSource::Desktop?duration:0;
    }
    double projected(Tick now) const {
        const double diff = playing && sampled && now > sampled ? static_cast<double>(now - sampled)*rate : 0;
        return position+diff;
    }
    int time(Tick now) const {
        const double current=projected(now);
        // A repeat-one session may not publish a new timeline when it wraps.
        // Keep the overshoot, including when a sleeping UI misses several loops.
        if (playing && sampled && (repeat==1 || repeating_locally()) && duration>0 && current>=duration)
            return int(std::fmod(current,double(duration)));
        return int(clamp(current, 0., duration ? double(duration) : double(INT_MAX)));
    }
    wstring identity() const {
        return title.empty() ? wstring{} : hex_id(lower(trim(artist)) + L"\n" + lower(trim(title)) + L"\n" + lower(trim(album)));
    }
};
struct TimelineSample {
    int raw=-1, duration=0;
    int64_t age=-1, stamp=0;
    int seekLimit=0;
    bool republished=false;
};
// A player can restart with the same SMTC app ID, title and artist. Reuse
// the Windows creation time already used for the short-lived restart ticket.
struct PlayerProcess {
    DWORD pid=0;
    uint64_t created=0;
    bool operator==(PlayerProcess const&) const=default;
    static PlayerProcess query(DWORD pid);
    bool replaced_by(PlayerProcess observed) {
        if(!observed.pid || !observed.created)return false;
        const bool replaced=pid && created && *this!=observed;
        *this=observed;
        return replaced;
    }
    bool still_running() const {return pid && created && *this==query(pid);}
};
// Only the timing state needed to continue one blank CloudMusic timeline.
// No song text, artwork, player permissions, lyric offsets or diagnostic IDs.
struct ClockResume {
    enum class LocalLength : uint32_t { None, Observed, Manual };
    wchar_t key[17]{};
    Tick at=0;
    int position=0,duration=0;
    double rate=1;
    uint32_t loops=0,playing=0,uncertain=0,canWrap=0;
    LocalLength localLength=LocalLength::None;
    static ClockResume capture(Track const& track,Tick now);
    bool restore(Track& track,Tick now,ClockAnchor reason) const;
};
// Latest public session fields for the in-app source inspector. No history,
// device identifiers or logging. Unknown and explicitly disabled differ.
struct SessionFields {
    TimelineSample timeline{};
    Tick readAt=0;
    int repeat=-1,shuffle=-1,rateMilli=0;
    bool seek=false;
};
struct MediaState {
    Track track;
    vector<Source> sources;
    wstring pinned, status, notice;
    Tick notified = 0;
    uint64_t revision = 0;
    int sessionCount = 0;
    HRESULT error = S_OK;
    TimelineSample diagnosticSample;
    SessionFields fields;
};
enum class Control { Toggle, Previous, Next, Seek, Repeat, Shuffle, Favorite, Refresh, AlignLyrics };
struct Request {
    Control control;
    int value = 0;
    wstring target, identity;
    Tick issuedAt=0;
    // AlignLyrics only. No value keeps the current length, 0 clears a
    // manual duration. Never sent to a player or used as a seek limit.
    std::optional<int> manualDuration{};
};
struct Options {
    bool allowOther = false, desktop = true, beefweb = false, lx = false;
    wstring pinned;
    bool diagnostics=false;
    bool cloudQueue=false;
};
struct Provider {
    wstring name;
    bool music = false, browser = false;
};
Provider describe(wstring_view app);
inline constexpr wchar_t QQSessionPin[]=L"player/qqmusic/smtc";
bool qq_music(wstring_view app);
inline bool qq_smtc(wstring_view source,wstring_view app) { return source.starts_with(L"smtc/") && qq_music(app); }
void normalize_metadata(Track& track,wstring_view subtitle={},wstring_view albumArtist={});
int select_source(vector<Source> const& items, wstring_view current, wstring_view last, Options const& options);
int timeline_position(int raw, int length, int64_t age, double rate, bool playing);

// One per bound player. The previous published track is the monotonic clock
// anchor. Keep the publisher's raw positions separately from extrapolated time.
struct PlaybackClock {
    int raw=-1, desktopRaw=-1, seekTarget=-1;
    int endOverrun=0;
    int64_t stamp=0;
    Tick boundAt=0, desktopAt=0, seekUntil=0, rawSince=0, desktopSince=0, checkAt=0;
    int lastLimit=0;
    Tick limitSince=0;
    bool emptyRange=false;
    ActivityPulse previousPulse;
    int candidateMs=0;
    Tick cycleStart=0, continuousSince=0;
    unsigned gaps=0;
    void apply(Track& next, Track const& last, TimelineSample sample, Track const* desktop, Tick now,
               int metadataMs=0,int queueMs=0);
    void seek(int ms, Tick now) { seekTarget=ms;seekUntil=now+2000; }
    bool align(Track& track,int position,Tick now,std::optional<int> manualDuration={});
    bool on_activity(Track& track,ActivityPulse pulse,Tick now,int lastCue=0);
};

class MediaService {
    struct Worker;
    std::unique_ptr<Worker> worker;
public:
    MediaService();
    ~MediaService();
    void start(Options const& options,ClockResume resume={});
    void configure(Options const& options);
    void duration_hint(Track const& track, int length);
    void activity(Track const& track,ActivityPulse pulse,int lastCue);
    void queue(Request request);
    shared_ptr<const MediaState> read() const;
    void close();
};

} // namespace mb
