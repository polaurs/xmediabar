#pragma once
#include "common.hpp"

namespace mb {
enum class Endpoint { Beefweb, Lx, Lrclib, Netease, SpotifyAccounts, SpotifyApi, Art1, Art2, Art3, Art4, Update, QQSuggestions, QQCatalog };
struct Response {
    DWORD status = 0;
    vector<uint8_t> bytes;
    DWORD retryAfter = 0;
    string text() const { return string(bytes.begin(),bytes.end()); }
    explicit operator bool() const { return status>=200 && status<300; }
};
// Closed endpoint list. Requests never include ambient credentials, saved
// cookies, local file paths, or a caller-supplied destination URL.
Response request(Endpoint dest, wstring const& path, std::optional<string> payload = {},
                 size_t limit = 1024*1024, const std::atomic<bool>* cancelled = nullptr);
}
