#include "app.hpp"
#include <shobjidl.h>
#include <wrl/client.h>
#include <cstdio>

namespace mb {
namespace {
wstring file_date(diag::File file) {
    FILETIME utc{DWORD(file.id),DWORD(file.id>>32)},local{};
    SYSTEMTIME t{};
    if(!FileTimeToLocalFileTime(&utc,&local) || !FileTimeToSystemTime(&local,&t))return {};
    wchar_t text[40]{};
    swprintf_s(text,L"%04d-%02d-%02d  %02d:%02d:%02d",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond);
    return text;
}

void export_report(App& app,HWND owner,diag::File file,string const& text,bool feedback) {
    Microsoft::WRL::ComPtr<IFileSaveDialog> save;
    if(FAILED(CoCreateInstance(CLSID_FileSaveDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&save)))) {
        app.toast(L"无法打开保存窗口");return;
    }
    DWORD flags=0;save->GetOptions(&flags);
    save->SetOptions(flags|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST|FOS_DONTADDTORECENT|FOS_NOCHANGEDIR|FOS_STRICTFILETYPES);
    COMDLG_FILTERSPEC filter{L"诊断报告（文本）",L"*.txt"};
    save->SetFileTypes(1,&filter);save->SetDefaultExtension(L"txt");
    save->SetTitle(L"导出所选异常报告 · 请使用新文件名");
    save->SetFileName((L"XMediaBar-report-"+std::to_wstring(file.id)+L".txt").c_str());
    auto hr=save->Show(owner);
    if(hr==HRESULT_FROM_WIN32(ERROR_CANCELLED))return;
    Microsoft::WRL::ComPtr<IShellItem> item;
    PWSTR path=nullptr;
    if(FAILED(hr) || FAILED(save->GetResult(&item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH,&path))) {
        app.toast(L"无法读取保存位置");return;
    }
    bool ok=diag::export_text(app.prefs.root,path,text);
    CoTaskMemFree(path);
    if(!ok){app.toast(L"导出失败，请在诊断目录外使用新的 .txt 文件名");return;}
    app.toast(L"已导出本地报告，未上传");
    if(!feedback)return;
    if(MessageBoxW(owner,
        L"报告已保存。是否打开 GitHub Issues？\n\n"
        L"Issue 可能公开展示机型和诊断数据。请先检查导出的文本，再自行决定是否附上文件并提交。\n"
        L"打开网页不会附带任何诊断内容。",
        L"手动反馈 · 公开可见",MB_YESNO|MB_ICONINFORMATION|MB_DEFBUTTON2)!=IDYES)return;
    if(INT_PTR(ShellExecuteW(owner,L"open",L"https://github.com/polaurs/xmediabar/issues/new",
                            nullptr,nullptr,SW_SHOWNORMAL))<=32)
        app.toast(L"报告已保存，无法打开 GitHub Issues");
}
}

void App::configure_diagnostics() {
    diagnostics.stop();
    drawStart=0;manualReport=false;
    if(quiet || demo || !persist || prefs.temporary || !prefs.get(L"telemetry"))return;
    if(!diagnostics.start(prefs.root)){
        prefs.set(L"telemetry",0);
        toast(L"无法启动本地诊断，已保持关闭");
    }
}
void App::refresh_reports() {
    reportIndex=0;
    reports=quiet || demo || !persist || prefs.temporary?diag::Index{}:diag::list(prefs.root);
    views[Settings].dirty=true;
}
void App::diagnostic_tick(Tick work) {
    if(auto saved=diagnostics.result()){
        if(!*saved)toast(L"异常报告未保存，请检查本地目录和可用空间");
        else if(manualReport)toast(L"歌词错位已记录在本机");
        manualReport=false;
        if(page==8 && subPage==3)refresh_reports();
    }
    shared_ptr<const Lyrics> doc=pluginDoc;
    if(!doc && lyrics && !lyrics->doc.lines.empty())doc=shared_ptr<const Lyrics>(lyrics,&lyrics->doc);
    diagnostics.observe({now,snapshot?snapshot->revision:0,identity,track,std::move(doc),
        snapshot?snapshot->diagnosticSample:TimelineSample{},position,lyricTime,row,lyric_offset(),
        screens.empty()?96:int(display(prefs.get(L"monitor")).dpi),!lyrics && !pluginDoc,
        draftSeek>=0 || requestedSeek>=0,spwMatch && !!spwFrame,lyrics && lyrics->local});
    if(work>=200 && !inDialog && !menuOpen)diagnostics.report(diag::Fault::UiStall,work);
}
wstring App::diagnostic_text(wstring_view key) const {
    if(key==L"diagSize"){
        if(reports.error)return L"无法读取本地记录";
        if(reports.files.empty())return L"暂无异常记录";
        return std::to_wstring(reports.files.size())+L" 条异常  ·  "+
            std::to_wstring((reports.bytes+999)/1000)+L" KB";
    }
    if(reportIndex<0 || reportIndex>=int(reports.files.size()))return {};
    auto file=reports.files[reportIndex];
    if(key==L"diagTitle")return diag::label(file.reason);
    if(key==L"diagTime")return file_date(file)+L"    ·    第 "+std::to_wstring(reportIndex+1)+L" 条";
    return {};
}
void App::diagnostic_action(wstring_view key,int value) {
    if(quiet || demo || !persist || prefs.temporary || inDialog || prefs.root.empty())return;
    if(key==L"diagMark"){
        if(!diagnostics.enabled() || identity.empty()){toast(L"请先开启诊断并选择歌曲");return;}
        if(!manualReport && diagnostics.report(diag::Fault::LyricMismatch)) {
            manualReport=true;
            toast(L"正在保存本次歌词错位…");
        } else toast(L"上一份报告尚未完成，请稍后再试");
        return;
    }
    if(reports.files.empty())return;
    if(key==L"diagPage"){
        reportIndex=clamp(reportIndex+clamp(value,-1,1),0,int(reports.files.size())-1);
        views[Settings].dirty=true;return;
    }
    HWND owner=views[Settings].window;
    inDialog=true;
    if(key==L"diagClear") {
        if(MessageBoxW(owner,L"清空本机的全部异常记录？已导出的副本不受影响。",
            L"清空诊断记录",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)==IDYES) {
            diagnostics.result(true);manualReport=false;
            toast(diag::clear(prefs.root)?L"本地异常记录已清空":L"部分记录无法删除");
            refresh_reports();
        }
    } else if(reportIndex>=0 && reportIndex<int(reports.files.size())){
        auto file=reports.files[reportIndex];
        auto text=diag::read(prefs.root,file);
        if(text.empty()){toast(L"记录已丢失或损坏，请重新选择");refresh_reports();}
        else if(key==L"diagPreview")
            MessageBoxW(owner,wide(text).c_str(),L"本地报告预览 · 分享前请核对机型与数据",MB_OK);
        else if(key==L"diagExport" || key==L"diagIssues")export_report(*this,owner,file,text,key==L"diagIssues");
    }
    inDialog=false;lastActivity=ticks();
    invalidate();
}
}
