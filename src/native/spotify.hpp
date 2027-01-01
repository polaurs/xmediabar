#pragma once
#include "common.hpp"
#include "http.hpp"

namespace mb {
inline constexpr PCWSTR SpotifyRedirect=L"http://127.0.0.1:53973/xmediabar";
struct SpotifyPlayback {
    wstring device, name, uri;
};
bool spotify_client(wstring_view value);
std::optional<SpotifyPlayback> spotify_current(std::string_view json,Track const& track);
std::optional<bool> spotify_saved(std::string_view json);
struct SpotifyStatus {
    wstring info, device, identity, source, candidate;
    bool linked=false, working=false, ready=false, favorite=false;
    uint64_t revision=0;
};
class Spotify {
    struct Worker;
    std::unique_ptr<Worker> worker;
public:
    enum Action { Authorize, Inspect, Bind, Save, Clear, Check, Cancel };
    Spotify();
    ~Spotify();
    void start(fs::path root);
    void watch(Track const& track);
    void request(Action what,int value=0,wstring client={});
    SpotifyStatus read();
    void close();
};

namespace oauth {
struct Grant { wstring code,verifier; };
std::optional<Grant> authorize(wstring const& client,std::atomic<bool> const& cancel);
bool protect(fs::path const& path,wstring_view value);
wstring unprotect(fs::path const& path);
Response exchange(wstring const& form);
Response player(wstring const& access);
Response library(wstring const& access,wstring const& uri,std::optional<bool> write={});
}
}
