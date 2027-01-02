#include "release.hpp"
#include "json.hpp"
#include "http.hpp"
#include "github.hpp"
#include "xmb_build.h"
#include <bcrypt.h>
#include <msi.h>
#include <msiquery.h>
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
// Authenticate the exact file bytes before parsing the JSON. The public key
// is part of the installed host, never supplied by the feed or by a sidecar.
bool signed_by_publisher(std::string_view document,std::span<const uint8_t> signature) {
    if(document.empty() || document.size()>maxManifest || signature.size()!=updateSignatureSize)return false;
    uint8_t digest[32]{};
    if(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,
        reinterpret_cast<PUCHAR>(const_cast<char*>(document.data())),ULONG(document.size()),digest,sizeof(digest))<0)return false;
    auto blob=update_public_key();
    BCRYPT_KEY_HANDLE key=nullptr;
    if(BCryptImportKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE,nullptr,BCRYPT_ECCPUBLIC_BLOB,
        &key,blob.data(),ULONG(blob.size()),0)<0)return false;
    auto status=BCryptVerifySignature(key,nullptr,digest,sizeof(digest),
        const_cast<PUCHAR>(signature.data()),ULONG(signature.size()),0);
    BCryptDestroyKey(key);
    return status>=0;
}
bool same_package(Package const& a,Package const& b) {
    return a.name==b.name && a.size==b.size && a.sha==b.sha;
}
bool authentic_upgrade(Release const& r) {
    if(!r.newer || !r.proof || !signed_by_publisher(r.proof->document,r.proof->signature))return false;
    auto actual=release_manifest(r.proof->document,release_version());
    if(!actual || !actual->newer || actual->version!=r.version ||
       !same_package(actual->msi,r.msi) || !same_package(actual->zip,r.zip))return false;
    auto from=parse_release_version(release_version()),to=parse_release_version(actual->version);
    return from && to && (*to)[3]>=(*from)[3];
}

// Authenticode is an additional constraint. A Windows-signed client must
// still match its trusted signer. Trust errors are distinct from no signature.
struct PlatformSignature {
    LONG status;
    vector<uint8_t> certificate;
};
PlatformSignature signer(fs::path const& path) {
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
    return {result,std::move(bytes)};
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
bool platform_allows(fs::path const& path) {
    auto local=signer(exe_path());
    auto incoming=signer(path);
    if(local.status==TRUST_E_NOSIGNATURE)
        return incoming.status==TRUST_E_NOSIGNATURE ||
               (incoming.status==ERROR_SUCCESS && !incoming.certificate.empty());
    return local.status==ERROR_SUCCESS && incoming.status==ERROR_SUCCESS &&
        !local.certificate.empty() && local.certificate==incoming.certificate;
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
    if(result.portable)result.message=L"更新签名和便携包校验通过。请解压到新目录";
    else if(!release.newer)result.message=L"更新签名和安装包校验通过，版本未高于当前版本";
    else if(!authentic_upgrade(release))result.message=L"版本通道不匹配或签名无效，已阻止升级";
    else if(!platform_allows(file))result.message=L"Windows 签名检查未通过，已阻止升级";
    else {
        result.verifiedInstaller=true;
        result.message=L"更新签名、版本和安装包校验通过，可确认升级";
    }
    return result;
}
UpdateInfo process(UpdateAction task,UpdateInfo previous,fs::path const& location,std::atomic<bool>& stop) {
    UpdateInfo out;
    if(task==UpdateAction::Download || task==UpdateAction::DownloadZip) {
        if(!previous.downloadable() || location.empty() || !authentic_upgrade(previous.release))return out;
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
    vector<uint8_t> signature;
    if(task==UpdateAction::Local) {
        if(location.empty() || !location.is_absolute() || location.wstring().starts_with(L"\\\\")) {
            out.message=L"请选择本地磁盘中的发布清单";return out;
        }
        auto bytes=read_file(location,maxManifest);
        text.assign(bytes.begin(),bytes.end());
        auto sidecar=location;
        sidecar+=L".sig";
        signature=read_file(sidecar,updateSignatureSize);
    } else if(github_releases()) {
        return check_github_releases(release_version(),stop);
    } else {
        auto response=request(Endpoint::Update,XMB_RELEASE_PREFIX L"/XMediaBar-win-x64.json",{},maxManifest,&stop);
        if(!response || stop){out.message=L"无法读取发布清单，请稍后再试";return out;}
        text=response.text();
        auto proof=request(Endpoint::Update,XMB_RELEASE_PREFIX L"/XMediaBar-win-x64.json.sig",{},updateSignatureSize,&stop);
        if(!proof || stop){out.message=L"无法读取更新签名，已停止更新";return out;}
        signature=std::move(proof.bytes);
    }
    auto r=verified_manifest(std::move(text),std::move(signature),release_version());
    if(!r){out.message=L"清单或更新签名无效，请核对同一版本的 JSON 和 .sig";return out;}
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
std::optional<Release> verified_manifest(string document,vector<uint8_t> signature,wstring_view running) {
    if(!signed_by_publisher(document,signature))return {};
    auto parsed=release_manifest(document,running);
    if(!parsed)return {};
    if(parsed->newer) {
        auto from=parse_release_version(running),to=parse_release_version(parsed->version);
        if(!from || !to || (*to)[3]<(*from)[3])return {};
    }
    parsed->proof=make_shared<SignedManifest const>(SignedManifest{std::move(document),std::move(signature)});
    return parsed;
}

// Keep the lock alive through the hand-off. Neither a previously checked file
// nor a mutable UI flag is sufficient authority to run an installer.
static bool validate_installer(UpdateInfo const& info,ReadLock const& lock) {
    return info.installable() && info.file.is_absolute() && !info.file.wstring().starts_with(L"\\\\") &&
        info.file.filename()==info.release.msi.name && authentic_upgrade(info.release) &&
        lock.matches(info.release.msi) && correct_product(info.file,info.release) && platform_allows(info.file);
}
bool installer_verified(UpdateInfo const& info) {
    return info.installable() && validate_installer(info,ReadLock(info.file));
}
UpgradeResult confirm_upgrade(UpdateInfo info,
    std::function<int(wstring const&,UINT)> const& prompt,
    std::function<bool()> const& save,
    std::function<bool(fs::path const&)> const& open) {
    if(!installer_verified(info))return UpgradeResult::Rejected;
    const auto question=L"已验证 XMediaBar 更新签名。Windows 仍可能显示未知发布者。\n\n"
        L"退出 XMediaBar 并打开 "+info.release.version+L" 的安装向导？";
    if(prompt(question,MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES)return UpgradeResult::Cancelled;
    if(!save())return UpgradeResult::SaveFailed;
    // The file may have changed while the user was reading the dialog.
    ReadLock lock(info.file);
    if(!validate_installer(info,lock))return UpgradeResult::Rejected;
    return open(info.file)?UpgradeResult::Opened:UpgradeResult::OpenFailed;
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
