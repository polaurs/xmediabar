#pragma once
#include "lyrics.hpp"

namespace mb {
// SPW Lyrics v1 is an optional, read-only adapter for a local Salt Player
// session. It never supplies a media-control target or an online cache entry.
struct SpwFrame {
    wstring session, key, status;
    int64_t revision=-1, trackRevision=-1, playbackRevision=-1;
    Track sampled;
    shared_ptr<const Lyrics> document;
    bool matches(Track const& current) const;
};
class SpwEvents {
    string line,event,data;
    bool cr=false,first=true;
    std::function<void(SpwFrame const&)> publish;
    SpwFrame current;
    void finish_line();
    void dispatch();
public:
    explicit SpwEvents(std::function<void(SpwFrame const&)> emit):publish(std::move(emit)){}
    bool push(std::string_view chunk);
};

constexpr int defaultSpwPort=47831;
struct SpwAccess {
    int port=defaultSpwPort;
    wstring token;
    bool valid() const;
    void wipe();
    ~SpwAccess(){wipe();}
};
bool save_spw(fs::path const& root,SpwAccess const& value);
bool read_spw(fs::path const& root,SpwAccess& value);
bool forget_spw(fs::path const& root);
class SpwClient {
    std::thread worker;
    std::mutex mutex;
    std::condition_variable changed;
    std::atomic<bool> stopping=false;
    shared_ptr<const SpwFrame> published;
    void emit(SpwFrame const& next);
    void listen(SpwAccess const& auth);
public:
    ~SpwClient(){close();}
    bool active() const {return worker.joinable();}
    void start(SpwAccess const& auth);
    void close();
    shared_ptr<const SpwFrame> read();
};
} // namespace mb
