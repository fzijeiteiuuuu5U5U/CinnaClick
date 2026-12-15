#include "../src/ClickPolicy.h"
#include <cstdio>
using namespace cinnaclick;
int main() {
    unsigned passed=0;
    const auto check=[&](bool ok,const char* name){if(!ok){std::printf("FAIL: %s\n",name);return false;}++passed;return true;};
    Settings settings;Context game{true,true,Hand::Other,1},inventory{true,false,Hand::Other,1},other{};
    ClickPolicy click;
    if(!check(!click.toggle(other) && !click.enabled,"toggle ignored outside the game"))return 1;
    if(!check(click.toggle(game) && click.enabled,"toggle admitted inside the game"))return 1;
    click.physicalDown(0,game,settings);
    if(!check(click.update(0,game,settings)==ClickPolicy::Edge::None && click.emitted==0,"physical first click is never delayed or duplicated"))return 1;
    if(!check(click.update(8000,game,settings)==ClickPolicy::Edge::Up
        && click.update(83332,game,settings)==ClickPolicy::Edge::None
        && click.update(83333,game,settings)==ClickPolicy::Edge::Down,"repeats follow 12 CPS"))return 1;
    click.physicalUp();
    if(!check(click.update(83334,game,settings)==ClickPolicy::Edge::None && !click.ownsDown(),"release stops repeats immediately"))return 1;
    click.physicalDown(100000,game,settings);click.update(108000,game,settings);click.update(183333,game,settings);
    if(!check(click.update(184000,inventory,settings)==ClickPolicy::Edge::Up
        && click.update(300000,inventory,settings)==ClickPolicy::Edge::None,"visible inventory releases and suspends the click"))return 1;
    settings.noInventory=false;
    if(!check(click.update(300001,inventory,settings)==ClickPolicy::Edge::Up
        && click.update(300002,inventory,settings)==ClickPolicy::Edge::Down,"inventory option can be disabled"))return 1;
    if(!check(click.update(300003,other,settings)==ClickPolicy::Edge::Up
        && !click.physicallyHeld && click.update(400000,game,settings)==ClickPolicy::Edge::None,"focus loss releases and requires a fresh physical press"))return 1;
    settings.noInventory=true;click.cancel();click.enabled=true;
    click.physicalDown(0,game,settings);click.update(8000,game,settings);click.update(83333,game,settings);
    if(!check(click.update(10000000,game,settings)==ClickPolicy::Edge::Up
        && click.update(10000001,game,settings)==ClickPolicy::Edge::Down
        && click.update(10000002,game,settings)==ClickPolicy::Edge::None,"a stalled timer cannot create a catch-up burst"))return 1;
    if(!check(ClickPolicy::interval(0)==1000000
        && ClickPolicy::interval(999)==25000,"CPS limits are enforced"))return 1;
    ShortcutLatch latch;
    if(!check(latch.update(0x75,true) && !latch.update(0x75,true)
        && !latch.update(0x75,false) && latch.update(0x75,true),"held shortcut never repeats its toggle"))return 1;
    latch.update(0x77,true);latch.update(0x77,false);
    if(!check(latch.update(0x75,true),"first press after changing the shortcut works"))return 1;
    using Edge=ClickPolicy::Edge;
    const Context pick{true,true,Hand::Pickaxe,1},unknown{true,true,Hand::Unknown,1};
    click.cancel();click.enabled=true;
    const auto count=click.emitted;
    click.physicalDown(0,pick,settings);
    if(!check(click.update(8000,pick,settings)==Edge::None && click.update(5000000,pick,settings)==Edge::None
        && !click.deadline() && click.emitted==count && !click.ownsDown(),"pickaxe keeps physical press down for mining"))return 1;
    if(!check(click.update(5000001,game,settings)==Edge::Up && click.update(5000002,game,settings)==Edge::Down,
        "auto resumes on switching away without a second physical press"))return 1;
    if(!check(click.update(5000003,pick,settings)==Edge::None && click.update(7000000,pick,settings)==Edge::None
        && click.ownsDown() && !click.deadline(),"switch during a pressed repeat retains the hold"))return 1;
    click.physicalUp();
    if(!check(!click.ownsDown() && click.update(7100000,game,settings)==Edge::None,"real release ends a transferred hold"))return 1;
    click.physicalDown(0,game,settings);
    if(!check(click.update(8000,game,settings)==Edge::Up && click.update(16000,pick,settings)==Edge::RestoreHold
        && click.update(800000,pick,settings)==Edge::None && click.emitted==count+1 && click.ownsDown(),
        "switch during a released gap restores only one hold"))return 1;
    if(!check(click.update(800001,other,settings)==Edge::Up && !click.physicallyHeld
        && click.update(800002,pick,settings)==Edge::None,"focus loss releases restored press"))return 1;
    click.physicalDown(0,game,settings);
    if(!check(click.update(2000,pick,settings)==Edge::None && click.update(90000,pick,settings)==Edge::None
        && !click.ownsDown(),"switch before initial release preserves original down"))return 1;
    click.physicalUp();click.physicalDown(0,unknown,settings);
    if(!check(click.update(90000,unknown,settings)==Edge::None && !click.deadline(),"missing equipment defaults to manual hold"))return 1;
    click.physicalUp();settings.noPickaxe=false;
    click.physicalDown(0,pick,settings);
    if(!check(click.update(8000,pick,settings)==Edge::Up && click.update(83333,unknown,settings)==Edge::Down,
        "disabling the filter works without a mod or with a pickaxe"))return 1;
    settings.noPickaxe=true;
    if(!check(click.update(83334,{true,false,Hand::Pickaxe},settings)==Edge::Up
        && click.update(83335,inventory,settings)==Edge::None,"menu takes priority over mining"))return 1;
    click.physicalUp(); click.physicalDown(0,game,settings);
    click.update(8000,game,settings);
    const auto before=click.emitted;
    if(!check(click.checkPress(click.update(83333,game,settings),other,settings)==Edge::None
        && !click.ownsDown() && click.emitted==before,"focus changes at press boundary never send a click"))return 1;
    click.physicalDown(0,game,settings);click.update(8000,game,settings);
    if(!check(click.checkPress(click.update(83333,game,settings),pick,settings)==Edge::RestoreHold
        && click.emitted==before && click.update(90000,pick,settings)==Edge::None,"last-moment pickaxe change restores a hold only"))return 1;
    click.physicalUp();click.physicalDown(100,other,settings);
    if(!check(click.update(200,game,settings)==Edge::None && !click.physicallyHeld,"mouse pressed outside game cannot start the auto"))return 1;
    const Context nine{true,true,Hand::Other,9},missing{true,true,Hand::Other,0};
    Settings left,right;
    left.slots=slotBit(1);right.slots=slotBit(9);right.noPickaxe=false;
    ClickPolicy a,b;a.toggle(game);b.toggle(game);
    if(!check(!a.permitted(missing,left) && !b.permitted(missing,right)
        && !a.permitted({true,true,Hand::Other,10},left),"unknown and invalid slots never repeat"))return 1;
    if(!check(a.permitted(game,left) && !a.permitted(nine,left) && !b.permitted(game,right)
        && b.permitted(nine,right),"separate slot lists"))return 1;
    a.physicalDown(0,game,left);b.physicalDown(0,game,right);
    if(!check(a.update(8000,game,left)==Edge::Up && b.update(8000,game,right)==Edge::None
        && a.update(83333,game,left)==Edge::Down && b.update(83333,game,right)==Edge::None,
        "right stays manual while left repeats"))return 1;
    if(!check(a.update(84000,nine,left)==Edge::Up && b.update(84000,nine,right)==Edge::Up
        && b.update(84001,nine,right)==Edge::Down && a.update(84001,nine,left)==Edge::None,
        "hotbar switch transfers repetition to the allowed side"))return 1;
    if(!check(b.update(92001,nine,right)==Edge::Up && b.update(92002,game,right)==Edge::None
        && b.update(500000,game,right)==Edge::None && !b.ownsDown(),"no accidental use on an excluded slot"))return 1;
    b.physicalUp();b.physicalDown(0,nine,right);b.update(8000,nine,right);
    if(!check(b.checkPress(b.update(83333,nine,right),game,right)==Edge::None && !b.ownsDown()
        && b.emitted==1,"slot verified at the final DOWN boundary"))return 1;
    right.slots=0;
    if(!check(!b.permitted(game,right) && !b.permitted(nine,right),"empty list stays manual"))return 1;
    right.slots=AllSlots;right.active=false;
    if(!check(!b.permitted(game,right) && !b.permitted(nine,right),"disabled right never repeats"))return 1;
    right.active=true;
    if(!check(!a.permitted(pick,left) && b.permitted(pick,right),"mining exception only affects the left button"))return 1;
    a.physicalUp();b.physicalUp();a.physicalDown(0,game,left);b.physicalDown(0,game,right);
    a.update(8000,game,left);b.update(8000,game,right);
    if(!check(a.update(83333,game,left)==Edge::Down && b.update(83333,game,right)==Edge::Down
        && a.update(83334,inventory,left)==Edge::Up && b.update(83334,inventory,right)==Edge::Up,
        "simultaneous buttons both stop on inventory"))return 1;
    Settings range;range.minCps=13;range.maxCps=17;
    unsigned seen=0;bool bounded=true;
    a.seed(12345);b.seed(98765);
    bool different=false;
    for(unsigned i=0;i<2000;++i) {
        const auto period=a.samplePeriod(range);
        different|=period!=b.samplePeriod(range);
        bounded&=period>=ClickPolicy::interval(17) && period<=ClickPolicy::interval(13);
        for(unsigned rate=13;rate<=17;++rate) if(period==ClickPolicy::interval(rate)) seen|=1u<<(rate-13);
    }
    if(!check(bounded && seen==31 && different,"independent random streams cover the whole inclusive range"))return 1;
    ClickPolicy timeline;timeline.toggle(game);timeline.seed(9876);
    timeline.physicalDown(0,game,range);
    std::int64_t start=0;
    bool scheduled=true;
    for(unsigned i=0;i<1000;++i) {
        const auto up=timeline.deadline();
        scheduled&=up>start && timeline.update(up,game,range)==Edge::Up;
        const auto down=timeline.deadline();
        scheduled&=down-start>=ClickPolicy::interval(17) && down-start<=ClickPolicy::interval(13);
        scheduled&=timeline.update(down-1,game,range)==Edge::None && timeline.update(down,game,range)==Edge::Down;
        start=down;
    }
    if(!check(scheduled && timeline.emitted==1000,"1000 actual intervals stay in the selected range"))return 1;
    bool lists=true;
    for(unsigned mask=0;mask<=AllSlots;++mask) {
        range.slots=mask;
        for(unsigned slot=1;slot<=9;++slot) {
            lists&=timeline.permitted({true,true,Hand::Other,slot},range)==bool((mask>>(slot-1))&1u);
        }
    }
    if(!check(lists,"all 512 hotbar combinations"))return 1;
    range.minCps=range.maxCps=15;
    if(!check(a.samplePeriod(range)==66666 && b.samplePeriod(range)==66666,"equal limits keep fixed cadence"))return 1;
    range.minCps=999;range.maxCps=0;range.normalize();
    if(!check(range.minCps==1 && range.maxCps==40,"inverted and out-of-range values normalize"))return 1;
    std::printf("PASS: %u policy checks.\n",passed);return 0;
}
