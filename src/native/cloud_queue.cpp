#include "players.hpp"
#include "json.hpp"
#include <shlobj.h>

namespace mb {
namespace {
constexpr size_t queueLimit=12*1024*1024;
bool eligible(Track const& t) {
    return !t.duration && t.player==L"网易云音乐" && t.source.starts_with(L"smtc/") &&
        !trim(t.title).empty() && !trim(t.artist).empty() && t.artist!=t.player &&
        t.artist!=L"未知歌手" && lower(trim(t.artist))!=L"unknown artist";
}
bool credits_match(List const& artists,wstring const& expected) {
    if(!artists || !artists.Size() || artists.Size()>32)return false;
    vector<wstring> names;
    for(auto const& artist:artists) {
        if(artist.ValueType()!=js::JsonValueType::Object)return false;
        auto name=lower(trim(str(artist.GetObject(),L"name")));
        if(name.empty() || name.size()>512)return false;
        names.push_back(std::move(name));
    }
    // Compare the complete credit in order. Do not split a single artist
    // whose name already contains a slash or silently drop a guest singer.
    for(auto sep:{L"/",L" / ",L"、",L", ",L",",L" & ",L"; "}) {
        wstring joined=names.front();
        for(size_t i=1;i<names.size();++i)joined+=sep+names[i];
        if(joined==expected)return true;
        if(names.size()==1)break;
    }
    return false;
}
CloudQueue::FileStamp queue_stamp(fs::path const& path) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if(!GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&data) ||
       (data.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) ||
       data.nFileSizeHigh || !data.nFileSizeLow || data.nFileSizeLow>queueLimit)return {};
    return {(uint64_t(data.ftLastWriteTime.dwHighDateTime)<<32)|data.ftLastWriteTime.dwLowDateTime,
            data.nFileSizeLow};
}
string read_queue(fs::path const& path,CloudQueue::FileStamp stamp) {
    if(!stamp.bytes)return {};
    auto bytes=read_file(path,queueLimit);
    if(bytes.size()!=stamp.bytes || queue_stamp(path)!=stamp)return {};
    return {reinterpret_cast<char const*>(bytes.data()),bytes.size()};
}
Json queue_json(std::string_view text) {
    if(text.size()>queueLimit)return nullptr;
    if(text.starts_with("\xef\xbb\xbf"))text.remove_prefix(3);
    return parse_json(text);
}
}

int cloud_queue_duration(Track const& track,std::string_view list,std::string_view fm) try {
    if(!eligible(track))return 0;
    const auto title=lower(trim(track.title)), artist=lower(trim(track.artist)), album=lower(trim(track.album));
    int length=0;
    auto match=[&](Json const& song) {
        if(!song || lower(trim(str(song,L"name")))!=title ||
           !credits_match(array(song,L"artists"),artist))return true;
        if(!album.empty() && lower(trim(str(object(song,L"album"),L"name")))!=album)return true;
        const double n=number(song,L"duration");
        if(n<1000 || n>=86400000 || n!=std::floor(n) || (length && length!=int(n)))return false;
        length=int(n);
        return true;
    };
    if(auto rows=array(queue_json(list),L"list")) {
        if(rows.Size()>10000)return 0;
        for(auto const& row:rows) {
            if(row.ValueType()!=js::JsonValueType::Object)continue;
            auto item=row.GetObject();
            if(!match(object(item,L"track")))return 0;
        }
    }
    // An old radio queue can remain on disk. Only its selected entry is
    // eligible and it must independently match the current SMTC credits.
    if(auto radio=queue_json(fm)) {
        const auto index=number(radio,L"currentIndex",-1);
        auto rows=array(radio,L"queue");
        if(rows && index>=0 && index<rows.Size() && index==std::floor(index)) {
            auto value=rows.GetAt(uint32_t(index));
            if(value.ValueType()==js::JsonValueType::Object && !match(value.GetObject()))return 0;
        }
    }
    return length;
} catch(...) { return 0; }

void CloudQueue::refresh(DesktopState& state,Track const& song,Options const& options,Tick now) {
    if(!options.desktop || !options.cloudQueue || !eligible(song)) {
        retryAt=0;state.queueSource.clear();state.queueIdentity.clear();state.queueDuration=0;
        return;
    }
    auto key=song.identity();
    const bool same=state.queueSource==song.source && state.queueIdentity==key;
    if(same && now<retryAt)return;
    if(!same) {
        checked={};state.queueDuration=0;
        state.queueSource=song.source;state.queueIdentity=std::move(key);
    }
    retryAt=now+15000;
    try {
        PWSTR folder=nullptr;
        if(FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,KF_FLAG_DONT_VERIFY,nullptr,&folder)) || !folder)return;
        std::unique_ptr<wchar_t,decltype(&CoTaskMemFree)> holder(folder,CoTaskMemFree);
        const auto root=fs::path(folder)/L"NetEase"/L"CloudMusic"/L"WebData"/L"file";
        if(!root.is_absolute())return;
        auto list=root/L"playingList",fm=root/L"fmPlay";
        std::array current{queue_stamp(list),queue_stamp(fm)};
        // An unchanged list can span hundreds of laps. Don't reparse it
        // every minute. Retry a file which changed during the read.
        if(same && checked==current)return;
        auto songs=read_queue(list,current[0]),radio=read_queue(fm,current[1]);
        if(songs.size()!=current[0].bytes || radio.size()!=current[1].bytes)return;
        state.queueDuration=cloud_queue_duration(song,songs,radio);
        checked=current;
    } catch(...) { /* Optional client data may disappear during a list update. */ }
}
} // namespace mb
