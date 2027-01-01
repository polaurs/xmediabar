#include "lyrics.hpp"
#include <shlwapi.h>
#include <xmllite.h>
#include <wrl/client.h>
#include <cwchar>

namespace mb {
// Match a small local vocabulary only when the timed line changes. The
// character index comes from the original line, so word times survive seeks.
LyricAccent lyric_accent(Cue const& cue,bool translation){
    if(cue.end<=cue.start)return {};
    struct Term {int effect;PCWSTR word;};
    static constexpr Term terms[]={
        {1,L"咖啡"},{1,L"coffee"},{1,L"espresso"},{1,L"カフェ"},{1,L"コーヒー"},
        {2,L"星光"},{2,L"星空"},{2,L"流星"},{2,L"星河"},{2,L"星星"},{2,L"stars"},{2,L"starlight"},{2,L"星屑"},
        {3,L"雨"},{3,L"rain"},{3,L"raindrops"},{3,L"raining"},
        {4,L"雪"},{4,L"snow"},{4,L"snowfall"},{4,L"snowflakes"},
        {5,L"花瓣"},{5,L"落花"},{5,L"樱花"},{5,L"桜"},{5,L"petals"},{5,L"blossom"},
        {6,L"海浪"},{6,L"大海"},{6,L"海边"},{6,L"潮水"},{6,L"ocean"},{6,L"waves"},{6,L"sea"},{6,L"波音"},
        {7,L"萤火"},{7,L"螢火"},{7,L"蛍"},{7,L"fireflies"},{7,L"firefly"},
        {8,L"心跳"},{8,L"心动"},{8,L"heartbeat"},{8,L"heartbeats"},{8,L"鼓動"}
    };
    const auto latin=[](wchar_t c){return (c>=L'a' && c<=L'z') || (c>=L'0' && c<=L'9');};
    for(int pass=0;pass<(translation?2:1);++pass){
        auto text=lower(wstring_view(pass?cue.translation:cue.text).substr(0,4096));
        if(text.empty())continue;
        size_t first=text.npos;
        int effect=0;
        for(auto term:terms){
            wstring_view token=term.word;
            for(auto i=text.find(token);i<first;i=text.find(token,i+1)){
                const auto after=i+token.size();
                if(latin(token.front()) && ((i && latin(text[i-1])) || (after<text.size() && latin(text[after]))))continue;
                effect=term.effect;first=i;break;
            }
        }
        if(!effect)continue;
        int start=cue.start;
        if(!pass)for(auto const& word:cue.words){
            if(word.offset<=int(first) && int(first)-word.offset<word.length && word.start>=start && word.start<cue.end){
                start=word.start;break;
            }
        }
        return {effect,start,cue.end};
    }
    return {};
}

wstring display_entities(wstring_view input){
    if(input.find(L'&')==input.npos)return wstring(input);
    wstring out;out.reserve(input.size());
    for(size_t i=0;i<input.size();++i){
        wchar_t c=input[i];
        if(c!=L'&'){out+=c;continue;}
        auto part=input.substr(i+1,12);
        auto end=part.find(L';');
        if(!end || end==part.npos){out+=c;continue;}
        auto name=part.substr(0,end);
        uint32_t point=0;
        if(name.starts_with(L"#")){
            name.remove_prefix(1);
            int base=10;
            if(name.starts_with(L"x") || name.starts_with(L"X")){name.remove_prefix(1);base=16;}
            for(auto ch:name) {
                int digit=ch>=L'0' && ch<=L'9'?ch-L'0':ch>=L'a' && ch<=L'f'?ch-L'a'+10:
                    ch>=L'A' && ch<=L'F'?ch-L'A'+10:99;
                if(digit>=base){point=0;break;}
                point=point*base+digit;
                if(point>0x10ffff)break;
            }
        } else {
            struct Entity {wstring_view key;wchar_t value;};
            static constexpr Entity known[]={{L"amp",L'&'},{L"apos",L'\''},{L"quot",L'"'},{L"lt",L'<'},{L"gt",L'>'},
                {L"nbsp",L' '},{L"oelig",L'œ'},{L"OElig",L'Œ'},{L"eacute",L'é'},{L"Eacute",L'É'},
                {L"lsquo",L'‘'},{L"rsquo",L'’'},{L"ldquo",L'“'},{L"rdquo",L'”'},{L"hellip",L'…'}};
            for(auto const& entity:known)if(name==entity.key){point=entity.value;break;}
        }
        if(point<32 || (point>=0xd800 && point<=0xdfff) || point>0x10ffff){out+=c;continue;}
        if(point>0xffff){point-=0x10000;out+=wchar_t(0xd800+(point>>10));out+=wchar_t(0xdc00+(point&1023));}
        else out+=wchar_t(point);
        i+=end+1;
    }
    return out;
}
namespace {
constexpr size_t MaxRows=12000, MaxLength=4096;
bool digits(wstring_view s, int& v) {
    if (s.empty() || s.size()>9) return false;
    int n=0;
    for (wchar_t c:s) {
        if (c<L'0'||c>L'9') return false;
        n=n*10+int(c-L'0');
    }
    v=n;return true;
}
int clock_ms(wstring_view s) {
    if (s.empty() || s.size()>24) return -1;
    int ms=0;
    if (s.ends_with(L"ms")) return digits(s.substr(0,s.size()-2),ms)?ms:-1;
    bool suffix=s.back()==L's';
    if (suffix) s.remove_suffix(1);
    auto point=s.find_first_of(L".,");
    if (point!=s.npos) {
        auto f=s.substr(point+1);
        if (!digits(f.substr(0,3),ms)) return -1;
        if (f.size()==1) ms*=100;
        if (f.size()==2) ms*=10;
        s=s.substr(0,point);
    }
    int n=0,part=0;
    int64_t sec=0;
    while (!s.empty()) {
        auto sep=s.find(L':');
        if (++n>3 || !digits(s.substr(0,sep),part) || (n>1 && part>=60)) return -1;
        sec=sec*60+part;
        if (sec>INT_MAX/1000) return -1;
        if (sep==s.npos) break;
        s.remove_prefix(sep+1);
        if (s.empty()) return -1;
    }
    if (!n || (n<2 && !suffix) || sec*1000+ms>INT_MAX) return -1;
    return int(sec*1000+ms);
}
bool interval(wstring_view s,int& start,int& length) {
    auto comma=s.find(L',');
    if (comma==s.npos) return false;
    auto rest=s.substr(comma+1);
    return digits(s.substr(0,comma),start) && digits(rest.substr(0,rest.find(L',')),length);
}
void append(Cue& c,wstring_view text,int start=-1,int end=-1) {
    text=text.substr(0,MaxLength-c.text.size());
    if (text.empty()) return;
    if (start>=0 && (c.words.empty() || start>=c.words.back().start)) {
        c.words.push_back({start,end,int(c.text.size()),int(text.size())});
    }
    c.text.append(text);
}
void parse_words(Cue& c,wstring_view s) {
    // Enhanced LRC uses <mm:ss.xx> before a word. A final empty timestamp
    // terminates the previous word. YRC uses prefix tuples and QRC suffixes.
    // SPL puts the end of a line after its final word. Only strip an
    // actual closing timestamp, leaving ordinary bracketed words intact.
    if(s.ends_with(L"]")) {
        const auto open=s.rfind(L'[');
        if(open!=s.npos && open>0) {
            int end=clock_ms(s.substr(open+1,s.size()-open-2));
            if(end>c.start){c.end=end;s=s.substr(0,open);}
        }
    }
    int at=-1,until=-1;
    for (size_t i=0;i<s.size() && c.text.size()<MaxLength;) {
        if (s[i]==L'<') {
            auto end=s.find(L'>',i+1);
            if(end!=s.npos && end-i<30) {
                auto tick=s.substr(i+1,end-i-1);
                int relative=0,length=0;
                // LX OpenAPI gives a millisecond offset relative to this
                // line and a duration. Enhanced LRC timestamps are absolute.
                if(tick.find_first_of(L":.")==tick.npos &&
                    tick.find(L',')==tick.rfind(L',') && interval(tick,relative,length)) {
                    at=bounded_ms(int64_t(c.start)+relative);
                    until=bounded_ms(int64_t(at)+length);
                    i=end+1;continue;
                }
                int n=clock_ms(tick);
                if(n>=0) {
                    if(!c.words.empty() && c.words.back().end<0) c.words.back().end=n;
                    at=n;until=-1;i=end+1;continue;
                }
            }
        }
        size_t stop=s.find(L'<',i+1);
        if(stop==s.npos)stop=s.size();
        append(c,s.substr(i,stop-i),at,until);at=until=-1;i=stop;
    }
}
void parse_tuple_words(Cue& c,wstring_view s) {
    bool prefix=s.starts_with(L"(");
    size_t pos=0;
    while(pos<s.size() && c.text.size()<MaxLength) {
        auto a=s.find(L'(',pos), b=a==s.npos?s.npos:s.find(L')',a+1);
        int at=0,span=0;
        if (a==s.npos || b==s.npos || !interval(s.substr(a+1,b-a-1),at,span)) {append(c,s.substr(pos));break;}
        if(prefix) {
            auto end=s.find(L'(',b+1);
            if(end==s.npos) end=s.size();
            append(c,s.substr(b+1,end-b-1),at,at+span);
            pos=end;
        } else {
            append(c,s.substr(pos,a-pos),at,at+span);
            pos=b+1;
        }
    }
}
void finish(Lyrics& doc,int duration) {
    auto& v=doc.lines;
    std::stable_sort(v.begin(),v.end(),[](auto const& a,auto const& b){return a.start<b.start;});
    vector<Cue> rows;
    rows.reserve(v.size());
    for(auto& c:v) {
        if(c.text.empty() || c.start<0 || c.start>INT_MAX-60000) continue;
        if(!rows.empty() && rows.back().start==c.start) {
            auto& prev=rows.back();
            if(c.text!=prev.text) {
                if(prev.translation.empty()) prev.translation=c.text;
                else if(prev.roman.empty() && c.text!=prev.translation) prev.roman=c.text;
            }
            continue;
        }
        rows.push_back(std::move(c));
    }
    v=std::move(rows);
    for(size_t i=0;i<v.size();i++) {
        auto& c=v[i];
        int end=i+1<v.size()?v[i+1].start:(duration>c.start ? duration : c.start+5000);
        if(c.end<=c.start || c.end>end) c.end=end;
        for(size_t j=0;j<c.words.size();j++) {
            auto& w=c.words[j];
            w.start=clamp(w.start,c.start,c.end);
            int next=j+1<c.words.size()?clamp(c.words[j+1].start,w.start,c.end):c.end;
            if(w.end<w.start || w.end>next) w.end=next;
        }
        if(!c.words.empty())doc.syllables=true;
    }
}

// QRC exported as readable XML stores the timed data in an attribute.
// Preserve literal line breaks there before XML attribute normalization.
wstring qrc_contents(wstring_view text) {
    using Microsoft::WRL::ComPtr;
    wstring xmlText;xmlText.reserve(text.size());
    wchar_t quote=0;
    for(auto c:text){
        if(quote==c)quote=0;
        else if(!quote && (c==L'"' || c==L'\''))quote=c;
        if(quote && (c==L'\n'||c==L'\r'))xmlText+=L"&#10;";
        else xmlText+=c;
        if(xmlText.size()>6*1024*1024)return {};
    }
    auto buffer=utf8(xmlText);
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(buffer.data()),UINT(buffer.size())));
    ComPtr<IXmlReader> reader;
    if(!stream || FAILED(CreateXmlReader(__uuidof(IXmlReader),&reader,nullptr)) ||
       FAILED(reader->SetProperty(XmlReaderProperty_DtdProcessing,DtdProcessing_Prohibit)) ||
       FAILED(reader->SetProperty(XmlReaderProperty_MaxElementDepth,32)) ||
       FAILED(reader->SetInput(stream.Get())))return {};
    wstring content;
    XmlNodeType kind;HRESULT hr;
    while((hr=reader->Read(&kind))==S_OK){
        if(kind!=XmlNodeType_Element || !content.empty())continue;
        const WCHAR* name=nullptr;
        if(FAILED(reader->GetLocalName(&name,nullptr)) || !name ||
           (!wstring_view(name).starts_with(L"Lyric_") && wcscmp(name,L"Lyric")))continue;
        if(reader->MoveToAttributeByName(L"LyricContent",nullptr)==S_OK) {
            const WCHAR* value=nullptr;UINT n=0;
            if(SUCCEEDED(reader->GetValue(&value,&n)) && value && n<=4*1024*1024)content=trim({value,n});
            reader->MoveToElement();
        }
    }
    if(FAILED(hr) || !content.starts_with(L"["))return {};
    return content;
}

int attribute_time(IXmlReader* xml,const wchar_t* name) {
    const WCHAR* value=nullptr;
    int n=-1;
    if (xml->MoveToAttributeByName(name,nullptr)==S_OK) {
        if(SUCCEEDED(xml->GetValue(&value,nullptr)) && value) n=clock_ms(value);
        xml->MoveToElement();
    }
    return n;
}
wstring role(IXmlReader* xml) {
    const WCHAR *name=nullptr,*value=nullptr;
    wstring result;
    for (auto h=xml->MoveToFirstAttribute();h==S_OK;h=xml->MoveToNextAttribute()) {
        if(SUCCEEDED(xml->GetLocalName(&name,nullptr)) && name && wcscmp(name,L"role")==0 &&
           SUCCEEDED(xml->GetValue(&value,nullptr)) && value) result=lower(value);
    }
    xml->MoveToElement();return result;
}
Lyrics ttml(wstring_view text, int duration) {
    using Microsoft::WRL::ComPtr;
    Lyrics doc;
    string encoded=utf8(text);
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(encoded.data()),UINT(encoded.size())));
    ComPtr<IXmlReader> xml;
    if(!stream || FAILED(CreateXmlReader(__uuidof(IXmlReader),&xml,nullptr)) ||
       FAILED(xml->SetProperty(XmlReaderProperty_DtdProcessing,DtdProcessing_Prohibit)) ||
       FAILED(xml->SetProperty(XmlReaderProperty_MaxElementDepth,64)) || FAILED(xml->SetInput(stream.Get()))) return {};
    XmlNodeType kind;
    struct Style { int start=-1,end=-1,layer=0; };
    vector<Style> stack;
    Cue cue;
    HRESULT hr;
    while((hr=xml->Read(&kind))==S_OK && doc.lines.size()<MaxRows) {
        const WCHAR *name=nullptr,*value=nullptr;
        if(kind==XmlNodeType_Element || kind==XmlNodeType_EndElement) xml->GetLocalName(&name,nullptr);
        if(kind==XmlNodeType_Element && name) {
            if(xml->IsEmptyElement()) continue;
            if(!wcscmp(name,L"p")) {
                cue=Cue{};cue.start=attribute_time(xml.Get(),L"begin");cue.end=attribute_time(xml.Get(),L"end");
                int span=attribute_time(xml.Get(),L"dur");
                if(cue.end<0 && span>0) cue.end=bounded_ms(int64_t(cue.start)+span);
                stack={{}};
            } else if(!stack.empty()) {
                Style s=stack.back();
                auto r=role(xml.Get());
                if(r.find(L"translat")!=r.npos) s.layer=1;
                if(r.find(L"roman")!=r.npos || r.find(L"translit")!=r.npos) s.layer=2;
                int start=attribute_time(xml.Get(),L"begin");
                if(start>=0) {s.start=start;s.end=attribute_time(xml.Get(),L"end");}
                stack.push_back(s);
            }
        } else if(kind==XmlNodeType_EndElement && !stack.empty()) {
            if(name && !wcscmp(name,L"p")) {
                if(cue.start<0 && !cue.words.empty())cue.start=cue.words.front().start;
                if(cue.start>=0 && !cue.text.empty())doc.lines.push_back(std::move(cue));
                stack.clear();
            } else stack.pop_back();
        } else if(!stack.empty() && (kind==XmlNodeType_Text || kind==XmlNodeType_CDATA || kind==XmlNodeType_Whitespace)) {
            if(FAILED(xml->GetValue(&value,nullptr)) || !value)continue;
            auto s=stack.back();
            wstring_view v(value);
            if(v.find_first_of(L"\r\n")!=v.npos && trim(v).empty()) continue;
            if(s.layer==1)cue.translation+=v.substr(0,MaxLength-cue.translation.size());
            else if(s.layer==2)cue.roman+=v.substr(0,MaxLength-cue.roman.size());
            else append(cue,v,s.start,s.end);
        }
    }
    if(FAILED(hr))return {};
    finish(doc,duration);return doc;
}
} // namespace

Lyrics parse_lyrics(wstring_view text,int duration) {
    if (text.empty() || text.size()>4*1024*1024) return {};
    if(text.front()==0xfeff)text.remove_prefix(1);
    wstring wrapped;
    auto start=text.find_first_not_of(L" \t\r\n");
    if(start!=text.npos && text[start]==L'<' && text.find(L"LyricContent")!=text.npos){
        wrapped=qrc_contents(text);
        if(wrapped.empty())return {};
        text=wrapped;
    }
    if (text.find(L"<tt")!=text.npos && text.find(L"<p")!=text.npos) return ttml(text,duration);
    Lyrics result;
    vector<wstring> plain;
    bool srt=text.find(L"-->")!=text.npos;
    Cue sub;sub.start=-1;
    while(!text.empty() && result.lines.size()<MaxRows) {
        auto end=text.find_first_of(L"\r\n");
        wstring line=trim(text.substr(0,end).substr(0,MaxLength*4));
        if(end==text.npos) text={};
        else {
            bool crlf=text[end]==L'\r' && end+1<text.size() && text[end+1]==L'\n';
            text.remove_prefix(end+(crlf?2:1));
        }
        wstring_view s=line;
        if (srt) {
            auto arrow=s.find(L"-->");
            if(arrow!=s.npos) {
                if(sub.start>=0 && !sub.text.empty())result.lines.push_back(sub);
                sub=Cue{};sub.start=clock_ms(trim(s.substr(0,arrow)));
                auto rest=trim(s.substr(arrow+3));
                sub.end=clock_ms(rest.substr(0,rest.find(L' ')));
            } else if(s.empty()) {
                if(sub.start>=0 && !sub.text.empty())result.lines.push_back(sub);
                sub=Cue{};sub.start=-1;
            } else if(sub.start>=0) {
                if(sub.text.empty()) sub.text=clean(s,MaxLength);
                else if(sub.translation.empty())sub.translation=clean(s,MaxLength);
            }
            continue;
        }
        if (s.empty())continue;
        if (s.size()>9 && s.ends_with(L"]") && lower(s.substr(0,8))==L"[length:") {
            const int length=clock_ms(trim(s.substr(8,s.size()-9)));
            if(length>0 && length<=24*60*60*1000)result.declaredDuration=length;
            continue;
        }
        if (s.starts_with(L"[offset:") && s.ends_with(L"]")) {
            auto value=s.substr(8,s.size()-9);
            int sign=value.starts_with(L"-")?-1:1;
            if(value.starts_with(L"-") || value.starts_with(L"+"))value.remove_prefix(1);
            int v=0;
            if(digits(value,v))result.offset=sign*min(600000,v);
            continue;
        }
        if(!s.starts_with(L"[")) {
            if(plain.size()<MaxRows) plain.push_back(clean(s,MaxLength));
            continue;
        }
        vector<int> times;
        int at=0,span=0;
        while(s.starts_with(L"[") && times.size()<32) {
            auto bracket=s.find(L']');
            if (bracket==s.npos)break;
            auto stamp=s.substr(1,bracket-1);
            int t=clock_ms(stamp);
            if(t>=0)times.push_back(t);
            else if(interval(stamp,at,span)) {
                Cue c;c.start=at;c.end=at+span;
                parse_tuple_words(c,s.substr(bracket+1));
                if(!c.text.empty())result.lines.push_back(std::move(c));
                break;
            } else break;
            s.remove_prefix(bracket+1);
        }
        for(int t:times) {
            if (result.lines.size()>=MaxRows) break;
            Cue c;c.start=t;parse_words(c,s);
            if(!c.text.empty())result.lines.push_back(std::move(c));
        }
    }
    if(srt && sub.start>=0 && !sub.text.empty())result.lines.push_back(std::move(sub));
    if(result.lines.empty() && !plain.empty()) {
        result.timed=false;
        for (auto const& value:plain) {
            Cue c;c.start=int(result.lines.size())*1000;c.text=value;
            result.lines.push_back(std::move(c));
        }
    }
    if(result.declaredDuration && result.timed && std::any_of(result.lines.begin(),result.lines.end(),[&](auto const& cue){
        return cue.start>=result.declaredDuration;
    }))result.declaredDuration=0;
    finish(result,duration?duration:result.declaredDuration);
    return result;
}

void overlay(Lyrics& target,Lyrics const& layer,bool roman) {
    for(auto const& l:layer.lines) {
        const int start=bounded_ms(int64_t(l.start)-layer.offset+target.offset);
        int i=target.index(start);
        if(i+1<int(target.lines.size()) && (i<0 || target.lines[i+1].start-start < start-target.lines[i].start)) ++i;
        if(i<0)continue;
        auto& line=target.lines[i];
        if(std::abs(line.start-start)>850 || line.text==l.text)continue;
        if(roman)line.roman=l.text;else line.translation=l.text;
    }
}
int Lyrics::index(int clock) const {
    auto it=std::upper_bound(lines.begin(),lines.end(),clock,[](int n,Cue const& c){return n<c.start;});
    return int(it-lines.begin())-1;
}
Word Cue::segment(int clock) const {
    if(words.empty())return {start,end,0,int(text.size())};
    auto it=std::upper_bound(words.begin(),words.end(),clock,[](int n,Word const& w){return n<w.start;});
    if(it==words.begin())return {start,words.front().start,0,words.front().offset};
    return *std::prev(it);
}
} // namespace mb
