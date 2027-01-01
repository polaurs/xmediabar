#include "app.hpp"
#include "github.hpp"
#include <shlobj.h>
#include <ctime>

namespace mb {
void App::update_tick() {
    if(updateInfo.working) {
        auto state=updates.read();
        if(updateInfo.revision!=state.revision) {
            updateInfo=std::move(state);
            if(updateInfo.downloadable() && !views[Settings].visible && !full)
                toast(L"发现 XMediaBar "+updateInfo.release.version+L"，可在设置查看");
            invalidate();
        }
    }
    if(demo || quiet || !persist || sleeping || updateInfo.working || now<updateAfter || !prefs.get(L"updateAuto"))return;
    updateAfter=now+1800000;
    if(release_host().empty())return;
    const int today=int(std::time(nullptr)/86400);
    if(today<=0 || today<=prefs.get(L"updateDay") || !updateInfo.file.empty())return;
    if(updates.start(UpdateAction::Check)) {
        prefs.set(L"updateDay",today);
        updateInfo=updates.read();invalidate();
    }
}
void App::update_action(wstring_view key) {
    if(quiet || previewEnd || inDialog)return;
    if(key==L"updateCancel"){updates.cancel();return;}
    auto owner=views[Settings].window;
    if(key==L"updatePage" && github_releases() && persist && !demo) {
        wstring url=github::page;
        if(updateInfo.remote && parse_release_version(updateInfo.release.version))
            url+=L"/tag/v"+updateInfo.release.version;
        if(INT_PTR(ShellExecuteW(owner,L"open",url.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32)
            toast(L"无法打开 GitHub 发布页");
        return;
    }
    if(updateInfo.working)return;
    if(key==L"updateLocal"){dialog(key);return;}
    if(key==L"updateFile" && !updateInfo.file.empty()) {
        auto id=ILCreateFromPathW(updateInfo.file.c_str());
        if(!id || FAILED(SHOpenFolderAndSelectItems(id,0,nullptr,0)))toast(L"文件已移动或无法定位");
        if(id)ILFree(id);
        return;
    }
    if(!persist || demo)return;
    if(key==L"updateInstall" && updateInfo.installable()) {
        inDialog=true;
        const auto question=L"退出 XMediaBar 并打开版本 "+updateInfo.release.version+L" 的安装向导？";
        int reply=MessageBoxW(owner,question.c_str(),L"确认升级",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2);
        inDialog=false;
        if(reply!=IDYES)return;
        if(!prefs.save()){toast(L"无法保存设置，已取消升级");return;}
        if(start_new_installer(updateInfo))run=false;
        else toast(L"重新校验或打开安装向导失败");
        return;
    }
    if(release_host().empty())return;
    if(key==L"updateCheck") {
        if(updates.start(UpdateAction::Check) && prefs.get(L"updateAuto"))
            prefs.set(L"updateDay",int(std::time(nullptr)/86400));
    }
    if((key==L"updateDownload" || key==L"updateZip") && updateInfo.downloadable() && !prefs.root.empty())
        updates.start(key==L"updateZip"?UpdateAction::DownloadZip:UpdateAction::Download,prefs.root/L"updates");
    updateInfo=updates.read();invalidate();
}
} // namespace mb
