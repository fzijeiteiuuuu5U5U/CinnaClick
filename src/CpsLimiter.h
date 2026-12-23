#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

namespace cinnaclick {
struct LimiterSettings {
    bool enabled=false;
    unsigned maximum=15;
    unsigned cap() const { return enabled?std::clamp(maximum,1u,40u):0u; }
};

// Each button keeps its own history even across releases and mode switches.
// The newest 40 timestamps suffice for every supported threshold.
class CpsLimiter {
    using Time=std::int64_t;
    static constexpr Time Second=1000000;
    std::array<Time,40> stamps_{};
    unsigned head_=0,size_=0;
public:
    void record(Time now) {
        stamps_[head_]=now;
        head_=(head_+1)%40;
        if(size_<40)++size_;
    }
    unsigned count(Time now) const {
        unsigned n=0;
        while(n<size_ && stamps_[(head_+39-n)%40]>now-Second)++n;
        return n;
    }
    Time last() const {return size_?stamps_[(head_+39)%40]:0;}

    // Reserve capacity for a potential opening while aiming in the air,
    // or for a known recovery. A priority click still obeys the hard cap.
    bool allows(Time now,unsigned cap,bool air,Time recovery,bool anticipate=false,bool followUp=false) const {
        if(!cap)return true;
        const auto used=count(now);
        if(used>=cap)return false;
        if(air && cap>1 && used+1>=cap)return false;
        // A full burst just before contact can otherwise leave no room
        // for the first recovery, even when the opening itself fits.
        if(anticipate && cap>=4 && (air || followUp) &&
           count(now+450000)+1+unsigned(air)>=cap)return false;
        if(!recovery)return true;
        if(now>=recovery-10000 && now<=recovery+10000)return true;
        if(now<recovery && count(recovery)+1>=cap)return false;
        // A follow-up or a preparation can also crowd out the next
        // recovery when the ceiling is low. Allow for an early next flash.
        const Time next=recovery+450000;
        if(next>now && next-now<Second && count(next)+1+(now<recovery)>=cap)return false;
        return true;
    }
};
}
