#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "../src/CombatLog.h"
#include <sstream>
using namespace cinnaclick;
using namespace cinnaclick::combat;
#define CHECK(x) do { if(!(x)){std::printf("FAIL line %d: %s\n",__LINE__,#x);return 1;} } while(0)
int main(int argc,char** argv) {
    if(argc==2 && std::string(argv[1])=="--live") {
        wchar_t local[32768]{};
        if(!GetEnvironmentVariableW(L"LOCALAPPDATA",local,32768))return 1;
        Batch b;
        CHECK(readBatch(std::wstring(local)+L"\\Cinnabar\\mods\\CinnaClickHit.settings.json",b));
        CHECK(b.ready && b.stamp+9500>utcMs());
        std::puts("PASS: live combat feed, synchronized and fresh.");
        return 0;
    }
    const auto json=R"({"hit":2,"seq":1,"ms":100000,"log":[123,1,1,99200,1,1,255,177,2,99300,2,1,0,178,3,99600,3,0,0,179,4,99900,1,2,185,180]})";
    Batch b;
    CHECK(Batch::parse(json,b) && b.events.size()==4 && b.ready);
    CHECK(HitSample::decode(HitSample::parse(std::string_view(json,80)),0,HitSample::epochDelta+100000).open(false));
    std::ostringstream out;
    Ledger ledger(out);
    ledger.input({99100,"start",1,13,17,true,true});
    ledger.input({99500});
    ledger.input({99800,"start",1,13,17,false,true});
    ledger.observe(b,100010);
    auto first=out.str();
    CHECK(first.find("99200;1;attack;1;1;1;13;17;1;255;0;177;")!=std::string::npos);
    CHECK(first.find("99300;1;hurt_target;1;1;")!=std::string::npos);
    CHECK(first.find("99600;")==std::string::npos);
    CHECK(first.find("99900;2;attack;0;1;")!=std::string::npos);
    ledger.observe(b,100011);
    CHECK(first==out.str());
    CHECK(Batch::parse(R"({"hit":0,"seq":0,"ms":100100,"log":[123,1,7,100050,3,0,0,194]})",b));
    ledger.observe(b,100111);
    CHECK(out.str().find(";gap;")!=std::string::npos);
    CHECK(out.str().find(";hurt_self;")!=std::string::npos);
    for(auto raw:{"",R"({"hit":2,"seq":1,"ms":100000,"log":[1,1,123]})",R"({"hit":0,"seq":0,"ms":1,"log":[1,1,1,12,1,1,1,1]})"})
        CHECK(!Batch::parse(raw,b));
    namespace fs=std::filesystem;
    const auto dir=fs::temp_directory_path()/(L"CinnaClickJournalTest"+std::to_wstring(GetCurrentProcessId()));
    CHECK(fs::create_directory(dir));
    Journal log;
    log.start(dir,(dir/L"missing.json").wstring());
    Settings left;left.perfectHit=true;
    Context c{true,true,Hand::Other,1,{Hit::Lead,1}};
    log.sync(false,c,left);
    log.click(0,true,c,left,left);
    log.sync(true,c,left);
    // Mirror an asynchronous snapshot from the real companion protocol.
    const auto now=utcMs();
    const auto mod=dir/L"missing.json";
    {
        std::ofstream out(mod);
        out<<"{\"hit\":2,\"seq\":1,\"ms\":"<<now<<",\"log\":["<<now<<",1,1,"<<now
           <<",1,2,248,112,2,"<<now<<",2,2,0,113]}";
    }
    for(unsigned i=0;i<100 && !log.receiving;++i) Sleep(10);
    CHECK(log.receiving);
    Sleep(100);
    log.click(0,true,c,left,left);
    log.click(0,false,c,left,left,16300);
    log.click(0,false,c,left,left,21000,false,true);
    log.click(1,false,c,left,left);
    log.close();
    left.perfectHit=false;left.smart.enabled=true;left.drag.enabled=true;
    log.sync(true,c,left,15);
    log.filtered(c,left);
    log.limited(0,c,left);
    log.limited(1,c,left);
    for(int i=0;i<2000;++i) log.click(0,false,c,left,left);
    log.holdRelease(left);
    c.cursorHidden=false;log.sync(true,c,left);log.click(0,true,c,left,left);
    log.finish();
    CHECK(!log.lost.load() && !log.failed.load());
    std::ifstream csv(log.path());
    std::string row;int lines=0,press=0,advanced=0,repeated=0,attack=0,hurt=0,filtered=0,opening=0;
    int capped=0;
    while(std::getline(csv,row)){
        ++lines;
        if(row.find("_limited;")!=std::string::npos && row.find(";1;36;6;250;15")!=std::string::npos)++capped;
        if(row.find(";left_first;1;1;1;12;12;0;0;21000;0;3;1;")!=std::string::npos)++opening;
        if(row.find(";left_repeat;0;")!=std::string::npos)CHECK(row.find(";0;0;0;0;3;0;1;100;")!=std::string::npos);
        if(row.find(";smart_filtered;")!=std::string::npos && row.find(";1;100;2;3;9;10;10;10;0")!=std::string::npos)++filtered;
        if(row.find(";attack;1;")!=std::string::npos)++attack;
        if(row.find(";hurt_target;1;")!=std::string::npos)++hurt;
        if(row.find(";left_press;")!=std::string::npos)++press;
        if(row.find(";left_lead;1;1;1;12;12;0;0;16300;0;3")!=std::string::npos)++advanced;
        if(row.find(";left_repeat;0;")!=std::string::npos && row.find(";1;36;6;250")!=std::string::npos)++repeated;
    }
    csv.close();fs::remove(log.path());fs::remove(mod);fs::remove(dir);
    CHECK(lines==2015 && capped==2 && filtered==1 && opening==1 && press==1 && advanced==1 && repeated==2000 && attack==1 && hurt==1);
    std::puts("PASS: snapshot parser, duplicate batches, time-bound mode changes, gaps, async CSV and inactive gates.");
    return 0;
}
