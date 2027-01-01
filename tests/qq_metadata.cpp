// Manual opt-in transport check. No session access, personal query, song
// identifiers in output, playback, or requests for lyric text.
#include "qq_lyrics.hpp"
#include <cstdio>
using namespace mb;
int main(){
    Apartment apt;
    Track fixture;fixture.title=L"Mozart";
    std::atomic<bool> cancelled=false;
    wstring issue;
    auto list=qq::search(fixture,cancelled,issue);
    size_t complete=0;
    for(auto const& entry:list)
        if(lyric_key(entry.key) && entry.key.starts_with(L"Q") && !entry.title.empty() &&
           !entry.artist.empty() && entry.length>0 && !entry.album.empty())++complete;
    std::printf("Public directory via application WinHTTP, candidates=%zu complete=%zu errors=%d\n",
                list.size(),complete,!issue.empty());
    return complete && issue.empty()?0:1;
}
