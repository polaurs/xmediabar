#pragma once
#include "lyrics.hpp"
#include <future>

namespace mb::diag {
inline constexpr uint64_t budget=60'000'000;
inline constexpr size_t maxReport=64*1024, maxCount=1024;
enum class Fault {
    LyricMismatch, MissingClock, InferredLoop, AtEnd, SlowLyrics, MediaTimeout,
    SlowFrame, DrawFailed, UiStall, HighCpu, HighMemory, GuiHandles, PastLastCue, AudioGap, Count
};
PCWSTR label(Fault reason);
struct File {
    uint64_t id=0;
    Fault reason=Fault::Count;
};
struct Index {
    vector<File> files; // newest first
    uint64_t bytes=0;
    bool error=false;
};
Index list(fs::path const& root);
bool clear(fs::path const& root);
string read(fs::path const& root,File file);
bool save(fs::path const& root,Fault reason,std::string_view report);
bool export_text(fs::path const& root,fs::path const& dest,std::string_view report);

struct Usage {
    int cpu=-1,privateMiB=-1,workingMiB=-1,gdi=-1,user=-1;
    Fault pressure() const;
};
struct Frame {
    Tick now=0;
    uint64_t revision=0;
    wstring_view identity;
    Track const& track;
    shared_ptr<const Lyrics> lyrics;
    TimelineSample timeline;
    int position=0,lyricTime=0,row=-1,offset=0,dpi=96;
    bool waiting=false,preview=false,plugin=false,localFile=false;
};

// Owned by the UI thread. Only an anomaly starts a background write.
// No sampler, session key or hardware lookup exists until explicit opt-in.
class Recorder {
    struct Session;
    std::unique_ptr<Session> session;
    std::future<bool> pending;
public:
    Recorder();
    ~Recorder();
    bool start(fs::path const& root);
    void stop();
    bool enabled() const {return !!session;}
    void observe(Frame const& f);
    bool report(Fault reason,Tick elapsed=0,int view=-1);
    std::optional<bool> result(bool wait=false);
};
}
