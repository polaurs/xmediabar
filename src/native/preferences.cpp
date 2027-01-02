#include "preferences.hpp"
#include "player_link.hpp"
#include "lyrics.hpp"
#include "json.hpp"
#include <shlobj.h>

namespace mb {
namespace {
struct Item { int initial, low, high; };
const std::map<wstring,Item,std::less<>> defaults={
    {L"bar",{1,0,1}},{L"width",{0,0,720}},{L"position",{0,0,3}},{L"monitor",{0,0,31}},
    {L"freeX",{0,-131072,131072}},{L"freeY",{0,-131072,131072}},{L"card",{0,0,1}},
    {L"cardX",{-131072,-131072,131072}},{L"cardY",{-131072,-131072,131072}},{L"pin",{1,0,1}},
    {L"cardSize",{100,70,165}},{L"compact",{0,0,1}},{L"theme",{0,0,3}},{L"material",{0,0,2}},
    {L"motion",{1,0,1}},{L"spin",{1,0,1}},{L"wave",{1,0,1}},{L"taskLyrics",{1,0,1}},
    {L"twoLines",{1,0,1}},{L"language",{1,0,2}},{L"focusLanguage",{1,0,2}},{L"highlight",{1,0,1}},
    {L"fontScale",{100,75,300}},{L"focusFont",{100,65,300}},{L"captionScale",{100,75,300}},{L"sourceOrder",{0,0,7}},
    {L"embedded",{0,0,1}},{L"lyricCache",{1,0,1}},{L"other",{0,0,1}},{L"desktop",{1,0,1}},
    {L"cloudQueue",{1,0,1}},
    {L"preferPlayer",{0,0,1}},
    {L"beefweb",{0,0,1}},{L"lx",{0,0,1}},{L"spectrum",{1,0,2}},{L"wheel",{2,1,10}},
    {L"game",{0,0,3}},{L"gameCompact",{1,0,1}},{L"gameControls",{0,0,1}},{L"gameTop",{1,0,1}},
    {L"focusMonitor",{0,0,31}},{L"scene",{0,0,28}},{L"fullscreen",{0,0,1}},{L"focusShuffle",{0,0,1}},
    {L"panelLock",{0,0,1}},{L"notify",{0,0,1}},{L"hideIdle",{0,0,1}},{L"hotkeys",{0,0,1}},
    {L"firstRun",{1,0,1}},{L"opacity",{96,30,100}},{L"autoHide",{1,0,1}},{L"fps",{30,15,60}},
    {L"barCover",{1,0,1}},{L"barButtons",{1,0,1}},{L"focusCover",{1,0,1}},{L"focusClock",{1,0,1}},
    {L"barText",{1,0,1}},{L"barSpectrum",{1,0,1}},{L"barHeart",{0,0,1}},{L"barVolume",{0,0,1}},
    {L"barDevice",{0,0,1}},{L"hoverButtons",{0,0,1}},{L"showProgress",{1,0,1}},{L"tapProgress",{0,0,1}},
    {L"barShape",{0,0,2}},{L"barArtSize",{100,55,120}},{L"spinSeconds",{18,3,90}},
    {L"barSecond",{0,0,2}},{L"barItalic",{0,0,1}},{L"followSystem",{0,0,1}},{L"barCorner",{0,0,1}},{L"barFullHeight",{0,0,1}},
    {L"barGlass",{1,0,1}},{L"coverOpensPlayer",{0,0,1}},{L"barZones",{0,0,1}},
    {L"barFinish",{1,1,3}},{L"edgeGlow",{1,0,1}},{L"edgeStyle",{1,0,2}},{L"edgePower",{62,10,100}},
    {L"waveStyle",{0,0,2}},{L"waveHeight",{100,55,135}},{L"fitFloat",{1,0,1}},
    {L"waveCover",{1,0,1}},
    {L"autoLimit",{500,240,720}},{L"smoothWidth",{1,0,1}},
    {L"lastWidth",{336,48,720}},
    {L"barTap",{0,0,6}},{L"barTapArt",{0,0,6}},{L"barTapText",{0,0,6}},
    {L"barTapBands",{0,0,6}},{L"barTapGap",{0,0,6}},{L"barLock",{0,0,1}},
    {L"trayClick",{1,0,1}},{L"plainWheel",{1,0,1}},{L"shiftWheel",{1,0,1}},{L"middleClick",{1,0,1}},
    {L"changeNear",{0,0,1}},{L"dragBack",{1,0,1}},{L"dragFocus",{1,0,1}},{L"holdDrag",{1,0,1}},
    {L"floating",{0,0,1}},{L"floatLock",{0,0,1}},{L"floatHideBar",{1,0,1}},{L"floatTop",{1,0,1}},
    {L"floatMode",{1,1,4}},{L"lowerDistance",{16,6,40}},{L"lowerWidth",{310,208,760}},{L"islandTop",{12,0,160}},
    {L"orbSize",{72,44,126}},{L"orbSide",{1,0,1}},{L"orbRing",{1,0,1}},
    {L"deck",{0,0,1}},{L"deckTop",{1,0,1}},{L"deckSize",{100,65,170}},{L"deckLock",{0,0,1}},
    {L"deckMaterial",{0,0,3}},{L"deckX",{-131072,-131072,131072}},{L"deckY",{-131072,-131072,131072}},
    {L"deckScreen",{0,0,31}},{L"deckLyrics",{1,0,1}},{L"deckPass",{0,0,1}},
    {L"orbX",{-131072,-131072,131072}},{L"orbY",{-131072,-131072,131072}},
    {L"islandOnSong",{1,0,1}},{L"islandAlways",{0,0,1}},{L"islandWidth",{220,164,340}},
    {L"islandSpin",{1,0,1}},
    {L"floatX",{-131072,-131072,131072}},{L"floatY",{-131072,-131072,131072}},{L"floatWidth",{380,128,820}},
    {L"floatOpacity",{94,15,100}},{L"floatAvoid",{0,0,1}},{L"floatScreen",{0,0,31}},
    {L"peekBar",{0,0,1}},{L"peekTray",{0,0,1}},{L"peekDelay",{450,150,1200}},
    {L"changeCard",{0,0,1}},{L"changeScreen",{0,0,31}},{L"changeCorner",{3,0,3}},{L"changeSeconds",{4,2,12}},
    {L"cardAuto",{0,0,1}},{L"cardCorner",{3,0,3}},{L"cardLock",{0,0,1}},{L"cardPass",{0,0,1}},
    {L"cardArt",{1,0,1}},{L"cardMaterial",{0,0,5}},{L"cardDarkText",{0,0,1}},
    {L"panelSize",{100,65,160}},{L"panelCompact",{0,0,1}},{L"panelArt",{1,0,1}},{L"panelLyrics",{1,0,1}},
    {L"discCover",{0,0,1}},{L"focusAwake",{0,0,1}},{L"drum",{1,0,1}},
    {L"photoActive",{0,0,1}},{L"photoSaved",{0,0,1}},{L"photoShade",{45,12,88}},
    {L"focusAutoHide",{1,0,1}},{L"focusGlow",{1,0,1}},{L"focusRows",{0,0,2}},
    {L"focusWords",{0,0,2}},{L"focusStrength",{1,0,2}},
    {L"updateAuto",{0,0,1}},{L"updateDay",{0,0,1000000}},{L"telemetry",{0,0,1}},
    {L"cloudArt",{0,0,1}},{L"localArt",{1,0,1}},{L"spwEnabled",{0,0,1}},
    {L"focusLyrics",{1,0,1}},{L"gameWidth",{360,180,760}},{L"mirror",{0,0,1}}
};
}
fs::path data_root() {
    PWSTR path=nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,KF_FLAG_DEFAULT,nullptr,&path)) || !path) return {};
    fs::path result=fs::path(path)/L"XMediaBar";
    CoTaskMemFree(path);return result;
}
bool set_startup(int mode) {
    auto app=exe_path();
    auto folder=app.parent_path();
    if(!folder.is_absolute() || _wcsicmp(app.filename().c_str(),L"XMediaBar.exe"))return false;
    auto old=link::current(folder);
    if(old==link::other)return false;
    if(mode==link::off) {
        if(old==link::off)return true;
        return RegDeleteKeyValueW(HKEY_CURRENT_USER,link::registry,link::valueName)==ERROR_SUCCESS &&
               link::current(folder)==link::off;
    }
    auto cmd=link::command(folder,mode);
    if(cmd.empty() || cmd.size()>=260)return false;
    if(link::valid(mode)) {
        auto attributes=GetFileAttributesW((folder/L"XMBLink.exe").c_str());
        if(attributes==INVALID_FILE_ATTRIBUTES || (attributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))return false;
    }
    return RegSetKeyValueW(HKEY_CURRENT_USER,link::registry,link::valueName,REG_SZ,cmd.c_str(),
        DWORD((cmd.size()+1)*sizeof(wchar_t)))==ERROR_SUCCESS && link::current(folder)==mode;
}
bool valid_chord(unsigned code) {
    auto mods=code>>8,key=code&255;
    if(!(mods&(MOD_CONTROL|MOD_ALT)) || (mods&~unsigned(MOD_ALT|MOD_CONTROL|MOD_SHIFT)))return false;
    if((mods&MOD_ALT) && key==VK_F4)return false;
    return key==VK_SPACE || (key>=VK_LEFT && key<=VK_DOWN) || (key>=VK_F1 && key<VK_F12) ||
           (key>='0' && key<='9') || (key>='A' && key<='Z');
}
wstring describe_chord(unsigned code){
    unsigned mods=code>>8,key=code&255;wstring text;
    if(mods&MOD_CONTROL)text+=L"Ctrl + ";
    if(mods&MOD_ALT)text+=L"Alt + ";
    if(mods&MOD_SHIFT)text+=L"Shift + ";
    if(key==VK_SPACE)return text+L"Space";
    if(key>=VK_LEFT && key<=VK_DOWN)return text+L"←↑→↓"[key-VK_LEFT];
    if(key>=VK_F1 && key<VK_F12)return text+L"F"+std::to_wstring(key-VK_F1+1);
    return text+wchar_t(key);
}
Preferences::Preferences(){for(auto const& [key,spec]:defaults)values.emplace(key,spec.initial);}
int Preferences::get(wstring_view key) const {
    if(key==L"sourceOrder")return priority.setting();
    auto it=values.find(key); return it==values.end()?0:it->second;
}
bool Preferences::has(wstring_view key) const {return defaults.contains(key);}
bool Preferences::set(wstring_view key,int value) {
    if(key==L"sourceOrder"){
        auto before=priority;priority.select(value);
        if(priority==before)return false;
        changed();return true;
    }
    auto spec=defaults.find(key);
    if(spec==defaults.end())return false;
    value=clamp(value,spec->second.low,spec->second.high);
    if (key==L"width" && value>0){
        value=max(48,value);
        values[L"lastWidth"]=value;
    }
    auto& slot=values[spec->first];
    if(slot==value)return false;
    slot=value;changed();return true;
}
void Preferences::changed(){dirty=ticks()+350;}
bool Preferences::move_component(int from,int to) {
    if(from<0 || to<0 || from>=int(components.size()) || to>=int(components.size()) || from==to)return false;
    auto p=components.begin();
    if(from<to)std::rotate(p+from,p+from+1,p+to+1);
    else std::rotate(p+to,p+from,p+from+1);
    changed();return true;
}
Options Preferences::options() const {
    return {bool(get(L"other")),bool(get(L"desktop")),bool(get(L"beefweb")),bool(get(L"lx")),pinned,
            !temporary && !root.empty() && get(L"telemetry")==1,
            !temporary && get(L"desktop") && get(L"cloudQueue")};
}
TrackPrefs Preferences::song(wstring const& id) const {
    auto it=tracks.find(id);return it!=tracks.end()?it->second:TrackPrefs{};
}
wstring player_key(Track const& track) {
    if(track.source.empty())return {};
    auto app=lower(trim(track.app));
    if(!app.empty()){
        auto name=app.substr(app.find_last_of(L"\\/")+1);
        auto provider=describe(name);
        // Desktop and SMTC aliases share a music player's calibration.
        // Unknown applications and browsers use their application ID.
        if(provider.music)name=provider.name;
        if(!name.empty())return hex_id(L"app/"+name);
    }
    return hex_id(L"source/"+lower(track.source));
}
int Preferences::player_offset(wstring const& key) const {
    auto it=playerOffsets.find(key);
    return it==playerOffsets.end()?0:it->second;
}
void Preferences::calibrate_player(wstring const& key,int value) {
    if(key.size()!=16 || key.find_first_not_of(L"0123456789abcdef")!=wstring::npos)return;
    value=clamp(value,-600000,600000);
    if(value==player_offset(key))return;
    if(value)playerOffsets[key]=value;
    else playerOffsets.erase(key);
    changed();
}
void Preferences::remember(Track const& track,TrackPrefs value) {
    auto id=track.identity();if(id.empty())return;
    value.offset=clamp(value.offset,-600000,600000);
    if(value.empty())tracks.erase(id);
    else {value.title=track.title;value.artist=track.artist;tracks[id]=std::move(value);}
    changed();
}
wstring Preferences::match(wstring_view id) const {
    for(auto const& [identity,value]:matches)if(id==identity)return value;
    return {};
}
void Preferences::select_match(wstring_view id,wstring_view key) {
    if(id.size()!=16 || id.find_first_not_of(L"0123456789abcdef")!=wstring_view::npos ||
        (!key.empty() && !lyric_key(key)))return;
    std::erase_if(matches,[&](auto const& row){return row.first==id;});
    if(!key.empty())matches.emplace_back(wstring(id),wstring(key));
    if(matches.size()>64)matches.pop_front();
    changed();
}
shared_ptr<FolderIndex> Preferences::index() {
    if(!catalog && !folders.empty())catalog=make_shared<FolderIndex>(folders);
    return catalog;
}
bool Preferences::add_folder(wstring path) {
    if(!local_path(path) || folders.size()>=16)return false;
    auto normalized=fs::path(path).lexically_normal().make_preferred().wstring();
    while(normalized.size()>3 && normalized.back()==L'\\')normalized.pop_back();
    for(auto const& existing:folders)if(lower(existing)==lower(normalized))return false;
    folders.push_back(std::move(normalized));catalog.reset();changed();return true;
}
bool Preferences::edit_folder(int n,bool remove) {
    if(n<0 || n>=int(folders.size()) || (!remove && !n))return false;
    if(remove)folders.erase(folders.begin()+n);
    else std::swap(folders[n],folders[n-1]);
    catalog.reset();changed();return true;
}
void Preferences::load() {
    if(temporary || root.empty())return;
    try {
        auto content=read_file(root/L"settings.json",8*1024*1024);
        if(content.empty())return;
        Json json=parse_json({reinterpret_cast<const char*>(content.data()),content.size()});
        if(!json)return;
        if(auto options=object(json,L"options")) for(auto const& [key,item]:defaults) {
            // An existing user's rotation choice seeds the new island switch once.
            const double fallback=key==L"islandSpin"?number(options,L"spin",item.initial):item.initial;
            double v=number(options,key.c_str(),fallback);
            if(key==L"telemetry" || key==L"updateAuto") {
                auto consent=options.GetNamedValue(key,nullptr);
                v=consent && consent.ValueType()==js::JsonValueType::Number && consent.GetNumber()==1?1:0;
            }
            if(key==L"sourceOrder" && (v<0 || v>7 || v!=std::floor(v)))v=0;
            set(key,int(clamp(v,double(item.low),double(item.high))));
        }
        if(auto choice=object(json,L"lyricPriority")){
            auto mask=number(choice,L"checked",-1),scope=number(choice,L"scope",-1);
            if(mask>=0 && mask<=7 && mask==std::floor(mask) && scope>=0 && scope<=2 && scope==std::floor(scope)){
                LyricPriority restored{str(choice,L"tags"),int(mask),int(scope)};
                if(restored.valid())priority=std::move(restored);
            }
        }
        folders.clear();catalog.reset();
        if(auto paths=array(json,L"folders")) {
            for(uint32_t i=0;i<min(paths.Size(),16u);++i) {
                auto p=paths.GetAt(i);
                if(p.ValueType()==js::JsonValueType::String)add_folder(wstring(p.GetString()));
            }
        } else add_folder(str(json,L"folder"));
        pinned=str(json,L"source");
        textFamily=str(json,L"textFamily");
        if(textFamily.size()>=LF_FACESIZE || textFamily.starts_with(L"@") ||
           std::any_of(textFamily.begin(),textFamily.end(),[](wchar_t c){return c<32;}))textFamily.clear();
        if(auto order=array(json,L"barOrder");order && order.Size()==components.size()) {
            Components proposed{};
            std::set<int> seen;
            for(unsigned i=0;i<proposed.size();++i) {
                auto entry=order.GetAt(i);
                if(entry.ValueType()!=js::JsonValueType::Number)break;
                auto n=entry.GetNumber();
                if(!(n>=0 && n<double(proposed.size())) || n!=std::floor(n))break;
                proposed[i]=int(n);seen.insert(int(n));
            }
            if(seen.size()==proposed.size())components=proposed;
        }
        if(auto keys=array(json,L"shortcuts");keys && keys.Size()==shortcuts.size()) {
            std::set<unsigned> unique;Chords selected{};
            for(unsigned i=0;i<keys.Size();i++){
                auto item=keys.GetAt(i);
                if(item.ValueType()!=js::JsonValueType::Number)break;
                double n=item.GetNumber();
                if(!(n>0 && n<=65535) || n!=std::floor(n) || !valid_chord(unsigned(n)))break;
                selected[i]=unsigned(n);unique.insert(selected[i]);
            }
            if(unique.size()==shortcuts.size())shortcuts=selected;
        }
        if(auto choices=array(json,L"lyricMatches"))for(auto const& entry:choices) {
            if(entry.ValueType()!=js::JsonValueType::Object)continue;
            auto choice=entry.GetObject();
            select_match(str(choice,L"id"),str(choice,L"key"));
        }
        playerOffsets.clear();
        if(auto offsets=object(json,L"playerOffsets"))for(auto const& entry:offsets){
            if(entry.Value().ValueType()!=js::JsonValueType::Number)continue;
            auto value=entry.Value().GetNumber();
            if(value>=-600000 && value<=600000 && value==std::floor(value))
                calibrate_player(wstring(entry.Key()),int(value));
        }
        if(auto saved=object(json,L"tracks"))for(auto const& entry:saved) {
            auto id=wstring(entry.Key());
            if(id.size()!=16 || entry.Value().ValueType()!=js::JsonValueType::Object)continue;
            auto rec=entry.Value().GetObject();
            TrackPrefs p;
            p.title=clean(str(rec,L"title"));p.artist=clean(str(rec,L"artist"));p.file=str(rec,L"file");
            p.cover=str(rec,L"cover");
            p.offset=int(clamp(number(rec,L"offset"),-600000.,600000.));
            p.calibrated=p.offset!=0 || number(rec,L"calibrated")==1;
            p.heart=number(rec,L"heart")!=0;
            if(!p.empty())tracks[id]=std::move(p);
        }
    } catch(...) { set(L"telemetry",0);set(L"updateAuto",0); } // Never infer consent from a partially loaded file.
    dirty=0;
}
bool Preferences::save() {
    if (!dirty || temporary) {dirty=0;return true;}
    if (root.empty())return false;
    dirty=ticks()+5000;
    try {
        Json doc,options,saved;
        put(doc,L"version",2);put(doc,L"source",pinned);
        put(doc,L"textFamily",textFamily);
        List paths;
        for(auto const& path:folders)paths.Append(js::JsonValue::CreateStringValue(path));
        doc.SetNamedValue(L"folders",paths);
        List order;
        for(auto n:components)order.Append(js::JsonValue::CreateNumberValue(n));
        doc.SetNamedValue(L"barOrder",order);
        List keys;
        for(auto code:shortcuts)keys.Append(js::JsonValue::CreateNumberValue(code));
        doc.SetNamedValue(L"shortcuts",keys);
        // A downgrade must never clamp a custom permutation to preset 7 and
        // silently authorize QQ Music for someone who did not enable it.
        const int mode=priority.setting();
        for(auto const& [key,v]:values)put(options,key.c_str(),key==L"sourceOrder"?(mode<=7?mode:0):v);
        Json choice;
        put(choice,L"tags",priority.tags);put(choice,L"checked",priority.checked);put(choice,L"scope",priority.scope);
        doc.SetNamedValue(L"lyricPriority",choice);
        Json offsets;
        for(auto const& [id,delay]:playerOffsets)put(offsets,id.c_str(),delay);
        doc.SetNamedValue(L"playerOffsets",offsets);
        for(auto const& [id,p]:tracks) {
            Json entry;
            put(entry,L"title",p.title);put(entry,L"artist",p.artist);
            put(entry,L"cover",p.cover);
            put(entry,L"file",p.file);put(entry,L"offset",p.offset);put(entry,L"heart",int(p.heart));
            if(p.has_offset())put(entry,L"calibrated",1);
            saved.SetNamedValue(id,entry);
        }
        doc.SetNamedValue(L"options",options);doc.SetNamedValue(L"tracks",saved);
        List choices;
        for(auto const& [identity,key]:matches) {
            Json entry;put(entry,L"id",identity);put(entry,L"key",key);
            choices.Append(entry);
        }
        doc.SetNamedValue(L"lyricMatches",choices);
        auto text=utf8(doc.Stringify().c_str());
        if(text.size()>8*1024*1024 || !write_atomic(root/L"settings.json",text))return false;
        dirty=0;return true;
    } catch (...) { return false; }
}
} // namespace mb
