#include "spotify.hpp"
#include "json.hpp"

namespace mb {
bool spotify_client(wstring_view text) {
    return text.size()==32 && std::all_of(text.begin(),text.end(),[](wchar_t c){
        return (c>=L'0' && c<=L'9') || (c>=L'a' && c<=L'f') || (c>=L'A' && c<=L'F');
    });
}
static wstring comparable(wstring_view input) {
    wstring value=lower(trim(input));
    std::erase_if(value,[](wchar_t c){return c<=32 || c==L'·' || c==L',' || c==L'，';});
    return value;
}
std::optional<SpotifyPlayback> spotify_current(std::string_view json,Track const& t) {
    if(t.player!=L"Spotify" || !t.source.starts_with(L"smtc/") || t.title.empty() || t.artist.empty())return {};
    try {
        auto state=parse_json(json);
        auto device=object(state,L"device"), track=object(state,L"item");
        if(!device || !track || str(device,L"type")!=L"Computer" || !device.GetNamedBoolean(L"is_active",false) ||
           str(track,L"type")!=L"track" || track.GetNamedBoolean(L"is_local",false))return {};
        auto id=str(device,L"id");
        auto uri=str(track,L"uri");
        if(id.empty() || id.size()>256 || !uri.starts_with(L"spotify:track:") || uri.size()!=36 ||
           !std::all_of(uri.begin()+14,uri.end(),[](auto c){return c<128 && iswalnum(c);}))return {};
        if(comparable(str(track,L"name"))!=comparable(t.title))return {};
        auto length=number(track,L"duration_ms");
        if(t.duration && (length<=0 || std::abs(length-t.duration)>3000))return {};
        auto artists=array(track,L"artists");
        if(!artists || !artists.Size())return {};
        auto credit=comparable(t.artist);
        wstring names;
        bool matches=false;
        for(auto const& a:artists) {
            if(a.ValueType()!=js::JsonValueType::Object)continue;
            auto part=comparable(str(a.GetObject(),L"name"));
            names+=part;
            if(!part.empty() && credit==part)matches=true;
        }
        if(!matches && credit!=names)return {};
        return SpotifyPlayback{std::move(id),clean(str(device,L"name"),128),std::move(uri)};
    } catch(...) {return {};}
}
std::optional<bool> spotify_saved(std::string_view data) {
    try {
        List list{nullptr};
        if(List::TryParse(wide(data),list) && list.Size()==1 &&
           list.GetAt(0).ValueType()==js::JsonValueType::Boolean)return list.GetBooleanAt(0);
    } catch(...){}
    return {};
}
}
