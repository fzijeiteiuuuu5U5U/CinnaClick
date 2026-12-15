#pragma once
#include "ClickPolicy.h"
#include <windows.h>
#include <string>

namespace cinnaclick {
struct Preferences {
    unsigned key=VK_F6;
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
    p.side[1].active=number(L"CinnaClick",L"RightEnabled",0)!=0;
    p.side[0].noPickaxe=number(L"CinnaClick",L"NoPickaxe",1)!=0;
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
    const auto number=[&](const wchar_t* section,const wchar_t* key,unsigned value){
        return WritePrivateProfileStringW(section,key,std::to_wstring(value).c_str(),path.c_str())!=FALSE;
    };
    if(!number(L"CinnaClick",L"ToggleKey",p.key)
        || !number(L"CinnaClick",L"NoInventory",p.side[0].noInventory)
        || !number(L"CinnaClick",L"NoPickaxe",p.side[0].noPickaxe)
        || !number(L"CinnaClick",L"RightEnabled",p.side[1].active)) return false;
    for(unsigned i=0;i<2;++i) {
        const auto section=i?L"Right":L"Left";
        const auto& s=p.side[i];
        std::wstring allowed;
        for(unsigned slot=1;slot<=9;++slot) if(s.allows(slot)) allowed+=wchar_t(L'0'+slot);
        if(allowed.empty()) allowed=L"-";
        if(!number(section,L"MinCPS",s.minCps) || !number(section,L"MaxCPS",s.maxCps)
            || !WritePrivateProfileStringW(section,L"Slots",allowed.c_str(),path.c_str())) return false;
    }
    return true;
}
}
