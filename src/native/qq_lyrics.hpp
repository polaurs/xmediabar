#pragma once
#include "lyrics.hpp"

namespace mb::qq {
// Anonymous public catalogue, then plain timed text for one confirmed song.
// No player accounts, audio playback URLs, protected files or credentials.
vector<LyricCandidate> search(Track const&,std::atomic<bool> const&,wstring& problem);
wstring reference(wstring_view link);
vector<LyricCandidate> from_reference(wstring_view id,std::atomic<bool> const&,wstring& problem);
wstring choose(Track const&,vector<LyricCandidate> const&);
LyricText fetch(wstring_view key,std::atomic<bool> const&,wstring& problem);
LyricText match(Track const&,std::atomic<bool> const&,wstring& problem);
}
