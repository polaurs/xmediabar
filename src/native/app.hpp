#pragma once
#include "audio.hpp"
#include "artwork.hpp"
#include "lyrics.hpp"
#include "diagnostics.hpp"
#include "preferences.hpp"
#include "player_link.hpp"
#include "placement.hpp"
#include "spotify.hpp"
#include "spw.hpp"
#include "release.hpp"
#include <commctrl.h>
#include <shellapi.h>
#include <future>

namespace mb {
enum View : int { Bar, Panel, Card, Focus, Settings, Game, Float, Peek, Deck, Quick, ViewCount };
struct Action {
    wstring key;
    int value=0;
    int origin=Bar;
    wstring binding;
};
struct Hit {
    RECT rect;
    wstring action;
    int value=0;
    wstring binding;
};
struct Surface {
    WidthMotion fit;
    HWND window=nullptr;
    HWND dock=nullptr;
    HWND receiver() const {return dock && !dragging?dock:window;}
    RECT rect{};
    float scale=1;
    bool visible=false, shown=false, dirty=true, top=false;
    Tick painted=0;
    bool dragging=false, holding=false, tracking=false, over=false;
    int mx=-1000,my=-1000;
    int browseRow=-1, dragRows=0;
    Tick browseUntil=0;
    bool scrolling=false;
    void follow(){browseRow=-1;browseUntil=0;dirty=true;}
    POINT down{},previous{};
    RECT initial{};
    Hit pressed{};
    Hit hovered{};
    vector<Hit> hits;
    Hit hit(int x,int y) const;
    void place(RECT r,float dpi,bool onTop);
    void show(bool value,bool activate=false);
    bool hover(wstring_view key,int value) const;
};

class App {
public:
    Preferences prefs;
    diag::Recorder diagnostics;
    diag::Index reports;
    int reportIndex=0;
    Tick drawStart=0;
    bool manualReport=false;
    void configure_diagnostics();
    void diagnostic_tick(Tick work);
    void diagnostic_action(wstring_view key,int value);
    void refresh_reports();
    wstring diagnostic_text(wstring_view key) const;
    struct {
        int from=-1,to=-1;
        float offset=0;
        bool active() const {return from>=0;}
    } tagDrag;
    void cancel_tag_drag();
    Apartment apartment{true};
    MediaService media;
    LyricService lyricService;
    LyricService lookup;
    shared_ptr<const LyricResult> catalog;
    bool searching=false;
    int lyricDuration=0;
    int choicePage=0;
    uint64_t lastPurge=0;
    void reset_choices();
    int preferred_source() const {return prefs.get(L"preferPlayer")?prefs.priority.preferred(track):-1;}
    int lyric_setting() const {return prefs.priority.setting(preferred_source());}
    void priority_changed(int previous);
    void lookup_lyrics(wstring reference={});
    void paste_qq_link();
    void apply_choice(int index);
    AudioService audio;
    ArtService artService;
    shared_ptr<const Artwork> cover;
    shared_ptr<const Picture> photo;
    std::future<PhotoResult> photoTask;
    bool importingPhoto=false,photoError=false;
    void load_photo(fs::path source={});
    void photo_tick();
    bool focusIdle=false;
    Tick focusInput=0;
    shared_ptr<const Picture> const& artwork() const;
    void reload_art();
    Updates updates;
    UpdateInfo updateInfo;
    Tick updateAfter=0;
    void update_action(wstring_view key);
    void update_tick();
    Spotify spotify;
    SpotifyStatus spotifyState;
    wstring spotifyClient;
    bool spotify_ready() const;
    void spotify_action(wstring_view key);
    SpwClient spw;
    shared_ptr<const SpwFrame> spwFrame;
    int spwPort=defaultSpwPort;
    bool spwMatch=false,spwReadError=false;
    bool playing() const {return spwMatch && spwFrame?spwFrame->sampled.playing:track.playing;}
    void spw_tick();
    void spw_action(wstring_view key);
    void spw_reset();
    wstring spw_status() const;
    uint64_t documentSerial=0;
    LyricAccent accent;
    int accentRow=-1,accentMode=0,effectSample=1;
    int glassSample=0;
    bool sampleLight=false;
    uint64_t accentSerial=0;
    shared_ptr<const Lyrics> pluginDoc;
    TrayProbe probe;
    vector<Display> screens;
    Blocked blocked;
    Tick dockRetry=0, probeStarted=0;
    void arrange_dock(HWND shell,RECT rect);
    void drop_dock(bool failed=false);
    bool systemLight=false,systemTransparent=true;
    uint32_t systemColor=0x3293df;
    void read_theme();
    void overlay_tick();
    void floating_layout();
    int fit_mode(int index) const;
    bool hold_width(int index) const;
    int capsule_width(int index) const;
    void fit_target(int index,int wanted);
    void fit_tick();
    void choose_mode(int mode);
    float panelProgress=1.f;
    bool panelClosing=false;
    Tick panelTick=0;
    void panel_request(bool open);
    void panel_tick();
    void reset_panel();
    void island_tick();
    Tick islandTick=0,islandUntil=0,islandHover=0;
    float islandOpen=0;
    float armPosition=0;
    void popup_layout();
    void notify_song();
    void screen_awake(bool enabled);
    int screen_at(POINT p,int fallback) const;
    int flyoutOrigin=Bar,hoverOrigin=-1,peekOrigin=-1;
    enum DropHint {NoHint,HoldHint,DockHint,FocusHint,MoveHint,ScreenHint};
    struct {
        int origin=-1;
        Tick started=0;
        bool held=false;
        DropHint hint=NoHint;
    } capsulePress;
    DropHint drop_at(POINT point) const;
    bool capsule_tick();
    bool end_capsule(POINT point,bool cancel);
    Tick hoverStart=0,peekUntil=0,changeUntil=0,nextPointer=0;
    bool autoCard=false,cardDismissed=false,primaryFull=false,keepingAwake=false;
    bool floatAway=false,customPanel=false;
    RECT trayAnchor{},panelBounds{};
    int panelMonitor=0;
    std::array<Surface,ViewCount> views;
    std::deque<Action> actions;
    Action active;
    std::deque<wstring> borrowed;
    shared_ptr<const MediaState> snapshot;
    shared_ptr<const LyricResult> lyrics;
    AudioState mix;
    Track track;
    TrackPrefs song;
    wstring playerKey;
    int lyric_offset() const {return song.has_offset()?song.offset:prefs.player_offset(playerKey);}
    wstring identity, notice, sourceStatus;
    mutable wstring cachedHint;
    Tick started=ticks(), now=started, lastInput=started, nextCheck=0, nextLayout=0, lastFrame=0;
    Tick lastSong=0, noticeEnd=0, volumeEnd=0, previewEnd=0, lastMediaNotice=0, lastAudioNotice=0;
    Tick lastActivity=0, lastAudioRead=0, nextDevice=0;
    Tick reclaimAfter=0, lastReclaim=0;
    float phase=0, spin=0, islandAngle=0;
    void advance_rotation(float seconds);
    int position=0, lyricTime=0, row=-1, plainRow=0;
    bool waitingForClock=false;
    int page=0, folderPage=0, mixPage=0, subPage=0, galleryPage=0, songPage=0, devicePage=0, sourcePage=0;
    int volume=-1, draftSeek=-1, demoIndex=0, volumeDelta=0;
    int frameNo=0, frameLimit=0, exitCode=0;
    int dragSource=-1;
    int previousRow=-1;
    Tick seekEnd=0;
    int requestedSeek=-1;
    std::array<shared_ptr<const Picture>,3> demoPictures;
    std::optional<Preferences> livePrefs;
    void invalidate();
    bool redraw(int index) const;
    bool preview_motion() const;
    void on_track(bool changed);
    bool current_audio() const;
    bool run=true, demo=false, renderTest=false, probeOnly=false, background=false, quiet=false;
    bool overlayGame=false, gallery=false, startedUI=false, menuOpen=false, sleeping=false;
    bool drawn=false, needLayout=true, isVertical=false, isDocked=false, rearmOnExit=false;
    int startupMode=link::off;
    bool probeReady=false, full=false, demoPlaying=true, persist=true, fakeFullscreen=false;
    bool recording=false, inDialog=false;
    bool exercise=false, stress=false, idle=false;
    Tick idleStart=0;
    int idleAt=0, idlePaints=0;
    uint64_t idleCpu=0;
    void idle_step();
    uint64_t warmBytes=0;
    void exercise_step();
    void stress_step();
    fs::path outDir;
    HANDLE single=nullptr;
    UINT taskbarCreated=0, showMessage=0;
    NOTIFYICONDATAW tray{};
    HICON icon=nullptr;
    HPOWERNOTIFY power=nullptr;
    bool hotkeys=false;
    int shortcutIndex=-1;
    bool searchOpen=false;
    int searchIndex=0;
    wstring searchText;
    void change_shortcuts(Chords const& proposed);
    void stop_recording();
    bool settings_input(UINT msg,WPARAM key,LPARAM bits);
    void check_cover();
    int boot();
    bool attach(int index,HWND window);
    bool start();
    bool step(int delay);
    void finish();
    void post(wstring_view key,int value=0,int origin=Bar);
    wstring target(wstring_view key,int value) const;
    bool claim_instance();
    void toast(wstring message,int duration=2300);
    void set(wstring_view key,int value);
    int get(wstring_view key,int index=0) const;
    float scalar(wstring_view key,int index=0) const;
    wstring text(wstring_view key,int index=0) const;
    void command(wstring_view key,int value,int origin);
    void update_media();
    void reload_lyrics(bool force);
    void transport(Control op,int value);
    void demo_track(int index);
    void update_clock();
    void layout(bool recheck);
    void tray_icon(bool add);
    void context(int origin,POINT at);
    int quickOrigin=Bar,quickFocus=-1;
    POINT quickPoint{};
    void show_quick(int origin,POINT at);
    void quick_layout();
    void quick_key(WPARAM key);
    void register_keys();
    void activate(int view,bool value);
    void present(int index,bool ok);
    void handle_wheel(int index,int delta,bool shift);
    LRESULT message(int view,UINT msg,WPARAM wp,LPARAM lp,HWND sender=nullptr);
    void render_setup();
    bool capture(int index,void const* pixels,int width,int height);
    void dialog(wstring_view kind);
    void output(int index);
    void adjust(int index,int value,AudioCommand::Kind kind);
    void refresh_screen();
    Display const& display(int index) const;
    Lyrics const* document() const;
    Cue const* cue(int relative) const;
    void reset_positions();
};
inline constexpr UINT TrayMessage=WM_APP+76;
inline constexpr UINT BringForward=WM_APP+77;
} // namespace mb
