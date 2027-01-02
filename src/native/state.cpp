#include "app.hpp"

namespace mb {
namespace {
shared_ptr<const LyricResult> demo_lyrics(Track const& track) {
    // A silent, bilingual tour. The timestamps and text belong to this demo.
    struct Line { PCWSTR word, en, roman; };
    static constexpr Line lines[]={
        {L"欢迎打开静音演示",L"Welcome to the silent tour",L"huān yíng dǎ kāi jìng yīn yǎn shì"},
        {L"轻点封面，进入专注模式",L"Select the artwork to enter Focus",L"qīng diǎn fēng miàn, jìn rù zhuān zhù mó shì"},
        {L"向上滚动，调高音量",L"Scroll up to raise the volume",L"xiàng shàng gǔn dòng, tiáo gāo yīn liàng"},
        {L"每个字都有自己的时间",L"Each character has its own timing",L"měi gè zì dōu yǒu zì jǐ de shí jiān"},
        {L"跟着光，读到下一行",L"Follow the next line",L"gēn zhe guāng, dú dào xià yì háng"},
        {L"轻点任意一句，回到那一刻",L"Choose a line to jump to that moment",L"qīng diǎn rèn yì yí jù, huí dào nà yí kè"},
        {L"拖动进度条，预览时间",L"Drag the timeline to preview a position",L"tuō dòng jìn dù tiáo, yù lǎn shí jiān"},
        {L"从画廊选一片新的天色",L"Pick another sky from the gallery",L"cóng huà láng xuǎn yí piàn xīn de tiān sè"},
        {L"可以把卡片拖到另一块屏幕",L"Move the card to a second display",L"kě yǐ bǎ kǎ piàn tuō dào lìng yí kuài píng mù"},
        {L"点按图钉，留在桌面上方",L"Pin the card to keep it in view",L"diǎn àn tú dīng, liú zài zhuō miàn shàng fāng"},
        {L"右键打开常用菜单",L"Right-click to open the menu",L"yòu jiàn dǎ kāi cháng yòng cài dān"},
        {L"在媒体源中连接播放器",L"Connect a player in Sources",L"zài méi tǐ yuán zhōng lián jiē bō fàng qì"}
    };
    auto result=make_shared<LyricResult>();
    auto& doc=result->doc;
    doc.source=L"静音演示 · 逐字";doc.identity=track.identity();doc.syllables=true;
    for(int n=0;n<int(std::size(lines));n++) {
        auto const& a=lines[n];
        Cue c{n*6000,(n+1)*6000,a.word,a.en,a.roman,{}};
        for(int j=0;j<int(c.text.size());j++){
            int first=c.start+j*5500/int(c.text.size());
            int last=c.start+(j+1)*5500/int(c.text.size());
            c.words.push_back({first,last,j,1});
        }
        doc.lines.push_back(std::move(c));
    }
    return result;
}
}
void App::invalidate() {for(auto& v:views)v.dirty=true;}

bool App::preview_motion() const {
    const bool animated=(page==4 && (subPage==2 || (!subPage && !prefs.get(L"photoActive")))) ||
        (page==0 && (subPage==7 || subPage==8) && glassSample!=2);
    return animated && !searchOpen &&
        views[Settings].visible && prefs.get(L"motion") && !IsIconic(views[Settings].window);
}
bool App::redraw(int i) const {
    if(i<0 || i>=ViewCount || !run || sleeping || probeOnly)return false;
    auto const& v=views[i];
    if(!v.visible || IsIconic(v.window))return false;
    if(renderTest || v.dirty || v.dragging || v.holding || !v.painted)return true;
    const Tick elapsed=now-v.painted;
    if((now>=noticeEnd && v.painted<noticeEnd) || (now>=volumeEnd && v.painted<volumeEnd))return true;
    if(i==Settings)return elapsed>=(preview_motion()?unsigned(max(31,1000/prefs.get(L"fps")-2)):200u);
    if(now<volumeEnd || (i==Focus && prefs.get(L"motion")) || playing())
        return elapsed>=unsigned(max(8,1000/prefs.get(L"fps")-2));
    return elapsed>=1000 && i==Focus && prefs.get(L"focusClock");
}
bool App::current_audio() const {
    return !track.app.empty() && mix.target==track.app && mix.selected>=0 && mix.selected<int(mix.sessions.size());
}
void App::demo_track(int index) {
    demoIndex=(index%3+3)%3;
    const wchar_t* titles[]={L"晴岚入海",L"晚风过境",L"青山浮光"};
    const wchar_t* albums[]={L"山与海之间",L"紫色时刻",L"雨后的山谷"};
    auto& image=demoPictures[demoIndex];
    if(!image)image=sample_picture(demoIndex);
    Track t;
    t.source=L"demo";t.player=L"静音演示";t.app=L"xmb-demo";
    t.title=titles[demoIndex];t.artist=L"XFrame Studio";t.album=albums[demoIndex];
    t.duration=72000;t.position=identity.empty()?25650:0;t.sampled=now;
    t.caps=Toggle|Next|Previous|Repeat|Shuffle|Seek;t.playing=demoPlaying;
    t.picture=image;
    t.repeat=track.repeat;t.shuffle=track.shuffle;
    track=std::move(t);
    if(mix.target!=track.app) {
        mix={};mix.target=track.app;mix.selected=0;
        mix.sessions={{L"demo",track.app,L"XMediaBar · 静音演示",0,68,false,true}};
        mix.devices={{L"demo",L"模拟输出 · 不播放声音",true}};
    }
    mix.capturing=true;volume=mix.sessions[0].volume;
    on_track(true);
}
void App::on_track(bool changed) {
    if(!changed)return;
    auto id=track.identity();
    if(identity!=id && !id.empty()) {
        lastSong=now;
        notify_song();
        if(prefs.get(L"focusShuffle"))prefs.set(L"scene",(prefs.get(L"scene")+1+int(now%28))%29);
        if(prefs.get(L"notify") && !prefs.get(L"changeCard") && !quiet && !demo && !full && tray.hWnd && !views[Focus].visible) {
            auto n=tray;n.uFlags=NIF_INFO;n.dwInfoFlags=NIIF_NONE|NIIF_NOSOUND;
            wcsncpy_s(n.szInfoTitle,track.title.c_str(),_TRUNCATE);
            auto info=track.artist.empty()?track.player:track.artist;
            wcsncpy_s(n.szInfo,info.c_str(),_TRUNCATE);
            Shell_NotifyIconW(NIM_MODIFY,&n);
        }
    }
    identity=std::move(id);song=prefs.song(identity);playerKey=player_key(track);
    row=-1;plainRow=0;draftSeek=-1;requestedSeek=-1;seekEnd=0;
    reset_choices();
    reload_art();
    lyrics.reset();reload_lyrics(false);
    needLayout=true;invalidate();
}
shared_ptr<const Picture> const& App::artwork() const {
    if(cover && cover->image && cover->identity==identity &&
       (!song.cover.empty() || !track.picture ||
       min(track.picture->width,track.picture->height)<min(cover->image->width,cover->image->height)))return cover->image;
    return track.picture;
}
void App::reload_art() {
    cover.reset();
    ArtQuery q;
    if(!identity.empty()) {
        q.file=song.cover;q.track=track;q.track.picture.reset();
        if(!demo && (!track.picture || min(track.picture->width,track.picture->height)<380)) {
            if(prefs.get(L"localArt"))q.library=prefs.index();
            q.embedded=prefs.get(L"embedded")!=0;
            q.online=prefs.get(L"cloudArt")!=0;
        }
    }
    artService.submit(std::move(q));invalidate();
}
void App::reset_choices() {
    if(searching)lookup.submit({});
    searching=false;choicePage=0;catalog.reset();
}
void App::priority_changed(int previous) {
    const int current=lyric_setting();
    if(previous==current)return;
    reset_choices();
    // Reordering a manual selection should never clear or fetch it again.
    if(!song.file.empty())return;
    const auto choice=prefs.match(identity);
    if(lyric_key(choice) && lyric_enabled(track_provider(previous,track),choice[0]) &&
       lyric_enabled(track_provider(current,track),choice[0]))return;
    reload_lyrics(false);
}
void App::lookup_lyrics(wstring reference) {
    if(demo){toast(L"退出演示后可以查找其他版本");return;}
    if(identity.empty() || !track_provider(prefs.get(L"sourceOrder"),track)){toast(qq_scope(prefs.get(L"sourceOrder"))?L"请先连接 QQ 音乐 SMTC 并播放歌曲":L"请先播放歌曲并在匹配来源中开启在线匹配");return;}
    if(searching)return;
    reset_choices();
    LyricQuery q;q.track=track;q.track.picture.reset();q.provider=lyric_setting();q.search=true;
    q.qqReference=std::move(reference);
    lookup.submit(std::move(q));searching=true;invalidate();
}
void App::apply_choice(int index) {
    if(!catalog || catalog->doc.identity!=identity || demo || index<0 || index>=int(catalog->choices.size()))return;
    auto const& item=catalog->choices[index];
    if(!lyric_key(item.key) || !lyric_enabled(track_provider(prefs.get(L"sourceOrder"),track),item.key[0]))return;
    song.file.clear();prefs.remember(track,song);prefs.select_match(identity,item.key);
    reload_lyrics(false);toast(L"已选择 "+lyric_label(item.key));
}
void App::reload_lyrics(bool force) {
    lyricDuration=track.reported_duration();
    if(!demo)media.duration_hint(track,0);
    ++documentSerial;pluginDoc.reset();
    for(auto& v:views)v.follow();
    plainRow=0;
    if(demo && song.file.empty()) {
        if(!track.title.empty())lyrics=demo_lyrics(track);
        return;
    }
    LyricQuery q;
    q.track=track;q.track.picture.reset();
    q.track.duration=lyricDuration;
    q.overrideFile=song.file;
    if(!demo) {
        q.library=prefs.index();
        q.match=prefs.match(identity);
        if(catalog && catalog->doc.identity==identity && !q.match.empty()) {
            for(auto const& item:catalog->choices)if(item.key==q.match){q.selection=item;break;}
        }
        q.provider=lyric_setting();
        q.lx=prefs.get(L"lx")!=0;q.embedded=prefs.get(L"embedded")!=0;
        q.cache=persist && !quiet && !prefs.temporary && prefs.get(L"lyricCache")!=0 && !prefs.root.empty();
        if(q.cache)q.cacheDir=prefs.root/L"lyrics";
    }
    q.force=force;
    plainRow=0;lyrics.reset();
    lyricService.submit(std::move(q));invalidate();
}
void App::update_media() {
    if(demo) {
        if(track.playing && track.time(now)>=track.duration) {
            if(track.repeat==1){track.sampled=now;track.position=0;}
            else demo_track(demoIndex+(track.shuffle?2:1));
        }
    } else {
        auto state=media.read();
        if(state && state!=snapshot) {
            snapshot=std::move(state);
            bool changed=identity!=snapshot->track.identity() || track.source!=snapshot->track.source;
            bool repaint=changed || track.playing!=snapshot->track.playing || track.picture!=snapshot->track.picture ||
                track.durationSource!=snapshot->track.durationSource || track.localClock!=snapshot->track.localClock ||
                track.anchor!=snapshot->track.anchor || track.uncertainStart!=snapshot->track.uncertainStart ||
                track.caps!=snapshot->track.caps || track.shuffle!=snapshot->track.shuffle ||
                track.repeat!=snapshot->track.repeat || track.favorite!=snapshot->track.favorite ||
                track.duration!=snapshot->track.duration || std::abs(track.time(now)-snapshot->track.time(now))>350 ||
                sourceStatus!=snapshot->status;
            sourceStatus=snapshot->status;
            track=snapshot->track;
            if(snapshot->notified>lastMediaNotice){lastMediaNotice=snapshot->notified;toast(snapshot->notice);}
            if(repaint)invalidate();
            on_track(changed);
            // QQ updates metadata and the timeline independently. Re-evaluate
            // an automatic match when a usable or corrected duration arrives.
            if(!changed && track.reported_duration()>0 &&
               !identity.empty() && qq_smtc(track.source,track.app) &&
               (!lyricDuration || std::abs(track.duration-lyricDuration)>5000) && song.file.empty() &&
               prefs.match(identity).empty() && lyric_enabled(track_provider(prefs.get(L"sourceOrder"),track),L'Q'))
                reload_lyrics(true);
        }
        if(!quiet && persist) {
            spotify.watch(track);
            auto status=spotify.read();
            if(status.revision!=spotifyState.revision) {
                if(spotifyState.working && !status.working && !status.info.empty())toast(status.info);
                spotifyState=std::move(status);invalidate();
            }
        }
        spw_tick();
        const bool mixer=views[Settings].visible && page==3 && !quiet;
        int spectrum=prefs.get(L"spectrum");
        bool listen=!sleeping && playing() && spectrum && (!track.app.empty() || spectrum==2) &&
            (views[Bar].visible || views[Float].visible || views[Card].visible || views[Focus].visible || views[Panel].visible || views[Game].visible || mixer);
        const bool clock=!sleeping && !spwMatch && prefs.get(L"desktop") && track.observe_audio();
        if(!quiet)audio.watch(track.app,listen?spectrum:0,mixer,clock);
        if(!quiet && (now>=lastAudioRead+(listen?28:mixer?140:400) || mix.target!=track.app)) {
            lastAudioRead=now;
            bool pressed=views[Settings].holding && views[Settings].pressed.action==L"mixSet";
            auto previous=mix.pulse;
            if(!pressed)mix=audio.read();
            if(clock && current_audio() && mix.pulse.resumed && mix.pulse.resumed!=previous.resumed &&
               (mix.pulse.gapMs<=ActivityPulse::cycleLimit || previous.session==mix.pulse.session)) {
                auto doc=document();
                media.activity(track,mix.pulse,doc?doc->cycle_cue():0);
            }
            volume=current_audio()?mix.sessions[mix.selected].volume:-1;
            if(mix.notified>lastAudioNotice){lastAudioNotice=mix.notified;toast(mix.notice);}
        }
    }
    if(!cover && !identity.empty()) {
        auto artwork=artService.read();
        if(artwork && artwork->identity==identity){cover=std::move(artwork);invalidate();}
    }
    if(!demo || !song.file.empty()) {
        auto result=lyricService.current();
        if(result && result->purged) {
            if(result->revision!=lastPurge){lastPurge=result->revision;toast(result->status);}
        } else if(result && result!=lyrics && result->doc.identity==identity) {
            lyrics=std::move(result);
            if(!demo)media.duration_hint(track,lyrics->matchedDuration);
            if(!pluginDoc || lyrics->local){
                ++documentSerial;plainRow=0;for(auto& v:views)v.follow();invalidate();
            }
        }
    }
    if(searching) {
        auto result=lookup.current();
        if(result && result->doc.identity==identity) {
            catalog=std::move(result);searching=false;choicePage=0;invalidate();
        }
    }
}
Lyrics const* App::document() const {
    if(pluginDoc)return pluginDoc.get();
    return lyrics && !lyrics->doc.lines.empty()?&lyrics->doc:nullptr;
}
Cue const* App::cue(int relative) const {
    auto doc=document();
    if(!doc || int64_t(row)+relative<0 || int64_t(row)+relative>=int64_t(doc->lines.size()))return nullptr;
    return doc->at(row+relative);
}
void App::update_clock() {
    auto plugin=spwMatch && spwFrame && song.file.empty() && (!lyrics || !lyrics->local)?spwFrame->document:nullptr;
    if(plugin) {
        auto chosen=prefs.match(identity);
        if(lyric_key(chosen) && lyric_enabled(track_provider(prefs.get(L"sourceOrder"),track),chosen[0]))plugin.reset();
    }
    if(plugin!=pluginDoc) {
        pluginDoc=std::move(plugin);++documentSerial;plainRow=0;
        for(auto& v:views)v.follow();
        invalidate();
    }
    position=spwMatch && spwFrame?spwFrame->sampled.time(now):track.time(now);
    if(track.duration)position=min(position,track.duration);
    if(requestedSeek>=0 && now<seekEnd && std::abs(position-requestedSeek)>850)position=requestedSeek;
    else requestedSeek=-1;
    if(draftSeek>=0 && track.duration)position=int(int64_t(track.duration)*draftSeek/10000);
    auto doc=document();
    lyricTime=bounded_ms(int64_t(position)+lyric_offset()+(doc?doc->offset:0));
    waitingForClock=!demo && !spwMatch && doc && doc->past_local_lyrics(track,lyricTime);
    row=doc && !waitingForClock?(doc->timed?doc->index(lyricTime):clamp(plainRow,0,int(doc->lines.size())-1)):-1;
    const int mode=doc && doc->timed && prefs.get(L"motion") && views[Focus].visible && !gallery?
        prefs.get(L"focusWords"):0;
    if(accentRow!=row || accentSerial!=documentSerial || accentMode!=mode){
        accentRow=row;accentSerial=documentSerial;accentMode=mode;
        accent=mode && cue(0)?lyric_accent(*cue(0),mode==2):LyricAccent{};
    }
    if(row!=previousRow){invalidate();previousRow=row;}
    for(auto& v:views)if(v.browseRow>=0 &&
       (!doc || !doc->timed || !doc->at(v.browseRow) || (!v.holding && now>=v.browseUntil)))v.follow();
}
} // namespace mb
