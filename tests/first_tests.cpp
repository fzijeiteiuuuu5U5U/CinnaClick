#include "../src/ClickPolicy.h"
#include <iostream>
#include <vector>
using namespace cinnaclick;
using Edge=ClickPolicy::Edge;
int main() {
    Context air{true,true,Hand::Other,1,{Hit::Idle}};
    Context target=air;
    target.hit={Hit::Ready,1,0,0,1000};
    Settings config;
    config.perfectHit=true;
    for(int scenario=0;scenario<9;++scenario){
        ClickPolicy p;
        p.enabled=true;
        auto settings=config;
        auto seen=target;
        if(scenario==1) settings.perfectHit=false;
        if(scenario==8) settings.anticipate=false;
        if(scenario==2) seen.hit.entryMs=0;
        if(scenario==3) seen.slot=2;
        if(scenario==4) seen.cursorHidden=false;
        p.physicalDown(100000,scenario==5?target:air,settings);
        if(p.update(108000,air,settings)!=Edge::Up) return 1;
        if(p.update(124999,seen,settings)!=Edge::None) return 2;
        auto edge=p.update(125000,seen,settings);
        if(scenario>=1 && scenario<=5){
            if(edge!=Edge::None)return 3;
            continue;
        }
        if(edge!=Edge::Down || !p.firstAdvanced())return 4;
        if(scenario==6)seen.hit.sequence++;
        if(scenario==7)seen.hit.entryMs++;
        edge=p.checkPress(edge,seen,settings);
        if(scenario==6 || scenario==7){
            if(edge!=Edge::None || p.emitted || p.assisted)return 5;
        }else{
            if(edge!=Edge::Down || p.emitted!=1)return 6;
            p.update(133000,seen,settings);
            if(p.update(150000,seen,settings)!=Edge::None)return 7;
            p.physicalUp();
            if(p.update(420000,seen,settings)!=Edge::None)return 8;
        }
    }
    auto latency=[&](unsigned seed,int contactMs,bool withEntry,bool smart=false){
        auto settings=config;
        settings.perfectHit=settings.anticipate=true;
        settings.smart.enabled=smart;
        settings.minCps=13;settings.maxCps=17;
        ClickPolicy policy;
        policy.seed(seed);
        policy.enabled=true;
        policy.physicalDown(0,air,settings);
        for(int ms=1;ms<contactMs+100;++ms){
            auto context=ms<contactMs?air:target;
            if(!withEntry)context.hit.entryMs=0; // historical Perfect Hit without the opening signal
            if(smart)context.hit.motion=ms<contactMs?SmartMotion::Unknown:SmartMotion::Allow;
            const auto edge=policy.update(ms*1000,context,settings);
            if(policy.checkPress(edge,context,settings)==Edge::Down && ms>=contactMs)
                return ms-contactMs;
        }
        return -1;
    };
    std::vector<int> on,off;
    for(unsigned seed=1;seed<=50;++seed){
        for(int contact=1;contact<=120;++contact){
            on.push_back(latency(seed,contact,true));
            off.push_back(latency(seed,contact,false));
            if(on.back()<0 || off.back()<on.back())return 9;
        }
    }
    std::sort(on.begin(),on.end());
    std::sort(off.begin(),off.end());
    std::cout<<"Acquisition to scheduled click (6000 paired trials, 1 ms polling): median with entry "
             <<on[on.size()/2]<<" ms, without "<<off[off.size()/2]<<" ms.\n";
    // Same 3 s pre-hold and CPS seed on both sides. No Minecraft input
    // is emitted here. Measure the first proposed click, not server damage.
    on.clear();off.clear();
    unsigned earlier=0;
    for(unsigned seed=1;seed<=50;++seed)for(int contact=3000;contact<3120;++contact) {
        const auto first=latency(seed,contact,true,true),normal=latency(seed,contact,false,true);
        if(first<0 || normal<first || first!=latency(seed,contact,true,false) ||
           normal!=latency(seed,contact,false,false))return 10;
        earlier+=first<normal;
        on.push_back(first);off.push_back(normal);
    }
    if(!earlier)return 11;
    std::sort(on.begin(),on.end());std::sort(off.begin(),off.end());
    std::cout<<"Smart ON, Perfect Hit 460 ms, 13-17 CPS, 6000 paired openings: "
             <<"median with/without entry "<<on[3000]<<"/"<<off[3000]<<" ms, p95 "<<on[5699]<<"/"<<off[5699]
             <<" ms, earlier "<<earlier<<", same "<<6000-earlier<<", later 0.\n";
    static_assert(HitWindow::AimUs==460000);
    std::cout<<"First Hit hold, slot, focus, stale data and final target check passed.\n";
}
