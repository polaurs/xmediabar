#include "common.hpp"
#include <cwctype>
#include <cstdio>

namespace mb {
wstring wide(std::string_view bytes, unsigned page) {
    if (bytes.empty() || bytes.size() > INT_MAX) return {};
    DWORD flags = page == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0;
    int n = MultiByteToWideChar(page,flags,bytes.data(),int(bytes.size()),nullptr,0);
    if (n <= 0) return {};
    wstring result(size_t(n),0);
    if (!MultiByteToWideChar(page,flags,bytes.data(),int(bytes.size()),result.data(),n)) return {};
    return result;
}

string utf8(wstring_view value) {
    if (value.empty() || value.size() > INT_MAX) return {};
    int n = WideCharToMultiByte(CP_UTF8,0,value.data(),int(value.size()),nullptr,0,nullptr,nullptr);
    if (n <= 0) return {};
    string result(size_t(n),0);
    WideCharToMultiByte(CP_UTF8,0,value.data(),int(value.size()),result.data(),n,nullptr,nullptr);
    return result;
}

wstring lower(wstring_view value) {
    wstring s(value);
    if (!s.empty()) CharLowerBuffW(s.data(),DWORD(s.size()));
    return s;
}
wstring trim(wstring_view s) {
    const auto a = s.find_first_not_of(L" \t\r\n\u3000\ufeff");
    if (a == wstring::npos) return {};
    return wstring(s.substr(a,s.find_last_not_of(L" \t\r\n\u3000\ufeff") - a + 1));
}
wstring clean(wstring_view s, size_t limit) {
    auto v = trim(s.substr(0,limit));
    for (wchar_t& c: v) if (c < 32) c = L' ';
    if (!v.empty() && IS_HIGH_SURROGATE(v.back())) v.pop_back();
    return v;
}
wstring filename(wstring_view name) {
    auto s = clean(name,160);
    for (auto& c: s) if (wcschr(L"<>:\"/\\|?*",c)) c = L'_';
    while (!s.empty() && (s.back() == L'.' || s.back() == L' ')) s.pop_back();
    return s;
}
// Local lookup keys, never used to authenticate data.
wstring hex_id(wstring_view text) {
    uint64_t hash = 14695981039346656037ull;
    for (auto ch: text) { hash ^= ch; hash *= 1099511628211ull; }
    wchar_t buf[20]{};
    swprintf_s(buf,L"%016llx",static_cast<unsigned long long>(hash));
    return buf;
}
wstring format_time(int ms) {
    int n = max(0,ms/1000);
    wchar_t b[32];
    if (n < 3600) swprintf_s(b,L"%d:%02d",n/60,n%60);
    else swprintf_s(b,L"%d:%02d:%02d",n/3600,n%3600/60,n%60);
    return b;
}
wstring format_error(HRESULT hr) {
    wchar_t b[32];
    swprintf_s(b,L"0x%08X",static_cast<unsigned>(hr));
    return b;
}
wstring decode_text(std::span<const uint8_t> b) {
    if (b.empty()) return {};
    if (b.size() >= 2 && ((b[0] == 0xff && b[1] == 0xfe) || (b[0] == 0xfe && b[1] == 0xff))) {
        bool be = b[0] == 0xfe;
        wstring text;
        for (size_t i=2; i+1<b.size(); i+=2) text.push_back(wchar_t(b[i+be] | b[i+!be]<<8));
        return text;
    }
    if (b.size() >= 3 && b[0]==0xef && b[1]==0xbb && b[2]==0xbf) b=b.subspan(3);
    std::string_view bytes(reinterpret_cast<const char*>(b.data()),b.size());
    auto s=wide(bytes);
    return s.empty() ? wide(bytes,936) : s;
}
vector<uint8_t> read_file(fs::path const& file, size_t cap) {
    std::ifstream f(file, std::ios::binary | std::ios::ate);
    auto size = f.tellg();
    if (size <= 0 || uint64_t(size) > cap) return {};
    vector<uint8_t> out(static_cast<size_t>(size));
    f.seekg(0);
    if (!f.read(reinterpret_cast<char*>(out.data()), size)) return {};
    return out;
}
bool write_atomic(fs::path const& file, std::string_view bytes) {
    std::error_code error;
    if (!file.parent_path().empty()) fs::create_directories(file.parent_path(),error);
    if (error || bytes.size() > MAXDWORD) return false;
    fs::path temp=file;
    temp += L"." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(GetCurrentThreadId()) + L".tmp";
    HANDLE h=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (h==INVALID_HANDLE_VALUE) return false;
    DWORD written=0;
    bool ok=WriteFile(h,bytes.data(),DWORD(bytes.size()),&written,nullptr) && written==bytes.size() && FlushFileBuffers(h);
    CloseHandle(h);
    if (ok && MoveFileExW(temp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(temp.c_str());
    return false;
}
wstring url_part(wstring_view value) {
    constexpr wchar_t digits[]=L"0123456789ABCDEF";
    wstring result;
    for (unsigned char c : utf8(value)) {
        if ((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c=='~') result+=wchar_t(c);
        else { result+=L'%'; result+=digits[c>>4]; result+=digits[c&15]; }
    }
    return result;
}
fs::path exe_path() {
    wstring s(32768,0);
    DWORD len=GetModuleFileNameW(nullptr,s.data(),DWORD(s.size()));
    if (!len || len >= s.size()) return {};
    s.resize(len);
    return fs::path(s);
}

bool qq_music(wstring_view app) {
    // Desktop, packaged and localized AppUserModelIDs. Only consider the
    // basename, never the parent directory of a different executable.
    auto name=lower(trim(app.substr(app.find_last_of(L"\\/")+1)));
    if(name.ends_with(L".exe"))name.resize(name.size()-4);
#ifdef XMB_TEST_PUBLISHER
    // Only the isolated test host treats its own dummy session as QQ.
    if(name==L"xmbuifixture" || name.starts_with(L"xmediabar.test.ui."))return true;
#endif
    for(wstring_view alias:{L"qqmusic",L"qq.music",L"qq music",L"qq音乐",L"qq 音乐",L"qq-music",L"qqmusicsmtc"}) {
        auto pos=name.find(alias);
        if(pos==wstring::npos)continue;
        auto end=pos+alias.size();
        if(pos && !wcschr(L".!_- ",name[pos-1]) && !name.starts_with(L"tencentqqmusic"))continue;
        if(end==name.size() || wcschr(L".!_- ",name[end]) || name.substr(end)==L"pc" ||
           name.substr(end)==L"uwp" || name.substr(end)==L"desktop")return true;
    }
    return false;
}

Provider describe(wstring_view app) {
    if(qq_music(app))return {L"QQ 音乐",true,false};
    const auto key = lower(app);
    struct Rule { const wchar_t *match, *display; };
    static const Rule music[] = {
        {L"cloudmusic",L"网易云音乐"}, {L"netease",L"网易云音乐"},
        {L"applemusic",L"Apple Music"}, {L"itunes",L"iTunes"}, {L"spotify",L"Spotify"},
        {L"kugou",L"酷狗音乐"}, {L"kgmusic",L"酷狗音乐"}, {L"kuwo",L"酷我音乐"},
        {L"kwmusic",L"酷我音乐"}, {L"soda",L"汽水音乐"}, {L"qishui",L"汽水音乐"},
        {L"bodian",L"波点音乐"}, {L"foobar2000",L"foobar2000"}, {L"lx-music",L"洛雪音乐"},
        {L"lxmusic",L"洛雪音乐"}, {L"lx_music",L"洛雪音乐"}, {L"myplayergo",L"MyPlayerGO"},
        {L"musicbee",L"MusicBee"}, {L"anylisten",L"AnyListen"}, {L"aimp",L"AIMP"},
        {L"youtube music",L"YouTube Music"}, {L"youtube-music",L"YouTube Music"},
        {L"youtube.music",L"YouTube Music"}, {L"music.youtube.com",L"YouTube Music"},
        {L"zunemusic",L"媒体播放器"}, {L"wmplayer",L"Windows Media Player"},
        {L"saltplayer",L"椒盐音乐"}, {L"salt.player",L"椒盐音乐"}, {L"salt player",L"椒盐音乐"}, {L"tidal",L"TIDAL"},
        {L"musicplayer2",L"MusicPlayer2"}, {L"listen1",L"Listen 1"}, {L"yesplaymusic",L"YesPlayMusic"}
    };
    for (auto const& item: music) if (key.find(item.match)!=wstring::npos) return {item.display,true,false};
    static const Rule web[]={{L"chrome",L"Chrome"},{L"edge",L"Edge"},{L"firefox",L"Firefox"},
        {L"brave",L"Brave"},{L"vivaldi",L"Vivaldi"},{L"opera",L"Opera"},{L"browser",L"浏览器"}};
    for (auto const& item: web) if (key.find(item.match)!=wstring::npos) return {item.display,false,true};
    auto pos = app.find_last_of(L"\\/");
    wstring name = clean(app.substr(pos==wstring_view::npos ? 0 : pos+1),72);
    if (lower(name).ends_with(L".exe")) name.resize(name.size()-4);
    return {name.empty()?L"媒体会话":name,false,false};
}

void normalize_metadata(Track& track,wstring_view subtitle,wstring_view albumArtist) {
    auto& name=track.title;
    if(qq_smtc(track.source,track.app)) {
        auto placeholder=[](wstring_view s) {
            return s.empty() || s==L"未知歌手" || s==L"群星" || lower(s)==L"unknown artist" ||
                lower(s)==L"various artists" || qq_music(s) || s==L"正在加载…" || s==L"加载中";
        };
        for(wstring_view suffix:{L" - qq音乐",L" - qq 音乐",L" - qqmusic",L" - qq music"})
            if(name.size()>suffix.size() && lower(name).ends_with(suffix))name=trim(name.substr(0,name.size()-suffix.size()));
        // Some clients put the performer in Subtitle. Never replace a
        // populated Artist with an album credit or a track number.
        if(placeholder(track.artist)){
            track.artist=clean(subtitle);
            if(placeholder(track.artist) || lower(track.artist)==lower(name) || lower(track.artist)==lower(track.album) ||
               track.artist.find_first_not_of(L"0123456789 /:：-")==wstring::npos)
                track.artist=clean(albumArtist);
            if(placeholder(track.artist) || lower(track.artist)==lower(name))track.artist.clear();
        }
        if(!track.artist.empty()) {
            auto suffix=L" - "+lower(track.artist);
            if(name.size()>suffix.size() && lower(name).ends_with(suffix))name=trim(name.substr(0,name.size()-suffix.size()));
        }
    } else if(track.artist.empty())track.artist=clean(albumArtist);
    // Do not send a player's transient loading message to a search provider.
    // Preserve real songs named "Loading" when actual credits are present.
    if(track.source.starts_with(L"smtc/")){
        const auto title=lower(trim(name));
        const auto artist=lower(trim(track.artist));
        bool noCredits=artist.empty() || artist==L"未知歌手" || artist==L"unknown artist" ||
            artist==lower(track.player) || artist==L"网易云音乐" || qq_music(artist);
        if(noCredits && (title==L"loading" || title==L"loading..." || title==L"loading…" ||
           title==L"加载中" || title==L"加载中..." || title==L"加载中…" || title==L"正在加载" ||
           title==L"正在加载…" || title==L"正在加载..." || title==L"暂无播放" || title==L"未在播放" ||
           title==L"未知歌曲" || title==L"unknown title" || title==L"网易云音乐" ||
           title==L"qq音乐" || title==L"qq 音乐" || title==L"qqmusic" || title==L"qq music")){
            name.clear();track.artist.clear();track.album.clear();track.picture.reset();
            return;
        }
    }
    // Keep local paths and common audio filename suffixes out of search
    // terms. A normal title containing a slash is not treated as a filename.
    auto title=lower(name);
    bool file=false;
    for(wstring_view ext:{L".mp3",L".aac",L".flac",L".ogg",L".oga",L".m4a",L".alac",L".wav",L".opus",L".wma",L".ape",L".aiff"}) {
        if(title.size()>ext.size() && title.ends_with(ext)){
            name.resize(name.size()-ext.size());file=true;break;
        }
    }
    if(file || (name.size()>2 && name[1]==L':' && (name[2]==L'\\' || name[2]==L'/')) ||
       name.starts_with(L"\\\\") || title.starts_with(L"file:")) {
        auto sep=name.find_last_of(L"\\/");
        if(sep!=wstring::npos)name.erase(0,sep+1);
        name=trim(name);
    }
    if(track.player.starts_with(L"YouTube Music")) {
        for(int i=0;i<3;++i) {
            auto lc=lower(name);
            bool found=false;
            for(wstring_view ending:{L" - youtube",L" - youtube music",L" (official mv)",L" [official mv]",
                L" (official audio)",L" (official music video)",L" [official music video]",L" (lyrics)",L" [lyrics]"}) {
                if(lc.size()>ending.size() && lc.ends_with(ending)) {
                    name=trim(name.substr(0,name.size()-ending.size()));found=true;break;
                }
            }
            if(!found)break;
        }
        if(track.artist.size()>8 && lower(track.artist).ends_with(L" - topic"))track.artist=trim(track.artist.substr(0,track.artist.size()-8));
    }
}

int select_source(vector<Source> const& items, wstring_view current, wstring_view last, Options const& options) {
    int best = -1, score = -1;
    bool qqOnly=options.pinned==QQSessionPin;
    // The title adapter is suppressed while its SMTC counterpart exists.
    // Preserve legacy title pins and restore them when SMTC disconnects.
    if(options.pinned==L"title/qqmusic.exe")
        qqOnly=std::any_of(items.begin(),items.end(),[](auto const& s){return qq_smtc(s.key,s.app);});
    for (size_t i=0; i<items.size(); ++i) {
        const auto& item = items[i];
        if(qqOnly) {
            if(!qq_smtc(item.key,item.app))continue;
        } else if (!options.pinned.empty()) {
            if (item.key == options.pinned && (item.music || options.allowOther)) return int(i);
            continue;
        }
        // Browsers and unknown sources only participate when explicitly selected.
        if (!item.music) continue;
        int rank = (item.playing?16:0) + (item.key == current ? 4:0) + (item.key == last ? 2:0);
        if (rank > score) { best=int(i); score=rank; }
    }
    if(best>=0 && items[best].key.starts_with(L"smtc/")) {
        // Honour a specifically enabled player API when the matching music
        // app owns the active session. Never let a paused adapter take over
        // an active player, or override a user's exact source selection.
        auto const& selected=items[best];
        auto brand=describe(selected.app).name;
        int instances=0;
        for(auto const& s:items)if(s.key.starts_with(L"smtc/") && describe(s.app).name==brand)++instances;
        if(instances==1)for(size_t i=0;i<items.size();++i) {
            auto const& s=items[i];
            bool enabled=(s.key==L"lx" && options.lx) || (s.key==L"beefweb" && options.beefweb) ||
                ((s.key==L"aimp" || s.key==L"itunes") && options.desktop);
            if(enabled && s.playing==selected.playing && describe(s.app).name==brand)return int(i);
        }
    }
    return best;
}
int timeline_position(int raw, int length, int64_t age, double rate, bool playing) {
    if (!playing || !std::isfinite(rate) || rate < 0 || rate > 16 || age < 0 || age > 24LL*60*60*1000) age=0;
    const int64_t elapsed = age ? int64_t(double(age)*rate) : 0;
    return int(clamp<int64_t>(int64_t(raw)+elapsed,0,length>0 ? length : INT_MAX));
}

bool PlaybackClock::align(Track& track,int position,Tick now) {
    if(!boundAt || !track.can_align() || position<0 || (track.duration && position>=track.duration))return false;
    track.position=position;track.sampled=now;endOverrun=0;
    return true;
}

void PlaybackClock::apply(Track& next, Track const& last, TimelineSample sample, Track const* desktop, Tick now, int metadataMs) {
    const bool same=boundAt && !next.title.empty() && next.source==last.source && next.identity()==last.identity();
    if(!same){*this={};boundAt=now;}
    const bool anchored=same && last.sampled;
    // A late player correction can arrive just beyond the old catalog length.
    // Project first, then apply the best duration from this sample exactly once.
    int expected=anchored?int(clamp(last.projected(now)+endOverrun,0.,double(INT_MAX))):0;
    endOverrun=0;
    next.estimatedLoops=same?last.estimatedLoops:0;
    const bool fresh=desktop && desktop->sampled && desktop->sampled>=boundAt && desktop->sampled<=now &&
        now-desktop->sampled<5500 && desktop->duration>0 && desktop->position>=0 && desktop->position<=desktop->duration;
    // MaxSeekTime can be a moving buffer limit. Only consider a stable
    // zero-based range from a known music app as a last-resort display hint.
    int limit=sample.seekLimit;
    if(!limit && same && last.durationSource==DurationSource::SeekLimit && sample.raw<=last.duration)
        limit=last.duration;
    if(limit!=lastLimit){lastLimit=limit;limitSince=now;}
    next.duration=sample.duration;
    next.durationSource=next.source.starts_with(L"title/")?DurationSource::Desktop:DurationSource::Player;
    if(!next.duration) {
        next.caps&=~Seek;
        if(fresh) {
            next.duration=desktop->duration;
            next.durationSource=DurationSource::Desktop;
        } else if(same && last.reported_duration()) {
            next.duration=last.duration;
            next.durationSource=last.durationSource;
        } else if(metadataMs>0 && metadataMs>=sample.raw) {
            next.duration=metadataMs;
            next.durationSource=DurationSource::Metadata;
        } else if(lastLimit>0 && now>=limitSince+600 && lastLimit>=sample.raw) {
            next.duration=lastLimit;
            next.durationSource=DurationSource::SeekLimit;
        }
    }
    if(desktop && !fresh)next.desktopCaps&=~Seek;
    next.caps|=next.desktopCaps;

    // Some publishers emit all-zero placeholders or drop EndTime during
    // playback. Neither a missing range nor a cached range grants seek.
    const bool updated=sample.stamp && sample.stamp!=stamp;
    const bool cloud=next.source.starts_with(L"smtc/") && next.player.starts_with(L"网易云音乐");
    if(cloud && same && !next.repeatKnown && !next.repeat && !(next.caps&Repeat) && last.repeatKnown) {
        next.repeatKnown=true;next.repeat=last.repeat;
    }
    // CloudMusic can keep publishing a completely blank timeline (including a
    // zero FILETIME), or hold a single sample for an entire play. Don't grant
    // transport capabilities on the strength of a catalog duration.
    if(!rawSince || sample.raw!=raw || (!last.playing && next.playing && !last.localClock))rawSince=now;
    const bool frozen=anchored && sample.raw==raw && (last.localClock ||
        (last.playing && next.playing && now>=rawSince+1800));
    const bool blank=sample.raw<0 || (!sample.duration && !sample.raw);
    // A desktop slider can continue to move even when SMTC still supplies
    // a correct length but a frozen position. Require a compatible range.
    if(fresh && (!desktopSince || desktop->position!=desktopRaw || !last.playing))desktopSince=now;
    const bool desktopClock=fresh && (!sample.duration || std::abs(sample.duration-desktop->duration)<=1500) &&
        (!next.playing || now<desktopSince+5000);
    next.localClock=cloud && !desktopClock && (blank || frozen);
    const bool inferLoop=next.infer_loop();
    const bool nearEnd=next.duration>0 && expected>=next.duration-min(1200,next.duration/5);
    const bool single=next.playing && next.repeat==1 && next.duration>0;
    // Empty ranges during a track are common. A fresh return to zero at the
    // boundary, or a same-song replay notification, has a different meaning.
    const bool zero=sample.raw==0 && (updated || sample.republished);
    const bool replay=anchored && next.playing && (
        (nearEnd && sample.republished && (sample.raw<=0 || sample.raw==raw)) ||
        (zero && nearEnd && !emptyRange && raw>0) ||
        (zero && !single && next.duration && expected>=next.duration && !(inferLoop && emptyRange && !raw)) ||
        (zero && !next.duration && raw>0 && (next.repeat==1 || sample.republished)));
    if(sample.raw>=0)emptyRange=!sample.duration && !sample.raw;
    const bool valid=sample.raw>=0 && (sample.duration || sample.raw>0 || replay) &&
        (!next.duration || sample.raw<=next.duration);
    gaps=valid && sample.duration?0:min(3u,gaps+1);
    const bool seeked=valid && seekTarget>=0 && now<=seekUntil &&
        (updated || sample.raw!=raw) && std::abs(sample.raw-seekTarget)<1000;
    if(seeked || now>seekUntil)seekTarget=-1;
    if(single || (anchored && last.playing && !next.playing && next.repeat==1 && next.duration))
        expected%=next.duration;
    int position=expected;
    bool measured=false;
    if(replay && (sample.raw!=0 || !sample.duration || sample.age>2000)) {
        // Metadata changed at the end but the timeline still belongs to the
        // previous play. Don't extrapolate its stale stamp into the new play.
        position=0;
        measured=true;
    } else if(valid && (sample.raw!=raw || seeked || replay)) {
        position=timeline_position(sample.raw,single?0:next.duration,sample.age,next.rate,next.playing);
        if(single)position%=next.duration;
        measured=true;
    } else if((!sample.duration || (cloud && frozen)) && desktopClock &&
              desktop->sampled>desktopAt && desktop->position!=desktopRaw) {
        position=desktop->position;
        if(next.playing && (!anchored || last.playing))
            position=timeline_position(position,single?0:next.duration,now-desktop->sampled,next.rate,true);
        if(single)position%=next.duration;
        measured=true;
    } else if(!anchored && ((sample.raw==0 && !sample.duration) || (cloud && sample.raw<0 && next.playing))) {
        // An explicit zero can start a local clock, but the timestamp of an
        // empty range may be stale. Never extrapolate from that UTC stamp.
        raw=0;
        measured=true;
    }
    if(valid){raw=sample.raw;stamp=sample.stamp;}
    if(fresh){desktopAt=desktop->sampled;desktopRaw=desktop->position;}
    // A notification (even one with a fresh UTC timestamp) may just repeat
    // the last position. Keep advancing from the local anchor across those
    // events and freeze it at the pause edge, excluding time spent paused.
    if(anchored && last.playing && next.playing && !seeked && !replay && std::abs(position-expected)<200)
        position=expected;
    if(inferLoop && anchored && !measured && !seeked && !replay && position>=next.duration) {
        // Wait for a real track change at the boundary. Preserve the excess
        // across polls (and pause) so no polling delay accumulates per loop.
        int excess=position-next.duration;
        if(last.playing && (next.estimatedLoops || (next.playing && excess>=min(1200,next.duration/5)))) {
            next.estimatedLoops+=uint32_t(position/next.duration);
            position%=next.duration;
        } else endOverrun=excess;
    }
    next.position=next.duration?min(position,next.duration):position;
    next.sampled=(anchored || measured)?now:0;
}

} // namespace mb
