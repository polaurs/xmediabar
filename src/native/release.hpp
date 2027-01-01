#pragma once
#include "common.hpp"

namespace mb {
struct Package {
    wstring name,sha;
    size_t size=0;
    uint64_t githubId=0;
};
struct Release {
    wstring version;
    Package msi,zip;
    bool newer=false;
};
enum class UpdateAction { Local, Check, Download, DownloadZip };
struct UpdateInfo {
    Release release;
    wstring message;
    fs::path file;
    bool working=false, remote=false, matchingSigner=false, portable=false;
    uint64_t revision=0;
    bool installable() const {
        return !working && !portable && matchingSigner && !file.empty() && release.newer;
    }
    bool downloadable() const {
        return !working && remote && file.empty() && release.newer;
    }
};
wstring release_version();
wstring release_host();
bool github_releases();
// Numeric components, then channel within the same version (dev < beta < stable).
using ReleaseVersion=std::array<int,4>;
std::optional<ReleaseVersion> parse_release_version(wstring_view text);
UpdateInfo check_github_releases(wstring_view running,std::atomic<bool> const& stop);
std::optional<Release> release_manifest(std::string_view data,wstring_view running);
wstring package_sha256(std::span<const uint8_t> bytes);
bool start_new_installer(UpdateInfo const& info);

class Updates {
    mutable std::mutex mutex;
    std::thread thread;
    UpdateInfo info;
    std::atomic<bool> stop=false;
public:
    ~Updates(){close();}
    bool start(UpdateAction task,fs::path location={});
    UpdateInfo read() const;
    void cancel(){stop=true;}
    void close();
};
}
