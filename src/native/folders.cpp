#include "folders.hpp"
#include <set>
namespace mb {
bool local_path(wstring_view path) {
    if(path.size()<3 || path.size()>32000 || path.find(L'\0')!=path.npos)return false;
    return ((path[0]>=L'A' && path[0]<=L'Z') || (path[0]>=L'a' && path[0]<=L'z')) &&
        path[1]==L':' && (path[2]==L'\\' || path[2]==L'/');
}
namespace {
constexpr DWORD skip=FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE|FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS;
bool media_extension(wstring_view ext) {
    for(wstring_view type:{L".lrc",L".yrc",L".qrc",L".ttml",L".xml",L".srt",L".vtt",L".txt",L".spl",
        L".mp3",L".flac",L".m4a",L".ogg",L".oga",L".opus",L".wma",L".wav",L".png",L".jpg",L".jpeg",L".bmp",L".webp"})
        if(ext==type)return true;
    return false;
}
}
bool available_file(fs::path const& path) {
    auto attrs=GetFileAttributesW(path.c_str());
    return attrs!=INVALID_FILE_ATTRIBUTES && !(attrs&(skip|FILE_ATTRIBUTE_DIRECTORY));
}
FolderIndex::FolderIndex(vector<wstring> const& locations) {
    for(auto const& p:locations)if(local_path(p))roots.emplace_back(p);
}
bool FolderIndex::scan(std::atomic<bool> const& cancelled) {
    files.clear();directories.clear();count=-2;incomplete=false;
    std::set<wstring> visited;
    auto begin=ticks();
    for(auto const& root:roots) {
        if(cancelled)return false;
        auto drive=GetDriveTypeW(root.root_path().c_str());
        if(drive==DRIVE_REMOTE || drive==DRIVE_NO_ROOT_DIR || drive==DRIVE_UNKNOWN){incomplete=true;continue;}
        auto attrs=GetFileAttributesW(root.c_str());
        if(attrs==INVALID_FILE_ATTRIBUTES || !(attrs&FILE_ATTRIBUTE_DIRECTORY) || (attrs&skip)) {
            incomplete=true;continue;
        }
        std::deque<std::pair<fs::path,int>> queue;
        queue.emplace_back(root,0);
        while(!queue.empty()) {
            if(cancelled)return false;
            if(files.size()>=120000 || directories.size()>=15000 || ticks()-begin>=9000) {incomplete=true;break;}
            auto [folder,depth]=std::move(queue.front());queue.pop_front();
            if(!visited.insert(lower(folder.wstring())).second)continue;
            const size_t id=directories.size();
            directories.push_back(folder);
            if(!depth)files.emplace(L"",id);
            vector<fs::path> children;
            WIN32_FIND_DATAW entry{};
            auto f=FindFirstFileExW((folder/L"*").c_str(),FindExInfoBasic,&entry,FindExSearchNameMatch,nullptr,FIND_FIRST_EX_LARGE_FETCH);
            if(f==INVALID_HANDLE_VALUE){if(GetLastError()!=ERROR_FILE_NOT_FOUND)incomplete=true;continue;}
            struct Finder {HANDLE h;~Finder(){FindClose(h);}} lifetime{f};
            do {
                if(cancelled)return false;
                if(files.size()>=120000 || ticks()-begin>=9000){incomplete=true;break;}
                if(entry.dwFileAttributes&skip)continue;
                wstring_view item=entry.cFileName;
                if(item==L"." || item==L"..")continue;
                if(entry.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) {
                    if(depth<16 && children.size()+queue.size()<15000)children.push_back(folder/item);
                    else incomplete=true;
                    continue;
                }
                auto dot=item.find_last_of(L'.');
                if(dot==item.npos || !dot || !media_extension(lower(item.substr(dot))))continue;
                files.emplace(lower(item.substr(0,dot)),id);
            }while(FindNextFileW(f,&entry));
            std::sort(children.begin(),children.end());
            for(auto& child:children)queue.emplace_back(std::move(child),depth+1);
        }
    }
    count=int(files.size()-files.count(L""));
    expires=ticks()+180000;
    return true;
}
vector<fs::path> FolderIndex::find(vector<wstring> const& names,std::atomic<bool> const& cancelled) {
    std::lock_guard lock(mutex);
    if(cancelled)return {};
    if(ticks()>=expires && !scan(cancelled)){count=-1;expires=0;return {};}
    std::set<size_t> ids;
    auto append=[&](wstring const& name) {
        auto range=files.equal_range(lower(name));
        for(auto it=range.first;it!=range.second;++it)ids.insert(it->second);
    };
    append(L"");
    for(auto const& stem:names)if(!stem.empty())append(stem);
    vector<fs::path> result;
    for(auto id:ids)result.push_back(directories[id]);
    return result;
}
} // namespace mb
