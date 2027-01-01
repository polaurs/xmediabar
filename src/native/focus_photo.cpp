#include "app.hpp"

namespace mb {
void App::load_photo(fs::path source) {
    if(photoTask.valid() || quiet)return;
    const auto folder=persist && !demo?prefs.root:fs::path{};
    importingPhoto=!source.empty();
    photoError=false;
    try {
        photoTask=std::async(std::launch::async,[folder,source=std::move(source)]{
            Apartment init;
            return focus_picture(folder,source);
        });
    } catch(...) {
        photoError=true;toast(L"暂时不能载入图片");
    }
}

// The window thread owns the current frame. A decode or a file read never
// blocks a song transition, seek, volume wheel event or background redraw.
void App::photo_tick() {
    auto& focus=views[Focus];
    const bool open=focus.visible && !IsIconic(focus.window);
    bool idleNow=open && prefs.get(L"fullscreen") && prefs.get(L"focusAutoHide") && !gallery &&
                 now>focusInput+3250 && !focus.holding && !menuOpen && !inDialog && now>=volumeEnd;
    if(idleNow!=focusIdle){
        focusIdle=idleNow;focus.dirty=true;
        POINT pt{};
        if(!quiet && focus.over && GetCursorPos(&pt) && WindowFromPoint(pt)==focus.window)
            SetCursor(focusIdle?nullptr:LoadCursorW(nullptr,IDC_ARROW));
    }
    if(quiet)return;
    if(photoTask.valid()){
        if(photoTask.wait_for(0ms)!=std::future_status::ready)return;
        PhotoResult result;
        try {result=photoTask.get();}catch(...){result.error=L"载入背景图片失败";}
        if(result.image) {
            photo=std::move(result.image);
            if(importingPhoto) {
                prefs.set(L"photoSaved",1);prefs.set(L"photoActive",1);prefs.set(L"focusShuffle",0);
                gallery=false;focusInput=now;
            }
        } else {
            photoError=!photo;
            if(!importingPhoto)prefs.set(L"photoActive",0);
            toast(result.error,4400);
        }
        importingPhoto=false;invalidate();
    }
    const bool needPicture=(open && (prefs.get(L"photoActive") || gallery)) ||
        (views[Settings].visible && page==4 && !IsIconic(views[Settings].window));
    if(needPicture && prefs.get(L"photoSaved") && !photo && !photoError && !demo)load_photo();
    if(!needPicture && photo && !demo && persist)photo.reset();
}
} // namespace mb
