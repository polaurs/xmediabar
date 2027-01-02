#include "app.hpp"
#include "clock_restart.hpp"
#include <cstdio>

// Exercise the real preference, UI and renderer hooks without App::start,
// user windows, browser requests or a connection to any media provider.
using namespace mb;
static int checks=0;
#define CHECK(c) do { ++checks; if(!(c)) { std::fprintf(stderr,"diagnostic UI test %d: %s\n",__LINE__,#c);return 1; } } while(0)
int main() {
    App app;
    restart::Ticket ticket;
    ticket.clock.at=12000;ticket.clock.position=123456;
    ticket.player={456,987654321};ticket.saved={12100,11100};
    CHECK(ticket.accepts(ticket.player,{15100,14100}));
    CHECK(!ticket.accepts({457,987654321},{15100,14100}));
    CHECK(!ticket.accepts({456,987654322},{15100,14100}));
    CHECK(!ticket.accepts(ticket.player,{12101,11000}));
    CHECK(!ticket.accepts(ticket.player,{50000,13000}));
    CHECK(!ticket.accepts(ticket.player,{132001,131001}));
    auto root=exe_path().parent_path()/(L"diag-ui-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(ticks()));
    CHECK(!fs::exists(root));
    app.prefs.root=root;app.prefs.set(L"desktop",0);
    app.track.title=L"PrivateTitle";app.track.source=L"smtc/PrivateSource";
    app.track.player=L"网易云音乐";app.track.duration=205000;app.track.playing=true;
    app.track.localClock=true;app.track.uncertainStart=true;
    CHECK(app.get(L"canAlign") && app.text(L"clockAction").find(L"起点未知")!=wstring::npos);
    app.track.uncertainStart=false;app.track.anchor=ClockAnchor::Restart;
    CHECK(app.text(L"clockAction").find(L"接续")!=wstring::npos);
    app.track.caps=Seek;CHECK(!app.get(L"canAlign"));app.track.caps=0;
    app.identity=app.track.identity();app.position=103400;app.row=1;app.lyricTime=103200;
    auto lyrics=make_shared<LyricResult>();
    lyrics->doc.identity=app.identity;
    lyrics->doc.lines.push_back({0,99000,L"PrivateLyrics",{}, {},{}});
    lyrics->doc.lines.push_back({99000,108000,L"PrivateSecond",{}, {},{}});
    app.lyrics=lyrics;
    app.set(L"page",8);app.set(L"subPage",3);
    app.configure_diagnostics();
    app.command(L"diagMark",0,Settings);
    CHECK(!app.diagnostics.enabled() && app.reports.files.empty() && !fs::exists(root));
    app.set(L"telemetry",1);
    CHECK(app.diagnostics.enabled() && app.prefs.options().diagnostics && app.get(L"telemetry"));
    app.diagnostic_tick(1);
    CHECK(!fs::exists(root/L"diagnostics") && app.get(L"diagCount")==0);
    app.command(L"diagMark",0,Bar);
    CHECK(app.manualReport);
    auto limit=ticks()+3000;
    while(app.manualReport && ticks()<limit){Sleep(1);app.diagnostic_tick(0);}
    CHECK(app.get(L"diagCount")==1 && app.text(L"diagTitle")==diag::label(diag::Fault::LyricMismatch));
    auto selected=app.target(L"diagExport",0);
    auto first=diag::read(root,app.reports.files.front());
    CHECK(first.find("Private")==string::npos && first.find("103400 205000 103200 1 1")!=string::npos);
    app.drawStart=ticks()-151;
    app.present(Bar,true);
    CHECK(app.diagnostics.result(true).value_or(false));
    app.drawStart=ticks();
    app.present(Panel,false);
    CHECK(app.diagnostics.result(true).value_or(false));
    app.diagnostic_tick(375);
    CHECK(app.diagnostics.result(true).value_or(false));
    app.refresh_reports();
    CHECK(app.get(L"diagCount")==4 && app.target(L"diagExport",0)!=selected);
    CHECK(app.reports.files[0].reason==diag::Fault::UiStall);
    CHECK(app.reports.files[1].reason==diag::Fault::DrawFailed);
    CHECK(app.reports.files[2].reason==diag::Fault::SlowFrame);
    for(int i=0;i<5;++i)app.command(L"diagPage",1,Settings);
    CHECK(app.get(L"diagIndex")==3 && app.target(L"diagExport",0)==selected);
    app.set(L"telemetry",0);
    CHECK(!app.diagnostics.enabled() && !app.get(L"telemetry") && !app.prefs.options().diagnostics);
    app.command(L"diagMark",0,Settings);
    CHECK(diag::list(root).files.size()==4);
    Preferences reloaded;reloaded.root=root;reloaded.load();
    CHECK(!reloaded.get(L"telemetry") && !reloaded.options().diagnostics);
    app.demo=true;
    app.set(L"telemetry",1);app.refresh_reports();
    CHECK(!app.diagnostics.enabled() && !app.get(L"telemetry") && !app.get(L"diagCount"));
    CHECK(diag::clear(root) && diag::list(root).files.empty());
    fs::remove(root/L"settings.json");fs::remove(root/L"diagnostics");fs::remove(root);
    std::printf("Local diagnostic UI: %d checks passed (consent, manual marker, UI timing, selection, disable, demo)\n",checks);
    return 0;
}
