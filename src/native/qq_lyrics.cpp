#include "qq_lyrics.hpp"
#include "http.hpp"
#include "json.hpp"
#include <wincrypt.h>

namespace mb::qq {
namespace {
constexpr wchar_t musicPath[]=L"/cgi-bin/musicu.fcg";
constexpr wchar_t suggestions[]=L"/splcloud/fcgi-bin/smartbox_new.fcg?format=json&key=";
constexpr size_t maxSongs=8;
constexpr size_t maxLayer=1024*1024;
using Cancel=std::atomic<bool> const&;

bool valid_key(wstring_view key) {
    if(!lyric_key(key) || key[0]!=L'Q' || key.size()>11)return false;
    return key.size()<11 || key.substr(1)<=L"4294967295";
}
wstring key_for(Json const& item) {
    auto text=str(item,L"id");
    if(!text.empty())return valid_key(L"Q"+text)?L"Q"+text:L"";
    double id=number(item,L"id");
    if(id<1 || id>UINT32_MAX || std::floor(id)!=id)return {};
    return L"Q"+std::to_wstring(uint32_t(id));
}
wstring issue(DWORD status) {
    if(status==429)return L"QQ 音乐暂时限流，请稍后重试";
    if(status==401 || status==403)return L"QQ 音乐未开放当前内容，可选择本地歌词";
    return L"暂时无法连接 QQ 音乐，可重试或选择本地歌词";
}
Json checked(Response const& response,wstring& problem) {
    if(!response){problem=issue(response.status);return nullptr;}
    auto doc=parse_json(response.text());
    if(!doc || number(doc,L"code",-1)!=0){problem=L"QQ 音乐暂未返回可用数据";return nullptr;}
    return doc;
}
wstring scrub(wstring_view input) {
    auto s=lower(trim(display_entities(input)));
    std::erase_if(s,[](wchar_t c){return c<=32 || wcschr(L"·-—_.,，。'’()（）[]【】「」『』\u3000",c);});
    return s;
}
std::set<wstring> credits(wstring_view value) {
    std::set<wstring> out;
    while(!value.empty()){
        auto end=value.find_first_of(L"/／&＆、;；,，|");
        auto part=scrub(value.substr(0,end));
        if(!part.empty())out.insert(std::move(part));
        if(end==value.npos)break;
        value.remove_prefix(end+1);
    }
    return out;
}
wstring performers(Json const& song) {
    wstring artist;
    if(auto singers=array(song,L"singer"))for(auto const& s:singers){
        if(s.ValueType()!=js::JsonValueType::Object)continue;
        auto name=clean(display_entities(str(s.GetObject(),L"name")));
        if(name.empty())continue;
        if(!artist.empty())artist+=L" / ";
        artist+=name;
        if(artist.size()>256)break;
    }
    return clean(artist);
}
bool suggest(wstring const& query,vector<LyricCandidate>& songs,Cancel cancel,wstring& problem) {
    if(query.empty() || cancel)return false;
    auto response=request(Endpoint::QQSuggestions,suggestions+url_part(query),{},256*1024,&cancel);
    if(cancel)return false;
    auto doc=checked(response,problem);
    if(!doc)return false;
    auto list=array(object(object(doc,L"data"),L"song"),L"itemlist");
    if(!list)return true;
    for(auto const& v:list) {
        if(songs.size()>=maxSongs || cancel)break;
        if(v.ValueType()!=js::JsonValueType::Object)continue;
        auto entry=v.GetObject();
        auto key=key_for(entry);
        if(key.empty() || std::any_of(songs.begin(),songs.end(),[&](auto const& s){return s.key==key;}))continue;
        auto title=clean(display_entities(str(entry,L"name")));
        if(!title.empty())songs.push_back({key,title,clean(display_entities(str(entry,L"singer"))),{}});
    }
    return true;
}
bool valid_mid(wstring_view value){
    return value.size()==14 && value.find_first_not_of(L"0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz")==value.npos;
}
void fill_song(Json const& info,LyricCandidate& item) {
    auto name=clean(display_entities(str(info,L"name")));
    auto title=clean(display_entities(str(info,L"title")));
    // Prefer the complete version title when the catalog includes one.
    if(!title.empty() && (name.empty() || scrub(title).starts_with(scrub(name))))item.title=title;
    else if(!name.empty())item.title=name;
    auto artist=performers(info);
    if(!artist.empty())item.artist=std::move(artist);
    item.album=clean(display_entities(str(object(info,L"album"),L"name")));
    item.length=ms(number(info,L"interval"));
}
// The suggestion result contains neither album nor duration. In one bounded
// request obtain the missing fields. Join by the returned song ID, never by
// the order in which the service serialized its replies.
void details(vector<LyricCandidate>& songs,Cancel cancel,wstring& problem) {
    if(songs.empty() || cancel)return;
    string body=R"({"comm":{"format":"json"})";
    for(size_t i=0;i<songs.size();++i) {
        body+=",\"req_"+std::to_string(i)+R"(":{"module":"music.pf_song_detail_svr","method":"get_song_detail_yqq","param":{"song_id":)";
        body+=utf8(songs[i].key.substr(1))+R"(,"song_type":0}})";
    }
    body+="}";
    auto response=request(Endpoint::QQCatalog,musicPath,std::move(body),2*1024*1024,&cancel);
    if(cancel)return;
    auto doc=checked(response,problem);
    if(!doc)return;
    for(size_t i=0;i<songs.size();++i) {
        auto part=object(doc,(L"req_"+std::to_wstring(i)).c_str());
        if(number(part,L"code",-1)!=0)continue;
        auto info=object(object(part,L"data"),L"track_info");
        auto& item=songs[i];
        if(key_for(info)!=item.key)continue;
        fill_song(info,item);
    }
}

wstring layer(wstring value) {
    if(value.empty() || value.size()>maxLayer*2)return {};
    value=trim(value);
    if(!value.starts_with(L"[")) {
        // Plain UTF-8 is also carried as standard Base64 in some replies.
        // Binary and unrecognized formats are never passed to the renderer.
        if(value.empty() || value.find_first_not_of(L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/= \t\r\n")!=value.npos)return {};
        DWORD bytes=0;
        constexpr DWORD format=CRYPT_STRING_BASE64 | CRYPT_STRING_STRICT;
        if(!CryptStringToBinaryW(value.data(),DWORD(value.size()),format,nullptr,&bytes,nullptr,nullptr) ||
           !bytes || bytes>maxLayer)return {};
        string decoded(bytes,'\0');
        if(!CryptStringToBinaryW(value.data(),DWORD(value.size()),format,reinterpret_cast<BYTE*>(decoded.data()),&bytes,nullptr,nullptr))return {};
        value=trim(wide(decoded));
    }
    if(!value.starts_with(L"[") || value.size()>maxLayer || value.find(L'\0')!=value.npos)return {};
    if(std::any_of(value.begin(),value.end(),[](wchar_t c){return c<32 && c!=L'\r' && c!=L'\n' && c!=L'\t';}))return {};
    value=display_entities(value);
    auto doc=parse_lyrics(value,0);
    return doc.timed && !doc.lines.empty()?value:L"";
}
} // namespace

wstring reference(wstring_view link) {
    auto text=trim(link);
    if(text.size()>2048 || text.find_first_of(L" \n\r\t\\")!=text.npos)return {};
    if(valid_key(L"Q"+text))return L"Q"+text;
    auto token=text.substr(0,text.find_first_of(L"?#"));
    for(wstring_view head:{L"https://y.qq.com/n/ryqq/songDetail/",L"https://y.qq.com/n/yqq/song/"}) {
        if(!token.starts_with(head))continue;
        token.erase(0,head.size());
        if(token.ends_with(L".html"))token.resize(token.size()-5);
        if(valid_key(L"Q"+token))return L"Q"+token;
        if(valid_mid(token))return L"M"+token;
        return {};
    }
    return {};
}

vector<LyricCandidate> from_reference(wstring_view id,Cancel cancel,wstring& problem){
    problem.clear();
    if(cancel || id.empty())return {};
    bool numeric=valid_key(id);
    if(!numeric && (id.front()!=L'M' || !valid_mid(id.substr(1))))return {};
    auto token=utf8(id.substr(1));
    string body=R"({"comm":{"format":"json"},"req_0":{"module":"music.pf_song_detail_svr","method":"get_song_detail_yqq","param":{)";
    body+=numeric?"\"song_id\":"+token:"\"song_mid\":\""+token+"\"";
    body+=R"(,"song_type":0}}})";
    auto response=request(Endpoint::QQCatalog,musicPath,std::move(body),768*1024,&cancel);
    if(cancel)return {};
    auto doc=checked(response,problem);
    auto part=object(doc,L"req_0");
    if(number(part,L"code",-1)!=0)return {};
    auto info=object(object(part,L"data"),L"track_info");
    auto key=key_for(info);
    if(key.empty() || (numeric?key!=id:str(info,L"mid")!=id.substr(1)))return {};
    LyricCandidate item;item.key=key;
    fill_song(info,item);
    if(item.title.empty())return {};
    return {item};
}

wstring choose(Track const& track,vector<LyricCandidate> const& songs) {
    wstring best;
    int cost=INT_MAX;
    bool tied=false;
    const auto title=scrub(track.title);
    const auto base=scrub(untranslated_title(track.title));
    if(title.empty())return {};
    const auto artist=credits(track.artist);
    const auto album=scrub(track.album);
    for(auto const& item:songs) {
        if(!valid_key(item.key))continue;
        auto candidate=scrub(item.title);
        bool alternate=candidate!=title;
        if(alternate && (candidate.empty() || (candidate!=base && scrub(untranslated_title(item.title))!=title)))continue;
        const auto names=credits(item.artist);
        bool sameAlbum=!album.empty() && album==scrub(item.album);
        bool timed=track.duration>0 && item.length>0;
        int gap=timed?std::abs(track.duration-item.length):6000;
        if(timed && gap>5000)continue;
        if(alternate && !sameAlbum && (!timed || gap>1800))continue;
        // Exact artist tokens only: a short artist name is not a substring
        // match for an unrelated performer. Co-credits may be reordered.
        bool full=artist==names;
        if(artist.empty()){
            if(!sameAlbum || !timed || gap>1800)continue;
        } else if(!full){
            if(names.empty() || (!sameAlbum && (!timed || gap>1800)))continue;
            if(!std::includes(names.begin(),names.end(),artist.begin(),artist.end()) &&
               !std::includes(artist.begin(),artist.end(),names.begin(),names.end()))continue;
        }
        int score=gap+(full?0:4200)+(sameAlbum?0:7000)+(alternate?8500:0);
        if(score<cost){tied=cost-score<600;cost=score;best=item.key;}
        else if(score-cost<600 && best!=item.key)tied=true;
    }
    return tied?L"":best;
}

vector<LyricCandidate> search(Track const& track,Cancel cancel,wstring& problem) {
    problem.clear();
    vector<LyricCandidate> songs;
    if(cancel || track.title.empty())return songs;
    try {
        auto title=clean(track.title,180);
        auto artist=clean(track.artist,100);
        auto end=artist.find_first_of(L"/／&＆、;；,，|");
        auto query=trim(title+L" "+trim(artist.substr(0,end)));
        if(!suggest(query,songs,cancel,problem))return {};
        auto names=credits(artist);
        if(query!=title && !cancel && songs.size()<maxSongs &&
           std::none_of(songs.begin(),songs.end(),[&](auto const& s){
               if(scrub(s.title)!=scrub(title))return false;
               auto found=credits(s.artist);
               return names.empty() || std::any_of(names.begin(),names.end(),[&](auto const& name){return found.contains(name);});
           }))
            suggest(title,songs,cancel,problem);
        auto base=untranslated_title(title);
        if(!base.empty() && problem.empty() && !cancel && songs.size()<maxSongs &&
           std::none_of(songs.begin(),songs.end(),[&](auto const& s){return scrub(s.title)==scrub(title) || scrub(s.title)==scrub(base);}))
            suggest(trim(base+L" "+trim(artist.substr(0,end))),songs,cancel,problem);
        if(problem.empty())details(songs,cancel,problem);
    } catch(...) {problem=L"QQ 音乐曲目目录暂不可用";}
    if(cancel)return {};
    return songs;
}

// An alternate entry is eligible only on an explicit empty, successful
// public text response. An authorization error, invalid payload, mismatched
// song ID, protected data or cancellation is terminal for this source.
static LyricText read_text(wstring_view key,Cancel cancel,wstring& problem,bool& missing) {
    problem.clear();
    missing=false;
    if(cancel || !valid_key(key))return {};
    try {
        auto digits=utf8(key.substr(1));
        string body=R"({"comm":{"format":"json"},"req_0":{"module":"music.musichallSong.PlayLyricInfo","method":"GetPlayLyricInfo","param":{"songID":)";
        body+=digits+R"(,"songtype":0,"format":"json","nobase64":1,"trans":1,"trans_t":0,"roma":1,"roma_t":0}}})";
        auto response=request(Endpoint::QQCatalog,musicPath,std::move(body),3*1024*1024,&cancel);
        if(cancel)return {};
        auto doc=checked(response,problem);
        if(!doc)return {};
        auto part=object(doc,L"req_0");
        auto data=object(part,L"data");
        if(number(part,L"code",-1)!=0 || !data){
            problem=L"QQ 音乐未提供此版本的公开歌词，可更换版本或选本地文件";return {};
        }
        auto id=number(data,L"songID",number(data,L"songId",number(data,L"songid")));
        if(id && id!=std::strtod(digits.c_str(),nullptr)) {
            problem=L"QQ 音乐返回的曲目编号不符，已忽略";return {};
        }
        const auto main=str(data,L"lyric"),lines=str(data,L"lrc");
        auto text=layer(main);
        if(text.empty())text=layer(lines);
        if(text.empty()) {
            auto string_or_absent=[&](PCWSTR field){
                auto value=data.GetNamedValue(field,nullptr);
                return !value || value.ValueType()==js::JsonValueType::String;
            };
            missing=id>0 && main.empty() && lines.empty() && !data.HasKey(L"qrc") &&
                !data.HasKey(L"encrypted") && (data.HasKey(L"lyric") || data.HasKey(L"lrc")) &&
                string_or_absent(L"lyric") && string_or_absent(L"lrc");
            problem=L"QQ 音乐没有可用的明文歌词，可更换版本或选本地 LRC";return {};
        }
        if(cancel)return {};
        return {std::move(text),layer(str(data,L"trans")),layer(str(data,L"roma")),L"QQ 音乐"};
    } catch(...) {
        problem=L"暂时无法读取 QQ 音乐歌词";
        return {};
    }
}
LyricText fetch(wstring_view key,Cancel cancel,wstring& problem) {
    bool missing=false;
    return read_text(key,cancel,problem,missing);
}
static bool same_recording(Track const& t,LyricCandidate const& a,LyricCandidate const& b) {
    // Do not silently merge a concert, remix, cover or a different release.
    if(t.duration<=0 || a.length<=0 || a.length!=b.length || std::abs(t.duration-a.length)>1200 ||
       a.key==b.key || !valid_key(b.key))return false;
    auto album=scrub(t.album),name=scrub(t.title);
    if(album.empty() || name.empty() || scrub(a.album)!=album || scrub(b.album)!=album ||
       name!=scrub(a.title) || name!=scrub(b.title))return false;
    auto artists=credits(a.artist);
    return !artists.empty() && artists==credits(b.artist) && !credits(t.artist).empty();
}
LyricText match(Track const& track,Cancel cancel,wstring& problem) {
    auto songs=search(track,cancel,problem);
    if(cancel || !problem.empty())return {};
    vector<LyricCandidate> unique;
    for(auto const& song:songs)if(std::none_of(unique.begin(),unique.end(),[&](auto const& previous){
        return same_recording(track,previous,song);
    }))unique.push_back(song);
    auto key=choose(track,unique);
    if(key.empty()){
        problem=songs.empty()?L"QQ 音乐未找到曲目，可选择本地歌词":L"QQ 音乐版本不确定，在「更换歌词」中选择";
        return {};
    }
    bool missing=false;
    auto result=read_text(key,cancel,problem,missing);
    auto selected=std::find_if(unique.begin(),unique.end(),[&](auto const& s){return s.key==key;});
    if(selected!=unique.end() && !track.artist.empty() && scrub(track.title)==scrub(selected->title) &&
       credits(track.artist)==credits(selected->artist) &&
       (track.album.empty() || selected->album.empty() || scrub(track.album)==scrub(selected->album)))
        result.matchedDuration=selected->length;
    if(result || !missing || cancel)return result;
    if(selected!=unique.end())for(auto const& song:songs){
        if(cancel)break;
        if(same_recording(track,*selected,song))return fetch(song.key,cancel,problem);
    }
    return {};
}
} // namespace mb::qq
