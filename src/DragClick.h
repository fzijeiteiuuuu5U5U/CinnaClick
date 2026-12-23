#pragma once
#include <algorithm>
#include <cstdint>
#include <random>

namespace cinnaclick {
struct DragSettings {
    bool enabled=false;
    unsigned peak=36, length=6, pauseMs=250;
    void normalize() {
        peak=std::clamp(peak,25u,40u);
        length=std::clamp(length,3u,10u);
        pauseMs=std::clamp(pauseMs,70u,450u);
    }
    std::int64_t gap() const {return (1000000+peak-1)/peak;}
};

// Each press consumes one position in the burst, including the initial
// physical press. The classic CPS range never participates in this mode.
class DragPattern {
    using Time=std::int64_t;
    unsigned remaining_=0;
    std::uint64_t flash_=0;
    unsigned target_=0;
public:
    Time afterPress(const DragSettings& d,std::minstd_rand& rng,unsigned target,std::uint64_t flash) {
        if(!remaining_ || (flash && (flash!=flash_ || target!=target_))) {
            remaining_=d.length;
        }
        flash_=flash;target_=target;
        if(--remaining_==0) return d.pauseMs*1000LL;
        const auto rate=std::uniform_int_distribution<unsigned>(d.peak-4,d.peak)(rng);
        return (1000000+rate-1)/rate;
    }

    // Fit up to two warm-up clicks before the absolute 460 ms deadline.
    // Leave scheduling slack. If woken late, skip the warm-up instead of
    // pushing back the target press or dispatching a catch-up double click.
    static Time recovery(Time now,Time last,Time target,const DragSettings& d) {
        const Time gap=d.gap(), earliest=last+gap;
        for(int i=2;i>=1;--i) {
            const Time slot=target-i*(gap+3500);
            if(earliest<=slot && now<=slot+3000) return slot;
        }
        return std::max(earliest,target);
    }
};
}
