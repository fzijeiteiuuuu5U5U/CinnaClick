#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "../src/HandMonitor.h"
#include <cstdio>
#include <filesystem>
#include <fstream>
using namespace cinnaclick;
namespace fs=std::filesystem;

int wmain(int argc,wchar_t** argv) {
    if(argc==2 && std::wstring_view(argv[1])==L"--live") {
        const auto mods=fs::path(_wgetenv(L"LOCALAPPDATA"))/L"Cinnabar"/L"mods";
        HandMonitor monitor;
        if(!monitor.start(mods.wstring()) || WaitForSingleObject(monitor.event(),2000)!=WAIT_OBJECT_0) return 1;
        auto item=monitor.current();
        std::printf("Live hand: %u, slot: %u\n",unsigned(item.hand),item.slot);
        if(WaitForSingleObject(monitor.event(),8500)!=WAIT_OBJECT_0) return 2;
        item=monitor.current();
        std::printf("Live hand after refresh: %u, slot: %u\n",unsigned(item.hand),item.slot);
        return item.slot==0?3:0;
    }
    const auto folder=fs::temp_directory_path()/(L"CinnaClickTest-"+std::to_wstring(GetCurrentProcessId()));
    if(!fs::create_directory(folder)) return 1;
    const auto file=folder/L"CinnaClickHand.settings.json",tmp=folder/L"next.tmp";
    struct Cleanup {
        fs::path file,tmp,folder;
        ~Cleanup(){std::error_code ec;fs::remove(file,ec);fs::remove(tmp,ec);fs::remove(folder,ec);}
    } cleanup{file,tmp,folder};
    HandMonitor monitor;
    if(!monitor.start(folder.wstring()) || monitor.current().slot) return 2;
    auto publish=[&](const char* json,bool stale=false){
        {std::ofstream stream(tmp);stream<<json;}
        if(stale) fs::last_write_time(tmp,fs::file_time_type::clock::now()-std::chrono::seconds(20));
        return MoveFileExW(tmp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING)!=0;
    };
    auto wait=[&](Hand expected,unsigned slot=0) {
        const auto matches=[&](){const auto item=monitor.current();return item.hand==expected && item.slot==slot;};
        const auto start=GetTickCount64();
        while(!matches() && GetTickCount64()-start<1800) WaitForSingleObject(monitor.event(),25);
        return matches();
    };
    if(!publish(R"({"hand":1,"slot":1})") || !wait(Hand::Other,1)) return 3;
    if(monitor.current(UINT64_MAX).slot) return 4;
    if(!publish(R"({"hand":2,"slot":3})") || !wait(Hand::Pickaxe,3)) return 5;
    if(!publish(R"({"hand":1,"slot":3})",true) || !wait(Hand::Unknown)) return 6;
    if(!publish(R"({"hand":2,"slot":9})") || !wait(Hand::Pickaxe,9)) return 7;
    if(!publish(R"({"hand":1,"slot":x})") || !wait(Hand::Unknown)) return 8;
    if(!publish(R"({"hand":1,"slot":5})") || !wait(Hand::Other,5)) return 9;
    if(!publish(R"({"hand":1,"slot":6})") || !wait(Hand::Other,6)) return 11;
    if(!publish(R"({"hand":1})") || !wait(Hand::Unknown)) return 12;
    if(!publish(R"({"hand":0,"slot":7})") || !wait(Hand::Unknown,7)) return 13;
    if(!fs::remove(file) || !wait(Hand::Unknown)) return 10;
    std::puts("PASS: file monitor, replacement, expiry, process age, malformed and missing state.");
    return 0;
}
