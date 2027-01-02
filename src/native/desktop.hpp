#pragma once
#include "common.hpp"

namespace mb {
struct PlayerWindow {
    HWND hwnd{};
    DWORD pid{};
    wstring exe, label;
};
wstring process_name(DWORD pid);
vector<PlayerWindow> player_windows();
PlayerProcess cloud_process(std::span<const PlayerWindow> windows);
bool player_caption_matches(Track const& track,wstring_view exe,wstring_view title);
bool reveal_player(Track const& track);
bool control_window(PlayerWindow const& window, Track const& from, Request const& request);
bool inspect_window(PlayerWindow const& window,Track& current);
bool parse_clock_pair(wstring_view text,int& at,int& duration);
std::optional<int> parse_alignment(wstring_view text,int duration);
std::optional<Track> caption_track(PlayerWindow const& window,wstring title);
std::optional<Track> desktop_track(PlayerWindow const& window);
std::optional<Track> itunes_track(Request const* request=nullptr);
std::optional<Track> itunes_session(IDispatch* app,Request const* request=nullptr);
std::optional<Track> aimp(HWND remote,Request const* request=nullptr);
std::optional<Track> aimp_transport(HWND remote,std::span<const uint8_t> block,Request const* request=nullptr);
shared_ptr<const Picture> aimp_art(HWND remote);
std::optional<Track> parse_aimp(std::span<const uint8_t> data);
std::optional<Track> parse_beefweb(string const& body);
std::optional<Track> parse_lx(string const& body);
}
