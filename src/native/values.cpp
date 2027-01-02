#include "app.hpp"

namespace mb {
namespace {
template<class T> bool valid(vector<T> const& v,int i){return i>=0 && i<int(v.size());}
wstring clock_value() {
    SYSTEMTIME local{};GetLocalTime(&local);
    wchar_t time[16]{};
    swprintf_s(time,L"%02d:%02d",local.wHour,local.wMinute);
    return time;
}
wstring duration_status(Track const& track) {
    if(!track.duration)return L"等待时长";
    PCWSTR label=L"播放器时长";
    if(track.durationSource==DurationSource::Desktop)label=L"窗口时长";
    else if(track.durationSource==DurationSource::Metadata)label=L"参考时长";
    else if(track.durationSource==DurationSource::SeekLimit)label=L"进度范围估计";
    else if(track.durationSource==DurationSource::ObservedCycle)label=L"循环估计时长";
    else if(track.durationSource==DurationSource::Manual)label=L"手动时长";
    else if(track.durationSource==DurationSource::NetEaseQueue)label=L"网易云本地时长";
    return wstring(label)+L" "+format_time(track.duration);
}
wstring monitor_name(Display const& d,int i) {
    return (d.primary?L"主屏幕 ":L"显示器 ")+std::to_wstring(i+1)+L"   "+
        std::to_wstring(width(d.area))+L" × "+std::to_wstring(height(d.area));
}
}
int App::get(wstring_view key,int i) const {
    if(key==L"liveSMTC")return !demo && snapshot && snapshot->fields.readAt && track.source.starts_with(L"smtc/");
    if(key==L"view")return active.origin;
    if(key==L"effectSample")return effectSample;
    if(key==L"glassSample")return glassSample;
    if(key==L"quickOrigin")return quickOrigin;
    if(key==L"sampleLight")return sampleLight;
    if(key==L"fitNow"){
        if(fit_mode(i)<0 || (i==Bar && isVertical) || (i==Float && floatAway))return false;
        const auto& v=views[i];const auto& fit=v.fit;
        return v.dirty || fit.mode!=fit_mode(i) || fit.row!=row || fit.serial!=documentSerial ||
               fit.spectrum!=(get(L"capturing")!=0) || fit.selected!=!track.source.empty();
    }
    if(key==L"focusEffect")return lyricTime>=accent.start && lyricTime<accent.end?accent.effect:0;
    if(key==L"sourceScope")return prefs.priority.scope;
    if(key==L"preferredSource")return preferred_source();
    if(key==L"sourceItem")return prefs.priority.item(i);
    if(key==L"sourceChecked")return prefs.priority.enabled(i);
    if(key==L"tagFrom")return tagDrag.from;
    if(key==L"tagTo")return tagDrag.to;
    if(key==L"value")return active.value;
    if(key==L"component")return i>=0 && i<int(prefs.components.size())?prefs.components[i]:-1;
    if(key==L"peekOrigin")return peekOrigin;
    if(key==L"dropHint")return int(capsulePress.hint);
    if(key==L"photoBusy")return photoTask.valid();
    if(key==L"photoReady")return photo!=nullptr;
    if(key==L"focusIdle")return focusIdle;
    if(key==L"autoCard")return autoCard;
    if(key==L"floatAway")return floatAway;
    if(key==L"mode")return prefs.get(L"floating")?prefs.get(L"floatMode"):0;
    if(key==L"page")return page;
    if(key==L"searchOpen")return searchOpen;
    if(key==L"searchIndex")return searchIndex;
    if(key==L"recordKey")return shortcutIndex;
    if(key==L"subPage")return subPage;
    if(key==L"gallery")return gallery;
    if(key==L"galleryPage")return galleryPage;
    if(key==L"sourcePage")return sourcePage;
    if(key==L"songPage")return songPage;
    if(key==L"folders")return int(prefs.folders.size());
    if(key==L"folderPage")return folderPage;
    if(key==L"choicePage")return choicePage;
    if(key==L"matchCount")return catalog?int(catalog->choices.size()):0;
    if(key==L"searching")return searching;
    if(key==L"matched")return catalog && valid(catalog->choices,i) && prefs.match(identity)==catalog->choices[i].key;
    if(key==L"mixPage")return mixPage;
    if(key==L"devicePage")return devicePage;
    if(key==L"demo")return demo;
    if(key==L"diagCount")return int(reports.files.size());
    if(key==L"diagIndex")return reportIndex;
    if(key==L"sleeping")return sleeping;
    if(key==L"startup")return startupMode==link::direct;
    if(key==L"watchPlayer")return startupMode;
    if(key==L"watchCount")return link::count;
    if(key==L"updateConfigured")return !release_host().empty();
    if(key==L"updateGitHub")return github_releases();
    if(key==L"updateBusy")return updateInfo.working;
    if(key==L"updateReady")return !updateInfo.file.empty();
    // Off-screen previews draw the buttons without authorizing any operation.
    if(key==L"updateAvailable")return renderTest && quiet ? frameNo==77 : updateInfo.downloadable();
    if(key==L"updateTrusted")return renderTest && quiet ? frameNo==78 : updateInfo.installable() && !demo && !quiet;
    if(key==L"render")return renderTest;
    if(key==L"delay") {
        if((quiet && !idle) || !run)return 0;
        if(sleeping)return 650;
        if(panelTick)return 14;
        bool activeView=false;
        for(int j=0;j<ViewCount;j++)if(views[j].visible && !IsIconic(views[j].window)) {
            activeView=true;
            if(views[j].dirty)return 0;
            if(views[j].dragging || views[j].holding)return 10;
        }
        if(!activeView)return 210;
        for(int index:{Bar,Float})if(views[index].visible && views[index].fit.pending() && !hold_width(index))
            return max(1,1000/max(1,prefs.get(L"fps"))-int(min<Tick>(ticks()-lastFrame,1000)));
        if(views[Deck].visible && armPosition!=(playing()?1.f:0.f))return 16;
        if(views[Float].visible && get(L"mode")==1 && ((islandOpen>0 && islandOpen<1) ||
           (!islandOpen && (views[Float].over || now<islandHover || now<islandUntil))))return 14;
        if(playing() || now<volumeEnd || (views[Focus].visible && prefs.get(L"motion") && !IsIconic(views[Focus].window))) {
            return max(1,1000/max(1,prefs.get(L"fps"))-int(min<Tick>(ticks()-lastFrame,1000)));
        }
        if(preview_motion())return max(1,1000/min(30,prefs.get(L"fps"))-int(min<Tick>(ticks()-lastFrame,1000)));
        return views[Settings].visible?125:200;
    }
    if(key==L"visible")return i>=0 && i<ViewCount && views[i].visible;
    if(key==L"requested")return i>=0 && i<ViewCount && views[i].visible && (i!=Panel || !panelClosing);
    if(key==L"redraw")return redraw(i);
    if(key==L"over")return i>=0 && i<ViewCount && views[i].over;
    if(key==L"playing")return playing();
    if(key==L"caps")return track.caps;
    if(key==L"repeat")return track.repeat;
    if(key==L"repeatModes")return track.source==L"aimp"?2:3;
    if(key==L"shuffle")return track.shuffle;
    if(key==L"spotifyLinked")return spotifyState.linked;
    if(key==L"spotifyReady")return spotify_ready();
    if(key==L"spotifyBusy")return spotifyState.working;
    if(key==L"spotifyClient")return !spotifyClient.empty();
    if(key==L"spotifyCandidate")return !spotifyState.candidate.empty();
    if(key==L"heart" && track.player==L"Spotify" && spotifyState.linked)return spotify_ready() && spotifyState.favorite;
    if(key==L"heart")return (track.caps&Favorite)?track.favorite:song.heart;
    if(key==L"bookmark")return song.heart;
    if(key==L"positionMs")return position;
    if(key==L"canAlign")return !demo && !spwMatch && track.can_align();
    if(key==L"waitingForClock")return waitingForClock;
    if(key==L"duration")return track.duration;
    if(key==L"hasTrack")return !identity.empty();
    if(key==L"selected")return !track.source.empty();
    if(key==L"lyricTime")return lyricTime;
    if(key==L"row")return row;
    if(key==L"browseRow")return i>=0 && i<ViewCount?views[i].browseRow:-1;
    if(key==L"timed")return document() && document()->timed;
    if(key==L"words")return document() && document()->syllables;
    if(key==L"lines")return document()?int(document()->lines.size()):0;
    if(key==L"offset")return lyric_offset();
    if(key==L"playerOffset")return prefs.player_offset(playerKey);
    if(key==L"fixedOffset")return song.has_offset();
    if(key==L"hasPlayer")return !playerKey.empty();
    if(key==L"start")return cue(i)?cue(i)->start:-1;
    if(key==L"end")return cue(i)?cue(i)->end:-1;
    if(key==L"wordStart" || key==L"wordEnd" || key==L"first" || key==L"length") {
        auto c=cue(i);
        if(!c)return 0;
        auto word=c->segment(lyricTime);
        if(key==L"wordStart")return word.start;
        if(key==L"wordEnd")return word.end;
        if(key==L"first")return word.offset;
        return word.length;
    }
    if(key==L"color")return artwork()?artwork()->tone:0x71dcc7;
    if(key==L"waveColor" && i>=0 && i<6) {
        static constexpr WavePalette fallback{};
        auto const& picture=artwork();
        auto const& palette=picture && prefs.get(L"waveCover")?picture->waveColors:fallback;
        return int(i<3?palette.dark[i]:palette.light[i-3]);
    }
    if(key==L"systemLight")return systemLight;
    if(key==L"systemColor")return systemColor;
    if(key==L"systemTransparent")return systemTransparent;
    if(key==L"vertical")return isVertical;
    if(key==L"docked")return isDocked;
    if(key==L"notice")return now<noticeEnd;
    if(key==L"volume")return volume;
    if(key==L"muted")return current_audio() && mix.sessions[mix.selected].muted;
    if(key==L"volumeShown")return now<volumeEnd;
    if(key==L"capturing")return (demo || mix.capturing) && prefs.get(L"spectrum") && playing();
    if(key==L"mixCount")return int(mix.sessions.size());
    if(key==L"deviceCount")return int(mix.devices.size());
    if(key==L"mixVolume")return valid(mix.sessions,i)?mix.sessions[i].volume:0;
    if(key==L"mixMuted")return valid(mix.sessions,i) && mix.sessions[i].muted;
    if(key==L"mixPlaying")return valid(mix.sessions,i) && mix.sessions[i].active;
    if(key==L"chosenDevice")return valid(mix.devices,i) && mix.devices[i].current;
    if(key==L"sources")return demo?1:snapshot?int(snapshot->sources.size()):0;
    if(key==L"auto")return prefs.pinned.empty();
    if(key==L"qqPinned")return prefs.pinned==QQSessionPin;
    if(key==L"qqLyrics")return lyric_enabled(track_provider(prefs.get(L"sourceOrder"),track),L'Q');
    if(key==L"qqSelected")return !demo && qq_smtc(track.source,track.app);
    if(key==L"qqSessions")return !demo && snapshot?int(std::count_if(snapshot->sources.begin(),snapshot->sources.end(),
        [](auto const& source){return qq_smtc(source.key,source.app);})):0;
    if(key==L"chosen")return demo?i==0:snapshot && valid(snapshot->sources,i) && snapshot->sources[i].key==track.source;
    if(key==L"sourcePlaying")return demo?track.playing:snapshot && valid(snapshot->sources,i) && snapshot->sources[i].playing;
    if(key==L"screens")return int(screens.size());
    if(key==L"songCount")return int(prefs.tracks.size());
    if(key==L"savedHeart" && i>=0 && i<int(prefs.tracks.size()))return std::next(prefs.tracks.begin(),i)->second.heart;
    if(key==L"seekPreview")return draftSeek>=0;
    if(key==L"idleMs")return renderTest?0:bounded_ms(now>=lastInput?now-lastInput:0);
    if(key==L"elapsed")return renderTest?7200:bounded_ms(now-started);
    if(key==L"hasPref")return prefs.has(active.key);
    return prefs.get(key);
}
float App::scalar(wstring_view key,int i) const {
    if(key==L"effectTime")return max(0,lyricTime-accent.start)*0.001f;
    if(key==L"effectStrength"){
        int edge=min(lyricTime-accent.start,accent.end-lyricTime);
        return clamp(float(edge)/clamp((accent.end-accent.start)/4,1,620),0.f,1.f);
    }
    if(key==L"tagOffset")return tagDrag.offset;
    if(key==L"panelOpacity")return panelProgress*panelProgress*(3-2*panelProgress);
    if(key==L"phase")return phase;
    if(key==L"spin")return spin;
    if(key==L"islandAngle")return islandAngle;
    if(key==L"arm")return armPosition*armPosition*(3-2*armPosition);
    if(key==L"island")return islandOpen*islandOpen*(3-2*islandOpen);
    if(key==L"ripple")return now>=volumeEnd?1:clamp(1-float(volumeEnd-now)/1280,0.f,1.f);
    if(key==L"band")return i>=0 && i<int(mix.bands.size())?mix.bands[i]:0;
    if(i<0 || i>=ViewCount)return 0;
    auto const& v=views[i];
    if(key==L"w")return float(width(v.rect))/v.scale;
    if(key==L"h")return float(height(v.rect))/v.scale;
    if(key==L"mx")return v.mx/v.scale;
    if(key==L"my")return v.my/v.scale;
    if(key==L"scale")return v.scale;
    return 0;
}
wstring App::text(wstring_view key,int i) const {
    if(key==L"clockSource") {
        if(spwMatch && spwFrame)return L"SPW 播放进度";
        if(waitingForClock)return L"等待有效进度";
        if(track.anchor==ClockAnchor::CycleCandidate)return L"循环估时，等待确认";
        if(track.localClock) {
            if(track.anchor==ClockAnchor::Manual)return L"手动对齐";
            if(track.anchor==ClockAnchor::AudioCycle)return L"循环估时";
            if(track.uncertainStart)return L"本地估时，起点未知";
            return L"本地估时";
        }
        if(track.anchor==ClockAnchor::Desktop)return L"播放器窗口";
        return track.sampled?L"播放器进度":L"等待有效进度";
    }
    if(key==L"clockLength")return duration_status(track);
    if(key==L"clockGap" && track.localClock && track.gapAt && track.gapMs)
        return L"最近一次音频中断 "+std::to_wstring(track.gapMs)+L" 毫秒，已从本地估时扣除。仍有偏差时可按句校准。";
    if(key==L"sessionValue" && snapshot && get(L"liveSMTC")) {
        const auto& f=snapshot->fields;
        const auto& sample=f.timeline;
        switch(i) {
        case 0: if(sample.raw>0 || (sample.raw==0 && sample.duration>0))return format_time(sample.raw);break;
        case 1: if(sample.duration>0)return format_time(sample.duration);break;
        case 2: {
            if(!sample.stamp || sample.age<0 || sample.age>86400000)break;
            auto seconds=(sample.age+(now>f.readAt?now-f.readAt:0))/1000;
            return seconds>3600?L"超过 1 小时":std::to_wstring(seconds)+L" 秒前";
        }
        case 3: if(f.rateMilli>0) {
            wchar_t value[32]{};
            swprintf_s(value,L"%.3g ×",f.rateMilli/1000.);
            return value;
        } break;
        case 4: if(f.repeat>=0 && f.repeat<=2)return f.repeat==0?L"关闭":f.repeat==1?L"单曲循环":L"列表循环";break;
        case 5: if(f.shuffle>=0)return f.shuffle?L"开启":L"关闭";break;
        case 6: return f.seek?L"支持":L"未开放";
        case 7: {
            wstring info;
            auto append=[&](PCWSTR field){if(!info.empty())info+=L"、";info+=field;};
            if(!track.title.empty())append(L"曲名");
            if(!track.artist.empty())append(L"歌手");
            if(!track.album.empty())append(L"专辑");
            if(track.picture)append(L"封面");
            if(!info.empty())return info;
        } break;
        }
        return L"未提供";
    }
    if(key.starts_with(L"diag"))return diagnostic_text(key);
    if(key==L"textFamily")return prefs.textFamily;
    if(key==L"action")return active.key;
    if(key==L"searchText")return searchText;
    if(key==L"shortcut" && i>=0 && i<5)return shortcutIndex==i?L"按下组合键，Esc 取消":describe_chord(prefs.shortcuts[i]);
    if(key==L"buildVersion")return release_version()+L"   ·   Windows x64   ·   XTS  /  XFrame";
    if(key==L"watchName")return link::valid(i)?link::choices[i-1].title:L"";
    if(key==L"startupName"){
        if(demo)return L"静音演示不会更改 Windows 启动项";
        if(link::valid(startupMode))return L"随 "+wstring(link::choices[startupMode-1].title)+L" 启动";
        if(startupMode==link::other)return L"检测到其他版本的启动项，未覆盖";
        return startupMode==link::direct?L"登录 Windows 时启动":L"手动启动";
    }
    if(key==L"updateProvider"){
        if(demo)return L"静音演示只支持本地校验";
        if(github_releases()){
            auto version=release_version();
            return version.ends_with(L"-dev")?L"GitHub Releases  ·  开发版、Beta 和正式版":
                version.ends_with(L"-beta")?L"GitHub Releases  ·  Beta 和正式版":L"GitHub Releases  ·  仅正式版";
        }
        return release_host().empty()?L"此构建仅支持本地校验":L"发布主机  "+release_host();
    }
    if(key==L"updateStatus")return updateInfo.message.empty()?L"尚未检查更新":updateInfo.message;
    if(key==L"updateMsi" || key==L"updateZipName"){
        const bool zip=key==L"updateZipName";
        auto const& item=zip?updateInfo.release.zip:updateInfo.release.msi;
        return (zip?L"便携包  ·  ":L"安装包  ·  ")+item.name+L"    "+std::to_wstring((item.size+1023)/1024)+L" KiB";
    }
    if(key==L"updateName")return updateInfo.portable?updateInfo.release.zip.name:updateInfo.release.msi.name;
    if(key==L"updateHash")return updateInfo.portable?updateInfo.release.zip.sha:updateInfo.release.msi.sha;
    if(key==L"title")return track.title;
    if(key==L"artist")return track.artist;
    if(key==L"album")return track.album;
    if(key==L"player")return track.player.empty()?L"系统媒体":track.player;
    if(key==L"spotifyClient")return spotifyClient.empty()?L"尚未填写 Client ID":spotifyClient;
    if(key==L"spotifyRedirect")return SpotifyRedirect;
    if(key==L"spotifyDevice")return spotifyState.device.empty()?L"尚未绑定设备":spotifyState.device;
    if(key==L"spotifyCandidate")return spotifyState.candidate;
    if(key==L"spotifyInfo")return demo?L"退出静音演示后可连接账号":spotifyState.info.empty()?L"尚未授权":spotifyState.info;
    if(key==L"capability") {
        if(track.source.empty())return prefs.pinned.empty()?L"自动跟随音乐播放器。也可以从上方列表手动选择并固定。":L"固定的来源未连接。点击「自动跟随」可以切换到正在播放的音乐。";
        wstring s=track.player+L"  ·  ";
        s+=(track.caps&Toggle)?L"可播放暂停":L"无播放控制";
        s+=get(L"canAlign")?L"  ·  本地估时":(track.caps&Seek) && track.duration>0?L"  ·  可跳转":L"  ·  进度只读";
        if(track.player==L"Spotify" && spotifyState.linked)
            s+=spotify_ready()?L"  ·  Spotify 红心":L"  ·  请检查 Spotify 绑定";
        else s+=(track.caps&Favorite)?L"  ·  播放器红心":L"  ·  本地喜欢";
        return s+L"  ·  "+duration_status(track);
    }
    if(key==L"status")return sourceStatus.empty()?L"等待播放":sourceStatus;
    if(key==L"line" || key==L"translation" || key==L"roman") {
        auto c=cue(i);if(!c)return {};
        return key==L"line"?c->text:key==L"roman"?c->roman:c->translation;
    }
    if(key==L"spwStatus")return spw_status();
    if(key==L"lyricsSource")return document()?document()->source:
        identity.empty()?L"播放歌曲后开始匹配":lyrics?lyrics->status:L"正在匹配歌词…";
    if(key==L"cueTime" && document()) {
        auto c=document()->at(i);
        if(c)return format_time(bounded_ms(int64_t(c->start)-document()->offset-lyric_offset()));
    }
    if(key==L"elapsed")return waitingForClock?L"--:--":format_time(position);
    if(key==L"clockAction") {
        if(waitingForClock)return L"校准本地进度";
        if(track.anchor==ClockAnchor::CycleCandidate)return L"循环待确认 · 校准";
        if(track.uncertainStart)return L"起点未知 · 校准进度";
        if(track.anchor==ClockAnchor::AudioCycle)return L"按循环估时 · 校准";
        if(track.anchor==ClockAnchor::Restart || track.anchor==ClockAnchor::Reconnect)return L"已接续估时 · 校准";
        return L"校准本地进度";
    }
    if(key==L"total")return track.duration?format_time(track.duration):L"--:--";
    if(key==L"clock")return renderTest?L"20:36":clock_value();
    if(key==L"notice")return now<noticeEnd?notice:L"";
    if(key==L"mixName" && valid(mix.sessions,i))return mix.sessions[i].display;
    if(key==L"device" && valid(mix.devices,i))return mix.devices[i].name;
    if(key==L"source" && demo)return L"静音演示";
    if(key==L"source" && snapshot && valid(snapshot->sources,i)){
        auto const& s=snapshot->sources[i];
        if(qq_smtc(s.key,s.app))return s.display+L" · SMTC";
        if(s.key==L"title/qqmusic.exe")return s.display+L" · 窗口标题";
        return s.display;
    }
    if(key==L"qqConnection"){
        if(demo)return L"静音演示中，未连接真实播放器";
        if(qq_smtc(track.source,track.app))
            return L"已连接 QQ 音乐 SMTC  ·  "+wstring(track.title.empty()?L"等待曲名":L"已读曲名")+
                (track.artist.empty()?L"  ·  歌手缺失":L"  ·  已读歌手")+L"  ·  "+duration_status(track);
        if(get(L"qqSessions"))return L"已发现 QQ 音乐 SMTC，当前跟随其他来源";
        if(track.source==L"title/qqmusic.exe")return L"当前仅读到窗口标题，尚未收到 QQ 音乐 SMTC";
        return L"未发现 QQ 音乐 SMTC";
    }
    if(key==L"sourceApp" && snapshot && !demo && valid(snapshot->sources,i))return snapshot->sources[i].app;
    if(key==L"folder")return prefs.folders.empty()?L"":prefs.folders.front();
    if(key==L"folderPath")return valid(prefs.folders,i)?prefs.folders[i]:L"";
    if(key==L"folderInfo") {
        if(prefs.folders.empty())return L"尚未添加本地目录";
        if(!prefs.catalog || prefs.catalog->count==-1)return L"下一次匹配时会在后台建立索引";
        if(prefs.catalog->count<0)return L"正在索引歌词与图片…";
        return std::to_wstring(prefs.catalog->count)+L" 个媒体文件"+(prefs.catalog->incomplete?L" · 部分目录不可用或达到扫描上限":L" · 索引已就绪");
    }
    if(key==L"file")return song.file;
    if(key==L"artPath")return song.cover.empty()?L"按当前歌曲自动选择":song.cover;
    if(key==L"artSource"){
        if(cover && cover->identity==identity && !cover->source.empty() && (!cover->image || artwork()==cover->image))
            return cover->source;
        return !artwork()?L"尚无封面":demo?L"静音演示 · 原创插画":L"播放器提供的封面";
    }
    if(key==L"artSize" && artwork())return std::to_wstring(artwork()->width)+L" × "+std::to_wstring(artwork()->height);
    if(key==L"matchedFile"){
        if(!song.file.empty())return L"指定文件    "+song.file;
        if(track.source==L"demo")return L"静音演示使用示例文字，不联网匹配";
        const int setting=lyric_setting();
        const int provider=track_provider(setting,track);
        auto choice=prefs.match(identity);
        if(lyric_key(choice)){
            if(lyric_enabled(provider,choice[0]))return L"指定歌词    "+lyric_label(choice);
            return L"指定歌词    "+lyric_label(choice)+L"  ·  当前未启用，已改用自动匹配";
        }
        if(!provider)return qq_scope(setting)?L"仅为 QQ 音乐 SMTC 联网，当前只查本地歌词":L"自动匹配    仅本地歌词";
        wstring order=L"自动匹配顺序    本地";
        for(auto source:lyric_order(provider))order.append(L" → ").append(lyric_provider_name(source));
        return order;
    }
    if(key==L"matchSummary")return searching?L"正在查找其他版本…":catalog?catalog->status:
        demo?L"退出演示后可查找其他版本":qq_scope(prefs.get(L"sourceOrder")) && !qq_smtc(track.source,track.app)?L"请先连接 QQ 音乐 SMTC":
        !prefs.get(L"sourceOrder")?L"请先在匹配来源中开启在线匹配":L"点击查找版本，只查询已启用的在线来源";
    if(catalog && valid(catalog->choices,i) && key.starts_with(L"match")) {
        auto const& item=catalog->choices[i];
        if(key==L"matchName")return item.title+(item.artist.empty()?L"":L"   ·   "+item.artist);
        if(key==L"matchInfo")return lyric_label(item.key)+(item.timed?L"   ·   有时间轴":L"")+
            (item.album.empty()?L"":L"   ·   "+item.album);
        if(key==L"matchTime")return item.length?format_time(item.length):L"--:--";
    }
    if(key==L"screen" && !screens.empty()) {
        i=clamp(i,0,int(screens.size())-1);
        return monitor_name(screens[i],i);
    }
    if(key==L"savedOffset" && i>=0 && i<int(prefs.tracks.size())) {
        const auto& saved=std::next(prefs.tracks.begin(),i)->second;
        return saved.has_offset()?std::to_wstring(saved.offset)+L" ms":saved.file.empty()?L"":L"手动歌词";
    }
    if(key==L"song" && i>=0 && i<int(prefs.tracks.size())) {
        auto const& saved=std::next(prefs.tracks.begin(),i)->second;
        return (saved.heart?L"♥   ":L"")+saved.title+L"   ·   "+saved.artist;
    }
    return {};
}
} // namespace mb
