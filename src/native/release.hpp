#pragma once
#include "common.hpp"

namespace mb {
using UpdatePublicKey=std::array<uint8_t,72>; // ECDSA P-256 CNG public blob
UpdatePublicKey const& update_public_key();
inline constexpr size_t updateSignatureSize=64; // P1363, fixed-width r || s
struct SignedManifest {
    string document;
    vector<uint8_t> signature;
};
struct Package {
    wstring name,sha;
    size_t size=0;
    uint64_t githubId=0;
};
struct Release {
    wstring version;
    Package msi,zip;
    bool newer=false;
    shared_ptr<SignedManifest const> proof;
};
enum class UpdateAction { Local, Check, Download, DownloadZip };
struct UpdateInfo {
    Release release;
    wstring message;
    fs::path file;
    bool working=false, remote=false, verifiedInstaller=false, portable=false;
    uint64_t revision=0;
    bool installable() const {
        return !working && !portable && verifiedInstaller && release.proof && !file.empty() && release.newer;
    }
    bool downloadable() const {
        return !working && remote && file.empty() && release.newer && release.proof;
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
std::optional<Release> verified_manifest(string document,vector<uint8_t> signature,wstring_view running);
wstring package_sha256(std::span<const uint8_t> bytes);
bool installer_verified(UpdateInfo const& info);
enum class UpgradeResult { Cancelled, SaveFailed, Rejected, OpenFailed, Opened };
// Capture a snapshot before entering the modal prompt. No independent
// "start installer" action exists for a timer or a completed download.
UpgradeResult confirm_upgrade(UpdateInfo info,
    std::function<int(wstring const&,UINT)> const& prompt,
    std::function<bool()> const& save,
    std::function<bool(fs::path const&)> const& open);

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
