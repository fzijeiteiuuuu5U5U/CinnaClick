#pragma once
#include <algorithm>
#include <cstdint>
#include <random>

namespace cinnaclick {
enum class Hand : unsigned { Unknown, Other, Pickaxe };
struct Equipment {
    Hand hand=Hand::Unknown;
    unsigned slot=0; // 1..9, zero if the selection is unavailable
};
struct Context {
    bool gameFocused=false;
    bool cursorHidden=false;
    Hand hand=Hand::Unknown;
    unsigned slot=0;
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
    bool allows(unsigned slot) const {return (slots&slotBit(slot))!=0;}
    void normalize() {
        minCps=std::clamp(minCps,1u,40u);
        maxCps=std::clamp(maxCps,1u,40u);
        if(minCps>maxCps) std::swap(minCps,maxCps);
        slots&=AllSlots;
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
    bool enabled=false;
    bool physicallyHeld=false;
    std::uint64_t emitted=0;
    void seed(unsigned value) {random_.seed(value);}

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
        cancel();
        physicallyHeld=context.gameFocused;
        if(!permitted(context,settings)) {running_=false;return;}
        // The real DOWN has already reached the input hook. Schedule only its
        // release and later repetitions; don't send a duplicate first click.
        running_=true;pressed_=true;owned_=false;
        const auto period=samplePeriod(settings);
        releaseAt_=now+hold(period);nextDown_=now+period;
    }
    void physicalUp() {physicallyHeld=false;running_=false;pressed_=false;owned_=false;}
    Edge update(std::int64_t now,Context context,const Settings& settings) {
        if(!inScope(context,settings) || !physicallyHeld || !settings.allows(context.slot)) {
            // On an excluded or unknown slot never synthesize another DOWN,
            // even to restore a hold: right-click could use the newly held item.
            const bool release=owned_;
            running_=false;pressed_=false;owned_=false;
            if(!context.gameFocused) physicallyHeld=false;
            return release?Edge::Up:Edge::None;
        }
        if(!permitted(context,settings)) {
            // Leave an existing press down for mining. If a repeat already
            // released the mouse, restore a single hold until physical UP.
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
            return Edge::Up;
        }
        if(pressed_) {
            if(now<releaseAt_) return Edge::None;
            pressed_=false;owned_=false;
            return Edge::Up;
        }
        if(now<nextDown_) return Edge::None;
        const auto period=samplePeriod(settings);
        nextDown_=now+period;
        releaseAt_=now+hold(period);pressed_=true;owned_=true;++emitted;
        return Edge::Down;
    }
    // Recheck the target before sending a new press. Do not send an UP for
    // a DOWN that was never delivered, or count a restored hold as a repeat.
    Edge checkPress(Edge edge,Context context,const Settings& settings) {
        if(edge!=Edge::Down && edge!=Edge::RestoreHold) return edge;
        if(!physicallyHeld || !inScope(context,settings) || !settings.allows(context.slot)) {
            if(edge==Edge::Down) --emitted;
            running_=false;pressed_=false;owned_=false;
            if(!context.gameFocused) physicallyHeld=false;
            return Edge::None;
        }
        if(edge==Edge::Down && !permitted(context,settings)) {
            --emitted;running_=false;
            return Edge::RestoreHold;
        }
        return edge;
    }
    std::int64_t deadline() const {return running_?(pressed_?releaseAt_:nextDown_):0;}
    bool ownsDown() const {return owned_;}
    void cancel() {running_=false;pressed_=false;owned_=false;physicallyHeld=false;}
    static std::int64_t interval(unsigned cps) {return 1000000/std::clamp(cps,1u,40u);}
    static std::int64_t hold(std::int64_t period) {return std::clamp<std::int64_t>(period/4,2000,8000);}
    std::int64_t samplePeriod(const Settings& settings) {
        if(settings.minCps==settings.maxCps) return interval(settings.minCps);
        const auto limits=std::minmax(settings.minCps,settings.maxCps);
        return interval(std::uniform_int_distribution<unsigned>(limits.first,limits.second)(random_));
    }
private:
    std::minstd_rand random_;
    bool running_=false,pressed_=false,owned_=false;
    std::int64_t releaseAt_=0,nextDown_=0;
};
}
