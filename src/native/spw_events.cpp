#include "spw.hpp"
#include "json.hpp"

namespace mb {
namespace {
constexpr size_t maxEvent=4*1024*1024;
bool boolean(Json const& j,PCWSTR key,bool fallback=false) {
    if(!j)return fallback;
    auto v=j.GetNamedValue(key,nullptr);
    return v && v.ValueType()==js::JsonValueType::Boolean?v.GetBoolean():fallback;
}
int64_t counter(Json const& j,PCWSTR key) {
    auto v=number(j,key,-1);
    return v>=0 && v<=9007199254740991. && std::floor(v)==v?int64_t(v):-1;
}
void sample(Track& track,Json const& playback) {
    auto state=str(playback,L"state");
    track.playing=state==L"playing" && boolean(playback,L"playing");
    track.rate=number(playback,L"playbackRate",1);
    if(track.rate<=0 || track.rate>16)track.rate=1;
    track.sampled=ticks();
    auto clock=std::chrono::system_clock::now().time_since_epoch();
    int64_t epoch=std::chrono::duration_cast<std::chrono::milliseconds>(clock).count();
    int64_t stamp=counter(playback,L"sampledAtMs");
    double position=double(bounded_ms(counter(playback,L"positionMs")));
    if(track.playing && stamp>0 && stamp<epoch)position+=double(epoch-stamp)*track.rate;
    track.position=int(min(position,double(track.duration?track.duration:INT_MAX)));
}
wstring artists(wstring_view s) {
    auto text=lower(trim(s));
    std::erase_if(text,[](wchar_t c){return iswspace(c) || c==L',' || c==L'/' || c==L'&' || c==L'、' || c==L'，';});
    return text;
}
wstring summary(wstring_view status) {
    if(status==L"instrumental")return L"插件标记为纯音乐";
    if(status==L"loading")return L"插件正在查找歌词";
    if(status==L"following_host")return L"插件正在跟随播放器";
    if(status==L"ready")return L"插件返回的歌词无法解析";
    return L"插件暂无可用歌词";
}
}
bool SpwFrame::matches(Track const& current) const {
    if(current.player!=L"椒盐音乐" || sampled.title.empty() || key.empty())return false;
    if(lower(trim(current.title))!=lower(trim(sampled.title)))return false;
    if(sampled.duration && current.duration && std::abs(current.duration-sampled.duration)>2000)return false;
    if(!sampled.album.empty() && !current.album.empty() && lower(trim(current.album))!=lower(trim(sampled.album)))return false;
    auto a=artists(current.artist),b=artists(sampled.artist);
    if(!a.empty() && !b.empty())return a==b;
    return current.duration>0 && sampled.duration>0 && !current.album.empty() && !sampled.album.empty();
}
void SpwEvents::dispatch() {
    if(data.empty() || (event!="snapshot" && event!="playback"))return;
    auto json=parse_json(data);
    if(!json || counter(json,L"protocolVersion")!=1)return;
    auto session=str(json,L"sessionId");
    auto revision=counter(json,L"revision"),trackRevision=counter(json,L"trackRevision");
    if(session.empty() || session.size()>256 || revision<0 || trackRevision<0)return;
    if(event=="playback") {
        auto serial=counter(json,L"playbackRevision");
        if(session!=current.session || revision!=current.revision || trackRevision!=current.trackRevision ||
           serial<=current.playbackRevision || current.key.empty() || current.key!=str(json,L"trackKey"))return;
        current.playbackRevision=serial;
        auto duration=bounded_ms(counter(json,L"durationMs"));
        if(duration)current.sampled.duration=duration;
        sample(current.sampled,json);
        if(str(json,L"state")==L"stopped") {
            current.sampled={};current.document.reset();current.key.clear();current.status=L"等待椒盐音乐播放";
        }
        publish(current);return;
    }
    if(session==current.session && (revision<=current.revision || trackRevision<current.trackRevision))return;
    auto id=object(json,L"identity"),song=object(json,L"track"),playback=object(json,L"playback");
    auto key=str(id,L"trackKey");
    SpwFrame next;
    next.session=session;next.revision=revision;next.trackRevision=trackRevision;
    next.status=L"等待椒盐音乐播放";
    if(song && boolean(json,L"active",true) && str(playback,L"state")!=L"stopped") {
        if(key.empty() || key.size()>256 || session!=str(id,L"sessionId") || trackRevision!=counter(id,L"trackRevision"))return;
        next.key=key;
        auto& track=next.sampled;
        track.title=clean(str(song,L"title"));track.artist=clean(str(song,L"artist"));track.album=clean(str(song,L"album"));
        track.duration=bounded_ms(counter(song,L"durationMs"));
        sample(track,playback);
        auto body=object(json,L"lyrics");
        auto status=str(body,L"status");
        next.status=summary(status);
        if(status==L"ready" && boolean(body,L"available")) {
            auto ttml=str(body,L"ttml");
            Lyrics document;
            if(ttml.find(L"<tt")!=ttml.npos)document=parse_lyrics(ttml,track.duration);
            bool xml=!document.lines.empty() && document.timed;
            if(!xml)document=parse_lyrics(str(body,L"spl"),track.duration);
            if(!document.lines.empty() && document.timed) {
                // The plugin has already processed offsets in the original
                // file. Its total is positive for delay, unlike our clock.
                document.offset=-int(clamp(number(body,L"offsetMs"),-600000.,600000.));
                document.identity=track.identity();
                document.source=xml?L"SPW Lyrics · TTML":L"SPW Lyrics · SPL";
                next.document=make_shared<Lyrics>(std::move(document));
                next.status=L"已同步插件歌词与进度";
            }
        }
    }
    current=std::move(next);publish(current);
}
void SpwEvents::finish_line() {
    if(first && line.starts_with("\xef\xbb\xbf"))line.erase(0,3);
    first=false;
    if(line.empty()) {
        try {dispatch();} catch(winrt::hresult_error const&) {}
        event.clear();data.clear();return;
    }
    auto colon=line.find(':');
    if(colon==0)return;
    std::string_view field(line),value;
    if(colon!=string::npos) {
        field=field.substr(0,colon);value=std::string_view(line).substr(colon+1);
        if(value.starts_with(" "))value.remove_prefix(1);
    }
    if(field=="event")event=value;
    if(field=="data"){data.append(value);data.push_back('\n');}
}
bool SpwEvents::push(std::string_view chunk) {
    // Split byte sequences only on ASCII line endings. UTF-8 can straddle
    // any read, as can a CRLF. A partial frame is discarded on reconnect.
    for(auto byte:chunk) {
        if(byte=='\n' && cr){cr=false;continue;}
        cr=byte=='\r';
        if(cr || byte=='\n') {finish_line();line.clear();}
        else {
            if(line.size()+data.size()>=maxEvent)return false;
            line.push_back(byte);
        }
    }
    return true;
}
} // namespace mb
