// Links against a closed in-memory feed. No test invokes an installer or a
// shell verb. With a path argument the real MSI/ZIP are also read back.
#include "release.hpp"
#include "http.hpp"
#include "xmb_build.h"
#include <cstdio>

using namespace mb;
namespace {
string feed;
vector<uint8_t> payload;
std::atomic<int> reads=0,downloads=0;
std::atomic<bool> hold=false,bad=false;
string link(wstring version,vector<uint8_t> const& bytes) {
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
bool await_done(Updates& updates) {
    auto until=ticks()+5000;
    while(updates.read().working && ticks()<until)Sleep(5);
    return !updates.read().working;
}
}
namespace mb {
Response request(Endpoint endpoint,wstring const& path,std::optional<string> post,size_t limit,
                 std::atomic<bool> const* stop) {
    if(endpoint!=Endpoint::Update || post || !stop)std::abort();
    ++reads;
    while(hold && !*stop)Sleep(2);
    if(*stop)return {};
    if(path==XMB_RELEASE_PREFIX L"/XMediaBar-win-x64.json" && limit==32768)
        return {200,{feed.begin(),feed.end()}};
    if(path==XMB_RELEASE_PREFIX L"/XMediaBar-255.255.65535-win-x64.msi" && limit==payload.size()) {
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
        REQUIRE(real.release.version==release_version() && !real.release.newer);
        auto zip=path.parent_path()/real.release.zip.name;
        REQUIRE(package_sha256(read_file(zip,16*1024*1024))==real.release.zip.sha);
        fs::create_directories(dir);
        fs::copy_file(path,dir/path.filename());fs::copy_file(zip,dir/zip.filename());
        REQUIRE(updates.start(UpdateAction::Local,dir/path.filename()) && await_done(updates));
        REQUIRE(updates.read().portable && updates.read().file==dir/zip.filename() && !updates.read().installable());
        REQUIRE(write_atomic(dir/zip.filename(),"partial"));
        REQUIRE(updates.start(UpdateAction::Local,dir/path.filename()) && await_done(updates));
        REQUIRE(updates.read().file.empty() && !updates.read().installable());
        REQUIRE(!reads && !downloads);
        std::printf("Real update manifest: %d checks, MSI product and file digest, ZIP digest, partial ZIP rejected\n",count);
        return 0;
    }
    payload={'a','b','c'};
    REQUIRE(package_sha256(payload)==L"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    feed=link(L"0.1.0",payload);
    auto initial=release_manifest(feed,L"0.1.0-dev");
    REQUIRE(initial && initial->newer && initial->msi.size==3);
    REQUIRE(!release_manifest(feed,L"0.1.0")->newer && !release_manifest(feed,L"0.10.0")->newer);
    REQUIRE(!release_manifest(link(L"0.1.0-dev",payload),L"0.1.0")->newer);
    REQUIRE(release_manifest(link(L"1.10.11",payload),L"1.9.99")->newer);
    REQUIRE(!release_manifest(changed(feed,"XMediaBar","Other"),L"0.0.0"));
    REQUIRE(!release_manifest(changed(feed,"win-x64","win-arm64"),L"0.0.0"));
    REQUIRE(!release_manifest(changed(feed,"XMediaBar-","../XMediaBar-"),L"0.0.0"));
    REQUIRE(!release_manifest(changed(feed,".msi",".exe"),L"0.0.0"));
    REQUIRE(!release_manifest(changed(feed,"ba7816","wrong!"),L"0.0.0"));
    REQUIRE(!release_manifest(changed(feed,"bytes\":3","bytes\":0.5"),L"0.0.0"));
    REQUIRE(!release_manifest(changed(feed,"bytes\":3","bytes\":16777217"),L"0.0.0"));
    REQUIRE(!release_manifest(link(L"256.0.0",payload),L"0.0.0"));
    REQUIRE(!release_manifest(link(L"1.01.0",payload),L"0.0.0"));
    REQUIRE(!release_manifest(link(L"1.0.x-dev",payload),L"0.0.0"));
    REQUIRE(!release_manifest(string(33000,'a'),L"0.0.0"));
    REQUIRE(!updates.start(UpdateAction::Download,dir));
    feed=link(L"255.255.65535",payload);hold=true;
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
    feed=link(release_version(),payload);
    REQUIRE(updates.start(UpdateAction::Check) && await_done(updates));
    REQUIRE(!updates.read().downloadable() && !updates.read().installable() && !updates.read().release.newer);
    REQUIRE(updates.start(UpdateAction::Local,L"relative.json") && await_done(updates));
    REQUIRE(!updates.read().remote && updates.read().file.empty());
    std::printf("Release worker: %d checks, mock feed, cancellation, corrupt data, wrong MSI and version gates\n",count);
    return 0;
}
