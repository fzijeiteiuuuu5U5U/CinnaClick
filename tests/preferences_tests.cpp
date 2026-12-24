#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "../src/Preferences.h"
#include <cstdio>
#include <filesystem>
#include <fstream>
using namespace cinnaclick;
namespace fs=std::filesystem;

int main() {
    const auto folder=fs::temp_directory_path()/(L"CinnaClickPrefs-"+std::to_wstring(GetCurrentProcessId()));
    if(!fs::create_directory(folder)) return 1;
    const auto ini=folder/L"Click.ini";
    struct Cleanup {
        fs::path ini,folder;
        ~Cleanup(){std::error_code ec;fs::remove(ini,ec);fs::remove(folder,ec);}
    } cleanup{ini,folder};
    std::ofstream(ini)<<"[CinnaClick]\nToggleKey=52\nCPS=15\nNoInventory=1\nNoPickaxe=1\n";
    auto p=loadPreferences(ini.wstring());
    for(unsigned ph:{0u,1u}) {
        WritePrivateProfileStringW(L"Left",L"PerfectHit",ph?L"1":L"0",ini.c_str());
        WritePrivateProfileStringW(L"Left",L"FirstHit",ph?L"0":L"1",ini.c_str());
        if(!migrateOpeningSetting(ini.wstring()) || !migrateOpeningSetting(ini.wstring()))return 16;
        const auto migrated=loadPreferences(ini.wstring());
        if(migrated.side[0].perfectHit!=bool(ph) || migrated.key!=52 ||
           GetPrivateProfileIntW(L"Left",L"FirstHit",99,ini.c_str())!=99)return 17;
    }
    if(!p.journal || !p.side[0].active) return 11;
    p.side[0].active=false;
    if(p.limiter.cap()!=0 || p.limiter.maximum!=15)return 21;
    p.limiter={true,16};
    p.journal=false;
    if(p.side[0].perfectHit || p.side[1].perfectHit || !p.side[0].anticipate) return 9;
    p.side[0].perfectHit=true;p.side[0].anticipate=false;
    if(p.side[0].drag.enabled || p.side[1].drag.enabled)return 18;
    p.side[0].drag={true,39,8,310};
    auto& smart=p.side[0].smart;
    if(smart.enabled || smart.adaptive || smart.chance!=100 || smart.start.low!=2 ||
        smart.start.high!=3 || smart.end.low!=9 || smart.end.high!=10 || smart.duration.low!=10) return 14;
    smart.enabled=true;smart.adaptive=true;smart.chance=74;
    smart.start={1,4};smart.end={7,8};smart.duration={3,7};
    if(p.key!=52 || !p.side[0].noPickaxe || !p.side[1].noInventory || p.side[1].active) return 2;
    for(auto& side:p.side)
        if(side.slots!=AllSlots || side.minCps!=13 || side.maxCps!=17) return 3;
    p.side[0].slots=slotBit(2)|slotBit(6);p.side[1].slots=slotBit(9);
    p.side[1].active=true;p.side[1].minCps=8;p.side[1].maxCps=8;
    p.side[0].minCps=12;p.side[0].maxCps=22;
    if(!savePreferences(ini.wstring(),p)) return 4;
    auto q=loadPreferences(ini.wstring());
    const auto& d=q.side[0].drag;
    if(q.limiter.cap()!=16)return 22;
    if(!d.enabled || d.peak!=39 || d.length!=8 || d.pauseMs!=310 || q.side[1].drag.enabled)return 19;
    const auto& restored=q.side[0].smart;
    if(!restored.enabled || !restored.adaptive || restored.chance!=74 || q.side[1].smart.enabled ||
       restored.start.low!=1 || restored.start.high!=4 || restored.end.low!=7 || restored.end.high!=8 ||
       restored.duration.low!=3 || restored.duration.high!=7) return 15;
    if(q.journal) return 12;
    if(!q.side[0].perfectHit || q.side[0].anticipate || q.side[1].perfectHit) return 10;
    if(q.side[0].active || q.side[0].slots!=34 || q.side[1].slots!=256 || !q.side[1].active || q.key!=52) return 5;
    if(q.side[0].minCps!=12 || q.side[0].maxCps!=22 || q.side[1].minCps!=8 || q.side[1].maxCps!=8) return 6;
    q.side[0].slots=0;q.side[1].active=false;
    q.side[0].drag.enabled=false;
    q.limiter.enabled=false;
    if(!savePreferences(ini.wstring(),q)) return 7;
    q=loadPreferences(ini.wstring());
    if(q.side[0].drag.enabled || q.side[0].drag.peak!=39 || q.side[0].maxCps!=22)return 20;
    if(q.side[0].slots!=0 || q.side[1].slots!=256 || q.side[1].active) return 8;
    if(q.limiter.cap() || q.limiter.maximum!=16)return 23;
    WritePrivateProfileStringW(L"CpsLimiter",L"MaxCPS",L"0",ini.c_str());
    if(loadPreferences(ini.wstring()).limiter.maximum!=1)return 24;
    WritePrivateProfileStringW(L"CpsLimiter",L"MaxCPS",L"1000",ini.c_str());
    if(loadPreferences(ini.wstring()).limiter.maximum!=40)return 25;
    std::puts("PASS: upgrade, slot lists, independent bounds, empty list, right activation.");
    return 0;
}
