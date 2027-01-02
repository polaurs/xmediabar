#pragma once
#include "common.hpp"

namespace mb {
using Bands=std::array<float,32>;
Bands analyze(std::span<const float> mono,unsigned sampleRate);
struct SessionVolume {
    wstring key, app, display;
    DWORD pid=0;
    int volume=0;
    bool muted=false,active=false;
};
struct Device { wstring id,name; bool current=false; };
struct AudioState {
    wstring target;
    vector<SessionVolume> sessions;
    vector<Device> devices;
    int selected=-1;
    Bands bands{};
    wstring notice;
    Tick notified=0;
    bool capturing=false;
    uint64_t packets=0;
    ActivityPulse pulse;
};
struct AudioCommand {
    enum Kind { Adjust, Set, Mute, Output } kind;
    wstring key;
    int value=0;
};
class AudioService {
    struct Worker;
    std::unique_ptr<Worker> worker;
public:
    AudioService();
    ~AudioService();
    void watch(wstring const& app,int spectrum,bool mixer,bool clock=false);
    void queue(AudioCommand command);
    AudioState read() const;
    void close();
};
} // namespace mb
