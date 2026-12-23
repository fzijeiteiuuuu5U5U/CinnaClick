#pragma once
#include <algorithm>
#include <cstdint>
#include <random>

namespace cinnaclick {
enum class SmartMotion : unsigned { Unknown, Allow, Filter, Blocked, Legacy };

struct TickRange {
    unsigned low, high;
    void normalize() {
        low=std::min(low,10u);high=std::min(high,10u);
        if(low>high) std::swap(low,high);
    }
    unsigned draw(std::minstd_rand& rng) const {
        return low==high?low:std::uniform_int_distribution<unsigned>(low,high)(rng);
    }
};
struct SmartSettings {
    bool enabled=false;
    TickRange start{2,3},end{9,10},duration{10,10};
    unsigned chance=100;
    bool adaptive=false;
    void normalize() {
        start.normalize();end.normalize();duration.normalize();
        chance=std::min(chance,100u);
    }
};

// Skid main b8f3b7f, NativeSmartClickingEngine. The desktop has a stream
// of scheduled repetitions, not a queue of events on every Java game tick.
// A short duration therefore releases the next due repetition, never an
// additional click between two scheduled mouse presses.
class SmartClicking {
    using Time=std::int64_t;
    static constexpr Time tick=50000;
    std::minstd_rand rng_;
    std::uint64_t flash_=0;
    unsigned target_=0,low_=0,high_=0,limit_=10;
    bool selected_=false,armed_=false;
    Time lastPass_=0,lastEntity_=0,windowStart_=0,lastSeen_=0;
    unsigned recovery_=0;
public:
    void seed(unsigned value) {rng_.seed(value);}
    void begin(Time now,const SmartSettings& settings) {
        lastPass_=now;limit_=settings.duration.low;
    }
    void reset() {
        target_=0;flash_=0;selected_=false;armed_=false;
        lastPass_=lastEntity_=windowStart_=lastSeen_=0;recovery_=0;
    }
    static unsigned hurtAt(Time elapsed) {
        return elapsed>=0 && elapsed<10*tick?10u-unsigned(elapsed/tick):0u;
    }
    static bool inWindow(unsigned hurt,unsigned low,unsigned high) {
        return hurt>low && hurt<=high;
    }
    bool filter(Time now,const SmartSettings& s,unsigned sequence,std::uint64_t onset,
                Time elapsed,SmartMotion motion) {
        if(!s.enabled || !sequence || motion==SmartMotion::Blocked ||
           motion==SmartMotion::Legacy || motion==SmartMotion::Unknown) {
            reset();lastPass_=now;
            return false;
        }
        if(sequence!=target_ || now-lastSeen_>=1500000) {
            target_=sequence;flash_=0;selected_=armed_=false;
            lastEntity_=windowStart_=0;recovery_=0;
        }
        lastSeen_=now;
        const unsigned hurt=onset?hurtAt(elapsed):0;
        if(hurt && flash_!=onset) {
            flash_=onset;
            selected_=std::uniform_int_distribution<unsigned>(1,100)(rng_)<=s.chance;
            low_=s.start.draw(rng_);high_=s.end.draw(rng_);
        }
        // Only a new, observed damage onset can start a rejection window.
        bool reject=selected_ && hurt && inWindow(hurt,low_,high_);
        if(s.adaptive && selected_) {
            if(lastEntity_ && now-lastEntity_>600000 && recovery_>4) armed_=true;
            if(hurt && !armed_ && windowStart_ && now-windowStart_<500000) reject=true;
        }
        if(reject && motion==SmartMotion::Filter) {
            if(limit_==10 || now-lastPass_<Time(limit_+1)*tick) return true;
            limit_=s.duration.draw(rng_);
        }
        lastEntity_=lastPass_=now;
        recovery_=hurt;
        if(armed_) {windowStart_=now;armed_=false;}
        return false;
    }
};
}
