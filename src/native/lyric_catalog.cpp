#include "lyrics.hpp"
#include "json.hpp"
#include "http.hpp"
#include "qq_lyrics.hpp"

namespace mb {
// Treat only a translation in a different script as a secondary spelling.
// Keep recording qualifiers and same-language subtitles as part of the name.
wstring untranslated_title(wstring_view title) {
    auto full=trim(title);
    if(full.size()<4)return {};
    wchar_t open=full.back()==L')'?L'(':full.back()==L'）'?L'（':0;
    if(!open)return {};
    auto mark=full.rfind(open);
    if(mark==full.npos || !mark)return {};
    auto alias=trim(full.substr(mark+1,full.size()-mark-2)),base=trim(full.substr(0,mark));
    if(alias.empty() || alias.size()>64 || base.empty())return {};
    bool chinese=false,foreign=false;
    for(auto c:alias){
        if(c>=0x3400 && c<=0x9fff)chinese=true;
        else if(!wcschr(L" ，。！？·、—…「」『』的",c))return {};
    }
    for(wstring_view term:{L"版",L"现场",L"翻唱",L"混音",L"伴奏",L"合唱",L"剪辑",L"重制",L"配乐",
        L"演唱",L"巡演",L"变速",L"加速",L"慢速",L"纯音乐",L"纯享",L"精选",L"录音",L"插曲",L"主题曲",L"片尾",L"片头"})
        if(alias.find(term)!=alias.npos)return {};
    for(auto c:base)if((c>=L'A' && c<=L'Z') || (c>=L'a' && c<=L'z') || (c>=0x00c0 && c<=0x024f) ||
        (c>=0x0370 && c<=0x052f) || (c>=0x3040 && c<=0x30ff) || (c>=0xac00 && c<=0xd7a3))foreign=true;
    return chinese && foreign?base:L"";
}
bool lyric_key(wstring_view key) {
    return key.size()>=2 && key.size()<=17 && (key[0]==L'L' || key[0]==L'N' || key[0]==L'Q') &&
           key[1]!=L'0' && key.find_first_not_of(L"0123456789",1)==wstring::npos;
}
int track_provider(int setting,Track const& track) {
    if(qq_scope(setting) && !qq_smtc(track.source,track.app))return 0;
    auto code=base_order(setting);
    return lyric_order(code).empty()?0:code;
}
bool lyric_enabled(int provider,wchar_t kind) {
    return lyric_order(provider).find(kind)!=wstring_view::npos;
}
PCWSTR lyric_provider_name(wchar_t kind) {
    return kind==L'L'?L"LRCLIB":kind==L'Q'?L"QQ 音乐":kind==L'N'?L"网易云音乐":L"";
}
wstring lyric_label(wstring_view key) {
    if(!lyric_key(key))return {};
    return wstring(lyric_provider_name(key[0]))+L"  ·  "+wstring(key.substr(1));
}
namespace {
wstring artist_names(Json const& song) {
    auto artists=array(song,L"artists");
    if(!artists)artists=array(song,L"ar");
    wstring result;
    if(artists)for(auto const& artist:artists) {
        if(artist.ValueType()!=js::JsonValueType::Object)continue;
        auto part=clean(str(artist.GetObject(),L"name"));
        if(part.empty())continue;
        if(!result.empty())result+=L" / ";
        result+=part;
        if(result.size()>256)break;
    }
    return clean(result);
}
}
vector<LyricCandidate> parse_candidates(wchar_t kind,std::string_view json) {
    vector<LyricCandidate> out;
    if((kind!=L'L' && kind!=L'N') || json.empty() || json.size()>3*1024*1024)return out;
    List songs{nullptr};
    if(kind==L'N')songs=array(object(parse_json(json),L"result"),L"songs");
    else if(!List::TryParse(wide(json),songs)){
        auto root=parse_json(json);songs=array(root,L"tracks");
        if(!songs)songs=array(root,L"results");
    }
    if(!songs)return out;
    std::set<wstring> seen;
    for(auto const& v:songs) {
        if(v.ValueType()!=js::JsonValueType::Object)continue;
        auto entry=v.GetObject();
        auto numberId=number(entry,L"id");
        if(numberId<1 || numberId>9e15 || std::floor(numberId)!=numberId)continue;
        LyricCandidate item;
        item.key=wstring(1,kind)+std::to_wstring(int64_t(numberId));
        if(seen.contains(item.key))continue;
        if(kind==L'L') {
            item.title=clean(str(entry,L"trackName"));
            item.artist=clean(str(entry,L"artistName"));
            item.album=clean(str(entry,L"albumName"));
            item.length=ms(number(entry,L"duration"));
            item.timed=entry.GetNamedBoolean(L"hasSyncedLyrics",false) || entry.GetNamedBoolean(L"hasWordSync",false);
            if(entry.GetNamedBoolean(L"instrumental",false))continue;
        } else {
            item.title=clean(str(entry,L"name"));item.artist=artist_names(entry);
            item.album=clean(str(object(entry,L"album"),L"name"));
            if(item.album.empty())item.album=clean(str(object(entry,L"al"),L"name"));
            auto length=number(entry,L"duration");
            if(length<=0)length=number(entry,L"dt");
            item.length=ms(length/1000.);
        }
        if(item.title.empty())continue;
        seen.insert(item.key);
        out.push_back(std::move(item));
        if(out.size()>=16)break;
    }
    return out;
}
LyricResult lookup_candidates(LyricQuery const& q,std::atomic<bool> const& cancel) {
    LyricResult result;auto const& t=q.track;
    result.doc.identity=t.identity();
    if(t.title.empty()){result.status=L"播放歌曲后可查找其他版本";return result;}
    auto order=lyric_order(track_provider(q.provider,t));
    if(order.empty()){result.status=qq_scope(q.provider)?L"只对 QQ 音乐 SMTC 开启了在线匹配":L"请先在匹配来源中开启在线匹配";return result;}
    wstring problem;
    if(!q.qqReference.empty()) {
        if(order.find(L'Q')==wstring_view::npos){result.status=L"请先启用 QQ 音乐歌词";return result;}
        result.choices=qq::from_reference(q.qqReference,cancel,problem);
        result.status=!problem.empty()?problem:result.choices.empty()?L"QQ 音乐未找到该编号":L"请核对歌曲和时长，点击下方版本后才会应用";
        return result;
    }
    bool failed=false,limited=false;
    for(wchar_t kind:order) {
        if(cancel)break;
        if(kind==L'Q'){
            auto items=qq::search(t,cancel,problem);
            failed|=!problem.empty();
            auto best=qq::choose(t,items);
            for(auto& item:items)if(item.key==best)result.choices.push_back(item);
            for(auto& item:items)if(item.key!=best)result.choices.push_back(std::move(item));
            continue;
        }
        auto query=kind==L'N'?L"/api/search/get?type=1&limit=16&offset=0&s="+url_part(trim(t.title+L" "+t.artist)):
            L"/api/v2/search?track_name="+url_part(t.title)+(t.artist.empty()?L"":L"&artist_name="+url_part(t.artist));
        try {
            auto response=request(kind==L'N'?Endpoint::Netease:Endpoint::Lrclib,query,{},1024*1024,&cancel);
            if(!response) {limited|=response.status==429;failed=true;continue;}
            auto list=parse_candidates(kind,response.text());
            auto score=[&](LyricCandidate const& a) {
                auto diff=t.duration>0 && a.length?std::abs(a.length-t.duration):6000;
                int cost=min(60000,diff);
                if(lower(a.title)!=lower(t.title))cost+=45000;
                if(!t.artist.empty() && lower(a.artist)!=lower(t.artist))cost+=22000;
                if(!t.album.empty() && lower(a.album)!=lower(t.album))cost+=8000;
                if(a.timed)cost-=2400;
                return cost;
            };
            std::stable_sort(list.begin(),list.end(),[&](auto const& a,auto const& b){return score(a)<score(b);});
            for(auto& item:list)result.choices.push_back(std::move(item));
        } catch(...){failed=true;}
    }
    if(result.choices.empty())result.status=!problem.empty()?problem:limited?L"来源暂时限流，请稍后重试":failed?L"连接来源失败，可选择本地文件":L"未找到其他版本";
    else result.status=std::to_wstring(result.choices.size())+L" 个版本"+(failed?L" · 部分来源不可用":L"");
    return result;
}
bool managed_cache(fs::path const& p) {
    if(p.extension()!=L".xlyric")return false;
    auto base=p.stem().wstring();
    if(base.size()<18 || base[16]!=L'-' || base.find_first_not_of(L"0123456789abcdef")!=16)return false;
    auto tail=wstring_view(base).substr(17);
    if(lyric_key(tail))return true;
    if(tail.size()>2 || tail.front()==L'0' || tail.find_first_not_of(L"0123456789")!=wstring_view::npos)return false;
    int code=tail.front()-L'0';
    if(tail.size()==2)code=code*10+tail.back()-L'0';
    return !lyric_order(code).empty();
}
size_t purge_lyric_cache(fs::path const& dir) {
    if(dir.empty())return 0;
    std::error_code ec;
    if(!fs::exists(dir,ec) && !ec)return 0;
    if(ec || !fs::is_directory(dir,ec) || (GetFileAttributesW(dir.c_str())&FILE_ATTRIBUTE_REPARSE_POINT))return 1;
    size_t failed=0;
    for(fs::directory_iterator it(dir,ec),end;it!=end && !ec;it.increment(ec)){
        auto const& file=it->path();std::error_code error;
        if(!managed_cache(file) || !it->is_regular_file(error) ||
            (GetFileAttributesW(file.c_str())&FILE_ATTRIBUTE_REPARSE_POINT))continue;
        if(!fs::remove(file,error) && error)++failed;
    }
    return failed+(ec?1:0);
}
} // namespace mb
