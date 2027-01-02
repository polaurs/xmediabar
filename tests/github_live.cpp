// Explicit opt-in only. Use the production WinHTTP transport and updater in an
// isolated directory. No browser, installation, settings or media session.
#include "release.hpp"
#include <cstdio>

using namespace mb;
static bool done(Updates& worker) {
    auto until=ticks()+90000;
    while(worker.read().working && ticks()<until)Sleep(20);
    auto info=worker.read();
    std::printf("%s\n",utf8(info.message).c_str());
    return !info.working;
}
int wmain(int argc,wchar_t** argv) {
    Apartment apartment;
    const bool download=argc==2 && wstring_view(argv[1])==L"--download";
    if(!github_releases() || (argc!=1 && !download))return 2;
    auto dir=exe_path().parent_path()/(L"download-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(ticks()));
    if(fs::exists(dir))return 3;
    Updates worker;
    std::printf("GitHub live test, simulated running version %s\n",utf8(release_version()).c_str());
    for(auto action:{UpdateAction::Download,UpdateAction::DownloadZip}) {
        if(!worker.start(UpdateAction::Check) || !done(worker))return 4;
        auto state=worker.read();
        if(!state.remote || state.release.version.empty() || !state.file.empty() || state.installable())return 5;
        if(!download)return 0;
        if(!state.downloadable() || !worker.start(action,dir) || !done(worker))return 6;
        auto result=worker.read();
        bool portable=action==UpdateAction::DownloadZip;
        auto const& item=portable?state.release.zip:state.release.msi;
        if(!result.remote || result.portable!=portable || result.file!=dir/item.name ||
           result.release.version!=state.release.version || !result.release.proof ||
           result.installable()==portable || installer_verified(result)==portable ||
           fs::file_size(result.file)!=item.size ||
           package_sha256(read_file(result.file,16*1024*1024))!=item.sha)return 7;
        std::printf("Verified %s %zu bytes %s\n",utf8(item.name).c_str(),item.size,utf8(item.sha).c_str());
        fs::remove(result.file);
    }
    fs::remove(dir);
    return 0;
}
