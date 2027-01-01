#include "release.hpp"
#include "json.hpp"
#include "http.hpp"
#include "github.hpp"
#include "xmb_build.h"
#include <bcrypt.h>
#include <msi.h>
#include <msiquery.h>
#include <shellapi.h>
#include <softpub.h>
#include <wintrust.h>

namespace mb {
wstring release_version(){return XMB_VERSION;}
wstring release_host(){return XMB_RELEASE_HOST;}
bool github_releases(){return XMB_GITHUB_RELEASES!=0;}

std::optional<ReleaseVersion> parse_release_version(wstring_view text) {
    ReleaseVersion v{};
    if(text.ends_with(L"-dev"))text.remove_suffix(4);
    else if(text.ends_with(L"-beta")){text.remove_suffix(5);v[3]=1;}
    else v[3]=2;
    for(int i=0;i<3;i++) {
        auto dot=text.find(L'.');
        if((dot==text.npos)!=(i==2))return {};
        auto field=text.substr(0,dot);
        if(field.empty() || field.size()>5 || (field.size()>1 && field.front()==L'0'))return {};
        for(auto c:field) {
            if(c<L'0' || c>L'9')return {};
            v[i]=v[i]*10+int(c-L'0');
        }
        if(v[i]>(i==2?65535:255))return {};
        if(i<2)text.remove_prefix(dot+1);
    }
    return v;
}
namespace {
constexpr size_t maxItem=16u*1024*1024;
constexpr size_t maxManifest=32u*1024;
constexpr auto upgradeCode=L"{26AA3EA6-DC47-49CE-98CF-BA49A7E57982}";
bool package(Json const& j,wstring const& expected,Package& entry) {
    if(!j || str(j,L"file")!=expected)return false;
    auto size=j.GetNamedValue(L"bytes",nullptr);
    if(!size || size.ValueType()!=js::JsonValueType::Number)return false;
    double count=size.GetNumber();
    if(!(count>=1 && count<=maxItem && count==std::floor(count)))return false;
    auto digest=lower(str(j,L"sha256"));
    if(digest.size()!=64 || digest.find_first_not_of(L"0123456789abcdef")!=wstring::npos)return false;
    entry={expected,digest,size_t(count)};return true;
}

wstring property(MSIHANDLE db,PCWSTR key) {
    wstring query=L"SELECT `Value` FROM `Property` WHERE `Property`='";
    query+=key;query+=L"'";
    PMSIHANDLE view,record;
    if(MsiDatabaseOpenViewW(db,query.c_str(),&view)!=ERROR_SUCCESS ||
       MsiViewExecute(view,0)!=ERROR_SUCCESS || MsiViewFetch(view,&record)!=ERROR_SUCCESS)return {};
    wchar_t text[256]{};DWORD length=DWORD(std::size(text));
    if(MsiRecordGetStringW(record,1,text,&length)!=ERROR_SUCCESS)return {};
    return wstring(text,length);
}
bool correct_product(fs::path const& path,Release const& release) {
    PMSIHANDLE db;
    if(MsiOpenDatabaseW(path.c_str(),MSIDBOPEN_READONLY,&db)!=ERROR_SUCCESS)return false;
    return property(db,L"ProductName")==L"XMediaBar" && property(db,L"UpgradeCode")==upgradeCode &&
        property(db,L"ProductVersion")==release.version.substr(0,release.version.find(L'-'));
}
// An adjacent manifest detects corruption but does not authenticate a
// publisher. Launching a package additionally requires the exact signing
// certificate of this executable and successful Windows trust checks.
vector<uint8_t> signer(fs::path const& path) {
    WINTRUST_FILE_INFO file{};file.cbStruct=sizeof(file);file.pcwszFilePath=path.c_str();
    WINTRUST_DATA data{};data.cbStruct=sizeof(data);data.dwUIChoice=WTD_UI_NONE;
    data.fdwRevocationChecks=WTD_REVOKE_WHOLECHAIN;data.dwUnionChoice=WTD_CHOICE_FILE;
    data.pFile=&file;data.dwStateAction=WTD_STATEACTION_VERIFY;
    data.dwProvFlags=WTD_CACHE_ONLY_URL_RETRIEVAL|WTD_REVOCATION_CHECK_CHAIN_EXCLUDE_ROOT;
    GUID action=WINTRUST_ACTION_GENERIC_VERIFY_V2;
    auto window=reinterpret_cast<HWND>(INVALID_HANDLE_VALUE);
    auto result=WinVerifyTrust(window,&action,&data);
    vector<uint8_t> bytes;
    if(result==ERROR_SUCCESS) {
        auto provider=WTHelperProvDataFromStateData(data.hWVTStateData);
        auto item=provider?WTHelperGetProvSignerFromChain(provider,0,FALSE,0):nullptr;
        if(item && item->csCertChain && item->pasCertChain) {
            auto cert=item->pasCertChain[0].pCert;
            if(cert && cert->cbCertEncoded && cert->cbCertEncoded<=65536)
                bytes.assign(cert->pbCertEncoded,cert->pbCertEncoded+cert->cbCertEncoded);
        }
    }
    data.dwStateAction=WTD_STATEACTION_CLOSE;WinVerifyTrust(window,&action,&data);
    return bytes;
}

struct ReadLock {
    HANDLE h=INVALID_HANDLE_VALUE;
    ReadLock(fs::path const& path) {
        h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        BY_HANDLE_FILE_INFORMATION info{};
        if(h!=INVALID_HANDLE_VALUE && (!GetFileInformationByHandle(h,&info) ||
            info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))) {
            CloseHandle(h);h=INVALID_HANDLE_VALUE;
        }
    }
    ReadLock(ReadLock const&)=delete;
    ~ReadLock(){if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);}
    bool matches(Package const& expected) const {
        LARGE_INTEGER length{};
        if(h==INVALID_HANDLE_VALUE || !GetFileSizeEx(h,&length) || length.QuadPart!=int64_t(expected.size) ||
           !expected.size || expected.size>maxItem)return false;
        vector<uint8_t> data(expected.size);DWORD got=0;
        return ReadFile(h,data.data(),DWORD(data.size()),&got,nullptr) && got==data.size() &&
            package_sha256(data)==expected.sha;
    }
};
bool same_publisher(fs::path const& path) {
    auto local=signer(exe_path());
    return !local.empty() && local==signer(path);
}

UpdateInfo inspect(Release const& release,fs::path const& dir,bool remote,bool portable=false) {
    UpdateInfo result;
    result.release=release;result.remote=remote;result.portable=portable;
    auto file=dir/(portable?release.zip.name:release.msi.name);
    std::error_code ec;
    if(!fs::exists(file,ec) && !ec && !remote){file=dir/release.zip.name;result.portable=true;}
    ReadLock lock(file);
    if(!lock.matches(result.portable?release.zip:release.msi)){
        result.message=L"缺少对应的文件，或文件大小和 SHA-256 与清单不符";return result;
    }
    if(!result.portable && !correct_product(file,release)){
        result.message=L"安装包的产品标识或版本与清单不符";return result;
    }
    result.file=file;
    if(!result.portable)result.matchingSigner=same_publisher(file);
    if(result.portable)result.message=L"便携包摘要相符。请自行确认来源后解压到新目录";
    else if(!result.matchingSigner)result.message=L"安装包摘要相符，未确认同一受信任签名。仅可查看文件";
    else if(result.release.newer)result.message=L"版本、摘要与发布者签名已通过校验，可确认升级";
    else result.message=L"安装包已核对，版本未高于当前版本";
    return result;
}
UpdateInfo process(UpdateAction task,UpdateInfo previous,fs::path const& location,std::atomic<bool>& stop) {
    UpdateInfo out;
    if(task==UpdateAction::Download || task==UpdateAction::DownloadZip) {
        if(!previous.downloadable() || location.empty())return out;
        auto const& r=previous.release;
        out.remote=true;out.release=r;out.portable=task==UpdateAction::DownloadZip;
        auto const& item=out.portable?r.zip:r.msi;
        auto file=location/item.name;
        std::error_code ec;
        if(fs::is_regular_file(file,ec)){
            auto existing=inspect(r,location,true,out.portable);
            if(!existing.file.empty())return existing;
        }
        const auto path=github_releases()?github::asset_path(item.githubId):XMB_RELEASE_PREFIX L"/"+item.name;
        auto response=request(Endpoint::Update,path,{},item.size,&stop);
        if(stop)return {};
        if(response.status!=200 || response.bytes.size()!=item.size || package_sha256(response.bytes)!=item.sha){
            out.message=L"下载失败或文件摘要不符，未使用此文件";return out;
        }
        if(!write_atomic(file,std::string_view(reinterpret_cast<char const*>(response.bytes.data()),response.bytes.size()))){
            out.message=L"无法保存至更新目录，请检查磁盘空间";return out;
        }
        return inspect(r,location,true,out.portable);
    }
    string text;
    if(task==UpdateAction::Local) {
        if(location.empty() || !location.is_absolute() || location.wstring().starts_with(L"\\\\")) {
            out.message=L"请选择本地磁盘中的发布清单";return out;
        }
        auto bytes=read_file(location,maxManifest);
        text.assign(bytes.begin(),bytes.end());
    } else if(github_releases()) {
        return check_github_releases(release_version(),stop);
    } else {
        auto response=request(Endpoint::Update,XMB_RELEASE_PREFIX L"/XMediaBar-win-x64.json",{},maxManifest,&stop);
        if(!response || stop){out.message=L"无法读取发布清单，请稍后再试";return out;}
        text=response.text();
    }
    auto r=release_manifest(text,release_version());
    if(!r){out.message=L"无法识别 XMediaBar Windows x64 发布清单";return out;}
    if(task==UpdateAction::Local)return inspect(*r,location.parent_path(),false);
    out.remote=true;out.release=*r;
    out.message=r->newer?L"有新版本。确认下载后才会获取安装包":L"当前已是最新版本";
    return out;
}
} // namespace

wstring package_sha256(std::span<const uint8_t> data) {
    if(data.empty() || data.size()>maxItem)return {};
    uint8_t digest[32]{};
    if(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,const_cast<PUCHAR>(data.data()),ULONG(data.size()),
        digest,sizeof(digest))<0)return {};
    constexpr wchar_t hex[]=L"0123456789abcdef";
    wstring result;
    for(auto b:digest){result+=hex[b>>4];result+=hex[b&15];}
    return result;
}
std::optional<Release> release_manifest(std::string_view data,wstring_view running) {
    if(data.empty() || data.size()>maxManifest || data.find('\0')!=data.npos)return {};
    try {
        auto root=parse_json(data);
        if(!root || root.GetNamedNumber(L"schema",0)!=1 || str(root,L"product")!=L"XMediaBar" ||
            str(root,L"platform")!=L"win-x64")return {};
        Release r;r.version=str(root,L"version");
        auto current=parse_release_version(running),incoming=parse_release_version(r.version);
        if(!current || !incoming)return {};
        r.newer=*incoming>*current;
        auto base=L"XMediaBar-"+r.version+L"-win-x64";
        if(!package(object(root,L"msi"),base+L".msi",r.msi) ||
           !package(object(root,L"zip"),base+L".zip",r.zip))return {};
        return r;
    } catch(...) {return {};}
}
bool start_new_installer(UpdateInfo const& info) {
    if(!info.installable())return false;
    auto current=parse_release_version(release_version()),candidate=parse_release_version(info.release.version);
    if(!current || !candidate || *candidate<=*current)return false;
    ReadLock lock(info.file);
    if(!lock.matches(info.release.msi) || !correct_product(info.file,info.release) || !same_publisher(info.file))return false;
    SHELLEXECUTEINFOW launch{sizeof(launch)};
    launch.lpVerb=L"open";launch.lpFile=info.file.c_str();
    launch.fMask=SEE_MASK_NOASYNC|SEE_MASK_FLAG_NO_UI;launch.nShow=SW_SHOWNORMAL;
    return ShellExecuteExW(&launch)!=0;
}
bool Updates::start(UpdateAction task,fs::path location) {
    auto previous=read();
    const bool download=task==UpdateAction::Download || task==UpdateAction::DownloadZip;
    if(previous.working || (download && (!previous.downloadable() || location.empty())))return false;
    if(thread.joinable())thread.join();
    stop=false;
    {
        std::lock_guard lock(mutex);
        info={};info.working=true;info.revision=previous.revision+1;
        info.message=task==UpdateAction::Check?L"正在检查更新…":download?L"正在下载并校验…":L"正在核对本地清单和软件包…";
    }
    thread=std::thread([this,task,location=std::move(location),previous]{
        Apartment com;
        UpdateInfo result;
        try {result=process(task,previous,location,stop);}
        catch(...) {result.message=L"更新检查失败，原有程序不受影响";}
        std::lock_guard lock(mutex);
        if(stop){
            result=(task==UpdateAction::Download || task==UpdateAction::DownloadZip)?previous:UpdateInfo{};
            result.message=L"已取消";
        }
        result.revision=info.revision+1;
        info=std::move(result);
    });
    return true;
}
UpdateInfo Updates::read() const {std::lock_guard lock(mutex);return info;}
void Updates::close() {
    cancel();if(thread.joinable())thread.join();
}
} // namespace mb
