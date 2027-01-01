#include "diagnostics.hpp"
#include <cstdio>

namespace mb::diag {
namespace {
std::mutex storage;
constexpr auto folder=L"diagnostics";

wstring name(File file) {
    wchar_t text[64]{};
    swprintf_s(text,L"xmb-%020llu-%02d.txt",file.id,int(file.reason));
    return text;
}
bool safe_directory(fs::path const& directory) {
    auto attr=GetFileAttributesW(directory.c_str());
    return attr!=INVALID_FILE_ATTRIBUTES && (attr&FILE_ATTRIBUTE_DIRECTORY) && !(attr&FILE_ATTRIBUTE_REPARSE_POINT);
}
bool valid(std::string_view report) {
    return report.size()<=maxReport && report.starts_with("XMediaBar diagnostic v1\n") &&
        report.ends_with("\n") && report.find('\0')==report.npos;
}
bool create(fs::path const& path,std::string_view body) {
    HANDLE h=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(h==INVALID_HANDLE_VALUE)return false;
    DWORD written=0;
    bool ok=WriteFile(h,body.data(),DWORD(body.size()),&written,nullptr) && written==body.size();
    if(!CloseHandle(h))ok=false;
    if(!ok)DeleteFileW(path.c_str());
    return ok;
}
Index scan(fs::path const& root) {
    Index result;
    if(root.empty() || !root.is_absolute()) {result.error=true;return result;}
    const auto dir=root/folder;
    if(!fs::exists(dir))return result;
    if(!safe_directory(root) || !safe_directory(dir)){result.error=true;return result;}
    for(auto const& entry:fs::directory_iterator(dir)) {
        WIN32_FILE_ATTRIBUTE_DATA data{};
        if(!GetFileAttributesExW(entry.path().c_str(),GetFileExInfoStandard,&data)){result.error=true;break;}
        if(data.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))continue;
        auto size=(uint64_t(data.nFileSizeHigh)<<32)|data.nFileSizeLow;
        if(size>UINT64_MAX-result.bytes){result.error=true;break;}
        result.bytes+=size;
        const auto leaf=entry.path().filename().wstring();
        uint64_t stamp=0;int kind=0;
        if(leaf.size()!=31 || swscanf_s(leaf.c_str(),L"xmb-%20llu-%2d.txt",&stamp,&kind)!=2 ||
           !stamp || kind<0 || kind>=int(Fault::Count))continue;
        File file{stamp,Fault(kind)};
        if(name(file)==leaf)result.files.push_back(file);
    }
    std::sort(result.files.begin(),result.files.end(),[](auto a,auto b){return a.id>b.id;});
    return result;
}
}
Index list(fs::path const& root) try {
    std::lock_guard lock(storage);
    return scan(root);
} catch(...){return {{},0,true};}

bool clear(fs::path const& root) try {
    std::lock_guard lock(storage);
    auto index=scan(root);
    if(index.error)return false;
    bool clean=true;
    for(auto file:index.files)if(!DeleteFileW((root/folder/name(file)).c_str()))clean=false;
    return clean;
} catch(...){return false;}

string read(fs::path const& root,File file) try {
    std::lock_guard lock(storage);
    if(!root.is_absolute() || !safe_directory(root) || !safe_directory(root/folder))return {};
    string body(maxReport,0);
    auto path=root/folder/name(file);
    HANDLE h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(h==INVALID_HANDLE_VALUE)return {};
    BY_HANDLE_FILE_INFORMATION info{};
    DWORD n=0;
    const bool ok=GetFileInformationByHandle(h,&info) && info.nNumberOfLinks==1 &&
        !(info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) &&
        !info.nFileSizeHigh && info.nFileSizeLow<=maxReport &&
        ReadFile(h,body.data(),info.nFileSizeLow,&n,nullptr) && n==info.nFileSizeLow;
    CloseHandle(h);
    body.resize(n);
    if(!ok || !valid(body))return {};
    return body;
} catch(...){return {};}

bool save(fs::path const& root,Fault reason,std::string_view report) try {
    if(!valid(report) || !root.is_absolute() || unsigned(reason)>=unsigned(Fault::Count))return false;
    std::lock_guard lock(storage);
    fs::create_directories(root);
    if(!safe_directory(root))return false;
    const auto dir=root/folder;
    fs::create_directories(dir);
    auto index=scan(root);
    if(index.error)return false;
    FILETIME now{};GetSystemTimeAsFileTime(&now);
    uint64_t id=uint64_t(now.dwHighDateTime)<<32|now.dwLowDateTime;
    if(!index.files.empty())id=max(id,index.files.front().id+1);
    // Reserve space before the write, including files we don't own. Never
    // delete an unrelated file or follow a junction to recover the quota.
    while(index.bytes>budget-report.size() || index.files.size()>=maxCount) {
        if(index.files.empty())return false;
        auto path=dir/name(index.files.back());
        auto size=fs::file_size(path);
        if(size>index.bytes || !DeleteFileW(path.c_str()))return false;
        index.bytes-=size;index.files.pop_back();
    }
    return create(dir/name({id,reason}),report);
} catch(...){return false;}

bool export_text(fs::path const& root,fs::path const& dest,std::string_view report) try {
    if(!root.is_absolute() || !dest.is_absolute() || lower(dest.extension().wstring())!=L".txt" ||
       dest.filename().wstring().find(L':')!=wstring::npos || !valid(report))return false;
    auto managed=lower(fs::weakly_canonical(root/folder).wstring())+L"\\";
    auto parent=lower(fs::weakly_canonical(dest.parent_path()).wstring())+L"\\";
    if(parent.starts_with(managed))return false;
    return create(dest,report);
} catch(...){return false;}
}
