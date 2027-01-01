#include "app.hpp"
namespace mb {
namespace {
INT_PTR CALLBACK prompt(HWND dlg,UINT message,WPARAM wp,LPARAM lp) {
    if(message==WM_INITDIALOG) {
        auto config=reinterpret_cast<SpwAccess*>(lp);
        SetWindowLongPtrW(dlg,DWLP_USER,lp);
        SendDlgItemMessageW(dlg,1001,EM_SETLIMITTEXT,5,0);
        SendDlgItemMessageW(dlg,1002,EM_SETLIMITTEXT,512,0);
        SetDlgItemInt(dlg,1001,config->port,FALSE);
        SetFocus(GetDlgItem(dlg,1002));return FALSE;
    }
    if(message==WM_CLOSE || (message==WM_COMMAND && LOWORD(wp)==IDCANCEL)) {
        SetDlgItemTextW(dlg,1002,L"");EndDialog(dlg,IDCANCEL);return TRUE;
    }
    if(message!=WM_COMMAND || LOWORD(wp)!=IDOK)return FALSE;
    auto config=reinterpret_cast<SpwAccess*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if(!config)return FALSE;
    config->port=int(GetDlgItemInt(dlg,1001,nullptr,FALSE));
    wchar_t token[513]{};
    auto length=GetDlgItemTextW(dlg,1002,token,int(std::size(token)));
    config->wipe();config->token=trim({token,length});
    SecureZeroMemory(token,sizeof(token));
    if(!config->valid()) {
        config->wipe();
        SetDlgItemTextW(dlg,1003,L"请填写 1024 至 65535 的端口和有效的本机令牌。");
    } else {
        SetDlgItemTextW(dlg,1002,L"");EndDialog(dlg,IDOK);
    }
    return TRUE;
}
}
void App::spw_reset() {
    spw.close();spwFrame.reset();spwMatch=false;spwReadError=false;
    spwPort=defaultSpwPort;
    needLayout=true;invalidate();
}
wstring App::spw_status() const {
    if(demo)return L"静音演示不会访问插件，退出演示后可配置";
    if(!prefs.get(L"spwEnabled"))return L"未启用";
    if(spwReadError)return L"无法读取已保存的授权，请重新配置";
    if(!spw.active())return L"已启用 · 等待媒体源切换到椒盐音乐";
    if(!spwFrame)return L"正在连接…";
    auto prefix=L"127.0.0.1:"+std::to_wstring(spwPort)+L"   ·   ";
    if(!spwMatch && !spwFrame->key.empty())return prefix+L"歌曲不一致，已保留当前歌词";
    if(spwMatch && spwFrame->document && !pluginDoc)return prefix+L"已连接，优先显示已选版本或本地文件";
    return prefix+spwFrame->status;
}
void App::spw_tick() {
    if(demo || quiet || !persist || sleeping || !prefs.get(L"spwEnabled") || track.player!=L"椒盐音乐") {
        if(spw.active() || spwFrame)spw_reset();
        return;
    }
    if(!spw.active() && !spwReadError) {
        SpwAccess config;
        if(!read_spw(prefs.root,config)){spwReadError=true;invalidate();return;}
        spwPort=config.port;spw.start(config);
    }
    auto frame=spw.read();
    bool match=frame && frame->matches(track);
    if(frame!=spwFrame || match!=spwMatch) {
        spwFrame=std::move(frame);spwMatch=match;needLayout=true;invalidate();
    }
}
void App::spw_action(wstring_view key) {
    if(demo || quiet || !persist || prefs.root.empty()){toast(L"请退出演示后再连接本机插件");return;}
    if(key==L"spwClear") {
        spw_reset();prefs.set(L"spwEnabled",0);
        toast(forget_spw(prefs.root)?L"已断开并移除本机令牌":L"已断开，无法清除 spw.bin");
        return;
    }
    if(key==L"spwRetry"){spw_reset();spw_tick();return;}
    if(key!=L"spwSetup" || inDialog)return;
    SpwAccess config;
    if(prefs.get(L"spwEnabled")){read_spw(prefs.root,config);config.wipe();}
    inDialog=true;
    auto accepted=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(102),views[Settings].window,
                                   prompt,reinterpret_cast<LPARAM>(&config));
    inDialog=false;
    if(accepted==-1){toast(L"无法打开插件配置窗口");return;}
    if(accepted!=IDOK)return;
    if(!save_spw(prefs.root,config)){toast(L"未能加密保存配置，原设置未变");return;}
    prefs.set(L"spwEnabled",1);
    spw_reset();spw_tick();toast(L"已启用 SPW Lyrics");
}
} // namespace mb
