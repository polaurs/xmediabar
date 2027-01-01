// All test data are synthetic. The integration test connects only to an
// ephemeral loopback socket belonging to this executable.
#include <winsock2.h>
#include "spw.hpp"
#include <cstdio>
using namespace mb;
namespace {
int passed=0;
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"SPW check failed at %d: %s\n",__LINE__,#x);return false;}++passed;}while(false)
string snapshot(int revision=1,int track=1,string key="a",string status="ready",string ttml="",string session="local") {
    return "event: snapshot\r\nid: local:1:0\r\ndata: {\"protocolVersion\":1,\"active\":true,\"sessionId\":\""+session+
        "\",\"revision\":"+std::to_string(revision)+",\"trackRevision\":"+std::to_string(track)+
        ",\r\ndata: \"identity\":{\"sessionId\":\""+session+"\",\"trackRevision\":"+std::to_string(track)+
        ",\"trackKey\":\""+key+"\"},"+
        R"("track":{"title":"同步测试","artist":"Alpha / Beta","album":"Fixture","durationMs":32000},)"
        R"("playback":{"state":"paused","playing":false,"positionMs":500,"playbackRate":1.0},)"
        R"("lyrics":{"available":true,"offsetMs":200,"trackOffsetMs":300,"sourceOffsetMs":-100,"status":")"+status+
        "\",\"ttml\":\""+ttml+R"(","spl":"[00:01.000]<00:01.000>连<00:01.500>接[00:02.250]\n[00:01.000]Connected[00:02.250]"}})"+"\r\n\r\n";
}
string playback(int revision,int track,string key,int serial) {
    return "event:playback\ndata:{\"protocolVersion\":1,\"sessionId\":\"local\",\"revision\":"+std::to_string(revision)+
        ",\"trackRevision\":"+std::to_string(track)+",\"trackKey\":\""+key+"\",\"playbackRevision\":"+std::to_string(serial)+
        R"(,"positionMs":900,"state":"playing","playing":true,"durationMs":32000,"playbackRate":1.5})"+"\n\n";
}
bool events() {
    vector<SpwFrame> log;
    SpwEvents parser([&](SpwFrame const& frame){log.push_back(frame);});
    auto bytes="\xef\xbb\xbfretry: 3000\r\n: heartbeat\r\n\r\n"+snapshot();
    for(char c:bytes)if(!parser.push({&c,1}))return false;
    CHECK(log.size()==1 && log[0].document && log[0].document->lines.size()==1);
    auto const& doc=*log[0].document;
    CHECK(doc.offset==-200 && doc.index(1199+doc.offset)==-1 && doc.index(1200+doc.offset)==0);
    auto& cue=doc.lines[0];
    CHECK(cue.text==L"连接" && cue.translation==L"Connected" && cue.words.size()==2 && cue.end==2250);
    CHECK(cue.words[1].start==1500 && cue.words[1].end==2250 && !log[0].sampled.playing);
    Track live=log[0].sampled;
    CHECK(!log[0].matches(live));live.player=L"椒盐音乐";live.artist=L"Alpha, Beta";
    CHECK(log[0].matches(live));live.title=L"Other";CHECK(!log[0].matches(live));
    live.title=L"同步测试";live.duration=21000;CHECK(!log[0].matches(live));
    live.duration=32000;live.artist=L"Different";CHECK(!log[0].matches(live));
    CHECK(parser.push(playback(1,1,"a",9)) && log.size()==2 && log.back().document==log.front().document);
    CHECK(log.back().sampled.time(log.back().sampled.sampled+2000)==3900);
    CHECK(parser.push(playback(1,1,"a",9)+playback(1,1,"a",6)+playback(1,2,"a",10)+playback(1,1,"b",11)+
                      playback(2,1,"a",13)+snapshot()) && log.size()==2);
    CHECK(parser.push(snapshot(2,2,"b","loading")) && !log.back().document && log.back().key==L"b");
    CHECK(parser.push(snapshot(3,3)+snapshot(2,2,"b")+playback(3,1,"a",12)) && log.size()==4 && log.back().trackRevision==3);
    auto xml=R"(<tt><body><p begin='1s' end='3s'>XML</p></body></tt>)";
    CHECK(parser.push(snapshot(4,3,"a","ready",xml)) && log.back().document && log.back().document->lines[0].text==L"XML");
    CHECK(parser.push(snapshot(5,3,"a","instrumental")) && !log.back().document);
    CHECK(parser.push(snapshot(1,1,"b","ready","","new")) && log.back().session==L"new" && log.back().document);
    CHECK(parser.push("event: snapshot\ndata: {\"protocolVersion\":1,\"sessionId\":\"new\",\"revision\":2,\"trackRevision\":2,\"active\":false,\"track\":null}\n\n") &&
        !log.back().document && log.back().key.empty());
    CHECK(parser.push("event: playback\ndata: garbage\n\n: heartbeat\n\n") && log.size()==8);
    CHECK(!parser.push(string(4*1024*1024+1,'a')));
    return true;
}
bool storage() {
    SpwAccess auth;auth.token=L"fixture_for_local_tests_876";auth.port=1023;
    CHECK(!auth.valid());auth.port=48120;
    CHECK(auth.valid());auth.token+=L"\r\n";CHECK(!auth.valid());auth.token.resize(auth.token.size()-2);
    auto dir=exe_path().parent_path()/L"fixtures"/L"spw";
    CHECK(save_spw(dir,auth));
    SpwAccess next;
    CHECK(read_spw(dir,next) && next.port==auth.port && next.token==auth.token);
    CHECK(write_atomic(dir/L"spw.bin","broken synthetic fixture"));
    CHECK(!read_spw(dir,next) && next.token.empty());
    CHECK(forget_spw(dir) && !fs::exists(dir/L"spw.bin"));
    return true;
}
struct Socket {
    SOCKET s;
    explicit Socket(SOCKET value):s(value){}
    ~Socket(){close();}
    void close(){if(s!=INVALID_SOCKET){closesocket(s);s=INVALID_SOCKET;}}
    bool listening() const {
        fd_set ready;FD_ZERO(&ready);FD_SET(s,&ready);
        timeval timeout{6,0};
        return select(0,&ready,nullptr,nullptr,&timeout)>0;
    }
    bool request_ok(int port) const {
        DWORD timeout=2500;setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<char*>(&timeout),sizeof(timeout));
        string header;
        char block[2048]{};
        while(header.find("\r\n\r\n")==string::npos && header.size()<8192) {
            int n=recv(s,block,sizeof(block),0);if(n<=0)return false;
            header.append(block,n);
        }
        auto line=lower(wide(header));
        return line.starts_with(L"get /v1/events http/1.1\r\n") &&
            line.find(L"\r\nhost: 127.0.0.1:"+std::to_wstring(port)+L"\r\n")!=line.npos &&
            header.find("Bearer Xmb_test_321\r\n")!=header.npos && line.find(L"cookie:")==line.npos;
    }
    bool send_all(string const& data) const {
        return send(s,data.data(),int(data.size()),0)==int(data.size());
    }
};
bool eventually(auto function) {
    auto end=ticks()+3000;
    while(ticks()<end){if(function())return true;Sleep(10);}
    return false;
}
bool transport() {
    Socket server(socket(AF_INET,SOCK_STREAM,IPPROTO_TCP));
    CHECK(server.s!=INVALID_SOCKET);
    sockaddr_in address{};address.sin_family=AF_INET;address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    CHECK(bind(server.s,reinterpret_cast<sockaddr*>(&address),sizeof(address))==0 && listen(server.s,1)==0);
    int length=sizeof(address);
    CHECK(getsockname(server.s,reinterpret_cast<sockaddr*>(&address),&length)==0);
    SpwAccess auth;auth.port=ntohs(address.sin_port);auth.token=L"Xmb_test_321";
    SpwClient client;client.start(auth);
    auto has=[&](wstring_view text){auto f=client.read();return f && f->status.find(text)!=f->status.npos;};
    CHECK(server.listening());
    Socket peer(accept(server.s,nullptr,nullptr));
    CHECK(peer.s!=INVALID_SOCKET && peer.request_ok(auth.port));
    const string head="HTTP/1.1 200 OK\r\nContent-Type: text/event-stream; charset=utf-8\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
    CHECK(peer.send_all(head+snapshot()+playback(1,1,"a",9)));
    CHECK(eventually([&]{auto f=client.read();return f && f->document && f->playbackRevision==9;}));
    peer.close();
    CHECK(eventually([&]{auto f=client.read();return f && !f->document && has(L"重试");}));
    CHECK(server.listening());
    Socket again(accept(server.s,nullptr,nullptr));
    CHECK(again.request_ok(auth.port) && again.send_all(head+snapshot()+playback(1,1,"a",1)));
    CHECK(eventually([&]{auto f=client.read();return f && f->document && f->playbackRevision==1;}));
    auto start=ticks();client.close();
    CHECK(!client.read() && ticks()-start<1000);again.close();
    client.start(auth);CHECK(server.listening());Socket refusal(accept(server.s,nullptr,nullptr));
    CHECK(refusal.request_ok(auth.port) && refusal.send_all("HTTP/1.1 401 Unauthorized\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"));
    CHECK(eventually([&]{return has(L"拒绝访问");}));client.close();refusal.close();
    client.start(auth);CHECK(server.listening());Socket redirect(accept(server.s,nullptr,nullptr));
    CHECK(redirect.request_ok(auth.port) && redirect.send_all("HTTP/1.1 302 Found\r\nLocation: /never-follow\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"));
    CHECK(eventually([&]{return has(L"拒绝重定向");}));client.close();
    return true;
}
}
int main() {
    Apartment apartment;
    WSADATA info{};
    if(WSAStartup(MAKEWORD(2,2),&info)!=0)return 2;
    const bool ok=events() && storage() && transport();
    WSACleanup();
    if(ok)std::printf("SPW Lyrics: %d checks, SPL/TTML, revisions, DPAPI and synthetic localhost SSE reconnect\n",passed);
    return ok?0:1;
}
