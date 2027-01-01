#pragma once
#include "folders.hpp"
#include "lyric_priority.hpp"

namespace mb {
using Chords=std::array<unsigned,5>;
using Components=std::array<int,7>;
inline constexpr Components defaultComponents{0,1,2,3,4,5,6};
inline constexpr unsigned chord(unsigned key,unsigned mods=MOD_ALT|MOD_CONTROL){return key|(mods<<8);}
inline constexpr Chords defaultKeys={chord(VK_SPACE),chord(VK_LEFT),chord(VK_RIGHT),chord('F'),chord('M')};
bool valid_chord(unsigned code);
wstring describe_chord(unsigned code);
struct TrackPrefs {
    wstring title, artist, file,cover;
    int offset = 0;
    bool heart = false;
    bool calibrated = false;
    bool has_offset() const {return calibrated || offset!=0;}
    bool empty() const {return file.empty() && cover.empty() && !has_offset() && !heart;}
};
wstring player_key(Track const& track);
struct Preferences {
    fs::path root;
    bool temporary = false;
    std::map<wstring,int,std::less<>> values;
    wstring pinned;
    wstring textFamily;
    vector<wstring> folders;
    shared_ptr<FolderIndex> catalog;
    shared_ptr<FolderIndex> index();
    bool add_folder(wstring path);
    bool edit_folder(int index,bool remove);
    Chords shortcuts=defaultKeys;
    Components components=defaultComponents;
    LyricPriority priority;
    bool move_component(int from,int to);
    std::map<wstring,TrackPrefs> tracks;
    std::map<wstring,int> playerOffsets;
    int player_offset(wstring const& key) const;
    void calibrate_player(wstring const& key,int value);
    std::deque<std::pair<wstring,wstring>> matches;
    wstring match(wstring_view identity) const;
    void select_match(wstring_view identity,wstring_view key);
    Tick dirty = 0;
    Preferences();
    int get(wstring_view key) const;
    bool set(wstring_view key,int value);
    bool has(wstring_view key) const;
    void changed();
    Options options() const;
    TrackPrefs song(wstring const& id) const;
    void remember(Track const& track,TrackPrefs value);
    void load();
    bool save();
};
fs::path data_root();
bool set_startup(int mode);
}
