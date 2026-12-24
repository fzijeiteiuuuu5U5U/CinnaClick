#include "../src/ClickPolicy.h"
#include <iostream>
#include <deque>
using namespace cinnaclick;
using Time=std::int64_t;
using Edge=ClickPolicy::Edge;
#define CHECK(x) do { if(!(x)){std::cerr<<"FAIL line "<<__LINE__<<": "<<#x<<"\n";return 1;} }while(0)
const Context air{true,true,Hand::Other,1,{Hit::Idle}};
int main() {
    CpsLimiter limit;
    CHECK(limit.allows(0,1,false,0));
    limit.record(0);limit.record(100);
    CHECK(!limit.allows(999999,2,false,0) && limit.allows(1000000,2,false,0));
    CHECK(limit.count(1000099)==1 && limit.count(1000100)==0);
    CHECK(limit.allows(200,0,false,0));
    CHECK(!limit.allows(1000,3,true,0) && limit.allows(1000,3,false,0));
    CHECK(!limit.allows(2000,3,false,460000) && limit.allows(460000,3,false,460000));
    for(int i=0;i<100;++i)limit.record(2000000+i);
    CHECK(!limit.allows(2000100,40,false,0) && limit.count(3000099)==0);
    // Recorded 11:52:42 burst, relative to the hurt event. The old policy
    // spent all 16 slots by +412 ms and blocked +464, +515 and +541.
    CpsLimiter trace;
    const Time anchor=2000000;
    for(Time ms:{-450,-425,-175,-149,-122,-96,-70,-42,-14,29,279,305,332,360})
        trace.record(anchor+ms*1000);
    CHECK(trace.count(anchor+360000)==14);
    for(Time ms:{385,412,438})
        CHECK(!trace.allows(anchor+ms*1000,16,false,0,true,false,true,true));
    CHECK(!trace.allows(anchor+431500,16,false,anchor+460000,true,false,true));
    CHECK(trace.allows(anchor+460000,16,false,anchor+460000,true,false,true));
    trace.record(anchor+460000);
    CHECK(!trace.allows(anchor+487000,16,false,anchor+460000,true,false,true));
    CHECK(trace.allows(anchor+515000,16,false,0,true,true,true));
    trace.record(anchor+515000);
    CHECK(!trace.allows(anchor+541000,16,false,0,true,true,true));
    CHECK(trace.count(anchor+541000)==16);
    ClickPolicy p;p.enabled=true;
    Settings cfg;cfg.minCps=cfg.maxCps=40;
    const auto run=[&](Time now,Context c,unsigned cap){
        const auto edge=p.checkPress(p.update(now,c,cfg),c,cfg,cap);
        if(edge==Edge::Down)p.delivered(now);
        return edge;
    };
    p.physicalDown(0,air,cfg);CHECK(run(8000,air,1)==Edge::Up);
    CHECK(run(25000,air,1)==Edge::None && !p.ownsDown() && p.limited==1 && !p.emitted);
    CHECK(run(32000,air,1)==Edge::None);
    p.physicalUp();p.cancel();
    p.physicalDown(300000,air,cfg);
    CHECK(p.outputCps(300000)==2 && run(308000,air,1)==Edge::Up);
    CHECK(run(1000000,air,1)==Edge::None && run(1300000,air,1)==Edge::Down);
    CHECK(p.ownsDown() && run(1308000,air,1)==Edge::Up);
    p.physicalUp();
    // Air repeats exhausting the ceiling must leave the opening available.
    cfg.perfectHit=true;
    p.physicalDown(3000000,air,cfg);CHECK(run(3008000,air,3)==Edge::Up);
    CHECK(run(3025000,air,3)==Edge::Down && run(3033000,air,3)==Edge::Up);
    CHECK(run(3050000,air,3)==Edge::None);
    auto target=air;target.hit={Hit::Ready,1,0,0,1234,SmartMotion::Allow};
    CHECK(run(3051000,target,3)==Edge::Down && p.firstAdvanced());
    CHECK(run(3059000,target,3)==Edge::Up && run(3076000,target,3)==Edge::None);
    CHECK(!p.ownsDown() && p.outputCps(3076000)==3);
    // Vary target arrival across bursts, pauses and budget exhaustion.
    // Require an opening and a recovery after a 70 ms feedback delay.
    for(bool drag:{false,true})for(unsigned cap:{5u,8u,15u})for(Time start=100000;start<=1900000;start+=17000){
        ClickPolicy duel;duel.enabled=true;
        auto s=cfg;s.drag={drag,40,8,250};s.smart.enabled=true;
        duel.physicalDown(0,air,s);
        Time first=0,flash=0;
        bool covered=false;
        for(Time now=500;now<=start+600000;now+=500) {
            auto c=now<start?air:target;
            if(first && now>=flash)c.hit={now-flash<450000?Hit::Hurt:Hit::Lead,1,1234,flash+460000,0,SmartMotion::Filter};
            const auto edge=duel.checkPress(duel.update(now,c,s),c,s,cap);
            if(edge!=Edge::Down)continue;
            duel.delivered(now);
            CHECK(duel.outputCps(now)<=cap);
            if(now>=start && !first){first=now;flash=first+70000;}
            else if(first && now>=flash+450000 && now<=flash+470000)covered=true;
        }
        CHECK(first && first-start<=25000);
        if(drag)CHECK(covered);
    }
    for(bool drag:{false,true})for(unsigned cap=1;cap<=40;++cap) {
        ClickPolicy q;q.enabled=true;
        cfg.perfectHit=false;cfg.drag={drag,40,8,250};
        std::deque<Time> sent{0};
        q.physicalDown(0,air,cfg);
        for(Time now=100;now<6000000;now+=500) {
            const auto e=q.checkPress(q.update(now,air,cfg),air,cfg,cap);
            if(e!=Edge::Down)continue;
            const auto actual=now+now%113;
            q.delivered(actual);
            while(!sent.empty() && actual-sent.front()>=1000000)sent.pop_front();
            sent.push_back(actual);
            CHECK(sent.size()<=cap && q.outputCps(actual)==sent.size());
        }
        CHECK(q.emitted>0);
    }
    std::cout<<"PASS: sliding second, re-press, recovery, opening and all limits in both modes.\n";
    return 0;
}
