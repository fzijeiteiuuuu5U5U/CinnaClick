#pragma once
#include "ClickPolicy.h"
#include <windows.h>
#include <string>

namespace cinnaclick {
struct Preferences {
    unsigned key=VK_F6;
    bool journal=true;
    LimiterSettings limiter{};
    Settings side[2];
    Preferences() {
        side[1].active=false;
        side[1].noPickaxe=false;
    }
};

inline Preferences loadPreferences(const std::wstring& path) {
    const auto number=[&](const wchar_t* section,const wchar_t* key,unsigned fallback){
        return GetPrivateProfileIntW(section,key,fallback,path.c_str());
    };
    Preferences p;
    p.key=number(L"CinnaClick",L"ToggleKey",VK_F6);
    p.journal=number(L"CinnaClick",L"Journal",1)!=0;
    p.limiter.enabled=number(L"CpsLimiter",L"Enabled",0)!=0;
    p.limiter.maximum=std::clamp(number(L"CpsLimiter",L"MaxCPS",p.limiter.maximum),1u,40u);
    p.side[0].active=number(L"CinnaClick",L"LeftEnabled",1)!=0;
    p.side[1].active=number(L"CinnaClick",L"RightEnabled",0)!=0;
    p.side[0].noPickaxe=number(L"CinnaClick",L"NoPickaxe",1)!=0;
    p.side[0].perfectHit=number(L"Left",L"PerfectHit",0)!=0;
    p.side[0].anticipate=number(L"Left",L"Anticipate",1)!=0;
    auto& drag=p.side[0].drag;
    drag.enabled=number(L"DragClick",L"Enabled",0)!=0;
    drag.peak=number(L"DragClick",L"PeakCPS",drag.peak);
    drag.length=number(L"DragClick",L"Length",drag.length);
    drag.pauseMs=number(L"DragClick",L"PauseMs",drag.pauseMs);
    auto& smart=p.side[0].smart;
    smart.enabled=number(L"SmartClicking",L"Enabled",0)!=0;
    smart.adaptive=number(L"SmartClicking",L"SmartHurtTime",0)!=0;
    smart.chance=number(L"SmartClicking",L"Chance",100);
    auto loadRange=[&](TickRange& r,const wchar_t* lo,const wchar_t* hi) {
        r.low=number(L"SmartClicking",lo,r.low);
        r.high=number(L"SmartClicking",hi,r.high);
    };
    loadRange(smart.start,L"StartMin",L"StartMax");
    loadRange(smart.end,L"EndMin",L"EndMax");
    loadRange(smart.duration,L"DurationMin",L"DurationMax");
    const bool inventory=number(L"CinnaClick",L"NoInventory",1)!=0;
    // Migrate the old fixed rate once. Stored per-button bounds take priority.
    const auto prior=std::clamp(number(L"CinnaClick",L"CPS",15),1u,40u);
    for(unsigned i=0;i<2;++i) {
        auto& s=p.side[i];
        const auto section=i?L"Right":L"Left";
        s.noInventory=inventory;
        s.minCps=number(section,L"MinCPS",prior>2?prior-2:1);
        s.maxCps=number(section,L"MaxCPS",std::min(prior+2,40u));
        wchar_t allowed[32]{};
        GetPrivateProfileStringW(section,L"Slots",L"123456789",allowed,32,path.c_str());
        s.slots=0;
        for(const auto ch:allowed) {
            if(!ch) break;
            if(ch>=L'1' && ch<=L'9') s.slots|=slotBit(ch-L'0');
        }
        s.normalize();
    }
    return p;
}

inline bool savePreferences(const std::wstring& path,const Preferences& p) {
    // Profile writes are synchronous. A single toggle should not flush every
    // unrelated option on the UI thread before the first animation frame.
    const auto store=[&](const wchar_t* section,const wchar_t* key,const std::wstring& value){
        wchar_t current[32]{};
        GetPrivateProfileStringW(section,key,L"",current,32,path.c_str());
        return value==current || WritePrivateProfileStringW(section,key,value.c_str(),path.c_str())!=FALSE;
    };
    const auto number=[&](const wchar_t* section,const wchar_t* key,unsigned value){
        return store(section,key,std::to_wstring(value));
    };
    const auto& smart=p.side[0].smart;
    if(!number(L"CpsLimiter",L"Enabled",p.limiter.enabled)
        || !number(L"CpsLimiter",L"MaxCPS",p.limiter.maximum)
        || !number(L"DragClick",L"Enabled",p.side[0].drag.enabled)
        || !number(L"DragClick",L"PeakCPS",p.side[0].drag.peak)
        || !number(L"DragClick",L"Length",p.side[0].drag.length)
        || !number(L"DragClick",L"PauseMs",p.side[0].drag.pauseMs)
        || !number(L"SmartClicking",L"Enabled",smart.enabled)
        || !number(L"SmartClicking",L"SmartHurtTime",smart.adaptive)
        || !number(L"SmartClicking",L"Chance",smart.chance)
        || !number(L"SmartClicking",L"StartMin",smart.start.low)
        || !number(L"SmartClicking",L"StartMax",smart.start.high)
        || !number(L"SmartClicking",L"EndMin",smart.end.low)
        || !number(L"SmartClicking",L"EndMax",smart.end.high)
        || !number(L"SmartClicking",L"DurationMin",smart.duration.low)
        || !number(L"SmartClicking",L"DurationMax",smart.duration.high)
        || !number(L"CinnaClick",L"ToggleKey",p.key)
        || !number(L"CinnaClick",L"Journal",p.journal)
        || !number(L"CinnaClick",L"NoInventory",p.side[0].noInventory)
        || !number(L"CinnaClick",L"NoPickaxe",p.side[0].noPickaxe)
        || !number(L"CinnaClick",L"LeftEnabled",p.side[0].active)
        || !number(L"CinnaClick",L"RightEnabled",p.side[1].active)
        || !number(L"Left",L"PerfectHit",p.side[0].perfectHit)
        || !number(L"Left",L"Anticipate",p.side[0].anticipate)) return false;
    for(unsigned i=0;i<2;++i) {
        const auto section=i?L"Right":L"Left";
        const auto& s=p.side[i];
        std::wstring allowed;
        for(unsigned slot=1;slot<=9;++slot) if(s.allows(slot)) allowed+=wchar_t(L'0'+slot);
        if(allowed.empty()) allowed=L"-";
        if(!number(section,L"MinCPS",s.minCps) || !number(section,L"MaxCPS",s.maxCps)
            || !store(section,L"Slots",allowed)) return false;
    }
    return true;
}

inline bool migrateOpeningSetting(const std::wstring& path) {
    // Drop the retired switch without rewriting unrelated settings or
    // turning Perfect Hit on for users who chose to keep it disabled.
    wchar_t old[16]{};
    if(!GetPrivateProfileStringW(L"Left",L"FirstHit",L"",old,16,path.c_str())) return true;
    return WritePrivateProfileStringW(L"Left",L"FirstHit",nullptr,path.c_str())!=FALSE;
}
}
