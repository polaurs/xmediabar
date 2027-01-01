#pragma once
#include "common.hpp"

namespace mb::github {
// No URLs from release notes, asset names or user settings are followed.
inline constexpr auto listPath=L"/repos/polaurs/xmediabar/releases?per_page=30";
inline constexpr auto latestPath=L"/repos/polaurs/xmediabar/releases/latest";
inline constexpr wstring_view assetPrefix=L"/repos/polaurs/xmediabar/releases/assets/";
inline constexpr size_t listingCap=2*1024*1024;
inline constexpr auto page=L"https://github.com/polaurs/xmediabar/releases";
inline constexpr auto cdn=L"release-assets.githubusercontent.com";

inline wstring asset_path(uint64_t id) {
    return wstring(assetPrefix)+std::to_wstring(id);
}
inline bool is_asset(wstring_view path) {
    if(!path.starts_with(assetPrefix))return false;
    path.remove_prefix(assetPrefix.size());
    return !path.empty() && path.size()<=16 && path[0]!=L'0' &&
        path.find_first_not_of(L"0123456789")==path.npos;
}
// Release asset requests may return the file or a single redirect. Keep
// the signed query only for this request. Never pass it to the UI or logs.
inline wstring redirect_path(wstring_view url) {
    constexpr wstring_view origin=L"https://release-assets.githubusercontent.com";
    if(!url.starts_with(origin) || url.size()>4096)return {};
    url.remove_prefix(origin.size());
    // GitHub numeric repository ID of polaurs/xmediabar.
    constexpr wstring_view prefix=L"/github-production-release-asset/1520225984/";
    if(!url.starts_with(prefix))return {};
    const auto query=url.find(L'?');
    if(query==url.npos || query<=prefix.size() || query+1>=url.size())return {};
    auto key=url.substr(prefix.size(),query-prefix.size());
    if(key.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_")!=key.npos)return {};
    for(auto c:url)if(c<33 || c>126 || c==L'#' || c==L'\\')return {};
    return wstring(url);
}
}
