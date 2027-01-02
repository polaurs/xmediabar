#pragma once
#include "folders.hpp"
#include "lyric_priority.hpp"
namespace mb {
struct Word {
    int start=0,end=0,offset=0,length=0;
};
struct Cue {
    int start=0,end=0;
    wstring text,translation,roman;
    vector<Word> words;
    Word segment(int clock) const;
};
struct LyricAccent {
    int effect=0,start=0,end=0;
};
LyricAccent lyric_accent(Cue const& cue,bool translation);
struct Lyrics {
    vector<Cue> lines;
    int offset=0;
    int declaredDuration=0;
    bool timed=true, syllables=false;
    wstring source,identity;
    int index(int clock) const;
    int cycle_cue() const { return timed && lines.size()>=4?lines.back().start:0; }
    // A long outro is possible. Stop presenting the final line as current
    // when the local clock is far outside the document, but never invent a
    // duration from it. Browsing and explicit alignment remain available.
    bool past_local_lyrics(Track const& track,int ms) const {
        return !track.duration && track.can_align() && track.player==L"网易云音乐" &&
            cycle_cue()>0 && int64_t(ms)>=int64_t(cycle_cue())+45000 && ms>=lines.back().end;
    }
    Cue const* at(int row) const { return row>=0 && size_t(row)<lines.size() ? &lines[row] : nullptr; }
};
Lyrics parse_lyrics(wstring_view text, int duration);
void overlay(Lyrics& dest, Lyrics const& layer, bool roman=false);
// Stable references contain only a provider prefix and a decimal entry ID.
// Candidate lists are ephemeral and never stored with the track.
struct LyricCandidate {
    wstring key,title,artist,album;
    int length=0;
    bool timed=false;
};
struct LyricText {
    wstring main,translation,roman,provider;
    int matchedDuration=0;
    explicit operator bool() const {return !main.empty();}
};
LyricText tagged_lyrics(fs::path const& path);
wstring untranslated_title(wstring_view title);
wstring display_entities(wstring_view input);
int track_provider(int setting,Track const& track);
bool lyric_key(wstring_view key);
bool lyric_enabled(int provider,wchar_t kind);
PCWSTR lyric_provider_name(wchar_t kind);
wstring lyric_label(wstring_view key);
vector<LyricCandidate> parse_candidates(wchar_t kind,std::string_view json);
bool managed_cache(fs::path const& p);
size_t purge_lyric_cache(fs::path const& dir);
struct LyricQuery {
    Track track;
    fs::path folder, overrideFile, cacheDir;
    shared_ptr<FolderIndex> library;
    int provider=0;
    bool embedded=false, lx=false, force=false, cache=true;
    wstring match;
    std::optional<LyricCandidate> selection;
    bool search=false, purge=false;
    wstring qqReference;
};
struct LyricResult {
    Lyrics doc;
    wstring status;
    uint64_t revision=0;
    vector<LyricCandidate> choices;
    bool purged=false,local=false;
    int matchedDuration=0;
};
LyricResult lookup_candidates(LyricQuery const& q,std::atomic<bool> const& cancel);
LyricResult find_lyrics(LyricQuery const& request, std::atomic<bool> const& cancel);
class LyricService {
    std::thread thread;
    std::mutex mutex;
    std::condition_variable ready;
    bool stop=false;
    uint64_t generation=0;
    fs::path pendingPurge;
    std::atomic<bool> cancelled{false};
    std::optional<LyricQuery> next;
    shared_ptr<const LyricResult> published;
    void run();
public:
    ~LyricService();
    void submit(LyricQuery query);
    shared_ptr<const LyricResult> current();
    void close();
};
}
