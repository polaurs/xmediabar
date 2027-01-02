// Links against a closed in-memory feed. No test invokes an installer or a
// shell verb. With a path argument the real MSI/ZIP are also read back.
#include "app.hpp"
#include "http.hpp"
#include "github.hpp"
#include "xmb_build.h"
#include <bcrypt.h>
#include <cstdio>

using namespace mb;
namespace {
string feed,listing,stable;
vector<uint8_t> payload;
// Only this offline executable replaces update_key.obj. The real package
// branch below keeps the production pin and has no signing key.
UpdatePublicKey testPin=XMB_UPDATE_PUBLIC_KEY;
struct TestSigner {
    BCRYPT_KEY_HANDLE key=nullptr;
    UpdatePublicKey blob{};
    TestSigner() {
        ULONG written=0;
        if(BCryptGenerateKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE,&key,256,0)<0 ||
           BCryptFinalizeKeyPair(key,0)<0 ||
           BCryptExportKey(key,nullptr,BCRYPT_ECCPUBLIC_BLOB,blob.data(),ULONG(blob.size()),&written,0)<0 ||
           written!=blob.size())std::abort();
    }
    ~TestSigner(){BCryptDestroyKey(key);}
    vector<uint8_t> sign(string const& data) const {
        uint8_t hash[32]{};
        vector<uint8_t> result(updateSignatureSize);
        ULONG n=0;
        if(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,(PUCHAR)data.data(),ULONG(data.size()),hash,sizeof(hash))<0 ||
           BCryptSignHash(key,nullptr,hash,sizeof(hash),result.data(),ULONG(result.size()),&n,0)<0 ||
           n!=result.size())std::abort();
        return result;
    }
};
TestSigner& test_signer(){static TestSigner key;return key;}
std::map<string,vector<uint8_t>> signatures;
vector<uint8_t> const& mock_signature(string const& data) {
    auto& value=signatures[data];
    if(value.empty())value=test_signer().sign(data);
    return value;
}
std::atomic<int> reads=0,downloads=0,manifests=0;
std::atomic<bool> hold=false,bad=false;
DWORD status=200;
string mock_manifest(wstring version,vector<uint8_t> const& bytes) {
    auto id=utf8(version);
    auto file=[&](string kind) {
        return "{\"file\":\"XMediaBar-"+id+"-win-x64."+kind+"\",\"bytes\":"+std::to_string(bytes.size())+
            ",\"sha256\":\""+utf8(package_sha256(bytes))+"\"}";
    };
    return "{\"schema\":1,\"product\":\"XMediaBar\",\"platform\":\"win-x64\",\"version\":\""+id+
        "\",\"msi\":"+file("msi")+",\"zip\":"+file("zip")+"}";
}
string changed(string value,string const& find,string const& replacement) {
    auto pos=value.find(find);
    if(pos==string::npos)std::abort();
    value.replace(pos,find.size(),replacement);return value;
}
string publication(string version,string const& manifest) {
    auto item=[](string const& name,int id,vector<uint8_t> const& bytes) {
        return "{\"id\":"+std::to_string(id)+",\"state\":\"uploaded\",\"name\":\""+name+"\",\"size\":"+
            std::to_string(bytes.size())+",\"digest\":\"sha256:"+utf8(package_sha256(bytes))+"\"}";
    };
    auto base="XMediaBar-"+version+"-win-x64";
    return "{\"tag_name\":\"v"+version+"\",\"draft\":false,\"published_at\":\"2027-01-01T00:00:00Z\","
        "\"prerelease\":"+(version.find('-')==string::npos?"false":"true")+",\"assets\":["+
        item("XMediaBar-win-x64.json",101,{manifest.begin(),manifest.end()})+","+
        item(base+".msi",102,payload)+","+item(base+".zip",103,payload)+","+
        item("XMediaBar-win-x64.json.sig",104,mock_signature(manifest))+"]}";
}
bool await_done(Updates& updates) {
    auto until=ticks()+5000;
    while(updates.read().working && ticks()<until)Sleep(5);
    return !updates.read().working;
}
}
namespace mb {
UpdatePublicKey const& update_public_key(){return testPin;}
Response request(Endpoint endpoint,wstring const& path,std::optional<string> post,size_t limit,
                 std::atomic<bool> const* stop) {
    if(endpoint!=Endpoint::Update || post || !stop)std::abort();
    ++reads;
    while(hold && !*stop)Sleep(2);
    if(*stop)return {};
    if(status!=200)return {status,{}};
    if(path==github::listPath && limit==github::listingCap)return {200,{listing.begin(),listing.end()}};
    if(path==github::latestPath && limit==github::listingCap)return {200,{stable.begin(),stable.end()}};
    if(path==github::asset_path(101) && limit==feed.size()){
        ++manifests;
        return {200,{feed.begin(),feed.end()}};
    }
    if(path==XMB_RELEASE_PREFIX L"/XMediaBar-win-x64.json" && limit==32768)
        return {200,{feed.begin(),feed.end()}};
    if((path==github::asset_path(104) || path==XMB_RELEASE_PREFIX L"/XMediaBar-win-x64.json.sig") &&
       limit==updateSignatureSize)return {200,mock_signature(feed)};
    if((path==XMB_RELEASE_PREFIX L"/XMediaBar-255.255.65535-win-x64.msi" ||
        path==XMB_RELEASE_PREFIX L"/XMediaBar-255.255.65535-win-x64.zip" ||
        path==github::asset_path(102) || path==github::asset_path(103)) && limit==payload.size()) {
        ++downloads;
        auto bytes=payload;
        if(bad)bytes[0]^=1;
        return {200,std::move(bytes)};
    }
    std::abort();
}
}
#define REQUIRE(x) do {++count;if(!(x)){std::fprintf(stderr,"FAIL release:%d %s\n",__LINE__,#x);return 1;}}while(0)
int wmain(int argc,wchar_t** argv) {
    Apartment apt;
    int count=0;
    Updates updates;
    auto dir=exe_path().parent_path()/L"fixtures"/(L"updates-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(ticks()));
    if(argc==2) {
        auto path=fs::absolute(argv[1]);
        REQUIRE(updates.start(UpdateAction::Local,path) && await_done(updates));
        auto real=updates.read();
        REQUIRE(!real.file.empty() && !real.portable && !real.remote && !real.installable());
        REQUIRE(real.release.version==release_version() && !real.release.newer && real.release.proof);
        REQUIRE(!installer_verified(real));
        auto zip=path.parent_path()/real.release.zip.name;
        REQUIRE(package_sha256(read_file(zip,16*1024*1024))==real.release.zip.sha);
        fs::create_directories(dir);
        fs::copy_file(path,dir/path.filename());fs::copy_file(zip,dir/zip.filename());
        // A copied manifest and a perfectly matching ZIP still need a signature.
        REQUIRE(updates.start(UpdateAction::Local,dir/path.filename()) && await_done(updates));
        REQUIRE(updates.read().file.empty() && !updates.read().release.proof);
        auto sig=fs::path(path.wstring()+L".sig");
        fs::copy_file(sig,dir/sig.filename());
        REQUIRE(write_atomic(dir/path.filename(),real.release.proof->document+" "));
        REQUIRE(updates.start(UpdateAction::Local,dir/path.filename()) && await_done(updates));
        REQUIRE(updates.read().file.empty() && !updates.read().release.proof);
        fs::copy_file(path,dir/path.filename(),fs::copy_options::overwrite_existing);
        REQUIRE(updates.start(UpdateAction::Local,dir/path.filename()) && await_done(updates));
        REQUIRE(updates.read().portable && updates.read().file==dir/zip.filename() && !updates.read().installable());
        REQUIRE(write_atomic(dir/zip.filename(),"partial"));
        REQUIRE(updates.start(UpdateAction::Local,dir/path.filename()) && await_done(updates));
        REQUIRE(updates.read().file.empty() && !updates.read().installable());
        REQUIRE(!reads && !downloads);
        fs::remove(dir/zip.filename());fs::remove(dir/path.filename());fs::remove(dir/sig.filename());fs::remove(dir);
        std::printf("Real signed manifest: %d checks, signature, MSI product and digest, ZIP digest, edits rejected\n",count);
        return 0;
    }
    testPin=test_signer().blob;
    payload={'a','b','c'};
    REQUIRE(package_sha256(payload)==L"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    feed=mock_manifest(L"0.1.0",payload);
    auto valid=mock_signature(feed);
    REQUIRE(verified_manifest(feed,valid,L"0.0.9"));
    REQUIRE(!verified_manifest(feed,{},L"0.0.9"));
    REQUIRE(!verified_manifest(feed+" ",valid,L"0.0.9"));
    REQUIRE(!verified_manifest(feed,TestSigner{}.sign(feed),L"0.0.9"));
    auto corrupt=valid;corrupt[0]^=1;
    REQUIRE(!verified_manifest(feed,corrupt,L"0.0.9"));
    valid.pop_back();
    REQUIRE(!verified_manifest(feed,valid,L"0.0.9"));
    auto devOnly=mock_manifest(L"1.0.0-dev",payload);
    REQUIRE(!verified_manifest(devOnly,mock_signature(devOnly),L"0.1.0-beta"));
    auto initial=release_manifest(feed,L"0.1.0-dev");
    REQUIRE(initial && initial->newer && initial->msi.size==3);
    UpdateInfo unsignedInfo;unsignedInfo.remote=true;unsignedInfo.release=*initial;
    REQUIRE(!unsignedInfo.downloadable() && !unsignedInfo.installable());
    REQUIRE(!release_manifest(feed,L"0.1.0")->newer && !release_manifest(feed,L"0.10.0")->newer);
    REQUIRE(!release_manifest(mock_manifest(L"0.1.0-dev",payload),L"0.1.0")->newer);
    REQUIRE(release_manifest(mock_manifest(L"1.10.11",payload),L"1.9.99")->newer);
    REQUIRE(!release_manifest(changed(feed,"XMediaBar","Other"),L"0.0.0"));
    REQUIRE(!release_manifest(changed(feed,"win-x64","win-arm64"),L"0.0.0"));
    REQUIRE(!release_manifest(changed(feed,"XMediaBar-","../XMediaBar-"),L"0.0.0"));
    REQUIRE(!release_manifest(changed(feed,".msi",".exe"),L"0.0.0"));
    REQUIRE(!release_manifest(changed(feed,"ba7816","wrong!"),L"0.0.0"));
    REQUIRE(!release_manifest(changed(feed,"bytes\":3","bytes\":0.5"),L"0.0.0"));
    REQUIRE(!release_manifest(changed(feed,"bytes\":3","bytes\":16777217"),L"0.0.0"));
    REQUIRE(!release_manifest(mock_manifest(L"256.0.0",payload),L"0.0.0"));
    REQUIRE(!release_manifest(mock_manifest(L"1.01.0",payload),L"0.0.0"));
    REQUIRE(!release_manifest(mock_manifest(L"1.0.x-dev",payload),L"0.0.0"));
    REQUIRE(!release_manifest(string(33000,'a'),L"0.0.0"));
    REQUIRE(release_manifest(mock_manifest(L"1.0.0-beta",payload),L"1.0.0-dev")->newer);
    REQUIRE(release_manifest(mock_manifest(L"1.0.0",payload),L"1.0.0-beta")->newer);
    REQUIRE(!release_manifest(mock_manifest(L"1.0.0-beta",payload),L"1.0.0")->newer);
    REQUIRE(!release_manifest(mock_manifest(L"1.0.0-beta2",payload),L"1.0.0"));
    REQUIRE(github::is_asset(github::asset_path(10000000001ull)));
    REQUIRE(!github::is_asset(github::asset_path(0)) && !github::is_asset(github::asset_path(123)+L"?x"));
    const wstring cdn=L"https://release-assets.githubusercontent.com/github-production-release-asset/1520225984/a2-b3?x=1%2B";
    REQUIRE(github::redirect_path(cdn)==L"/github-production-release-asset/1520225984/a2-b3?x=1%2B");
    REQUIRE(github::redirect_path(L"http://release-assets.githubusercontent.com/github-production-release-asset/1520225984/ab?x").empty());
    REQUIRE(github::redirect_path(L"https://release-assets.githubusercontent.com.example.org/github-production-release-asset/1520225984/ab?x").empty());
    REQUIRE(github::redirect_path(L"https://release-assets.githubusercontent.com/github-production-release-asset/11/ab?x").empty());
    REQUIRE(github::redirect_path(cdn+L"#part").empty() && github::redirect_path(cdn+L"\r\n").empty());
    std::atomic<bool> stop=false;
    auto check=[&](wstring_view version){return check_github_releases(version,stop);};
    feed=mock_manifest(L"0.1.13-beta",payload);
    const auto beta=publication("0.1.13-beta",feed);
    const auto dev=publication("0.1.15-dev",mock_manifest(L"0.1.15-dev",payload));
    stable=publication("0.1.9",mock_manifest(L"0.1.9",payload));
    auto draft=changed(publication("0.1.14-beta",feed),"\"draft\":false","\"draft\":true");
    listing="["+dev+","+draft+","+beta+","+stable+"]";
    auto update=check(L"0.1.12-beta");
    REQUIRE(update.downloadable() && update.release.version==L"0.1.13-beta" && !update.installable());
    REQUIRE(update.release.msi.githubId==102 && update.release.zip.githubId==103 && manifests==1 && downloads==0);
    REQUIRE(!check(L"0.1.13-beta").downloadable() && manifests==1);
    REQUIRE(check(L"0.1.16-dev").release.version==L"0.1.15-dev" && manifests==1);
    REQUIRE(check(L"0.1.12").release.version==L"0.1.9" && manifests==1);
    listing="["+changed(beta,"\"prerelease\":true","\"prerelease\":false")+","+dev+","+draft+"]";
    REQUIRE(!check(L"0.1.10-beta").downloadable() && manifests==1);
    listing="["+publication("0.1.13",mock_manifest(L"0.1.13",payload))+","+beta+"]";
    REQUIRE(check(L"0.1.13").release.version==L"0.1.9");
    REQUIRE(check(L"0.1.14-beta").release.version==L"0.1.13");
    listing="["+changed(beta,".zip",".txt")+"]";
    REQUIRE(!check(L"0.1.12-beta").downloadable() && manifests==1);
    listing="["+changed(beta,".json.sig",".json.missing")+"]";
    REQUIRE(!check(L"0.1.12-beta").downloadable() && manifests==1);
    listing="["+changed(beta,"\"id\":104","\"id\":101")+"]";
    REQUIRE(!check(L"0.1.12-beta").downloadable() && manifests==1);
    listing="["+changed(beta,"\"size\":64,","\"size\":65,")+"]";
    REQUIRE(!check(L"0.1.12-beta").downloadable() && manifests==1);
    // Even when the published digest follows an invalid signature, the
    // installed public key remains authoritative. No package is downloaded.
    signatures[feed][0]^=1;
    listing="["+beta+"]";
    REQUIRE(!check(L"0.1.12-beta").downloadable() && downloads==0);
    listing="["+publication("0.1.13-beta",feed)+"]";
    REQUIRE(!check(L"0.1.12-beta").downloadable() && downloads==0);
    signatures[feed][0]^=1;
    listing="["+changed(beta,"\"id\":102","\"id\":103")+"]";
    REQUIRE(!check(L"0.1.12-beta").downloadable());
    listing="["+changed(beta,"\"size\":3,","\"size\":4,")+"]";
    REQUIRE(!check(L"0.1.12-beta").downloadable());
    listing="["+beta+"]";
    feed[0]='x';
    REQUIRE(!check(L"0.1.12-beta").downloadable());
    feed=mock_manifest(L"0.1.12-beta",payload);
    listing="["+publication("0.1.13-beta",feed)+"]";
    REQUIRE(!check(L"0.1.10-beta").downloadable());
    listing="not json";
    REQUIRE(!check(L"0.1.12-beta").downloadable());
    listing="[]";
    REQUIRE(!check(L"0.1.12-beta").downloadable());
    status=429;
    REQUIRE(check(L"0.1.12-beta").message.find(L"限制")!=wstring::npos);
    status=200;
    REQUIRE(!updates.start(UpdateAction::DownloadZip,dir));
    REQUIRE(!updates.start(UpdateAction::Download,dir));
    feed=mock_manifest(L"255.255.65535",payload);hold=true;
    stable=publication("255.255.65535",feed);listing="["+stable+"]";
    REQUIRE(updates.start(UpdateAction::Check));
    REQUIRE(!updates.start(UpdateAction::Check));
    updates.cancel();REQUIRE(await_done(updates) && !updates.read().downloadable());
    hold=false;
    REQUIRE(updates.start(UpdateAction::Check) && await_done(updates));
    REQUIRE(updates.read().downloadable() && !updates.read().installable() && !downloads);
    bad=true;
    REQUIRE(updates.start(UpdateAction::Download,dir) && await_done(updates));
    REQUIRE(downloads==1 && updates.read().file.empty() && !fs::exists(dir));
    bad=false;
    REQUIRE(updates.start(UpdateAction::Download,dir) && await_done(updates));
    REQUIRE(downloads==2 && updates.read().file.empty() && !updates.read().installable());
    REQUIRE(updates.read().message.find(L"产品标识")!=wstring::npos);
    hold=true;
    REQUIRE(updates.start(UpdateAction::DownloadZip,dir));
    updates.cancel();REQUIRE(await_done(updates) && updates.read().downloadable());
    hold=false;
    REQUIRE(updates.start(UpdateAction::DownloadZip,dir) && await_done(updates));
    REQUIRE(downloads==3 && updates.read().portable && !updates.read().installable() &&
            updates.read().file==dir/L"XMediaBar-255.255.65535-win-x64.zip");
    REQUIRE(!updates.start(UpdateAction::DownloadZip,dir));
    feed=mock_manifest(release_version(),payload);
    stable=publication(utf8(release_version()),feed);listing="["+stable+"]";
    REQUIRE(updates.start(UpdateAction::Check) && await_done(updates));
    REQUIRE(!updates.read().downloadable() && !updates.read().installable() && !updates.read().release.newer);
    REQUIRE(updates.start(UpdateAction::Local,L"relative.json") && await_done(updates));
    REQUIRE(!updates.read().remote && updates.read().file.empty());
    if(github_releases()) {
        App app; // Do not start windows, a player or the normal settings loader.
        app.renderTest=true; // Commands must not lay out real displays in a headless fixture.
        app.prefs.root=dir/L"app";
        app.now=ticks();
        int before=reads,priorDownloads=downloads;
        REQUIRE(!app.get(L"updateAuto") && app.get(L"updateGitHub") && !app.get(L"telemetry"));
        app.update_tick();
        REQUIRE(!app.updateInfo.revision && reads==before);
        app.demo=true;app.command(L"updateCheck",0,Settings);
        app.demo=false;app.quiet=true;app.command(L"updateCheck",0,Settings);
        REQUIRE(!app.updateInfo.revision && reads==before);
        app.quiet=false;
        feed=mock_manifest(L"255.255.65535",payload);
        stable=publication("255.255.65535",feed);listing="["+stable+"]";
        app.set(L"updateAuto",1);
        app.update_tick();
        REQUIRE(await_done(app.updates));app.update_tick();
        REQUIRE(app.get(L"updateAvailable") && !app.get(L"updateTrusted") && app.get(L"updateDay")>0);
        REQUIRE(reads==before+3 && downloads==priorDownloads && !fs::exists(app.prefs.root/L"updates"));
        auto target=app.target(L"updateZip",0);
        app.now+=1900000;app.update_tick();
        REQUIRE(!app.updateInfo.working && reads==before+3 && target==app.target(L"updateZip",0));
        app.set(L"updateAuto",0);
        app.command(L"updateCheck",0,Settings);
        REQUIRE(await_done(app.updates));app.update_tick();
        REQUIRE(app.get(L"updateAvailable") && target!=app.target(L"updateZip",0) && reads==before+6);
        REQUIRE(!app.get(L"updateAuto") && !app.get(L"telemetry") && downloads==priorDownloads);
        app.command(L"updateZip",0,Settings);
        REQUIRE(await_done(app.updates));app.update_tick();
        REQUIRE(app.get(L"updateReady") && app.updateInfo.portable && !app.get(L"updateTrusted"));
        REQUIRE(app.text(L"updateName")==L"XMediaBar-255.255.65535-win-x64.zip" && downloads==priorDownloads+1);
        app.command(L"updateInstall",0,Settings);
        REQUIRE(app.run && !app.inDialog);
        fs::remove(app.updateInfo.file);
        fs::remove(app.prefs.root/L"updates");fs::remove(app.prefs.root);
    }
    fs::remove(dir/L"XMediaBar-255.255.65535-win-x64.zip");
    fs::remove(dir/L"XMediaBar-255.255.65535-win-x64.msi");fs::remove(dir);
    std::printf("Release worker: %d checks, GitHub channels, pinned assets, cancellation, MSI and ZIP\n",count);
    return 0;
}
