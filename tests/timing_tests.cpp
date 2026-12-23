#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "../src/HandMonitor.h"
#include <cstdio>
#include <vector>
#include <fstream>
#include <sstream>
#include <cstdlib>

using namespace cinnaclick;
using Edge=ClickPolicy::Edge;
using Time=std::int64_t;
#define CHECK(test) do{ if(!(test)){std::printf("FAIL line %d: %s\n",__LINE__,#test);return 1;} }while(0)
static Context target(Time now) {
    return {true,true,Hand::Other,1,{now<450000?Hit::Hurt:Hit::Lead,7,10000,460000}};
}
struct Result { Time closest=-1;unsigned prep=0,lead=0;bool valid=true; };
static Result simulate(unsigned seed,Time first,Time lag,bool enabled,bool legacy=false){
    Settings cfg;cfg.minCps=13;cfg.maxCps=17;cfg.perfectHit=true;cfg.anticipate=enabled;
    auto make=[&](Time now){
        auto ctx=target(now);
        if(legacy){ctx.hit.onsetMs=0;ctx.hit.targetUs=0;}
        return ctx;
    };
    ClickPolicy c;c.seed(seed);c.toggle(make(first));c.physicalDown(first,make(first),cfg);
    Result r;
    Time prev=first;
    while(true) {
        const auto due=c.deadline(make(prev),cfg);
        if(due<=prev || due>prev+77000){r.valid=false;break;}
        auto now=due+lag;
        // A newly published legacy lead may shorten the timer on this frame.
        if(legacy && prev<450000 && now>=450000){
            now=std::min(now,std::max<Time>(450000,c.deadline(make(450000),cfg))+lag);
        }
        if(now>=500000)break;
        auto ctx=make(now);
        const auto e=c.checkPress(c.update(now,ctx,cfg),ctx,cfg);
        if(e==Edge::Down) {
            if(now-prev<50000 || now>prev+77000+lag) r.valid=false;
            if(r.closest<0 || std::abs(now-460000)<std::abs(r.closest-460000))r.closest=now;
            if(c.advancedUs()) {
                if(c.preparing())++r.prep;else ++r.lead;
            }
            prev=now;
        }else if(e==Edge::Up) {
            // The previous DOWN remains the origin for the minimum period.
            if(now<prev+2000){r.valid=false;break;}
            if(c.deadline(ctx,cfg)<=now){r.valid=false;break;}
        }else {r.valid=false;break;}
    }
    return r;
}
int main(int argc,char** argv){
    const auto json=R"({"hit":1,"seq":7,"ms":10370,"start":10000,"log":[10,1]})";
    std::uint64_t onset=0;
    const auto sample=HitSample::parse(json,&onset);
    CHECK(sample && onset==10000);
    const auto base=HitSample::epochDelta+10000;
    auto ctx=target(400000);
    ctx.hit=HitSample::timed(sample,onset,0,(base+400)*1000,400000);
    CHECK(ctx.hit.targetUs==460000 && ctx.hit.timed());
    CHECK(!HitSample::timed(sample,onset,0,(base+500)*1000,500000).timed());
    CHECK(!HitSample::parse(R"({"hit":1,"seq":7,"ms":10370,"start":10371,"log":[10,1]})"));
    CHECK(!HitSample::parse(R"({"hit":2,"seq":7,"ms":10370,"start":10000,"log":[10,1]})"));
    CHECK(!HitSample::timed(sample,onset,base+1,(base+400)*1000,400000).timed());
    Settings s;s.perfectHit=true;s.minCps=s.maxCps=15;
    ClickPolicy c;c.toggle(ctx);c.physicalDown(370000,ctx,s);
    CHECK(c.update(378000,ctx,s)==Edge::Up);
    CHECK(c.deadline(ctx,s)==420000);
    const auto initial=c.deadline();
    auto reset=ctx;reset.hit.onsetMs+=50;reset.hit.targetUs+=50000;
    CHECK(c.checkPress(c.update(420000,ctx,s),reset,s)==Edge::None);
    CHECK(c.deadline()==initial && c.assisted==0 && !c.ownsDown());
    CHECK(c.checkPress(c.update(420000,ctx,s),ctx,s)==Edge::Down && c.preparing());
    CHECK(c.update(428000,ctx,s)==Edge::Up);
    auto lead=target(470000);
    CHECK(c.deadline(lead,s)==470000);
    CHECK(c.checkPress(c.update(470000,lead,s),lead,s)==Edge::Down && !c.preparing());
    c.physicalUp();
    CHECK(c.update(480000,lead,s)==Edge::None);
    c.physicalDown(390000,ctx,s);c.update(398000,ctx,s);
    CHECK(c.deadline(ctx,s)==456666); // a natural press already fits
    s.anticipate=false;
    CHECK(c.deadline(lead,s)==456666);
    s.anticipate=true;s.minCps=s.maxCps=25;
    c.physicalDown(400000,ctx,s);c.update(408000,ctx,s);
    CHECK(c.deadline(ctx,s)==440000);
    for(Time lag:{0,500,2000}){
        unsigned prior=0,actual=0,prepared=0;
        for(unsigned i=1;i<=2000;++i){
            const auto t=180000+(i*7907)%80000;
            const auto a=simulate(i*37,t,lag,true,true),b=simulate(i*37,t,lag,true),off=simulate(i*37,t,lag,false);
            CHECK(a.valid && b.valid && off.valid && !off.prep && !off.lead && b.lead<=1);
            prior+=a.closest>=450000 && a.closest<480000;
            actual+=b.closest>=450000 && b.closest<480000;
            prepared+=b.prep;
        }
        std::printf("Synthetic lag=%lld us, clicks at [450,480) ms: %u -> %u of 2000, preparatory advances=%u\n",lag,prior,actual,prepared);
        CHECK(actual>prior);
    }
    if(argc==2){
        std::ifstream in(argv[1]);CHECK(in);
        std::string line;
        std::puts("observed_ms,predicted_us,prep,lead");
        while(std::getline(in,line)){
            std::istringstream input(line);
            int old=0,start=0;CHECK(input>>old>>start);
            std::vector<unsigned> rates;
            unsigned rate;while(input>>rate)rates.push_back(rate);
            CHECK(!rates.empty());
            Settings cfg;cfg.minCps=13;cfg.maxCps=17;
            unsigned seed=1;
            for(;seed<500000;++seed) {
                ClickPolicy p;p.seed(seed);
                bool same=true;
                for(auto cps:rates) if(p.samplePeriod(cfg)!=p.interval(cps)){same=false;break;}
                if(same)break;
            }
            CHECK(seed<500000);
            const auto result=simulate(seed,start*1000,500,true);
            CHECK(result.valid);
            std::printf("%d,%lld,%u,%u\n",old,result.closest,result.prep,result.lead);
        }
    }
    return 0;
}
