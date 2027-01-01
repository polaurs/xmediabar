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
