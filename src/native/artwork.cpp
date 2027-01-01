#include "artwork.hpp"
#include "http.hpp"
#include "json.hpp"
#include <wincrypt.h>

namespace mb {
namespace {
constexpr size_t pictureLimit=16*1024*1024;
using Bytes=std::span<const uint8_t>;
uint32_t big(const uint8_t* p,bool sync=false){
    uint32_t n=0;
    for(int i=0;i<4;++i)n=(n<<(sync?7:8))|p[i];
    return n;
}
shared_ptr<const Picture> attached_picture(Bytes data) {
    if(data.size()<5 || data.front()>3)return {};
    unsigned width=data.front()==1 || data.front()==2?2:1;
    size_t p=1;
    while(p<data.size() && data[p])++p;
    if(p+2>=data.size() || (data[p+1]!=3 && data[p+1]!=0))return {};
    p+=2;
    for(;p+width<=data.size();p+=width) {
        if(data[p] || (width==2 && data[p+1]))continue;
        return decode_image(data.subspan(p+width));
    }
    return {};
}
shared_ptr<const Picture> flac_picture(Bytes data) {
    if(data.size()<32 || (big(data.data())!=3 && big(data.data())!=0))return {};
    data=data.subspan(4);
    for(int field=0;field<2;++field) {
        if(data.size()<4)return {};
        size_t length=big(data.data());
        if(length>data.size()-4)return {};
        data=data.subspan(4+length);
    }
    if(data.size()<20 || big(data.data()+16)!=data.size()-20)return {};
    return decode_image(data.subspan(20));
}
shared_ptr<const Picture> embedded_art(fs::path const& path) {
    std::ifstream input(path,std::ios::binary);
    uint8_t header[10]{};
    if(!input.read(reinterpret_cast<char*>(header),4))return {};
    // Only metadata blocks are read, with a hard cap before allocating.
    if(!memcmp(header,"fLaC",4)) {
        size_t left=pictureLimit;
        for(int count=0;count<64 && left; ++count) {
            if(!input.read(reinterpret_cast<char*>(header),4))return {};
            size_t size=big(header)&0xFFFFFF;
            if(size>left)return {};
            left-=size;
            if((header[0]&0x7f)==6) {
                vector<uint8_t> data(size);
                if(!input.read(reinterpret_cast<char*>(data.data()),size))return {};
                if(auto image=flac_picture(data))return image;
            } else if(!input.seekg(size,std::ios::cur))return {};
            if(header[0]&0x80)break;
        }
        return {};
    }
    if(memcmp(header,"ID3",3) || (header[3]!=3 && header[3]!=4) ||
       !input.read(reinterpret_cast<char*>(header+4),6) || (header[5]&0xc0))return {};
    auto left=big(header+6,true);
    if(left>pictureLimit)return {};
    bool v4=header[3]==4;
    for(int count=0;left>=10 && count<1024;++count) {
        if(!input.read(reinterpret_cast<char*>(header),10) || !header[0])return {};
        auto size=big(header+4,v4);
        if(size>left-10 || !size)return {};
        left-=10+size;
        if(!memcmp(header,"APIC",4) && !header[9]) {
            vector<uint8_t> data(size);
            if(!input.read(reinterpret_cast<char*>(data.data()),size))return {};
            if(auto image=attached_picture(data))return image;
        } else if(!input.seekg(size,std::ios::cur))return {};
    }
    return {};
}
shared_ptr<const Picture> local_image(fs::path const& path) {
    std::error_code ec;
    if(path.empty() || !fs::is_regular_file(path,ec))return {};
    auto ext=lower(path.extension().wstring());
    if(ext!=L".png" && ext!=L".jpg" && ext!=L".jpeg" && ext!=L".webp" && ext!=L".bmp")return {};
    return decode_image(read_file(path,pictureLimit));
}
shared_ptr<const Picture> cloud_art(Track const& track,std::atomic<bool> const& cancel) {
    if(track.title.empty() || track.artist.empty())return {};
    auto search=request(Endpoint::Netease,L"/api/search/get?type=1&limit=6&offset=0&s="+url_part(track.title+L" "+track.artist),{},512*1024,&cancel);
    if(!search || cancel)return {};
    auto songs=array(object(parse_json(search.text()),L"result"),L"songs");
    if(!songs)return {};
    for(auto const& value:songs) {
        if(value.ValueType()!=js::JsonValueType::Object)continue;
        auto item=value.GetObject();
        if(lower(clean(str(item,L"name")))!=lower(track.title))continue;
        int length=ms(number(item,L"duration")/1000.);
        if(track.duration && length && std::abs(track.duration-length)>4800)continue;
        auto artists=array(item,L"artists");bool matched=false;
        if(artists)for(auto const& a:artists) {
            if(a.ValueType()==js::JsonValueType::Object && lower(str(a.GetObject(),L"name"))==lower(track.artist))matched=true;
        }
        if(!matched)continue;
        auto album=object(item,L"album");
        if(!album || (!track.album.empty() && lower(str(album,L"name"))!=lower(track.album)))continue;
        auto url=str(album,L"picUrl");
        if(url.starts_with(L"http://"))url.insert(4,L"s");
        // Only album JPEGs on four fixed image hosts. Never follow an
        // arbitrary URL from metadata and never ask for a media stream.
        constexpr Endpoint shards[]={Endpoint::Art1,Endpoint::Art2,Endpoint::Art3,Endpoint::Art4};
        for(int i=0;i<4;++i){
            auto origin=L"https://p"+std::to_wstring(i+1)+L".music.126.net";
            if(!url.starts_with(origin+L"/"))continue;
            auto path=url.substr(origin.size());
            if(path.size()>512 || path.find(L"..")!=wstring::npos || !path.ends_with(L".jpg") ||
               path.find_first_not_of(L"/abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-=")!=wstring::npos)continue;
            auto image=request(shards[i],path+L"?param=640y640",{},6*1024*1024,&cancel);
            if(image && !cancel)return decode_image(image.bytes);
            return {};
        }
    }
    return {};
}
}
shared_ptr<const Picture> data_art(wstring_view value) {
    if(value.size()>8000000 || (!value.starts_with(L"data:image/jpeg;base64,") &&
       !value.starts_with(L"data:image/png;base64,") && !value.starts_with(L"data:image/webp;base64,")))return {};
    value.remove_prefix(value.find(L',')+1);
    DWORD n=0;
    if(value.empty() || !CryptStringToBinaryW(value.data(),DWORD(value.size()),CRYPT_STRING_BASE64,nullptr,&n,nullptr,nullptr) ||
       !n || n>6*1024*1024)return {};
    vector<uint8_t> buffer(n);
    if(!CryptStringToBinaryW(value.data(),DWORD(value.size()),CRYPT_STRING_BASE64,buffer.data(),&n,nullptr,nullptr))return {};
    return decode_image({buffer.data(),n});
}
Artwork find_artwork(ArtQuery const& q,std::atomic<bool> const& cancel){
    auto const& t=q.track;
    Artwork result;result.identity=t.identity();
    if(result.identity.empty() || cancel)return result;
    if(!q.file.empty()) {
        result.image=local_image(q.file);
        result.source=result.image?L"手动指定的图片":L"图片不可用，请重新选择或恢复自动";
        return result;
    }
    if(q.library || !q.folder.empty()) {
        vector<wstring> names;
        if(!t.artist.empty()){
            names.push_back(filename(t.artist+L" - "+t.title));names.push_back(filename(t.title+L" - "+t.artist));
        }
        names.push_back(filename(t.title));
        auto songNames=names.size();
        if(!t.album.empty())names.push_back(filename(t.album));
        auto directories=q.library?q.library->find(names,cancel):vector<fs::path>{q.folder};
        for(auto const& dir:directories) {
            for(size_t i=0;i<names.size();++i) {
                if(cancel)return result;
                auto const& name=names[i];
                if(name.empty())continue;
                for(auto ext:{L".png",L".jpg",L".jpeg",L".webp",L".bmp"}) {
                    const auto path=dir/(name+ext);
                    if(available_file(path))if(auto image=local_image(path))return {result.identity,L"本地同名图片",image};
                }
                if(q.embedded && i<songNames)for(auto ext:{L".mp3",L".flac"}) {
                    const auto path=dir/(name+ext);
                    if(available_file(path))if(auto image=embedded_art(path))return {result.identity,L"本地内嵌封面",image};
                }
            }
        }
    }
    if(q.online && !cancel)if(auto image=cloud_art(t,cancel))return {result.identity,L"网易云音乐 · 在线封面",image};
    return result;
}
void ArtService::run() {
    Apartment threadApartment;
    while(true){
        ArtQuery q;
        {
            std::unique_lock lock(mutex);
            wake.wait(lock,[&]{return stopping || pending.has_value();});
            if(stopping)return;
            q=std::move(*pending);pending.reset();cancel=false;
        }
        auto art=make_shared<Artwork>();
        try{*art=find_artwork(q,cancel);}catch(...){art->identity=q.track.identity();}
        std::lock_guard lock(mutex);
        if(!cancel && !stopping)result=std::move(art);
    }
}
void ArtService::submit(ArtQuery query) {
    std::lock_guard lock(mutex);
    cancel=true;pending.reset();result.reset();
    if(query.track.title.empty() || (query.file.empty() && query.folder.empty() && !query.library && !query.online))return;
    if(!thread.joinable())thread=std::thread([this]{run();});
    pending=std::move(query);wake.notify_one();
}
shared_ptr<const Artwork> ArtService::read() {
    std::lock_guard lock(mutex);return result;
}
void ArtService::close() {
    {std::lock_guard lock(mutex);stopping=true;cancel=true;wake.notify_one();}
    if(thread.joinable())thread.join();
}
ArtService::~ArtService(){close();}
} // namespace mb
