#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "../src/HandMonitor.h"
#include <cstdio>
#include <vector>
#include <string_view>
using namespace cinnaclick;
using Time=std::int64_t;
using Edge=ClickPolicy::Edge;
#define CHECK(test) do{ if(!(test)){std::printf("FAIL line %d: %s\n",__LINE__,#test);return 1;} }while(0)

struct Replay {
    std::vector<Time> downs;
    unsigned skipped=0,ups=0;
    bool valid=true;
};
static Replay replay(unsigned seed,bool smart,SmartMotion motion=SmartMotion::Filter) {
    Settings s;s.minCps=13;s.maxCps=17;s.perfectHit=s.anticipate=true;s.smart.enabled=smart;
    Context c{true,true,Hand::Other,1,{Hit::Ready,1}};
    ClickPolicy p;p.seed(seed);p.enabled=true;p.physicalDown(0,c,s);
    Time last=0;
    Replay result;
    for(;;) {
        const auto due=p.deadline(c,s);
        if(due<=last || due-last>77000) {result.valid=false;break;}
        if(due>=30000000) break;
        // A fresh hit every 500 ms. Wake on the same phase changes as the monitor.
        const auto pos=last%500000;
        last=std::min(due,last-pos+(pos<450000?450000:500000));
        const auto flash=last/500000*500000;
        c.hit={last-flash<450000?Hit::Hurt:Hit::Lead,1,10000+std::uint64_t(flash/1000),
               flash+460000,0,motion};
        const auto before=p.filtered;
        const auto e=p.checkPress(p.update(last,c,s),c,s);
        if(e==Edge::Down) result.downs.push_back(last);
        else if(e==Edge::Up) ++result.ups;
        if(before!=p.filtered && (e!=Edge::None || p.ownsDown())) result.valid=false;
    }
    result.skipped=unsigned(p.filtered);
    if(p.emitted!=result.downs.size() || result.ups!=result.downs.size()+1-unsigned(p.ownsDown())) result.valid=false;
    p.physicalUp();
    if(p.update(30000000,c,s)!=Edge::None || p.deadline()) result.valid=false;
    return result;
}

int main(int argc,char** argv) {
    const bool reference=argc==2 && std::string_view(argv[1])=="--reference";
    SmartSettings s;s.enabled=true;
    for(unsigned lo=0;lo<=10;++lo) for(unsigned hi=lo;hi<=10;++hi)
    for(unsigned chance:{0u,100u}) for(bool reject:{false,true}) {
        s.start={lo,lo};s.end={hi,hi};s.chance=chance;
        SmartClicking gate;gate.begin(0,s);
        for(unsigned t=0;t<=10;++t) {
            const bool actual=gate.filter(1000000+50000*t,s,1,1000,50000*t,reject?SmartMotion::Filter:SmartMotion::Allow);
            CHECK(actual==(reject && chance && 10-t>lo && 10-t<=hi));
            if(reference) std::putchar(actual?'1':'0');
        }
    }
    if(reference){std::putchar('\n');return 0;}
    CHECK(SmartClicking::hurtAt(-1)==0 && SmartClicking::hurtAt(49999)==10);
    CHECK(SmartClicking::hurtAt(50000)==9 && SmartClicking::hurtAt(499999)==1 && !SmartClicking::hurtAt(500000));
    s=SmartSettings{};s.enabled=true;s.start={3,3};s.end={9,9};
    SmartClicking gate;gate.begin(0,s);
    CHECK(!gate.filter(100000,s,7,0,100000,SmartMotion::Filter));
    CHECK(!gate.filter(100000,s,7,1,100000,SmartMotion::Legacy));
    CHECK(!gate.filter(100000,s,7,1,100000,SmartMotion::Blocked));
    CHECK(!gate.filter(100000,s,7,1,100000,SmartMotion::Unknown));
    CHECK(gate.filter(100000,s,7,1,100000,SmartMotion::Filter));
    CHECK(!gate.filter(100001,s,8,0,100001,SmartMotion::Filter));
    s.duration={2,2};gate.begin(0,s);
    CHECK(gate.filter(100000,s,7,1,100000,SmartMotion::Filter));
    CHECK(!gate.filter(150000,s,7,1,150000,SmartMotion::Filter));
    CHECK(gate.filter(200000,s,7,1,200000,SmartMotion::Filter));
    // Sampling is per onset, never per click.
    s.duration={10,10};s.chance=50;gate.begin(0,s);
    unsigned selected=0;
    for(unsigned i=1;i<=200;++i) {
        const Time now=1000000*i;
        const bool block=gate.filter(now,s,7,i,100000,SmartMotion::Filter);
        selected+=block;
        for(int k=1;k<=4;++k) CHECK(gate.filter(now+k*50000,s,7,i,100000+k*50000,SmartMotion::Filter)==block);
    }
    CHECK(selected>60 && selected<140);
    // A long gap after a passed attack in early recovery arms the adaptive
    // tail. Only the same target can carry that state to the next click.
    for(bool adaptive:{false,true}) {
        SmartClicking state;
        s=SmartSettings{};s.enabled=true;s.adaptive=adaptive;
        state.begin(0,s);
        CHECK(!state.filter(100000,s,7,10,100000,SmartMotion::Allow));
        state.begin(730000,s);
        CHECK(!state.filter(800000,s,7,0,0,SmartMotion::Allow));
        CHECK(state.filter(1200000,s,7,11,410000,SmartMotion::Filter)==adaptive);
        CHECK(!state.filter(1260000,s,8,11,470000,SmartMotion::Filter));
    }
    SmartMotion motion{};std::uint64_t onset=0;
    const auto sample=R"({"hit":1,"seq":4,"ms":10100,"start":10000,"entry":0,"smart":2,"log":[123,1]})";
    auto bits=HitSample::parse(sample,&onset,nullptr,&motion);
    CHECK(bits && onset==10000 && motion==SmartMotion::Filter);
    CHECK(!HitSample::parse(R"({"hit":1,"seq":4,"ms":10100,"smart":4})"));
    CHECK(HitSample::parse(R"({"hit":1,"seq":4,"ms":10100})",nullptr,nullptr,&motion) && motion==SmartMotion::Legacy);
    unsigned total=0,skipped=0,aimed=0;
    for(unsigned seed=1;seed<=100;++seed) {
        const auto baseline=replay(seed,false),trial=replay(seed,true),moving=replay(seed,true,SmartMotion::Allow);
        CHECK(baseline.valid && trial.valid && moving.valid);
        CHECK(moving.downs==baseline.downs && moving.skipped==0);
        CHECK(trial.skipped>0 && trial.skipped+trial.downs.size()==baseline.downs.size());
        for(Time instant:baseline.downs) {
            const auto time=instant%500000;
            const bool kept=std::binary_search(trial.downs.begin(),trial.downs.end(),instant);
            if(time>=400000) CHECK(kept);
            if(time>=450000 && time<=470000) ++aimed;
            if(time>=50000 && time<350000) CHECK(!kept);
        }
        total+=unsigned(baseline.downs.size());skipped+=trial.skipped;
    }
    std::printf("100 synthetic 30s holds: %u proposals, %u filtered, %u in 450-470 ms retained.\n",total,skipped,aimed);
    return 0;
}
