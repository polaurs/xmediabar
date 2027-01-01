#include "lyrics.hpp"
#include <fstream>

namespace mb {
namespace {
using Bytes=std::span<const uint8_t>;
constexpr size_t maxTags=4*1024*1024;
uint32_t le32(const uint8_t* data){
    return uint32_t(data[0]) | uint32_t(data[1])<<8 | uint32_t(data[2])<<16 | uint32_t(data[3])<<24;
}
bool length_field(Bytes& bytes,Bytes& out){
    if(bytes.size()<4)return false;
    size_t length=le32(bytes.data());
    if(length>bytes.size()-4)return false;
    out=bytes.subspan(4,length);bytes=bytes.subspan(4+length);
    return true;
}
// Xiph comments are UTF-8 length-prefixed fields, not NUL-terminated tags.
// Prefer timed fields even when an editor also stored a plain text copy.
LyricText comments(Bytes bytes,wstring label){
    Bytes value;
    if(bytes.size()>maxTags || !length_field(bytes,value) || bytes.size()<4)return {};
    uint32_t count=le32(bytes.data());bytes=bytes.subspan(4);
    if(count>65536 || count>bytes.size()/4)return {};
    LyricText output;output.provider=std::move(label);
    int best=0;
    for(uint32_t i=0;i<count;++i) {
        if(!length_field(bytes,value))return {};
        if(value.empty())continue;
        std::string_view entry(reinterpret_cast<const char*>(value.data()),value.size());
        auto split=entry.find('=');
        if(split==entry.npos || split>80 || split+1==entry.size())continue;
        auto key=lower(wide(entry.substr(0,split)));
        std::erase_if(key,[](wchar_t c){return c==L' ' || c==L'_' || c==L'-';});
        bool main=key==L"lyrics" || key==L"syncedlyrics" || key==L"synchronizedlyrics" ||
                  key==L"unsyncedlyrics" || key==L"unsynchronizedlyrics" || key==L"lrc";
        bool translation=key==L"translatedlyrics" || key==L"lyricstranslation" || key==L"tlyric";
        bool roman=key==L"romanizedlyrics" || key==L"lyricsroma" || key==L"romalrc";
        if(!main && !translation && !roman)continue;
        auto text=trim(wide(entry.substr(split+1)));
        if(text.empty() || text.find(L'\0')!=text.npos)continue;
        auto doc=parse_lyrics(text,0);
        if(doc.lines.empty())continue;
        if(main){
            int score=doc.syllables?3:doc.timed?2:1;
            if(score>best){best=score;output.main=std::move(text);}
        } else if(doc.timed && translation)output.translation=std::move(text);
        else if(doc.timed && roman)output.roman=std::move(text);
    }
    return output;
}
bool take(std::ifstream& file,uint8_t* out,size_t n) {
    return n==0 || !!file.read(reinterpret_cast<char*>(out),std::streamsize(n));
}
LyricText flac(std::ifstream& file){
    uint8_t head[4]{};
    if(!take(file,head,4) || memcmp(head,"fLaC",4))return {};
    // Only metadata blocks, ordered before the first audio frame.
    for(int block=0;block<256;++block){
        if(!take(file,head,4))return {};
        size_t size=(size_t(head[1])<<16)|(size_t(head[2])<<8)|head[3];
        if((head[0]&127)==4) {
            if(size>maxTags)return {};
            vector<uint8_t> bytes(size);
            if(!take(file,bytes.data(),bytes.size()))return {};
            return comments(bytes,L"本地内嵌 · FLAC");
        }
        if((head[0]&128) || !file.seekg(std::streamoff(size),std::ios::cur))return {};
    }
    return {};
}
LyricText ogg(std::ifstream& file){
    vector<uint8_t> packet;
    uint32_t serial=0,sequence=0;
    bool opus=false,identified=false;
    // Walk lacing values only until the comment packet is complete. Refuse
    // mixed logical streams, gaps, or a continuation without a predecessor.
    for(int page=0;page<128;++page) {
        uint8_t h[27]{},segments[255]{};
        if(!take(file,h,sizeof(h)) || memcmp(h,"OggS",4) || h[4] || !h[26])return {};
        if(!page){serial=le32(h+14);sequence=le32(h+18);if(!(h[5]&2))return {};}
        else if((h[5]&2) || le32(h+14)!=serial || le32(h+18)!=++sequence)return {};
        if(bool(h[5]&1)!=!packet.empty() || !take(file,segments,h[26]))return {};
        for(int i=0;i<h[26];++i){
            size_t n=segments[i],pos=packet.size();
            if(n+pos>maxTags || (!identified && n+pos>65536))return {};
            packet.resize(n+pos);
            if(n && !take(file,packet.data()+pos,n))return {};
            if(n==255)continue;
            if(!identified) {
                opus=packet.size()>=19 && !memcmp(packet.data(),"OpusHead",8);
                if(!opus && (packet.size()<30 || memcmp(packet.data(),"\1vorbis",7)))return {};
                identified=true;packet.clear();
            } else {
                size_t prefix=opus?8:7;
                if(packet.size()<=prefix || memcmp(packet.data(),opus?"OpusTags":"\3vorbis",prefix))return {};
                return comments(Bytes(packet).subspan(prefix),opus?L"本地内嵌 · Opus":L"本地内嵌 · Vorbis");
            }
        }
        if(h[5]&4)break;
    }
    return {};
}
} // namespace

LyricText tagged_lyrics(fs::path const& p) {
    auto ext=lower(p.extension().wstring());
    if(ext!=L".flac" && ext!=L".ogg" && ext!=L".opus" && ext!=L".oga")return {};
    std::ifstream file(p,std::ios::binary);
    if(!file)return {};
    return ext==L".flac"?flac(file):ogg(file);
}
} // namespace mb
