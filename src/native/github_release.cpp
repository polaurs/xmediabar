#include "release.hpp"
#include "github.hpp"
#include "http.hpp"
#include "json.hpp"

namespace mb {
namespace {
UpdateInfo message(wstring text) {
    UpdateInfo info;info.message=std::move(text);
    return info;
}
UpdateInfo failure(DWORD status) {
    if(status==403 || status==429)return message(L"GitHub 限制了本次请求，请稍后再试或查看发布页");
    return message(L"无法读取 GitHub 发布信息，请检查网络或查看发布页");
}

struct Candidate {
    Json item{nullptr};
    ReleaseVersion version{};
    wstring name;
    void consider(Json const& value,int channel) {
        if(!value || value.GetNamedBoolean(L"draft",true) || str(value,L"published_at").empty())return;
        auto tag=str(value,L"tag_name");
        if(!tag.starts_with(L'v'))return;
        tag.erase(0,1);
        auto parsed=parse_release_version(tag);
        if(!parsed || (*parsed)[3]<channel)return;
        // Require the GitHub publication flag to agree with the tag.
        auto preview=value.GetNamedValue(L"prerelease",nullptr);
        if(!preview || preview.ValueType()!=js::JsonValueType::Boolean ||
           preview.GetBoolean()!=((*parsed)[3]<2))return;
        if(!item || *parsed>version){item=value;version=*parsed;name=std::move(tag);}
    }
};

// Only the numeric ID is used to fetch a file, always through this repository's
// API. A malformed release cannot change the destination URL or local path.
std::optional<Package> asset(List const& files,wstring const& name,size_t cap) {
    if(!files || files.Size()>100)return {};
    Package result;
    for(auto const& value:files) {
        if(value.ValueType()!=js::JsonValueType::Object)continue;
        auto file=value.GetObject();
        if(str(file,L"name")!=name)continue;
        if(result.githubId || str(file,L"state")!=L"uploaded")return {};
        const double bytes=file.GetNamedNumber(L"size",0),id=file.GetNamedNumber(L"id",0);
        if(!(bytes>=1 && bytes<=double(cap) && bytes==std::floor(bytes)) ||
           !(id>=1 && id<=9007199254740991. && id==std::floor(id)))return {};
        auto digest=lower(str(file,L"digest"));
        if(digest.size()!=71 || !digest.starts_with(L"sha256:") ||
           digest.find_first_not_of(L"0123456789abcdef",7)!=wstring::npos)return {};
        result={name,digest.substr(7),size_t(bytes),uint64_t(id)};
    }
    if(!result.githubId)return {};
    return result;
}
}

UpdateInfo check_github_releases(wstring_view running,std::atomic<bool> const& stop) try {
    auto current=parse_release_version(running);
    if(!current || stop)return {};
    const int channel=(*current)[3];
    Candidate selected;
    bool latest=channel==2;
    if(!latest) {
        auto response=request(Endpoint::Update,github::listPath,{},github::listingCap,&stop);
        if(stop)return {};
        if(response.status!=200)return failure(response.status);
        List list{nullptr};
        if(!List::TryParse(wide(response.text()),list) || list.Size()>30)
            return message(L"GitHub 发布列表格式异常，请稍后重试");
        for(auto const& value:list)
            if(value.ValueType()==js::JsonValueType::Object)selected.consider(value.GetObject(),channel);
        // The newest stable release can be older than an entire page of dev builds.
        latest=!selected.item && list.Size()==30;
    }
    if(latest) {
        auto response=request(Endpoint::Update,github::latestPath,{},github::listingCap,&stop);
        if(stop)return {};
        if(response.status==200)selected.consider(parse_json(response.text()),2);
        else if(response.status!=404)return failure(response.status);
    }
    if(!selected.item)return message(channel==2?L"GitHub 暂无正式版":channel==1?
        L"GitHub 暂无 Beta 或正式版":L"GitHub 暂无可用版本");
    auto const& version=selected.name;
    if(selected.version<=*current) {
        auto info=message(selected.version==*current?L"已是最新版本  ·  "+version:
                                                   L"当前版本较新  ·  GitHub 最新版本为 "+version);
        info.remote=true;info.release.version=version;
        return info;
    }

    const auto files=array(selected.item,L"assets");
    const auto base=L"XMediaBar-"+version+L"-win-x64";
    auto manifest=asset(files,L"XMediaBar-win-x64.json",32768);
    auto signature=asset(files,L"XMediaBar-win-x64.json.sig",updateSignatureSize);
    auto msi=asset(files,base+L".msi",16*1024*1024);
    auto zip=asset(files,base+L".zip",16*1024*1024);
    if(!signature || signature->size!=updateSignatureSize)
        return message(L"GitHub 更新签名缺失或长度异常，已停止更新");
    if(!manifest || !msi || !zip ||
       std::set<uint64_t>{manifest->githubId,signature->githubId,msi->githubId,zip->githubId}.size()!=4)
        return message(L"GitHub 上 "+version+L" 的发布文件不完整，请稍后重试");

    // Checking for updates never fetches a package. Pin the small manifest
    // and both later downloads to this exact publication, even if a new tag
    // appears between checking and the user's download action.
    auto response=request(Endpoint::Update,github::asset_path(manifest->githubId),{},manifest->size,&stop);
    if(stop)return {};
    if(response.status!=200)return failure(response.status);
    if(response.bytes.size()!=manifest->size || package_sha256(response.bytes)!=manifest->sha)
        return message(L"GitHub 发布清单的大小或 SHA-256 不符，已停止更新");
    auto proof=request(Endpoint::Update,github::asset_path(signature->githubId),{},signature->size,&stop);
    if(stop)return {};
    if(proof.status!=200)return failure(proof.status);
    if(proof.bytes.size()!=signature->size || package_sha256(proof.bytes)!=signature->sha)
        return message(L"更新签名文件与 GitHub 记录不符，已停止更新");
    auto release=verified_manifest(response.text(),std::move(proof.bytes),running);
    if(!release)return message(L"更新签名或清单校验失败，已停止更新");
    if(!release->newer || release->version!=version ||
       release->msi.size!=msi->size || release->msi.sha!=msi->sha ||
       release->zip.size!=zip->size || release->zip.sha!=zip->sha)
        return message(L"发布清单与 GitHub 上的版本或文件信息不一致，已停止更新");
    release->msi.githubId=msi->githubId;
    release->zip.githubId=zip->githubId;
    auto info=message(L"发现新版本 "+version+L"  ·  更新签名已验证");
    info.remote=true;info.release=std::move(*release);
    return info;
} catch(...) {
    return message(L"无法识别 GitHub 发布信息，未使用此次更新");
}
}
