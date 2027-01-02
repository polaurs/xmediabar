// A simulated older build with the production pin. Never launch the installer.
#include "release.hpp"
#include <cstdio>

using namespace mb;
#define CHECK(c) do { ++count; if(!(c)) {std::fprintf(stderr,"gate:%d %s\n",__LINE__,#c);return 1;} } while(0)
int wmain(int argc,wchar_t** argv) {
    if(argc!=2)return 2;
    Apartment apartment;
    int count=0;
    Updates worker;
    CHECK(worker.start(UpdateAction::Local,fs::absolute(argv[1])));
    auto until=ticks()+15000;
    while(worker.read().working && ticks()<until)Sleep(10);
    auto ready=worker.read();
    std::printf("Simulated prior client: %s\n",utf8(ready.message).c_str());
    CHECK(!ready.remote && ready.installable() && installer_verified(ready));
    auto copy=ready;
    copy.portable=true;
    CHECK(!installer_verified(copy));
    copy=ready;copy.verifiedInstaller=false;
    CHECK(!installer_verified(copy));
    copy=ready;copy.release.proof.reset();
    CHECK(!installer_verified(copy));
    copy=ready;copy.release.version=L"254.254.65534";
    CHECK(!installer_verified(copy));
    copy=ready;copy.release.msi.sha[0]^=1;
    CHECK(!installer_verified(copy));
    copy=ready;copy.release.zip.size++;
    CHECK(!installer_verified(copy));
    copy=ready;
    auto edited=make_shared<SignedManifest>(*ready.release.proof);
    edited->signature[0]^=1;
    copy.release.proof=edited;
    CHECK(!installer_verified(copy));

    // Replace only a scratch copy after the first inspection.
    auto dir=exe_path().parent_path()/(L"recheck-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(ticks()));
    CHECK(fs::create_directory(dir));
    copy=ready;copy.file=dir/ready.file.filename();
    CHECK(fs::copy_file(ready.file,copy.file));
    CHECK(installer_verified(copy));
    // Use the real confirmation policy with inert UI and launch callbacks.
    int reply=IDNO,asks=0,saves=0,opens=0;
    bool canSave=true,canOpen=true,questionOk=true,locked=false;
    auto prompt=[&](wstring const& text,UINT flags) {
        ++asks;
        questionOk=questionOk && text.find(ready.release.version)!=wstring::npos &&
            (flags&MB_TYPEMASK)==MB_YESNO && (flags&MB_DEFMASK)==MB_DEFBUTTON2;
        return reply;
    };
    auto save=[&] {++saves;return canSave;};
    auto open=[&](fs::path const& path) {
        ++opens;
        if(path!=copy.file)return false;
        auto writer=CreateFileW(path.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
        locked=writer==INVALID_HANDLE_VALUE && GetLastError()==ERROR_SHARING_VIOLATION;
        if(writer!=INVALID_HANDLE_VALUE)CloseHandle(writer);
        return canOpen;
    };
    for(int answer:{IDNO,IDCANCEL,0}) {
        reply=answer;
        CHECK(confirm_upgrade(copy,prompt,save,open)==UpgradeResult::Cancelled);
    }
    CHECK(asks==3 && questionOk && !saves && !opens);
    reply=IDYES;canSave=false;
    CHECK(confirm_upgrade(copy,prompt,save,open)==UpgradeResult::SaveFailed);
    CHECK(saves==1 && !opens);
    canSave=true;canOpen=false;
    CHECK(confirm_upgrade(copy,prompt,save,open)==UpgradeResult::OpenFailed);
    CHECK(saves==2 && opens==1 && locked);
    canOpen=true;locked=false;
    CHECK(confirm_upgrade(copy,prompt,save,open)==UpgradeResult::Opened);
    CHECK(asks==6 && saves==3 && opens==2 && locked && questionOk);
    auto bytes=read_file(copy.file,ready.release.msi.size);
    CHECK(!bytes.empty());
    bytes.back()^=1;
    bool replaced=false;
    auto whileAsking=[&](wstring const& text,UINT flags) {
        replaced=write_atomic(copy.file,{reinterpret_cast<char const*>(bytes.data()),bytes.size()});
        return prompt(text,flags);
    };
    CHECK(confirm_upgrade(copy,whileAsking,save,open)==UpgradeResult::Rejected);
    CHECK(replaced && asks==7 && saves==4 && opens==2);
    CHECK(!installer_verified(copy));
    CHECK(confirm_upgrade(copy,prompt,save,open)==UpgradeResult::Rejected);
    CHECK(asks==7 && saves==4 && opens==2);
    fs::remove(copy.file);fs::remove(dir);
    std::printf("Signed update gate: %d checks; no shell or installation invoked\n",count);
    return 0;
}
