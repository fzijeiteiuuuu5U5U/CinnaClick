#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "../src/HandMonitor.h"
#include <cstdio>

using namespace cinnaclick;
using Edge=ClickPolicy::Edge;
#define CHECK(test) do { if(!(test)){ std::printf("FAIL line %d: %s\n",__LINE__,#test);return 1; } } while(0)

int main() {
    const auto now=HitSample::epochDelta+123456;
    const auto ready=HitSample::parse(R"({"hit":2,"seq":8191,"ms":123456})");
    const auto lead=HitSample::parse(R"({"hit":3,"seq":1,"ms":123456})");
    CHECK(HitSample::decode(ready,now,now+179).sequence==8191);
    CHECK(!HitSample::decode(ready,now,now+180).open(true));
    CHECK(!HitSample::decode(ready,now+1,now+2).open(true));
    CHECK(!HitSample::decode(ready,0,now-1).open(true));
    CHECK(HitSample::decode(lead,0,now+49).open(true));
    CHECK(!HitSample::decode(lead,0,now+50).open(true));
    CHECK(!HitSample::decode(lead,0,now).open(false));
    std::uint64_t miss=0;
    const auto idle=HitSample::parse(R"({"hit":0,"seq":0,"ms":123456,"start":0,"entry":0,"smart":0,"reserve":123056,"log":[123,1]})",nullptr,nullptr,nullptr,&miss);
    CHECK(idle && miss==123056);
    const auto lost=HitSample::timed(idle,0,0,now*1000,1000000,miss);
    CHECK(lost.reserveUs==1060000 && !lost.timed() && !lost.open(true) && !lost.sequence && !lost.onsetMs);
    CHECK(!HitSample::timed(idle,0,0,(now+100)*1000,1100000,miss).reserveUs);
    CHECK(!HitSample::parse(R"({"hit":2,"seq":1,"ms":123456,"reserve":123056})"));
    CHECK(!HitSample::parse(R"({"hit":0,"seq":0,"ms":123456,"reserve":123457})"));
    for(auto invalid:{"",R"({"hit":9,"seq":1,"ms":123456})",R"({"hit":2,"seq":0,"ms":123456})",
        R"({"hit":2,"seq":8192,"ms":123456})",R"({"hit":2,"seq":1,"ms":123456}!)",
        R"({"hit":1,"seq":2,"ms":-1})",R"({"hit":2,"seq":1,"ms":281474976710656})"})
        CHECK(!HitSample::parse(invalid));

    Settings s;s.minCps=s.maxCps=10;s.perfectHit=true;
    Context clear{true,true,Hand::Other,1,{Hit::Ready,1}};
    Context flash=clear;flash.hit.signal=Hit::Hurt;
    Context early=clear;early.hit.signal=Hit::Lead;
    ClickPolicy c;c.toggle(clear);
    CHECK(c.update(50000,clear,s)==Edge::None);
    c.physicalDown(0,clear,s);
    CHECK(c.update(0,clear,s)==Edge::None);
    CHECK(c.update(8000,clear,s)==Edge::Up);
    CHECK(c.deadline(clear,s)==50000 && c.deadline(flash,s)==100000);
    CHECK(c.update(49999,clear,s)==Edge::None);
    CHECK(c.checkPress(c.update(50000,clear,s),clear,s)==Edge::Down);
    CHECK(c.advancedUs()==50000);
    CHECK(c.emitted==1 && c.assisted==1);
    for(unsigned i=0;i<200;++i) CHECK(c.update(50000,clear,s)==Edge::None);
    CHECK(c.update(58000,flash,s)==Edge::Up);
    CHECK(c.update(100000,flash,s)==Edge::None);
    CHECK(c.update(150000,flash,s)==Edge::Down);
    CHECK(c.advancedUs()==0);
    CHECK(c.assisted==1 && c.emitted==2);
    CHECK(c.update(158000,flash,s)==Edge::Up);
    s.anticipate=false;
    CHECK(c.update(200000,early,s)==Edge::None);
    s.anticipate=true;
    auto target2=clear;target2.hit.sequence++;
    CHECK(c.checkPress(c.update(200000,early,s),target2,s)==Edge::None);
    CHECK(c.deadline()==250000 && !c.ownsDown() && c.emitted==2 && c.assisted==1);
    CHECK(c.checkPress(c.update(201000,early,s),flash,s)==Edge::None);
    CHECK(c.checkPress(c.update(202000,early,s),early,s)==Edge::Down);
    CHECK(c.assisted==2 && c.emitted==3);
    c.physicalUp();
    CHECK(c.update(9999999,clear,s)==Edge::None);
    for(auto state:{Hit::Idle,Hit::Hurt,Hit::Blocked,Hit::Unavailable}) {
        auto other=clear;other.hit={state,0};
        c.physicalDown(0,other,s);
        CHECK(c.update(8000,other,s)==Edge::Up);
        CHECK(c.update(50000,other,s)==Edge::None);
        CHECK(c.update(100000,other,s)==Edge::Down);
    }
    for(unsigned i=0;i<5;++i) {
        auto other=clear;Settings cfg=s;
        if(!i) other.gameFocused=false;
        if(i==1) other.hand=Hand::Pickaxe;
        if(i==2) other.cursorHidden=false;
        if(i==3) cfg.slots=slotBit(2);
        if(i==4) cfg.perfectHit=false;
        c.physicalDown(0,other,cfg);
        c.update(8000,other,cfg);
        CHECK(c.update(50000,other,cfg)==Edge::None);
    }
    // A due native repetition gets priority even in an eligible window.
    for(unsigned rate:{20u,25u,40u}) {
        s.minCps=s.maxCps=rate;
        c.physicalDown(0,clear,s);
        CHECK(c.update(8000,clear,s)==Edge::Up);
        CHECK(c.update(ClickPolicy::interval(rate),clear,s)==Edge::Down);
        CHECK(c.assisted==2);
    }
    // Test a held 13-17 CPS configuration with the observer on the left only.
    s.minCps=13;s.maxCps=17;
    Settings right=s;right.perfectHit=false;
    ClickPolicy a,b;a.toggle(clear);b.toggle(clear);
    a.physicalDown(0,clear,s);b.physicalDown(0,clear,right);
    CHECK(a.update(8000,clear,s)==Edge::Up && b.update(8000,clear,right)==Edge::Up);
    CHECK(a.update(50000,clear,s)==Edge::Down && b.update(50000,clear,right)==Edge::None);
    CHECK(a.assisted==1 && !b.assisted);
    a.update(58000,flash,s);
    CHECK(a.deadline(flash,s)>=50000+ClickPolicy::interval(17));
    CHECK(a.deadline(flash,s)<=50000+ClickPolicy::interval(13));
    CHECK(a.update(100000,flash,s)==Edge::None);
    // Simulate 600 ticks including a frame stall and a low base rate.
    ClickPolicy p;p.toggle(clear);s.minCps=s.maxCps=2;p.physicalDown(0,clear,s);
    for(int tick=0;tick<600;++tick) {
        auto active=(tick%10==9)?early:flash;
        auto t=tick*50000;
        auto edge=p.update(t,active,s);
        CHECK((edge==Edge::Down)==(tick%10==9));
        if(edge==Edge::Down) CHECK(p.checkPress(edge,active,s)==edge);
        CHECK(p.update(t,active,s)==Edge::None);
        p.update(t+8000,active,s);
    }
    CHECK(p.emitted==60 && p.assisted==1);
    CHECK(p.update(40000000,clear,s)==Edge::Down && p.update(40000001,clear,s)==Edge::None);
    std::puts("PASS: hit phases, TTL, 600 ticks, hold, deduplication, priority and rollback.");
    return 0;
}
