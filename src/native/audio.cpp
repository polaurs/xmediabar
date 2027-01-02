#include "audio.hpp"
#include "desktop.hpp"
#include <wrl.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ks.h>
#include <ksmedia.h>
#include <propvarutil.h>

namespace mb {
using Microsoft::WRL::ComPtr;
namespace {
struct EndpointSession {
    SessionVolume session;
    ComPtr<ISimpleAudioVolume> control;
    ComPtr<IAudioSessionControl> events;
};
wstring device_id(IMMDevice* device) {
    LPWSTR value=nullptr;
    if (FAILED(device->GetId(&value)) || !value) return {};
    wstring s=value;CoTaskMemFree(value);return s;
}
wstring device_name(IMMDevice* device) {
    ComPtr<IPropertyStore> store;
    if(FAILED(device->OpenPropertyStore(STGM_READ,&store)))return L"输出设备";
    PROPVARIANT v{};
    wstring result;
    if (SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName,&v)) && v.vt==VT_LPWSTR && v.pwszVal)result=clean(v.pwszVal);
    PropVariantClear(&v);
    return result.empty()?L"输出设备":result;
}
bool matches_player(wstring const& exe,wstring const& app) {
    if (exe.empty() || app.empty())return false;
    wstring target=lower(app);
    if (target==exe || target.ends_with(L"\\"+exe))return true;
    auto before=describe(app), candidate=describe(exe);
    if (before.music && candidate.music && before.name==candidate.name)return true;
    if (before.browser && candidate.browser && before.name==candidate.name)return true;
    if (before.name==L"媒体播放器" && exe==L"music.ui.exe")return true;
    return false;
}
int collect(IMMDeviceEnumerator* mm, vector<EndpointSession>& out, vector<Device>& devices, wstring const& app) {
    int selected=-1,score=-1;
    ComPtr<IMMDevice> primary;
    wstring active;
    if(SUCCEEDED(mm->GetDefaultAudioEndpoint(eRender,eMultimedia,&primary)))active=device_id(primary.Get());
    ComPtr<IMMDeviceCollection> endpoints;
    if (FAILED(mm->EnumAudioEndpoints(eRender,DEVICE_STATE_ACTIVE,&endpoints))) return -1;
    UINT count=0;endpoints->GetCount(&count);
    for(UINT i=0;i<count;++i) {
        ComPtr<IMMDevice> device;
        if (FAILED(endpoints->Item(i,&device)))continue;
        auto id=device_id(device.Get());
        if (id.empty())continue;
        auto label=device_name(device.Get());
        devices.push_back({id,label,id==active});
        ComPtr<IAudioSessionManager2> manager;
        if (FAILED(device->Activate(__uuidof(IAudioSessionManager2),CLSCTX_ALL,nullptr,&manager)))continue;
        ComPtr<IAudioSessionEnumerator> list;
        if (FAILED(manager->GetSessionEnumerator(&list)))continue;
        int sessions=0;list->GetCount(&sessions);
        for(int j=0;j<sessions;++j) {
            ComPtr<IAudioSessionControl> base;
            ComPtr<IAudioSessionControl2> info;
            ComPtr<ISimpleAudioVolume> volume;
            DWORD pid=0;
            AudioSessionState state{};
            if (FAILED(list->GetSession(j,&base)) || FAILED(base.As(&info)) || FAILED(base.As(&volume)) ||
                FAILED(info->GetProcessId(&pid)) || !pid || pid==GetCurrentProcessId() ||
                FAILED(info->GetState(&state)) || state==AudioSessionStateExpired)continue;
            LPWSTR token=nullptr;
            if (FAILED(info->GetSessionInstanceIdentifier(&token)) || !token)continue;
            auto key=hex_id(id+L"/"+token);CoTaskMemFree(token);
            auto exe=process_name(pid);
            if(exe.empty())continue;
            float level=0; BOOL muted=FALSE;
            if (FAILED(volume->GetMasterVolume(&level)) || !std::isfinite(level) || FAILED(volume->GetMute(&muted)))continue;
            bool playing=state==AudioSessionStateActive;
            if(matches_player(exe,app)) {
                int rank=(playing?4:0)+(id==active?2:0)+(lower(app)==exe?1:0);
                if(rank>score) {selected=int(out.size());score=rank;}
            }
            auto title=describe(exe).name;
            if (count>1) title+=L" · "+label;
            SessionVolume s{key,exe,title,pid,int(std::round(clamp(level,0.f,1.f)*100)),!!muted,playing};
            out.push_back({s,volume,base});
        }
    }
    return selected;
}

// Optional desktop PolicyConfig interface. Only invoked after a device is
// explicitly selected by the user. Never change the communications device.
struct __declspec(uuid("F8679F50-850A-41CF-9C72-430F290290C8")) AudioPolicy : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE mix(PCWSTR,WAVEFORMATEX**)=0;
    virtual HRESULT STDMETHODCALLTYPE format(PCWSTR,INT,WAVEFORMATEX**)=0;
    virtual HRESULT STDMETHODCALLTYPE reset(PCWSTR)=0;
    virtual HRESULT STDMETHODCALLTYPE configure(PCWSTR,WAVEFORMATEX*,WAVEFORMATEX*)=0;
    virtual HRESULT STDMETHODCALLTYPE period(PCWSTR,INT,INT64*,INT64*)=0;
    virtual HRESULT STDMETHODCALLTYPE setPeriod(PCWSTR,INT64*)=0;
    virtual HRESULT STDMETHODCALLTYPE share(PCWSTR,void*)=0;
    virtual HRESULT STDMETHODCALLTYPE setShare(PCWSTR,void*)=0;
    virtual HRESULT STDMETHODCALLTYPE getProperty(PCWSTR,INT,const PROPERTYKEY*,PROPVARIANT*)=0;
    virtual HRESULT STDMETHODCALLTYPE setProperty(PCWSTR,INT,const PROPERTYKEY*,PROPVARIANT*)=0;
    virtual HRESULT STDMETHODCALLTYPE select(PCWSTR,ERole)=0;
};
bool choose_device(IMMDeviceEnumerator* mm,wstring const& id) {
    constexpr CLSID policyClass={0x870af99c,0x171d,0x4f9e,{0xaf,0x0d,0xe6,0x3d,0xf4,0x0c,0x2b,0xc9}};
    ComPtr<AudioPolicy> policy;
    ComPtr<IMMDevice> device,original;
    DWORD state=0;
    if (FAILED(mm->GetDevice(id.c_str(),&device)) || FAILED(device->GetState(&state)) || state!=DEVICE_STATE_ACTIVE ||
        FAILED(CoCreateInstance(policyClass,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&policy)))) return false;
    if (FAILED(mm->GetDefaultAudioEndpoint(eRender,eConsole,&original)))return false;
    auto prev=device_id(original.Get());
    if (FAILED(policy->select(id.c_str(),eConsole)))return false;
    if (FAILED(policy->select(id.c_str(),eMultimedia))) {
        if(!prev.empty())policy->select(prev.c_str(),eConsole);
        return false;
    }
    return true;
}

// Only state transitions on the selected player's render session. This never
// starts a loopback stream and works with the spectrum disabled.
class ActivitySink final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,IAudioSessionEvents> {
    std::atomic<Tick> idle{0},idleAwake{0};
    // A single atomic publication binds the resume tick to the correct
    // interval. Sixteen low bits easily hold the maximum 15 s interruption.
    std::atomic<Tick> edge{0};
    static Tick awake_ms() {
        ULONGLONG awakeTicks=0;
        return QueryUnbiasedInterruptTime(&awakeTicks)?awakeTicks/10000:0;
    }
public:
    const Tick since=ticks();
    shared_ptr<Wake> wake;
    ActivityPulse latest() const {
        const auto pair=edge.load();
        const unsigned gap=unsigned(pair&0xffff);
        return {since,pair>>16,gap && gap<=450,gap};
    }
    HRESULT STDMETHODCALLTYPE OnStateChanged(AudioSessionState state) override {
        const Tick now=ticks();
        if(state==AudioSessionStateInactive) {
            if(!idle.load()){idleAwake=awake_ms();idle=now;}
        }
        else {
            const auto start=idle.exchange(0),running=idleAwake.exchange(0),awake=awake_ms();
            const auto gap=ActivityPulse::interval(start,now,running && awake>=running?awake-running:0);
            if(state!=AudioSessionStateActive)edge=0;
            else if(gap) {
                edge=(now<<16)|gap;
                // Publish before a following pause can retire the observer.
                // No waits, locks or audio API calls in the callback.
                wake->reasons.fetch_or(1);
                wake->cv.notify_one();
            }
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnSessionDisconnected(AudioSessionDisconnectReason) override {
        idle=0;idleAwake=0;edge=0;return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDisplayNameChanged(LPCWSTR,LPCGUID) override {return S_OK;}
    HRESULT STDMETHODCALLTYPE OnIconPathChanged(LPCWSTR,LPCGUID) override {return S_OK;}
    HRESULT STDMETHODCALLTYPE OnSimpleVolumeChanged(float,BOOL,LPCGUID) override {return S_OK;}
    HRESULT STDMETHODCALLTYPE OnChannelVolumeChanged(DWORD,float[],DWORD,LPCGUID) override {return S_OK;}
    HRESULT STDMETHODCALLTYPE OnGroupingParamChanged(LPCGUID,LPCGUID) override {return S_OK;}
};
class ActivityMonitor {
    shared_ptr<Wake> wake;
    wstring key;
    ComPtr<IAudioSessionControl> session;
    ComPtr<ActivitySink> sink;
public:
    explicit ActivityMonitor(shared_ptr<Wake> signal):wake(std::move(signal)){}
    ~ActivityMonitor(){close();}
    void close() {
        if(session && sink)session->UnregisterAudioSessionNotification(sink.Get());
        session.Reset();sink.Reset();key.clear();
    }
    void watch(vector<EndpointSession> const& items,int index) {
        if(index<0 || items[index].session.app!=L"cloudmusic.exe" ||
           std::count_if(items.begin(),items.end(),[](auto const& item){
               return item.session.app==L"cloudmusic.exe" && item.session.active;
           })>1) {close();return;}
        auto const& item=items[index];
        if(item.session.key==key)return;
        close();
        if(!item.session.active)return;
        auto listener=Microsoft::WRL::Make<ActivitySink>();
        if(!listener)return;
        listener->wake=wake;
        if(FAILED(item.events->RegisterAudioSessionNotification(listener.Get())))return;
        session=item.events;sink=std::move(listener);key=item.session.key;
    }
    ActivityPulse latest() const {
        return sink?sink->latest():ActivityPulse{};
    }
};

class TapCallback final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
    IActivateAudioInterfaceCompletionHandler,Microsoft::WRL::FtmBase> {
public:
    HANDLE ready=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    ComPtr<IAudioClient> client;
    ~TapCallback() {if(ready)CloseHandle(ready);}
    HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation* op) override {
        ComPtr<IUnknown> result;
        HRESULT status=E_FAIL;
        if (SUCCEEDED(op->GetActivateResult(&status,&result)) && SUCCEEDED(status) && result)result.As(&client);
        SetEvent(ready);
        return S_OK;
    }
};
ComPtr<IAudioClient> process_tap(DWORD pid) {
    if(!pid)return {};
    auto sink=Microsoft::WRL::Make<TapCallback>();
    if(!sink || !sink->ready)return {};
    AUDIOCLIENT_ACTIVATION_PARAMS args{};
    args.ActivationType=AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    args.ProcessLoopbackParams.TargetProcessId=pid;
    args.ProcessLoopbackParams.ProcessLoopbackMode=PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
    PROPVARIANT params{};params.vt=VT_BLOB;params.blob.cbSize=sizeof(args);params.blob.pBlobData=reinterpret_cast<BYTE*>(&args);
    ComPtr<IActivateAudioInterfaceAsyncOperation> op;
    if(FAILED(ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK,__uuidof(IAudioClient),&params,sink.Get(),&op)) ||
       WaitForSingleObject(sink->ready,1000)!=WAIT_OBJECT_0) return {};
    return sink->client;
}

class Tap {
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> capture;
    std::array<float,2048> samples{};
    size_t cursor=0;
    Tick last=0;
    uint64_t received=0;
public:
    ~Tap(){close();}
    void close(){
        if(client)client->Stop();
        capture.Reset();client.Reset();
        samples.fill(0);cursor=0;last=0;received=0;
    }
    bool active() const {return !!capture;}
    uint64_t packets() const {return received;}
    bool open(IMMDeviceEnumerator* mm,DWORD pid,bool system) {
        close();
        if (system) {
            ComPtr<IMMDevice> dev;
            if (FAILED(mm->GetDefaultAudioEndpoint(eRender,eMultimedia,&dev)) ||
                FAILED(dev->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,&client)))return false;
        } else client=process_tap(pid);
        if(!client)return false;
        WAVEFORMATEX fmt{WAVE_FORMAT_PCM,2,48000,192000,4,16,0};
        DWORD flags=AUDCLNT_STREAMFLAGS_LOOPBACK|AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM|AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        if(FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED,flags,1500000,0,&fmt,nullptr)) ||
           FAILED(client->GetService(IID_PPV_ARGS(&capture))) || FAILED(client->Start())) {close();return false;}
        return true;
    }
    bool update(Bands& bars) {
        if (!capture)return false;
        bool got=false;
        for(int packets=0;packets<32;++packets) {
            UINT32 frames=0;
            if(FAILED(capture->GetNextPacketSize(&frames)))return false;
            if(!frames)break;
            BYTE* bytes=nullptr;DWORD flags=0;
            auto hr=capture->GetBuffer(&bytes,&frames,&flags,nullptr,nullptr);
            if(hr==AUDCLNT_S_BUFFER_EMPTY)break;
            if(FAILED(hr))return false;
            bool silent=!bytes || (flags&AUDCLNT_BUFFERFLAGS_SILENT);
            if(flags&AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY)samples.fill(0);
            auto pcm=reinterpret_cast<const int16_t*>(bytes);
            for(UINT32 i=0;i<frames;++i) {
                samples[cursor]=silent?0.f:float(pcm[i*2]+pcm[i*2+1])/65536.f;
                cursor=(cursor+1)%samples.size();
            }
            if(FAILED(capture->ReleaseBuffer(frames)))return false;
            ++received;
            got=true;
        }
        Tick now=ticks();
        if(!got && now-last<80)return true;
        Bands peaks{};
        if(got) {
            std::array<float,2048> frame{};
            for(size_t i=0;i<frame.size();++i)frame[i]=samples[(cursor+i)%samples.size()];
            peaks=analyze(frame,48000);last=now;
        }
        for(size_t i=0;i<bars.size();i++)bars[i]+=(peaks[i]-bars[i])*(peaks[i]>bars[i]?0.67f:0.21f);
        return true;
    }
};
} // namespace

struct AudioService::Worker {
    shared_ptr<Wake> wake=make_shared<Wake>();
    std::thread thread;
    std::mutex mutex;
    AudioState state;
    wstring selectedApp;
    int spectrum=0;
    bool mixer=false,clock=false;
    std::deque<AudioCommand> commands;
    void run() {
        Apartment apartment;
        ComPtr<IMMDeviceEnumerator> mm;
        if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&mm))))return;
        Tap tap;
        ActivityMonitor monitor(wake);
        Bands bars{};
        vector<EndpointSession> sessions;
        vector<Device> devices;
        DWORD tapped=0;
        int selected=-1,mode=0;
        bool inspecting=false,monitoring=false;
        wstring target,output;
        Tick rescan=0,retry=0;
        while(!wake->stop) {
            std::deque<AudioCommand> pending;
            int requested;bool inspect,observe;wstring app;
            {
                std::lock_guard lock(mutex);
                pending.swap(commands);requested=spectrum;inspect=mixer;app=selectedApp;
                observe=clock;
            }
            if(!inspect && app.empty() && requested==0 && pending.empty()) {
                monitor.close();monitoring=false;
                tap.close();sessions.clear();devices.clear();target.clear();output.clear();
                bars.fill(0);selected=-1;mode=0;tapped=0;rescan=0;inspecting=false;
                { std::lock_guard lock(mutex);state={}; }
                wake->wait(15000);
                continue;
            }
            bool refresh=target!=app || inspecting!=inspect || monitoring!=observe || !pending.empty() || ticks()>=rescan;
            if(refresh) {
                inspecting=inspect;
                target=app;
                devices.clear();sessions.clear();
                selected=collect(mm.Get(),sessions,devices,app);
                monitoring=observe;
                monitor.watch(sessions,monitoring?selected:-1);
                rescan=ticks()+(inspect?550:app.empty()?6500:1800);
                auto prev=output;
                output.clear();
                for(auto const& d:devices)if(d.current)output=d.id;
                if(output!=prev && mode==2) {tap.close();retry=0;}
            }
            for(auto const& cmd:pending) {
                bool ok=false;
                if(cmd.kind==AudioCommand::Output) {
                    ok=std::any_of(devices.begin(),devices.end(),[&](auto const& d){return d.id==cmd.key;}) && choose_device(mm.Get(),cmd.key);
                    rescan=0;
                } else for(auto& s:sessions) if(s.session.key==cmd.key) {
                    if(cmd.kind==AudioCommand::Mute) {
                        ok=SUCCEEDED(s.control->SetMute(!s.session.muted,nullptr));
                        if(ok)s.session.muted=!s.session.muted;
                    } else {
                        int n=clamp((cmd.kind==AudioCommand::Set?0:s.session.volume)+cmd.value,0,100);
                        ok=SUCCEEDED(s.control->SetMasterVolume(float(n)/100,nullptr));
                        if(ok)s.session.volume=n;
                    }
                    break;
                }
                if(!ok || cmd.kind==AudioCommand::Output) {
                    std::lock_guard lock(mutex);
                    state.notified=ticks();state.notice=ok?L"已切换音频输出":L"音频设备或会话已失效";
                }
            }
            DWORD pid=requested==1 && selected>=0?sessions[selected].session.pid:0;
            if(mode!=requested || tapped!=pid) {
                mode=requested;tapped=pid;tap.close();bars.fill(0);retry=0;
            }
            if((mode==2 || (mode==1 && pid)) && !tap.active() && ticks()>=retry) {
                if(!tap.open(mm.Get(),pid,mode==2))retry=ticks()+15000;
            }
            if(tap.active() && !tap.update(bars)) {tap.close();bars.fill(0);retry=ticks()+2000;}
            {
                std::lock_guard lock(mutex);
                state.capturing=tap.active();
                state.packets=tap.packets();
                state.bands=bars;
                state.pulse=monitor.latest();
                if(refresh) {
                    state.target=app;state.devices=devices;state.selected=selected;state.sessions.clear();
                    for(auto const& s:sessions)state.sessions.push_back(s.session);
                }
            }
            wake->wait(tap.active()?28:inspect?200:900);
        }
    }
};
AudioService::AudioService():worker(std::make_unique<Worker>()){}
AudioService::~AudioService(){close();}
void AudioService::watch(wstring const& app,int mode,bool mixer,bool clock) {
    if(!worker->thread.joinable() && !mixer && app.empty() && !mode)return;
    if(!worker->thread.joinable())worker->thread=std::thread([p=worker.get()]{p->run();});
    std::lock_guard lock(worker->mutex);
    if(worker->selectedApp==app && worker->spectrum==mode && worker->mixer==mixer && worker->clock==clock)return;
    worker->selectedApp=app;worker->spectrum=mode;worker->mixer=mixer;worker->clock=clock;
    worker->wake->signal();
}
void AudioService::queue(AudioCommand c) {
    std::lock_guard lock(worker->mutex);
    auto& q=worker->commands;
    if(c.kind==AudioCommand::Set && !q.empty() && q.back().kind==c.kind && q.back().key==c.key)q.pop_back();
    if(q.size()<32)q.push_back(std::move(c));
    worker->wake->signal();
}
AudioState AudioService::read() const {
    std::lock_guard lock(worker->mutex);return worker->state;
}
void AudioService::close() {
    worker->wake->finish();
    if(worker->thread.joinable())worker->thread.join();
}
} // namespace mb
