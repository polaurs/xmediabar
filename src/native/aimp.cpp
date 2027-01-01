// AIMP 5.40 Remote SDK (apiRemote.h). Only the published remote window,
// its read-only 2 KiB file information block and the cover art reply are used.
#include "desktop.hpp"
#include <commctrl.h>

namespace mb {
namespace {
constexpr UINT property=WM_USER+0x77, action=WM_USER+0x75;
bool send(HWND w,UINT msg,WPARAM key,LPARAM arg,int& result) {
    DWORD_PTR value=0;
    if(!w || !SendMessageTimeoutW(w,msg,key,arg,SMTO_BLOCK|SMTO_ABORTIFHUNG|SMTO_ERRORONEXIT,250,&value))return false;
    result=int(value);return true;
}
struct Reply {DWORD process=0;vector<uint8_t> bytes;};
LRESULT CALLBACK receive(HWND w,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR ref) noexcept {
    if(msg!=WM_COPYDATA)return DefSubclassProc(w,msg,wp,lp);
    auto& reply=*reinterpret_cast<Reply*>(ref);
    auto data=reinterpret_cast<COPYDATASTRUCT const*>(lp);
    if(!data || data->dwData!=0x41495043 || !data->lpData || !data->cbData ||
       data->cbData>8*1024*1024 || !reply.bytes.empty())return FALSE;
    DWORD source=0;
    if(wp && (!GetWindowThreadProcessId(reinterpret_cast<HWND>(wp),&source) || source!=reply.process))return FALSE;
    auto first=static_cast<const uint8_t*>(data->lpData);
    try {reply.bytes.assign(first,first+data->cbData);} catch(...) {return FALSE;}
    return TRUE;
}
}
std::optional<Track> parse_aimp(std::span<const uint8_t> bytes) {
    if (bytes.size()<88) return {};
    auto word=[&](size_t offset){uint32_t v; memcpy(&v,bytes.data()+offset,4);return v;};
    std::array<wstring,6> fields;
    size_t offset=88;
    for (unsigned i=0; i<6; ++i) {
        uint32_t count=word(40+i*4);
        if (count>512 || offset+count*2>bytes.size()) return {};
        fields[i].resize(count);
        if(count) memcpy(fields[i].data(),bytes.data()+offset,count*2);
        while(!fields[i].empty() && !fields[i].back()) fields[i].pop_back();
        fields[i]=clean(fields[i]);
        offset+=count*2;
    }
    Track t;
    t.title=fields[5].empty()?fs::path(fields[3]).stem().wstring():fields[5];
    if (t.title.empty()) return {};
    t.artist=fields[1]; t.album=fields[0]; t.duration=bounded_ms(word(16));
    t.source=L"aimp";t.player=L"AIMP";t.app=L"AIMP.exe";return t;
}

shared_ptr<const Picture> aimp_art(HWND remote) {
    Reply reply;
    if(!GetWindowThreadProcessId(remote,&reply.process))return {};
    auto receiver=CreateWindowExW(0,L"STATIC",nullptr,0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    if(!receiver)return {};
    if(SetWindowSubclass(receiver,receive,1,reinterpret_cast<DWORD_PTR>(&reply))) {
        DWORD_PTR result=0;
        // Do not block non-queued messages. The player responds synchronously
        // with WM_COPYDATA while this thread is waiting on the SDK call.
        SendMessageTimeoutW(remote,action,29,reinterpret_cast<LPARAM>(receiver),
            SMTO_ABORTIFHUNG|SMTO_ERRORONEXIT,450,&result);
        RemoveWindowSubclass(receiver,receive,1);
    }
    DestroyWindow(receiver);
    return reply.bytes.empty()?nullptr:decode_image(reply.bytes);
}
std::optional<Track> aimp_transport(HWND w,std::span<const uint8_t> block,Request const* command) {
    auto track=parse_aimp(block);
    int state=0,value=0;
    if(!track || !send(w,property,0x40,0,state) || (state!=1 && state!=2))return {};
    if(send(w,property,0x30,0,value) && value>0)track->duration=value;
    if(send(w,property,0x20,0,value))track->position=clamp(value,0,track->duration);
    track->playing=state==2;track->sampled=ticks();
    track->caps=Previous|Toggle|Next|(track->duration?Seek:0);
    if(send(w,property,0x70,0,value) && (value==0 || value==1)) {
        track->repeat=value;track->caps|=Repeat;
    }
    if(send(w,property,0x80,0,value) && (value==0 || value==1)) {
        track->shuffle=value==1;track->caps|=Shuffle;
    }
    if(!command)return track;
    if(command->target!=track->source || track->identity()!=command->identity ||
       !(track->caps&(1<<int(command->control))))return {};
    bool ok=false;
    int requested=command->value;
    switch(command->control) {
        case Control::Previous:ok=send(w,action,18,0,value);break;
        case Control::Next:ok=send(w,action,17,0,value);break;
        case Control::Toggle:ok=send(w,action,14,0,value);break;
        case Control::Seek:ok=send(w,property,0x21,clamp(requested,0,track->duration),value);break;
        case Control::Repeat:
        case Control::Shuffle:{
            if(requested!=0 && requested!=1)return {};
            const auto key=command->control==Control::Repeat?0x70:0x80;
            const int current=key==0x70?track->repeat:int(track->shuffle);
            ok=current==requested || (send(w,property,key|1,requested,value) && value &&
                send(w,property,key,0,value) && value==requested);
            break;
        }
        default:break;
    }
    if(!ok)return {};
    return track;
}
std::optional<Track> aimp(HWND w,Request const* command) {
    DWORD pid=0;
    if(!GetWindowThreadProcessId(w,&pid) || process_name(pid)!=L"aimp.exe")return {};
    HANDLE map=OpenFileMappingW(FILE_MAP_READ,FALSE,L"AIMP2_RemoteInfo");
    if(!map)return {};
    auto data=MapViewOfFile(map,FILE_MAP_READ,0,0,2048);
    CloseHandle(map);
    if(!data)return {};
    std::array<uint8_t,2048> bytes;
    memcpy(bytes.data(),data,bytes.size());
    UnmapViewOfFile(data);
    return aimp_transport(w,bytes,command);
}
} // namespace mb
