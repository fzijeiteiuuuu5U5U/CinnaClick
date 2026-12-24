#include "../src/ClickPolicy.h"
#include <iostream>
#include <vector>
#include <deque>
#include <string>
using namespace cinnaclick;
using Time=std::int64_t;
using Edge=ClickPolicy::Edge;
#define CHECK(x) do { if(!(x)){std::cerr<<"FAIL line "<<__LINE__<<": "<<#x<<"\n";return 1;} }while(0)
const Context air{true,true,Hand::Other,1,{Hit::Idle}};
static Settings config() {
    Settings s;
    s.minCps=13;s.maxCps=17;s.perfectHit=s.anticipate=s.smart.enabled=s.drag.enabled=true;
    return s;
}
static Context flash(Time start,Time now,unsigned seq=1) {
    auto c=air;
    c.hit={now-start<450000?Hit::Hurt:Hit::Lead,seq,1000+std::uint64_t(start/1000),
           start+460000,0,SmartMotion::Filter};
    return c;
}
static Edge next(ClickPolicy& p,Time t,Context c,const Settings& s) {
    return p.checkPress(p.update(t,c,s),c,s);
}
static std::vector<Time> freeRun(Settings s) {
    ClickPolicy p;p.enabled=true;p.seed(33);p.physicalDown(0,air,s);
    std::vector<Time> result{0};
    for(int i=0;i<42;++i) {
        const auto due=p.deadline(air,s);
        const auto e=next(p,due,air,s);
        if(e==Edge::Down)result.push_back(due);
        else if(e!=Edge::Up)return {};
    }
    return result;
}
struct Metrics {
    unsigned peak=0,limited=0;
    unsigned windows=0,covered=0,duplicates=0,clicks=0,stale=0;
    Time worst=0;
};
// Feed the same flash timestamps to both schedulers. No damage is inferred
// from a click. Count actual emitted edges, after the Smart Clicking check.
static void replay(Metrics& r,const std::vector<Time>& stamps,Settings s,unsigned seed,unsigned cap=0) {
    std::deque<Time> sent{0};
    ClickPolicy p;p.enabled=true;p.seed(seed);p.physicalDown(0,air,s);
    std::minstd_rand rng(seed);
    size_t i=0;Time prev=0;
    std::vector<int> counts(stamps.size());
    for(Time now=100;now<stamps.back()+499000;now+=std::uniform_int_distribution<int>(100,2000)(rng)) {
        while(i+1<stamps.size() && now>=stamps[i+1])++i;
        const auto elapsed=now-stamps[i];
        const auto c=elapsed>=0 && elapsed<500000?flash(stamps[i],now):air;
        if(p.checkPress(p.update(now,c,s),c,s,cap)!=Edge::Down)continue;
        const auto actual=now+(seed%13)*7;
        p.delivered(actual);
        while(!sent.empty() && actual-sent.front()>=1000000)sent.pop_front();
        sent.push_back(actual);
        r.peak=std::max(r.peak,unsigned(sent.size()));
        if(now-prev<25000)++r.stale;
        ++r.clicks;prev=now;
        if(elapsed>=450000 && elapsed<=470000) {
            ++counts[i];
            r.worst=std::max(r.worst,elapsed>=460000?elapsed-460000:460000-elapsed);
        }
    }
    r.limited+=unsigned(p.limited);
    for(int n:counts){++r.windows;r.covered+=n!=0;r.duplicates+=n>1;}
}
static void print(const char* type,const Metrics& r) {
    std::cout<<type<<" covered "<<r.covered<<"/"<<r.windows<<", duplicate windows "<<r.duplicates
             <<", short gaps "<<r.stale<<", max error in window "<<r.worst<<" us, clicks "<<r.clicks
             <<", limited "<<r.limited<<", peak "<<r.peak<<"\n";
}
int main(int argc,char** argv) {
    auto s=config();
    if(argc==2 && (std::string(argv[1])=="--trace" || std::string(argv[1])=="--cap")) {
        std::vector<Time> stamps;Time stamp;
        while(std::cin>>stamp)stamps.push_back(stamp*1000);
        CHECK(!stamps.empty() && std::is_sorted(stamps.begin(),stamps.end()));
        if(std::string(argv[1])=="--cap"){
            for(bool drag:{false,true})for(unsigned cap:{0u,15u,8u,5u,3u,2u}){
                s.drag={drag,40,8,250};Metrics m;
                replay(m,stamps,s,121,cap);
                std::cout<<"cap "<<cap<<" ";print(drag?"drag":"classic",m);
                CHECK(!cap || m.peak<=cap);
            }
            return 0;
        }
        for(bool drag:{false,true}) {
            Metrics m;s.drag.enabled=drag;
            replay(m,stamps,s,121);
            print(drag?"drag":"classic",m);
        }
        return 0;
    }
    CHECK(!Settings{}.drag.enabled);
    auto a=freeRun(s);CHECK(a.size()==22);
    for(size_t i=1;i<a.size();++i) {
        const auto dt=a[i]-a[i-1];
        if(i%6==0) CHECK(dt==250000);
        else CHECK(dt>=s.drag.gap() && dt<=31250);
    }
    auto other=s;other.minCps=other.maxCps=1;
    CHECK(freeRun(other)==a);
    other.drag.enabled=false;
    CHECK(freeRun(other)[1]==1000000);
    for(unsigned peak:{25u,36u,40u})for(unsigned len:{3u,6u,10u})for(unsigned pause:{70u,250u,450u}) {
        other.drag={true,peak,len,pause};
        const auto edges=freeRun(other);
        CHECK(edges.size()==22 && edges[len]-edges[len-1]==pause*1000);
    }
    ClickPolicy p;p.enabled=true;
    auto held=[&](){
        p.physicalDown(0,air,s);
        for(unsigned i=0;i<2*s.drag.length-1;++i)next(p,p.deadline(air,s),air,s);
        return p.deadline(air,s)-s.drag.pauseMs*1000;
    };
    auto target=air;target.hit={Hit::Ready,1,0,0,1234,SmartMotion::Allow};
    const auto last=held();
    CHECK(next(p,last+24999,target,s)==Edge::None);
    CHECK(next(p,last+25000,target,s)==Edge::Down && p.firstAdvanced());
    p.physicalUp(); CHECK(!p.deadline() && !p.ownsDown());
    for(int variant=0;variant<5;++variant) {
        auto c=air;const auto t=held();
        if(variant==0)c.slot=0;
        if(variant==1)c.cursorHidden=false;
        if(variant==2)c.gameFocused=false;
        if(variant==3)c.hand=Hand::Pickaxe;
        if(variant==4)p.physicalUp();
        CHECK(next(p,t+300000,c,s)==(variant==3?Edge::RestoreHold:Edge::None));
        CHECK(!p.deadline());p.physicalUp();
    }
    // Late timer wake-up skips a preparation, retaining the absolute deadline.
    p.physicalDown(0,air,s);next(p,8000,air,s);
    auto c=flash(0,447000);
    CHECK(next(p,447000,c,s)==Edge::None && p.deadline(c,s)==460000);
    c=flash(0,460000);
    const auto oldCount=p.emitted;
    const auto edge=p.update(460000,c,s);
    CHECK(edge==Edge::Down);
    CHECK(p.checkPress(edge,flash(0,460000,2),s)==Edge::None);
    CHECK(!p.ownsDown() && p.emitted==oldCount);
    CHECK(next(p,460000,c,s)==Edge::Down && p.emitted==oldCount+1);
    CHECK(next(p,461000,c,s)==Edge::None);
    p.physicalUp();
    // A missed ray may hold back a free-running press just before +460.
    // It may not advance one or supply a target. Re-entry gets a new epoch.
    for(bool smart:{true,false})for(unsigned cap:{0u,16u})for(Time gapStart:{29000,100000,200000,415000}){
        ClickPolicy fresh;fresh.enabled=true;
        auto cfg=config();cfg.drag={true,40,8,250};cfg.smart.enabled=smart;
        fresh.physicalDown(0,air,cfg);
        unsigned hits=0;
        const Time back=std::min<Time>(gapStart+250000,455000);
        for(Time now=500;now<=490000;now+=500){
            auto sample=flash(0,now,now<gapStart?1:2);
            if(now>=gapStart && now<back){
                sample=air;sample.hit.reserveUs=460000;
                CHECK(!sample.hit.timed() && !sample.hit.open(true));
            }
            auto edge=fresh.checkPress(fresh.update(now,sample,cfg),sample,cfg,cap);
            if(edge!=Edge::Down)continue;
            fresh.delivered(now);
            if(cap)CHECK(fresh.outputCps(now)<=cap);
            if(now>=435000 && now<460000)CHECK(false);
            if(now>=450000 && now<=470000) {CHECK(now==460000 && sample.hit.sequence==2);++hits;}
        }
        CHECK(hits==1);
    }
    // The switches and a stale observation must both disable alignment.
    for(int variant=0;variant<3;variant++){
        auto cfg=s;c=flash(0,10000);
        if(variant==0)cfg.anticipate=false;
        if(variant==1)cfg.perfectHit=false;
        if(variant==2)c.hit.onsetMs=0;
        p.physicalDown(0,air,cfg);next(p,8000,c,cfg);
        CHECK(p.deadline(c,cfg)<40000);
        p.physicalUp();
    }
    std::vector<Time> stamps;
    for(unsigned i=0;i<60;++i)stamps.push_back(30000+500000LL*i);
    Metrics classic,drag;
    for(unsigned seed=1;seed<=100;++seed){
        s.drag.enabled=false;replay(classic,stamps,s,seed);
        s.drag.enabled=true;replay(drag,stamps,s,seed);
    }
    print("classic",classic);print("drag",drag);
    CHECK(drag.covered==6000 && drag.duplicates==0 && drag.stale==0);
    Metrics limits;
    for(unsigned peak=25;peak<=40;++peak)for(unsigned length:{3u,10u})for(bool smart:{false,true}){
        s.smart.enabled=smart;s.drag={true,peak,length,450};
        replay(limits,stamps,s,peak+length);
    }
    print("limits",limits);
    CHECK(limits.covered==limits.windows && !limits.duplicates && !limits.stale);
    for(bool mode:{false,true}){
        s=config();s.drag={mode,40,8,250};
        Metrics base;replay(base,stamps,s,121);
        CHECK(!base.limited);
        print(mode?"40 CPS drag":"classic",base);
        for(unsigned cap=1;cap<=40;++cap)for(bool smart:{true,false}) {
            s.smart.enabled=smart;
            Metrics m;replay(m,stamps,s,121,cap);
            if(smart && (cap==3||cap==5||cap==15)){std::cout<<"cap "<<cap<<" ";print(mode?"drag":"classic",m);}
            CHECK(m.peak<=cap && !m.duplicates && !m.stale);
            if(smart && cap>=5)CHECK(m.covered==base.covered);
            if(mode && cap>=5)CHECK(m.covered==60);
        }
    }
    return 0;
}
