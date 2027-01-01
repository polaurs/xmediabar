#include "player_link.hpp"
#include <cstdio>
#include <set>
using namespace mb::link;
#define REQUIRE(code) do {++checks;if(!(code)){std::fprintf(stderr,"Link policy line %d failed\n",__LINE__);return 1;}}while(0)
int main(){
    int checks=0;
    fs::path parent=LR"(C:\Program Files\音乐胶囊)";
    std::set<std::wstring> names;
    for(int i=1;i<=count;++i){
        auto player=choices[i-1];
        REQUIRE(index(player.id)==i);
        REQUIRE(names.insert(player.id).second);
        REQUIRE(matches(i,player.first));
        REQUIRE(!matches(i,L"explorer.exe"));
        REQUIRE(!matches(i,L"spotify.exe.bak"));
        if(player.second)REQUIRE(matches(i,player.second));
        auto line=command(parent,i);
        REQUIRE(line.starts_with(L"\"C:\\Program Files\\音乐胶囊\\XMBLink.exe\" --watch "));
        REQUIRE(decode(parent,line)==i);
        REQUIRE(decode(parent/L"old",line)==off);
        REQUIRE(decode(parent,line+L" --after-exit")==off);
    }
    REQUIRE(index(L"no-such-player")==off && !valid(off) && !valid(direct));
    REQUIRE(command(parent,9001).empty() && command(L"relative",direct).empty());
    REQUIRE(decode(parent,command(parent,direct))==direct);
    REQUIRE(command(parent,direct)==L"\"C:\\Program Files\\音乐胶囊\\XMediaBar.exe\" --background");
    REQUIRE(matches(index(L"spotify"),L"SpOtIfY.Exe"));
    Gate first(false);
    REQUIRE(!first.observe(Presence::Unknown) && !first.observe(Presence::Absent));
    REQUIRE(first.observe(Presence::Running) && !first.observe(Presence::Running));
    Gate again(true);
    REQUIRE(!again.observe(Presence::Running));
    REQUIRE(!again.observe(Presence::Absent) && !again.observe(Presence::Unknown) && !again.observe(Presence::Running));
    REQUIRE(!again.observe(Presence::Absent) && !again.observe(Presence::Absent));
    REQUIRE(again.observe(Presence::Running) && !again.observe(Presence::Running));
    std::printf("Player link: %d isolated checks, %d profiles, no registry or process access\n",checks,count);
    return 0;
}
