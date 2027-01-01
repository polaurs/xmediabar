#include "lyrics.hpp"
#include "qq_lyrics.hpp"
#include "desktop.hpp"
#include "http.hpp"
#include "json.hpp"
#include <shobjidl.h>
#include <propkey.h>
#include <propvarutil.h>
#include <wrl/client.h>

namespace mb {
namespace {
using Raw=LyricText;

wstring frame_text(std::span<const uint8_t> bytes,int encoding) {
    while(!bytes.empty() && bytes.back()==0 && (encoding==0 || encoding==3)) bytes=bytes.first(bytes.size()-1);
    if(bytes.empty())return {};
    if(encoding==0 || encoding==3) {
        std::string_view value(reinterpret_cast<const char*>(bytes.data()),bytes.size());
        return wide(value,encoding==3?CP_UTF8:28591);
    }
    bool be=encoding==2;
    if(bytes.size()>=2 && ((bytes[0]==0xff && bytes[1]==0xfe) || (bytes[0]==0xfe && bytes[1]==0xff))) {
        be=bytes[0]==0xfe;bytes=bytes.subspan(2);
    }
    wstring value;
    for(size_t i=0;i+1<bytes.size();i+=2) {
        wchar_t unit=wchar_t(bytes[i+be] | (bytes[i+!be]<<8));
        if(!unit)break;
        value+=unit;
    }
    return value;
}

wstring id3_lyrics(fs::path const& path) {
    std::ifstream f(path,std::ios::binary);
    uint8_t header[10]{};
    if (!f.read(reinterpret_cast<char*>(header),10) || memcmp(header,"ID3",3) || (header[3]!=3 && header[3]!=4) ||
        (header[5]&0xC0)) return {};
    auto num=[](const uint8_t* p, bool sync) -> uint32_t {
        uint32_t n=0;for(int i=0;i<4;++i)n=(n<<(sync?7:8))|p[i];return n;
    };
    auto count=num(header+6,true);
    if(count>16*1024*1024)return {};
    vector<uint8_t> data(count);
    if(!f.read(reinterpret_cast<char*>(data.data()),count))return {};
    wstring fallback;
    for(size_t i=0;i+10<=data.size() && data[i];) {
        const auto* frame=data.data()+i;
        auto size=num(frame+4,header[3]==4);
        i+=10;
        if(!size || size>data.size()-i)break;
        auto text=std::span<const uint8_t>(data.data()+i,size);
        i+=size;
        bool synced=!memcmp(frame,"SYLT",4);
        if((!synced && memcmp(frame,"USLT",4)) || size<7 || frame[9]!=0 || text[0]>3 || size>4*1024*1024)continue;
        if(synced && text[4]!=2)continue;
        int encoding=text[0];
        size_t step=encoding==0 || encoding==3 ? 1:2;
        size_t p=synced?6:4;
        auto eat=[&](size_t start) {
            for(size_t pos=start;pos+step<=size;pos+=step)
                if(!text[pos] && (step==1 || !text[pos+1])) return pos;
            return size_t(size);
        };
        p=eat(p)+step;
        if(p>=size) continue;
        if(!synced) {
            fallback=frame_text(text.subspan(p),encoding);
            continue;
        }
        wstring lines;
        while(p<size && lines.size()<1024*1024) {
            size_t end=eat(p);
            if(end+step+4>size)break;
            auto value=frame_text(text.subspan(p,end-p),encoding);
            uint32_t time=num(text.data()+end+step,false);
            p=end+step+4;
            if(time>86400000 || value.empty())continue;
            wchar_t stamp[48];
            swprintf_s(stamp,L"[%02u:%02u.%03u]",time/60000,time/1000%60,time%1000);
            lines+=stamp;lines+=value;lines+=L'\n';
        }
        if(!lines.empty())return lines;
    }
    return fallback;
}

wstring embedded(fs::path const& path) {
    if (lower(path.extension().wstring())==L".mp3") if(auto s=id3_lyrics(path);!s.empty())return s;
    Microsoft::WRL::ComPtr<IPropertyStore> props;
    if(FAILED(SHGetPropertyStoreFromParsingName(path.c_str(),nullptr,GPS_BESTEFFORT,IID_PPV_ARGS(&props))))return {};
    PROPVARIANT value{};
    wstring result;
    if(SUCCEEDED(props->GetValue(PKEY_Music_Lyrics,&value)) && value.vt==VT_LPWSTR && value.pwszVal)
        result=wstring(value.pwszVal).substr(0,4*1024*1024);
    PropVariantClear(&value);
    return result;
}
bool audio_file(fs::path const& p) {
    auto ext=lower(p.extension().wstring());
    return ext==L".mp3" || ext==L".flac" || ext==L".m4a" || ext==L".ogg" || ext==L".oga" ||
           ext==L".opus" || ext==L".wma" || ext==L".wav";
}
Raw local_file(fs::path const& p) {
    if (p.empty()) return {};
    std::error_code ec;
    if (!fs::is_regular_file(p,ec))return {};
    if (audio_file(p)) {
        if(auto item=tagged_lyrics(p))return item;
        return {embedded(p),{},{},L"本地内嵌"};
    }
    Raw result;
    result.main=decode_text(read_file(p));
    if (result.main.empty())return {};
    auto ext=lower(p.extension().wstring());
    if(ext==L".qrc" || ext==L".xml" || ext==L".ttml"){
        auto text=parse_lyrics(result.main,0);
        if(!text.timed || text.lines.empty())return {};
    }
    auto stem=p.parent_path()/p.stem();
    for(auto layer:{L".trans.lrc",L".translation.lrc",L".zh.lrc"}) {
        auto file=fs::path(stem.wstring()+layer);
        if(fs::is_regular_file(file,ec)) { result.translation=decode_text(read_file(file));break; }
    }
    result.roman=decode_text(read_file(fs::path(stem.wstring()+L".roma.lrc")));
    result.provider=L"本地 · "+p.extension().wstring().substr(p.extension().empty()?0:1);
    return result;
}

Raw local(LyricQuery const& query,std::atomic<bool> const& cancel) {
    if(query.folder.empty() && !query.library)return {};
    auto const& t=query.track;
    vector<wstring> names;
    if(!t.artist.empty()) {
        names.push_back(filename(t.artist+L" - "+t.title));
        names.push_back(filename(t.title+L" - "+t.artist));
    }
    names.push_back(filename(t.title));
    if(auto base=untranslated_title(t.title);!base.empty()){
        if(!t.artist.empty()){
            names.push_back(filename(t.artist+L" - "+base));
            names.push_back(filename(base+L" - "+t.artist));
        }
        names.push_back(filename(base));
    }
    auto dirs=query.library?query.library->find(names,cancel):vector<fs::path>{query.folder};
    auto lookup=[&](std::initializer_list<PCWSTR> extensions)->Raw {
        for(auto const& dir:dirs)for(auto const& base:names)if(!base.empty()) {
            for(auto ext:extensions) {
                if(cancel)return {};
                auto path=dir/(base+ext);
                if(!available_file(path))continue;
                if(auto candidate=local_file(path))return candidate;
            }
        }
        return {};
    };
    if(query.embedded)if(auto item=lookup({L".mp3",L".flac",L".m4a",L".ogg",L".oga",L".opus",L".wma",L".wav"}))return item;
    return lookup({L".ttml",L".yrc",L".qrc",L".lrc",L".spl",L".srt",L".vtt",L".xml",L".txt"});
}

wstring normalized(wstring_view value) {
    auto s=lower(trim(value));
    std::erase_if(s,[](wchar_t c){return c<=32 || wcschr(L"·-—_.,，。'’()（）[]【】",c);});
    return s;
}
bool match(Track const& t,wstring_view title,wstring_view artist,int length) {
    if(normalized(title)!=normalized(t.title))return false;
    if(t.duration>0 && length>0 && std::abs(t.duration-length)>5500)return false;
    auto who=normalized(t.artist), credit=normalized(artist);
    if (who.empty())return true;
    if (credit.empty())return false;
    return who==credit || (min(who.size(),credit.size())>=2 &&
        (who.find(credit)!=wstring::npos || credit.find(who)!=wstring::npos));
}
// Matching words can tolerate an abbreviated credit. Borrowing a clock from
// the catalog needs a stronger match and must not silently switch recordings.
int recording_score(Track const& t,wstring_view title,wstring_view artist,wstring_view album) {
    auto credits=[](wstring_view value) {
        auto s=normalized(value);
        for(auto& c:s)if(c==L'、' || c==L'&')c=L'/';
        return s;
    };
    auto who=credits(t.artist);
    auto name=normalized(t.title);
    if(who.empty() || who!=credits(artist) || name.empty() || name!=normalized(title))return 0;
    auto release=normalized(t.album);
    if(release.empty() || album.empty())return 1;
    return release==normalized(album)?2:0;
}
Raw from_lrc_json(Json const& obj, Track const& t) {
    if(!obj || !match(t,str(obj,L"trackName"),str(obj,L"artistName"),ms(number(obj,L"duration"))))return {};
    auto main=str(obj,L"syncedLyrics");
    if(main.empty())main=str(obj,L"plainLyrics");
    Raw result{main,{},{},L"LRCLIB"};
    if(recording_score(t,str(obj,L"trackName"),str(obj,L"artistName"),str(obj,L"albumName")))
        result.matchedDuration=ms(number(obj,L"duration"));
    return result;
}
Raw lrclib(Track const& t,std::atomic<bool> const& cancel) {
    wstring args=L"track_name="+url_part(t.title)+L"&artist_name="+url_part(t.artist);
    if(t.duration>0 && !t.album.empty() && !t.artist.empty()) {
        auto resp=request(Endpoint::Lrclib,L"/api/get-cached?"+args+L"&album_name="+url_part(t.album)+L"&duration="+
                          std::to_wstring((int64_t(t.duration)+500)/1000),{},1024*1024,&cancel);
        if(resp) {
            auto item=from_lrc_json(parse_json(resp.text()),t);
            if(item)return item;
        }
    }
    if(cancel || t.artist.empty())return {};
    auto resp=request(Endpoint::Lrclib,L"/api/search?"+args,{},3*1024*1024,&cancel);
    List list{nullptr};
    if(!resp || !List::TryParse(wide(resp.text()),list))return {};
    Raw best;
    int score=INT_MAX;
    bool ambiguous=false;
    for(auto const& v:list) {
        if(v.ValueType()!=js::JsonValueType::Object)continue;
        auto obj=v.GetObject();
        auto item=from_lrc_json(obj,t);
        if(!item)continue;
        int diff=t.duration?std::abs(ms(number(obj,L"duration"))-t.duration):
            (2-recording_score(t,str(obj,L"trackName"),str(obj,L"artistName"),str(obj,L"albumName")))*60000;
        if(str(obj,L"syncedLyrics").empty())diff=min(diff,INT_MAX-30000)+30000;
        if(diff<score){best=item;score=diff;ambiguous=false;}
        else if(diff==score && std::abs(best.matchedDuration-item.matchedDuration)>1000)ambiguous=true;
    }
    if(ambiguous)best.matchedDuration=0;
    return best;
}
Raw lookup_id(wstring_view key,std::atomic<bool> const& cancel) {
    if(cancel || !lyric_key(key) || key[0]==L'Q')return {};
    auto id=wstring(key.substr(1));
    if(key.front()==L'L') {
        auto response=request(Endpoint::Lrclib,L"/api/get/"+id,{},2*1024*1024,&cancel);
        if(!response || cancel)return {};
        auto item=parse_json(response.text());
        if(!item || number(item,L"id")!=wcstod(id.c_str(),nullptr))return {};
        auto main=str(item,L"syncedLyrics");
        if(main.empty())main=str(item,L"plainLyrics");
        return {main,{},{},L"LRCLIB"};
    }
    auto response=request(Endpoint::Netease,L"/api/song/lyric?lv=-1&kv=-1&tv=-1&rv=-1&yv=-1&id="+id,{},2*1024*1024,&cancel);
    if(!response || cancel)return {};
    auto doc=parse_json(response.text());
    Raw item;
    item.main=str(object(doc,L"yrc"),L"lyric");
    if(item.main.empty())item.main=str(object(doc,L"lrc"),L"lyric");
    item.translation=str(object(doc,L"tlyric"),L"lyric");
    item.roman=str(object(doc,L"romalrc"),L"lyric");
    item.provider=L"网易云音乐";
    return item;
}
Raw cloud(Track const& t,std::atomic<bool> const& cancel) {
    // Public metadata and text endpoints only. No authentication or audio URLs.
    if(t.artist.empty()) return {};
    auto resp=request(Endpoint::Netease,L"/api/search/get?type=1&limit=8&offset=0&s="+url_part(t.title+L" "+t.artist),{},1024*1024,&cancel);
    if(!resp)return {};
    const auto songs=parse_candidates(L'N',resp.text());
    const LyricCandidate* best=nullptr;
    int score=-1;
    bool ambiguous=false;
    for(auto const& song:songs) {
        if(cancel)return {};
        int rank=recording_score(t,song.title,song.artist,song.album);
        if(!match(t,song.title,song.artist,song.length) &&
           (!rank || (t.duration && song.length && std::abs(t.duration-song.length)>5500)))continue;
        if(rank>score){
            best=&song;score=rank;ambiguous=false;
        } else if(rank==score) {
            if(std::abs(song.length-best->length)>1000)ambiguous=true;
            if(t.duration && song.length && (!best->length ||
               std::abs(song.length-t.duration)<std::abs(best->length-t.duration)))best=&song;
        }
    }
    if(!best)return {};
    auto result=lookup_id(best->key,cancel);
    if(score>0 && !ambiguous)result.matchedDuration=best->length;
    return result;
}
Raw lx_local(Track const& t,std::atomic<bool> const& cancel) {
    auto r=request(Endpoint::Lx,L"/lyric-all",{},1024*1024,&cancel);
    if (!r || cancel)return {};
    auto verify=request(Endpoint::Lx,L"/status?filter=status,name,singer,albumName,duration",{},65536,&cancel);
    auto now=verify?parse_lx(verify.text()):std::nullopt;
    if (!now || now->identity()!=t.identity())return {};
    auto obj=parse_json(r.text());
    auto words=str(obj,L"lxlyric");
    auto plain=str(obj,L"lyric");
    if(!words.empty() && parse_lyrics(words,t.duration).syllables)
        return {std::move(words),str(obj,L"tlyric"),str(obj,L"rlyric"),L"洛雪音乐 · 逐字"};
    return {std::move(plain),str(obj,L"tlyric"),str(obj,L"rlyric"),L"洛雪音乐"};
}

Raw cached(fs::path const& file,int duration=0) {
    std::error_code ec;
    auto time=fs::last_write_time(file,ec);
    if(ec || fs::file_time_type::clock::now()-time>24h*30)return {};
    auto j=parse_json(utf8(decode_text(read_file(file))));
    if(!j)return {};
    auto previous=number(j,L"duration");
    if(duration>0 && (previous<=0 || std::abs(previous-duration)>5000))return {};
    Raw result{str(j,L"main"),str(j,L"translation"),str(j,L"roman"),str(j,L"provider")+L" · 缓存"};
    if(previous>0 && previous<=24*60*60*1000 && previous==std::floor(previous))result.matchedDuration=int(previous);
    return result;
}
void cache_raw(fs::path const& file,Raw const& text,int duration=0) {
    Json doc;
    put(doc,L"main",text.main); put(doc,L"translation",text.translation);
    put(doc,L"roman",text.roman); put(doc,L"provider",text.provider);
    if(duration>0)put(doc,L"duration",duration);
    auto bytes=utf8(doc.Stringify().c_str());
    if(bytes.size()>4*1024*1024 || !write_atomic(file,bytes))return;
    std::error_code ec;
    vector<std::pair<fs::file_time_type,fs::path>> entries;
    for (auto const& e:fs::directory_iterator(file.parent_path(),ec)) {
        if(!managed_cache(e.path()) || !e.is_regular_file(ec) ||
           (GetFileAttributesW(e.path().c_str())&FILE_ATTRIBUTE_REPARSE_POINT))continue;
        auto stamp=e.last_write_time(ec);
        if(!ec)entries.emplace_back(stamp,e.path());
    }
    std::sort(entries.rbegin(),entries.rend());
    uint64_t total=0;
    for(size_t i=0;i<entries.size();++i) {
        auto const& path=entries[i].second;
        auto size=fs::file_size(path,ec);
        if(ec)continue;
        total+=size;
        if(i>=512 || total>64*1024*1024)fs::remove(path,ec);
    }
}
} // namespace

LyricResult find_lyrics(LyricQuery const& q,std::atomic<bool> const& cancel) {
    if(q.search)return lookup_candidates(q,cancel);
    LyricResult out;
    auto const& t=q.track;
    const auto id=t.identity();
    out.doc.identity=id;
    if (id.empty()) return out;
    auto accept=[&](Raw const& item) {
        if(!item || cancel)return false;
        int length=item.matchedDuration>0 && item.matchedDuration<=24*60*60*1000?item.matchedDuration:0;
        auto doc=parse_lyrics(item.main,t.duration?t.duration:length);
        if(doc.lines.empty())return false;
        if(!length)length=doc.declaredDuration;
        if(!length)length=out.matchedDuration;
        out.matchedDuration=length && (!doc.timed || doc.lines.back().start<length)?length:0;
        if(!item.translation.empty())overlay(doc,parse_lyrics(item.translation,t.duration));
        if(!item.roman.empty())overlay(doc,parse_lyrics(item.roman,t.duration),true);
        doc.identity=id; doc.source=item.provider;
        out.doc=std::move(doc);
        return true;
    };
    if (!q.overrideFile.empty()) {
        if(!accept(local_file(q.overrideFile)))out.status=L"指定的歌词不可用，可重新选择或恢复自动匹配";
        return out;
    }
    int provider=track_provider(q.provider,t);
    if(lyric_key(q.match) && lyric_enabled(provider,q.match[0])) {
        auto chosen=q.cacheDir/(id+L"-"+q.match+L".xlyric");
        auto const& selected=q.selection;
        auto accept_choice=[&](Raw& item){
            if(selected && selected->key==q.match && selected->length>0 &&
               recording_score(t,selected->title,selected->artist,selected->album))
                item.matchedDuration=selected->length;
            return accept(item);
        };
        if(q.cache && !q.cacheDir.empty() && !q.force) {
            auto saved=cached(chosen);
            if(accept_choice(saved))return out;
        }
        auto item=q.match[0]==L'Q'?qq::fetch(q.match,cancel,out.status):lookup_id(q.match,cancel);
        if(accept_choice(item)) {
            if(q.cache && !q.cacheDir.empty() && !cancel)cache_raw(chosen,item,out.matchedDuration);
        } else if(out.status.empty())out.status=L"所选版本暂不可用，可重新选择或恢复自动";
        return out;
    }
    if(accept(local(q,cancel))){out.local=true;return out;}
    if(cancel)return out;
    if(q.lx && t.source==L"lx" && accept(lx_local(t,cancel)))return out;
    if(!provider) {
        out.status=qq_scope(q.provider)?L"仅在 QQ 音乐 SMTC 会话中在线匹配":
            qq_smtc(t.source,t.app)?L"已连接 QQ 音乐 SMTC，可在匹配来源开启 QQ 音乐歌词":L"可从设置中选择本地歌词或开启在线匹配";
        return out;
    }
    auto file=q.cacheDir/(id+L"-"+std::to_wstring(provider)+L".xlyric");
    if(q.cache && !q.cacheDir.empty() && !q.force && accept(cached(file,t.duration)))return out;
    wstring problem;
    for(auto source:lyric_order(provider)) {
        if(cancel)break;
        try {
            Raw result=source==L'Q'?qq::match(t,cancel,problem):source==L'N'?cloud(t,cancel):lrclib(t,cancel);
            if(!result && !cancel && source!=L'Q')if(auto base=untranslated_title(t.title);!base.empty()) {
                auto alias=t;alias.title=std::move(base);
                result=source==L'N'?cloud(alias,cancel):lrclib(alias,cancel);
            }
            if(accept(result)) {
                if(q.cache && !cancel && !q.cacheDir.empty())cache_raw(file,result,t.duration?t.duration:out.matchedDuration);
                return out;
            }
            if(!result && !cancel && !out.matchedDuration && result.matchedDuration>0 &&
               result.matchedDuration<=24*60*60*1000)out.matchedDuration=result.matchedDuration;
        } catch (...) { /* try the next enabled provider */ }
    }
    out.status=problem.empty()?L"未匹配到歌词，可选择本地文件":std::move(problem);
    return out;
}
void LyricService::run() {
    Apartment apartment;
    while(true) {
        LyricQuery q;
        uint64_t id;
        fs::path purge;
        {
            std::unique_lock lock(mutex);
            ready.wait(lock,[&]{return stop || next.has_value();});
            if(stop)return;
            q=std::move(*next);next.reset();id=generation;cancelled=false;
            purge.swap(pendingPurge);
        }
        auto result=make_shared<LyricResult>();
        try {
            if(!purge.empty()) {
                size_t failed=purge_lyric_cache(purge);
                if(q.purge) {
                    result->purged=true;
                    result->doc.identity=q.track.identity();
                    result->status=failed?L"有缓存文件未能清除，请检查目录权限":L"已清除本机歌词缓存";
                }
            }
            if(!q.purge)*result=find_lyrics(q,cancelled);
        }
        catch (...) { result->status=L"无法读取歌词";result->doc.identity=q.track.identity(); }
        std::lock_guard lock(mutex);
        if(!stop && id==generation && !cancelled) {
            result->revision=id;
            published=std::move(result);
        }
    }
}
void LyricService::submit(LyricQuery q) {
    std::lock_guard lock(mutex);
    if(!thread.joinable())thread=std::thread([this]{run();});
    ++generation; cancelled=true;
    if(q.purge)pendingPurge=q.cacheDir;
    next=std::move(q);published.reset();
    ready.notify_one();
}
shared_ptr<const LyricResult> LyricService::current() {
    std::lock_guard lock(mutex);
    return published;
}
void LyricService::close() {
    {std::lock_guard lock(mutex);stop=true;cancelled=true;ready.notify_one();}
    if(thread.joinable())thread.join();
}
LyricService::~LyricService(){close();}
} // namespace mb
