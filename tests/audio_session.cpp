// An integration test for a private, non-persistent, silent audio session.
// Only the test child can enter the mixer's session list. No device switching,
// system loopback, sounds, real player controls, files or external services.
#include "audio.hpp"
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <audioclient.h>
#include <wrl/client.h>
#include <cstdio>

using namespace mb;
using Microsoft::WRL::ComPtr;
static DWORD childPid=0;
namespace mb {
// Only the process this test created is visible to the mixer.
wstring process_name(DWORD pid) {return pid && pid==childPid?L"cloudmusic.exe":L"";}
}

namespace {
struct Handle {
    HANDLE h=nullptr;
    ~Handle(){if(h)CloseHandle(h);}
    Handle()=default;
    explicit Handle(HANDLE value):h(value){}
    Handle(Handle const&)=delete;
};
struct Signals {
    Handle started,volume,muted,restored,cycle,stall,finish;
    explicit Signals(wstring const& unique) {
        auto make=[&](PCWSTR suffix){return CreateEventW(nullptr,TRUE,FALSE,(L"Local\\XMediaBarAudio."+unique+suffix).c_str());};
        started.h=make(L"Started");volume.h=make(L"Volume");muted.h=make(L"Muted");
        restored.h=make(L"Restored");cycle.h=make(L"Cycle");stall.h=make(L"Stall");finish.h=make(L"Finish");
    }
    explicit operator bool() const {return started.h && volume.h && muted.h && restored.h && cycle.h && stall.h && finish.h;}
};
#define REQUIRE(x) do {auto code=(x);if(FAILED(code)){std::fprintf(stderr,"Silent renderer at line %d: %08x\n",__LINE__,unsigned(code));return 3;}}while(0)
int publish(PCWSTR name) {
    GUID session{};if(wcslen(name)!=38 || FAILED(CLSIDFromString(name,&session)))return 64;
    Signals signals(name);if(!signals)return 5;
    ComPtr<IMMDeviceEnumerator> mm;ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> client;ComPtr<IAudioRenderClient> render;ComPtr<ISimpleAudioVolume> own;
    REQUIRE(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&mm)));
    REQUIRE(mm->GetDefaultAudioEndpoint(eRender,eMultimedia,&device));
    REQUIRE(device->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,&client));
    WAVEFORMATEX* format=nullptr;REQUIRE(client->GetMixFormat(&format));
    auto hr=client->Initialize(AUDCLNT_SHAREMODE_SHARED,AUDCLNT_STREAMFLAGS_NOPERSIST,1400000,0,format,&session);
    CoTaskMemFree(format);REQUIRE(hr);
    REQUIRE(client->GetService(IID_PPV_ARGS(&render)));REQUIRE(client->GetService(IID_PPV_ARGS(&own)));
    UINT32 capacity=0;REQUIRE(client->GetBufferSize(&capacity));
    REQUIRE(own->SetMasterVolume(0.50f,nullptr));REQUIRE(own->SetMute(FALSE,nullptr));
    auto silent=[&](UINT32 frames)->HRESULT{
        if(!frames)return S_OK;
        BYTE* writable=nullptr;
        auto result=render->GetBuffer(frames,&writable);
        return FAILED(result)?result:render->ReleaseBuffer(frames,AUDCLNT_BUFFERFLAGS_SILENT);
    };
    REQUIRE(silent(capacity));REQUIRE(client->Start());
    SetEvent(signals.started.h);
    bool changed=false;
    auto deadline=ticks()+20000;
    while(ticks()<deadline && WaitForSingleObject(signals.finish.h,10)==WAIT_TIMEOUT) {
        UINT32 used=0;REQUIRE(client->GetCurrentPadding(&used));
        if(used<capacity)REQUIRE(silent(capacity-used));
        float v=0;BOOL muted=FALSE;
        REQUIRE(own->GetMasterVolume(&v));REQUIRE(own->GetMute(&muted));
        if(std::abs(v-0.37f)<0.005f) {changed=true;SetEvent(signals.volume.h);}
        if(changed && muted)SetEvent(signals.muted.h);
        if(changed && !muted && std::abs(v-0.50f)<0.005f)SetEvent(signals.restored.h);
        if(WaitForSingleObject(signals.cycle.h,0)==WAIT_OBJECT_0) {
            ResetEvent(signals.cycle.h);REQUIRE(client->Stop());Sleep(180);REQUIRE(client->Start());
        }
        if(WaitForSingleObject(signals.stall.h,0)==WAIT_OBJECT_0) {
            ResetEvent(signals.stall.h);REQUIRE(client->Stop());Sleep(3200);REQUIRE(client->Start());
        }
    }
    REQUIRE(client->Stop());
    return 0;
}
int verify(Signals& signals) {
    if(WaitForSingleObject(signals.started.h,4000)!=WAIT_OBJECT_0)return 11;
    AudioService service;
    service.watch(L"cloudmusic.exe",0,true,true);
    auto until=[&](auto predicate,int ms=3000) {
        auto timeout=ticks()+ms;
        do {
            auto s=service.read();
            if(predicate(s))return true;
            Sleep(25);
        } while(ticks()<timeout);
        return false;
    };
    if(!until([](auto const& s){return s.selected==0 && s.sessions.size()==1 && s.sessions[0].pid==childPid &&
        s.sessions[0].active && !s.sessions[0].muted && s.sessions[0].volume==50;},4000))return 12;
    auto key=service.read().sessions[0].key;
    auto initial=service.read();
    if(!initial.pulse.session || initial.pulse.resumed || initial.capturing || initial.packets)return 20;
    SetEvent(signals.cycle.h);
    if(!until([&](auto const& s){return !s.capturing && !s.packets && s.pulse.session==initial.pulse.session &&
        s.pulse.resumed>initial.pulse.session && s.pulse.brief;}))return 21;
    std::puts("Own silent session: inactive/active notification received without a capture stream.");
    auto shortEdge=service.read().pulse;
    SetEvent(signals.stall.h);
    if(!until([&](auto const& s){return !s.capturing && !s.packets && s.pulse.session==shortEdge.session &&
        s.pulse.resumed>shortEdge.resumed && !s.pulse.brief;},5200))return 22;
    const auto stall=service.read().pulse;
    if(stall.gapMs<2900 || stall.gapMs>3500)return 23;
    PlaybackClock clock;
    Track track;
    auto blank=[&](Tick at) {
        Track next;next.source=L"smtc/cloudmusic";next.player=L"网易云音乐";next.title=L"Silent fixture";next.playing=true;
        clock.apply(next,track,{0,0,-1,0},nullptr,at,0,274045);
        track=std::move(next);
    };
    blank(stall.resumed-45000);blank(stall.resumed-1500);blank(stall.resumed+100);
    const int before=track.position;
    if(!clock.on_activity(track,stall,stall.resumed+100) || before-track.position!=int(stall.gapMs) ||
       clock.on_activity(track,stall,stall.resumed+100))return 24;
    std::printf("Inactive 3200 ms: observed %u ms, local clock %d -> %d, no capture.\n",stall.gapMs,before,track.position);
    service.queue({AudioCommand::Set,L"expired-test-key",1});
    if(!until([](auto const& s){return s.notified && s.selected==0 && s.sessions[0].volume==50;}))return 13;
    service.queue({AudioCommand::Adjust,key,-13});
    if(WaitForSingleObject(signals.volume.h,1800)!=WAIT_OBJECT_0)return 14;
    service.queue({AudioCommand::Mute,key,0});
    if(WaitForSingleObject(signals.muted.h,1800)!=WAIT_OBJECT_0)return 15;
    service.queue({AudioCommand::Set,key,50});service.queue({AudioCommand::Mute,key,0});
    if(WaitForSingleObject(signals.restored.h,1800)!=WAIT_OBJECT_0)return 16;
    std::puts("WASAPI silent child: match, expired-key guard, 50 -> 37, mute, restore 50/unmute acknowledged by child");
    service.watch(L"cloudmusic.exe",1,false);
    auto captured=until([](auto const& s){return s.capturing && s.packets>=5;},3400);
    auto sample=service.read();
    std::printf("Process-only loopback: active=%d packets=%llu\n",sample.capturing,sample.packets);
    if(!captured || sample.pulse.session || sample.pulse.resumed)return 17;
    if(std::any_of(sample.bands.begin(),sample.bands.end(),[](float x){return !std::isfinite(x) || x>0.001f;}))return 18;
    service.watch({},0,false);
    if(!until([](auto const& s){return !s.capturing && s.sessions.empty() && !s.packets && s.selected==-1;}))return 19;
    service.close();return 0;
}
}
int wmain(int argc,wchar_t** argv) {
    Apartment thread;
    if(argc==3 && wstring_view(argv[1])==L"--publish")return publish(argv[2]);
    if(argc!=2 || wstring_view(argv[1])!=L"--own-session")return 64;
    GUID session{};wchar_t name[64]{};
    if(FAILED(CoCreateGuid(&session)) || !StringFromGUID2(session,name,64))return 2;
    Signals signals(name);if(!signals)return 3;
    auto self=exe_path().wstring();
    auto args=L"\""+self+L"\" --publish "+name;
    STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
    if(!CreateProcessW(self.c_str(),args.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi))return 4;
    Handle process(pi.hProcess),threadHandle(pi.hThread);childPid=pi.dwProcessId;
    const auto owner=PlayerProcess::query(childPid);
    int code=verify(signals);
    SetEvent(signals.finish.h);
    DWORD child=99;
    if(WaitForSingleObject(process.h,3000)==WAIT_OBJECT_0)GetExitCodeProcess(process.h,&child);
    if(!code && (!owner.created || owner.still_running()))return 25;
    if(!code)std::puts("Exited test renderer rejected for same-song reconnect.");
    std::printf("Audio fixture: result=%d child=%lu\n",code,child);
    return code?code:child?21:0;
}
