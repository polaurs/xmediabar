#include "spw.hpp"
#include <wincrypt.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Web.Http.h>
#include <winrt/Windows.Web.Http.Filters.h>
#include <winrt/Windows.Web.Http.Headers.h>

namespace mb {
namespace {
namespace wf=winrt::Windows::Foundation;
namespace http=winrt::Windows::Web::Http;
namespace filters=http::Filters;
namespace streams=winrt::Windows::Storage::Streams;
// Use a separate format and purpose from the Spotify grant. Store the port
// with the token so editing a plain preference cannot retarget the request.
constexpr wchar_t purpose[]=L"XMediaBar SPW Lyrics v1";
struct Blob {
    DATA_BLOB data{};
    ~Blob(){if(data.pbData){SecureZeroMemory(data.pbData,data.cbData);LocalFree(data.pbData);}}
};
DATA_BLOB spw_tag(){return {DWORD(sizeof(purpose)),reinterpret_cast<BYTE*>(const_cast<wchar_t*>(purpose))};}
template<typename Op>
auto result(Op const& request,std::atomic<bool> const& stop,Tick limit) {
    auto end=ticks()+limit;
    while(request.Status()==wf::AsyncStatus::Started) {
        if(stop || ticks()>=end) {
            request.Cancel();
            throw winrt::hresult_canceled();
        }
        Sleep(35);
    }
    return request.GetResults();
}
}
bool SpwAccess::valid() const {
    if(port<1024 || port>65535 || token.empty() || token.size()>512)return false;
    return std::all_of(token.begin(),token.end(),[](wchar_t c){
        return (c>=L'a' && c<=L'z') || (c>=L'A' && c<=L'Z') || (c>=L'0' && c<=L'9') ||
               c==L'.' || c==L'_' || c==L'-' || c==L'~' || c==L'+' || c==L'/' || c==L'=';
    });
}
void SpwAccess::wipe() {
    if(!token.empty())SecureZeroMemory(token.data(),token.size()*sizeof(wchar_t));
    token.clear();
}
bool save_spw(fs::path const& root,SpwAccess const& value) {
    if(!value.valid() || root.empty())return false;
    auto raw=std::to_wstring(value.port)+L"\n"+value.token;
    DATA_BLOB input{DWORD(raw.size()*sizeof(wchar_t)),reinterpret_cast<BYTE*>(raw.data())};
    auto tag=spw_tag();
    Blob encrypted;
    bool ok=CryptProtectData(&input,purpose,&tag,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&encrypted.data)!=FALSE;
    SecureZeroMemory(raw.data(),input.cbData);
    return ok && write_atomic(root/L"spw.bin",{reinterpret_cast<char const*>(encrypted.data.pbData),encrypted.data.cbData});
}
bool read_spw(fs::path const& root,SpwAccess& value) {
    value.wipe();value.port=defaultSpwPort;
    if(root.empty())return false;
    auto encrypted=read_file(root/L"spw.bin",16384);
    if(encrypted.empty())return false;
    DATA_BLOB input{DWORD(encrypted.size()),encrypted.data()};
    auto tag=spw_tag();
    Blob plain;
    if(!CryptUnprotectData(&input,nullptr,&tag,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&plain.data) ||
       plain.data.cbData%sizeof(wchar_t))return false;
    wstring_view raw(reinterpret_cast<wchar_t const*>(plain.data.pbData),plain.data.cbData/sizeof(wchar_t));
    auto sep=raw.find(L'\n');
    if(sep>5 || sep<4)return false;
    int port=0;
    for(auto c:raw.substr(0,sep)){if(c<L'0'||c>L'9')return false;port=port*10+(c-L'0');}
    value.port=port;value.token=raw.substr(sep+1);
    if(value.valid())return true;
    value.wipe();value.port=defaultSpwPort;return false;
}
bool forget_spw(fs::path const& root) {
    if(root.empty())return false;
    auto path=root/L"spw.bin";
    return DeleteFileW(path.c_str()) || GetLastError()==ERROR_FILE_NOT_FOUND;
}
void SpwClient::emit(SpwFrame const& next) {
    std::lock_guard lock(mutex);
    if(!stopping)published=make_shared<SpwFrame>(next);
}
shared_ptr<const SpwFrame> SpwClient::read() {
    std::lock_guard lock(mutex);
    return published;
}
void SpwClient::start(SpwAccess const& auth) {
    close();
    if(!auth.valid())return;
    stopping=false;
    worker=std::thread([this,auth]{listen(auth);});
}
void SpwClient::close() {
    {std::lock_guard lock(mutex);stopping=true;published.reset();}
    changed.notify_one();
    if(worker.joinable())worker.join();
}
void SpwClient::listen(SpwAccess const& auth) {
    Apartment apartment;
    auto status=[&](PCWSTR text) {SpwFrame next;next.status=text;emit(next);};
    status(L"正在连接本机插件…");
    while(!stopping) {
        try {
            filters::HttpBaseProtocolFilter filter;
            filter.AllowAutoRedirect(false);filter.UseProxy(false);filter.AllowUI(false);
            filter.CookieUsageBehavior(filters::HttpCookieUsageBehavior::NoCookies);
            filter.CacheControl().ReadBehavior(filters::HttpCacheReadBehavior::MostRecent);
            filter.CacheControl().WriteBehavior(filters::HttpCacheWriteBehavior::NoCache);
            http::HttpClient client(filter);
            wf::Uri loopback(L"http://127.0.0.1:"+std::to_wstring(auth.port)+L"/v1/events");
            http::HttpRequestMessage request(http::HttpMethod::Get(),loopback);
            request.Headers().Authorization(http::Headers::HttpCredentialsHeaderValue(L"Bearer",auth.token));
            request.Headers().Append(L"Accept",L"text/event-stream");
            auto response=result(client.SendRequestAsync(request,http::HttpCompletionOption::ResponseHeadersRead),stopping,3500);
            auto code=int(response.StatusCode());
            if(code==401 || code==403) {status(L"插件拒绝访问，请重新填写端口和令牌");return;}
            if(code>=300 && code<400) {status(L"已拒绝重定向，请检查插件端口");return;}
            auto kind=response.Content().Headers().ContentType();
            if(code==200 && kind && lower(kind.MediaType().c_str())==L"text/event-stream") {
                auto input=result(response.Content().ReadAsInputStreamAsync(),stopping,3500);
                SpwEvents parser([&](SpwFrame const& frame){emit(frame);});
                streams::Buffer bytes(16384);
                while(!stopping) {
                    auto part=result(input.ReadAsync(bytes,bytes.Capacity(),streams::InputStreamOptions::Partial),stopping,24000);
                    if(!part.Length() || !parser.push({reinterpret_cast<char const*>(part.data()),part.Length()}))break;
                }
                input.Close();
            }
            response.Close();client.Close();
        } catch(winrt::hresult_error const&) {
            // Never log request headers, exception details or lyric bodies.
        } catch(...) {status(L"插件连接异常，请检查设置后重试");return;}
        if(stopping)return;
        status(L"未连接，3 秒后重试 · 请检查插件和端口");
        std::unique_lock lock(mutex);
        changed.wait_for(lock,3s,[&]{return stopping.load();});
    }
}
} // namespace mb
