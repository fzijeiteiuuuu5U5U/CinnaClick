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
    if(p.key!=52 || !p.side[0].noPickaxe || !p.side[1].noInventory || p.side[1].active) return 2;
    for(auto& side:p.side)
        if(side.slots!=AllSlots || side.minCps!=13 || side.maxCps!=17) return 3;
    p.side[0].slots=slotBit(2)|slotBit(6);p.side[1].slots=slotBit(9);
    p.side[1].active=true;p.side[1].minCps=8;p.side[1].maxCps=8;
    p.side[0].minCps=12;p.side[0].maxCps=22;
    if(!savePreferences(ini.wstring(),p)) return 4;
    auto q=loadPreferences(ini.wstring());
    if(q.side[0].slots!=34 || q.side[1].slots!=256 || !q.side[1].active || q.key!=52) return 5;
    if(q.side[0].minCps!=12 || q.side[0].maxCps!=22 || q.side[1].minCps!=8 || q.side[1].maxCps!=8) return 6;
    q.side[0].slots=0;q.side[1].active=false;
    if(!savePreferences(ini.wstring(),q)) return 7;
    q=loadPreferences(ini.wstring());
    if(q.side[0].slots!=0 || q.side[1].slots!=256 || q.side[1].active) return 8;
    std::puts("PASS: upgrade, slot lists, independent bounds, empty list, right activation.");
    return 0;
}
