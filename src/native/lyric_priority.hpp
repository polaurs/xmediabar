#pragma once
#include "common.hpp"

namespace mb {
// Stable cache keys. Slot 7 belongs to the original QQ-only SMTC preset.
// A scoped setting must pass track_provider before it can become a cache key.
inline constexpr wstring_view providerOrders[]={
    L"",L"LN",L"NL",L"L",L"N",L"QNL",L"Q",L"",
    L"QL",L"LQ",L"NQ",L"QN",L"LNQ",L"LQN",L"NLQ",L"NQL",L"QLN"
};
inline constexpr int qqScopeBit=32;
inline constexpr wstring_view lyric_order(int provider) {
    return provider>0 && size_t(provider)<std::size(providerOrders)?providerOrders[provider]:L"";
}
inline constexpr bool qq_scope(int setting) {
    return setting==7 || (setting>=qqScopeBit && !lyric_order(setting-qqScopeBit).empty());
}
inline constexpr int base_order(int setting) {
    return setting==7?6:qq_scope(setting)?setting-qqScopeBit:setting;
}
struct LyricPriority {
    static constexpr wstring_view names=L"QNL";
    enum {Off,QQOnly,All};
    // The full permutation includes unchecked tags. Re-enabling one restores its rank.
    wstring tags{names};
    int checked=1;
    int scope=Off;
    bool operator==(LyricPriority const&) const = default;
    int item(int position) const {
        return position>=0 && position<3?int(names.find(tags[position])):-1;
    }
    bool enabled(int id) const {return id>=0 && id<3 && (checked&(1<<id))!=0;}
    bool valid() const {
        return tags.size()==3 && tags.find(L'Q')!=wstring::npos && tags.find(L'N')!=wstring::npos &&
            tags.find(L'L')!=wstring::npos && checked>=0 && checked<=7 && scope>=Off && scope<=All;
    }
    bool move(int from,int to) {
        if(from<0 || from>2 || to<0 || to>2 || from==to)return false;
        auto p=tags.begin();
        if(from<to)std::rotate(p+from,p+from+1,p+to+1);
        else std::rotate(p+to,p+from,p+from+1);
        return true;
    }
    // A preference is a promotion within the enabled set, never a new
    // grant. Preserve the saved permutation when the player changes.
    int preferred(Track const& track) const {
        if(scope==Off || !checked || !valid())return -1;
        if(scope==QQOnly && !qq_smtc(track.source,track.app))return -1;
        const bool smtc=track.source.starts_with(L"smtc/");
        if(enabled(0) && (smtc || track.source==L"title/qqmusic.exe") && qq_music(track.app))return 0;
        if(enabled(1) && (smtc || track.source==L"title/cloudmusic.exe") && describe(track.app).name==L"网易云音乐")return 1;
        return -1;
    }
    int setting(int preferredId=-1) const {
        if(scope==Off || !checked || !valid())return 0;
        wchar_t order[3]{};size_t count=0;
        if(enabled(preferredId))order[count++]=names[preferredId];
        for(int i=0;i<3;++i)if(item(i)!=preferredId && enabled(item(i)))order[count++]=tags[i];
        for(int code=1;code<int(std::size(providerOrders));++code) {
            if(lyric_order(code)!=wstring_view(order,count))continue;
            if(scope==QQOnly)return code==6?7:code+qqScopeBit;
            return code;
        }
        return 0;
    }
    void select(int setting) {
        auto order=lyric_order(base_order(setting));
        if(order.empty()){scope=Off;return;}
        scope=qq_scope(setting)?QQOnly:All;
        checked=0;tags=order;
        for(int id=0;id<3;++id) {
            if(order.find(names[id])!=wstring_view::npos)checked|=1<<id;
            else tags+=names[id];
        }
    }
};
} // namespace mb
