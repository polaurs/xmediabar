#pragma once
#include "common.hpp"
namespace mb {
// Desktop sources isolated from the system media session worker. A provider
// may be slow or missing without holding up SMTC transport or the UI thread.
struct DesktopState {
    vector<Track> tracks;
    std::optional<Track> observed;
    wstring notice;
    Tick notified = 0;
    wstring queueSource,queueIdentity;
    int queueDuration=0;
    PlayerProcess cloudProcess;
};
int cloud_queue_duration(Track const& track,std::string_view list,std::string_view fm);
// Only the selected song's duration is kept between polls. Never use a list
// index, the queue order or the file's modification time as a playback clock.
struct CloudQueue {
    struct FileStamp {
        uint64_t written=0;
        DWORD bytes=0;
        bool operator==(FileStamp const&) const=default;
    };
    std::array<FileStamp,2> checked{};
    Tick retryAt=0;
    void refresh(DesktopState& state,Track const& song,Options const& options,Tick now);
};
class Players {
    struct Worker;
    std::unique_ptr<Worker> worker;
public:
    Players();
    ~Players();
    void configure(Options const& opts);
    void observe(Track const& track);
    void queue(Request const& action, Track const& track);
    shared_ptr<const DesktopState> read() const;
    void close();
};
bool supports_favorite(wstring_view player);
} // namespace mb
