#pragma once
#include <algorithm>
#include <cstdint>
#include <random>
#include "SmartClicking.h"
#include "DragClick.h"
#include "CpsLimiter.h"

namespace cinnaclick {
enum class Hand : unsigned { Unknown, Other, Pickaxe };
enum class Hit : unsigned { Idle, Hurt, Ready, Lead, Blocked, Unavailable };
struct HitWindow {
    Hit signal=Hit::Unavailable;
    unsigned sequence=0;
    std::uint64_t onsetMs=0;
    std::int64_t targetUs=0; // projected click time on the input thread's monotonic clock
    std::uint64_t entryMs=0;
    SmartMotion motion=SmartMotion::Legacy;
    std::int64_t reserveUs=0; // idle ray: may delay an air click, never authorizes a press
    static constexpr std::int64_t AimUs=460000;
    bool timed() const {
        return sequence && onsetMs && targetUs && (signal==Hit::Hurt || signal==Hit::Lead);
    }
    bool open(bool anticipate) const {
        return sequence && (signal==Hit::Ready || (anticipate && signal==Hit::Lead));
    }
};
struct Equipment {
    Hand hand=Hand::Unknown;
    unsigned slot=0; // 1..9, zero if the selection is unavailable
};
struct Context {
    bool gameFocused=false;
    bool cursorHidden=false;
    Hand hand=Hand::Unknown;
    unsigned slot=0;
    HitWindow hit{};
};
constexpr unsigned AllSlots=0x1ff;
constexpr unsigned slotBit(unsigned slot) {
    return slot>=1 && slot<=9 ? 1u<<(slot-1) : 0u;
}
struct Settings {
    unsigned minCps=12;
    unsigned maxCps=12;
    bool noInventory=true;
    bool noPickaxe=true;
    unsigned slots=AllSlots;
    bool active=true;
    bool perfectHit=false;
    bool anticipate=true;
    SmartSettings smart{};
    DragSettings drag{};
    bool allows(unsigned slot) const {return (slots&slotBit(slot))!=0;}
    void normalize() {
        minCps=std::clamp(minCps,1u,40u);
        maxCps=std::clamp(maxCps,1u,40u);
        if(minCps>maxCps) std::swap(minCps,maxCps);
        slots&=AllSlots;
        smart.normalize();
        drag.normalize();
    }
};
// Track the actual pressed key so a release arriving during a rebind cannot
// leave the new shortcut latched until a second press.
class ShortcutLatch {
public:
    bool update(unsigned key,bool down) {
        if(!down) {if(held_==key)held_=0;return false;}
        const bool first=held_!=key;held_=key;return first;
    }
private:
    unsigned held_=0;
};
// Scheduling takes time from the caller. The initial physical press is passed
// straight to the game; repeats never postpone or replace that first press.
class ClickPolicy {
public:
    enum class Edge {None,Up,Down,RestoreHold};
    static constexpr std::int64_t TickUs=50000;
    bool enabled=false;
    bool physicallyHeld=false;
    std::uint64_t emitted=0;
    std::uint64_t assisted=0;
    std::uint64_t filtered=0;
    std::uint64_t limited=0;
    unsigned outputCps(std::int64_t now) const {return output_.count(now);}
    // Call only after a repeat is accepted by the OS.
    void delivered(std::int64_t now) {output_.record(now);}
    void seed(unsigned value) {random_.seed(value);smart_.seed(value^0x536d6172u);}

    bool toggle(Context context) {
        if(!context.gameFocused) return false;
        enabled=!enabled;return true;
    }
    bool inScope(Context context,const Settings& settings) const {
        return enabled && settings.active && context.gameFocused && (!settings.noInventory || context.cursorHidden);
    }
    bool permitted(Context context,const Settings& settings) const {
        return inScope(context,settings) && settings.allows(context.slot)
            && (!settings.noPickaxe || context.hand==Hand::Other);
    }
    void physicalDown(std::int64_t now,Context context,const Settings& settings) {
        checkedAt_=now;
        // A second physical press during the same flash must not re-roll
        // Smart Clicking. Explicit cancellation still drops target history.
        airSlot_=0;running_=pressed_=owned_=false;
        physicallyHeld=context.gameFocused;
        if(!permitted(context,settings)) {smart_.reset();return;}
        // The real DOWN has already reached the input hook. Schedule only its
        // release and later repetitions; don't send a duplicate first click.
        running_=true;pressed_=true;owned_=false;
        output_.record(now);
        suppressed_=false;
        smart_.begin(now,settings.smart);
        drag_={};
        const auto period=periodAfter(settings,context,false);
        rememberPress(context);
        lastDown_=now;releaseAt_=now+hold(period);nextDown_=now+period;
    }
    void physicalUp() {physicallyHeld=false;running_=false;pressed_=false;owned_=false;}
    Edge update(std::int64_t now,Context context,const Settings& settings) {
        checkedAt_=now;
        if(!inScope(context,settings) || !physicallyHeld || !settings.allows(context.slot)) {
            // On an excluded or unknown slot never synthesize another DOWN,
            // even to restore a hold: right-click could use the newly held item.
            airSlot_=0;
            if(!permitted(context,settings)) smart_.reset();
            const bool release=owned_;
            running_=false;pressed_=false;owned_=false;
            if(!context.gameFocused) physicallyHeld=false;
            return release?Edge::Up:Edge::None;
        }
        if(!permitted(context,settings)) {
            // Leave an existing press down for mining. If a repeat already
            // released the mouse, restore a single hold until physical UP.
            airSlot_=0;
            smart_.reset();
            const bool releasedByUs=running_ && !pressed_;
            running_=false;
            if(releasedByUs) {
                pressed_=true;owned_=true;
                return Edge::RestoreHold;
            }
            return Edge::None;
        }
        if(!running_) {
            // Toggling on while already holding: an immediate released state
            // followed by a fresh edge on the next timer pass.
            running_=true;pressed_=false;owned_=false;nextDown_=now;
            drag_={};
            smart_.begin(now,settings.smart);
            return Edge::Up;
        }
        if(pressed_) {
            if(now<releaseAt_) return Edge::None;
            pressed_=false;owned_=false;
            return Edge::Up;
        }
        // A timed drag burst can replace even an already-due free-running
        // press. The initial physical press never takes this path.
        const bool synced=syncDrag(context,settings);
        if(now<nextEligible(context,settings,now)) return Edge::None;
        const bool early=now<nextDown_;
        pendingFirst_=early && now<normalEligible(context,settings) && canFirst(context,settings)?context.hit.entryMs:0;
        pendingHit_=(early || synced)?context.hit.sequence:0;
        pendingOnset_=pendingHit_?context.hit.onsetMs:0;
        preparation_=pendingOnset_ && now<context.hit.targetUs-10000;
        if(pendingHit_) {
            previousRandom_=random_;
            previousDrag_=drag_;
            previousDown_=lastDown_;previousDue_=nextDown_;
            previousSlot_=context.slot;
            if(early)++assisted;
        }
        const auto period=periodAfter(settings,context,synced);
        lastDown_=now;nextDown_=now+period;
        releaseAt_=now+hold(period);pressed_=true;owned_=true;++emitted;
        return Edge::Down;
    }
    // Recheck the target before sending a new press. Do not send an UP for
    // a DOWN that was never delivered, or count a restored hold as a repeat.
    Edge checkPress(Edge edge,Context context,const Settings& settings,unsigned cap=0) {
        if(edge!=Edge::Down && edge!=Edge::RestoreHold) return edge;
        if(!physicallyHeld || !inScope(context,settings) || !settings.allows(context.slot)) {
            if(edge==Edge::Down) discardPress();
            running_=false;pressed_=false;owned_=false;
            if(!context.gameFocused) physicallyHeld=false;
            return Edge::None;
        }
        if(edge==Edge::Down && !permitted(context,settings)) {
            discardPress();running_=false;
            return Edge::RestoreHold;
        }
        if(edge==Edge::Down && pendingHit_ && ((pendingFirst_ ? !canFirst(context,settings) || pendingFirst_!=context.hit.entryMs : !canAssist(context,settings))
            || context.hit.sequence!=pendingHit_ || context.slot!=previousSlot_
            || pendingOnset_!=context.hit.onsetMs)) {
            discardPress();
            random_=previousRandom_;
            drag_=previousDrag_;
            lastDown_=previousDown_;nextDown_=previousDue_;
            pressed_=false;owned_=false;
            return Edge::None;
        }
        if(edge==Edge::Down) {
            // Run Smart Clicking after Perfect Hit and the fresh target
            // and slot checks, before the output ceiling. Keep the sampled
            // cadence and its 460 ms preview, with no UP for a rejected DOWN.
            const auto& hit=context.hit;
            const auto priorSmart=smart_;
            if(settings.smart.enabled && context.cursorHidden &&
               smart_.filter(lastDown_,settings.smart,hit.sequence,
                   hit.timed()?hit.onsetMs:0,lastDown_-hit.targetUs+HitWindow::AimUs,hit.motion)) {
                discardPress();
                pressed_=owned_=false;
                airSlot_=0;
                ++filtered;
                return Edge::None;
            }
            const bool perfect=settings.perfectHit && context.cursorHidden;
            const auto target=perfect && settings.anticipate && hit.timed()?hit.targetUs:0;
            const bool followUp=perfect && hit.signal==Hit::Ready && !canFirst(context,settings);
            const bool protect=perfect && settings.anticipate && settings.drag.enabled;
            const bool undated=protect && !target && (hit.signal==Hit::Hurt || hit.signal==Hit::Unavailable);
            if(!output_.allows(lastDown_,cap,perfect && hit.signal==Hit::Idle,target,settings.anticipate,followUp,
                               protect,undated)) {
                // Consume only the proposed cadence slot. No synthetic UP,
                // no delayed replay and no Smart Clicking pass for this DOWN.
                smart_=priorSmart;
                discardPress();
                pressed_=owned_=false;
                if(hit.signal!=Hit::Idle)airSlot_=0;
                suppressed_=true;
                ++limited;
                return Edge::None;
            }
            suppressed_=false;
            rememberPress(context);
            if(pendingFirst_) lastFirst_=context.hit.entryMs;
        }
        return edge;
    }
    bool firstAdvanced() const { return pendingHit_ && pendingFirst_; }
    void discardPress() {
        --emitted;
        if(advancedUs()) --assisted;
        pendingHit_=0;
    }
    std::int64_t advancedUs() const { return pendingHit_ && previousDue_>lastDown_?previousDue_-lastDown_:0; }
    bool preparing() const { return pendingHit_ && preparation_; }
    std::int64_t deadline() const {return running_?(pressed_?releaseAt_:nextDown_):0;}
    std::int64_t deadline(Context context,const Settings& settings) const {
        if(running_ && !pressed_) return nextEligible(context,settings,checkedAt_);
        return deadline();
    }
    bool ownsDown() const {return owned_;}
    void cancel() {smart_.reset();airSlot_=0;running_=false;pressed_=false;owned_=false;physicallyHeld=false;}
    static std::int64_t interval(unsigned cps) {return 1000000/std::clamp(cps,1u,40u);}
    static std::int64_t hold(std::int64_t period) {return std::clamp<std::int64_t>(period/4,2000,8000);}
    std::int64_t samplePeriod(const Settings& settings) { return draw(settings,random_); }
private:
    CpsLimiter output_;
    bool suppressed_=false;
    SmartClicking smart_;
    DragPattern drag_,previousDrag_;
    std::int64_t periodAfter(const Settings& s,Context c,bool synced) {
        if(!s.drag.enabled)return samplePeriod(s);
        return drag_.afterPress(s.drag,random_,c.hit.sequence,synced?c.hit.onsetMs:0);
    }
    bool syncDrag(Context c,const Settings& s) const {
        return s.drag.enabled && s.perfectHit && s.anticipate && c.cursorHidden &&
               c.hit.timed() && lastDown_<c.hit.targetUs-10000;
    }
    static std::int64_t draw(const Settings& settings,std::minstd_rand& rng) {
        if(settings.minCps==settings.maxCps) return interval(settings.minCps);
        const auto limits=std::minmax(settings.minCps,settings.maxCps);
        return interval(std::uniform_int_distribution<unsigned>(limits.first,limits.second)(rng));
    }
    static bool canAssist(Context c,const Settings& s) {
        return s.perfectHit && c.cursorHidden &&
            (c.hit.open(s.anticipate) || (s.anticipate && c.hit.timed()));
    }
    unsigned airSlot_=0;
    std::uint64_t pendingFirst_=0,lastFirst_=0;
    void rememberPress(Context c) { airSlot_=c.cursorHidden && c.hit.signal==Hit::Idle ? c.slot : 0; }
    bool canFirst(Context c,const Settings& s) const {
        // Opening and recovery share one Perfect Hit switch. Anticipation
        // affects only the recovery window following observed damage.
        return s.perfectHit && c.cursorHidden && airSlot_ && c.slot==airSlot_ &&
            c.hit.signal==Hit::Ready && c.hit.sequence && c.hit.entryMs>lastFirst_ &&
            (!lastFirst_ || c.hit.entryMs-lastFirst_>=500);
    }
    std::int64_t nextEligible(Context c,const Settings& s,std::int64_t now) const {
        if(syncDrag(c,s)) {
            const auto due=DragPattern::recovery(now,lastDown_,c.hit.targetUs,s.drag);
            // A suppressed air click consumes its position in the burst, but
            // it was never pressed. Do not let it steal the 460 ms slot.
            if(suppressed_ && output_.last()+s.drag.gap()<=c.hit.targetUs)
                return std::min(due,c.hit.targetUs);
            return due;
        }
        if(c.hit.signal==Hit::Idle && c.hit.reserveUs && c.cursorHidden && s.drag.enabled &&
           s.perfectHit && s.anticipate && now+s.drag.gap()+3500>c.hit.reserveUs && now<=c.hit.reserveUs+10000)
            return std::max(nextDown_,c.hit.reserveUs+10001);
        const auto normal=normalEligible(c,s);
        return canFirst(c,s)?std::min(normal,(suppressed_?output_.last():lastDown_)+25000):normal;
    }
    std::int64_t normalEligible(Context c,const Settings& s) const {
        if(!canAssist(c,s)) return nextDown_;
        const auto earliest=lastDown_+TickUs;
        if(!c.hit.timed()) return std::min(nextDown_,earliest);
        if(s.drag.enabled)return std::min(nextDown_,earliest); // follow through if the flash ends late
        if(nextDown_<=earliest || s.maxCps>20) return nextDown_;
        const auto target=c.hit.targetUs;
        // Already covered by a physical or scheduled press. Do not chase
        // the end of the same flash with a second anticipation.
        if(lastDown_>=target-10000 || earliest>=target+40000) return nextDown_;
        if(target-lastDown_>200000 && nextDown_<target-10000) return nextDown_;
        // Preview the existing random cadence without consuming any draws.
        // If a natural click will land in [450,470] ms, leave it untouched.
        // Otherwise move only the presses needed to reserve 50 ms for each
        // remaining edge. No scheduled press or initial input is delayed.
        auto preview=random_;
        auto projected=nextDown_;
        std::int64_t reserved=0;
        while(projected<target-10000 && reserved<3*TickUs) {
            projected+=draw(s,preview);
            reserved+=TickUs;
        }
        if(projected<=target+10000) return nextDown_;
        return std::min(nextDown_,std::max(earliest,target-reserved));
    }
    std::minstd_rand previousRandom_;
    std::uint64_t pendingOnset_=0;
    bool preparation_=false;
    unsigned pendingHit_=0,previousSlot_=0;
    std::int64_t lastDown_=0,previousDown_=0,previousDue_=0;
    std::minstd_rand random_;
    bool running_=false,pressed_=false,owned_=false;
    std::int64_t releaseAt_=0,nextDown_=0,checkedAt_=0;
};
}
