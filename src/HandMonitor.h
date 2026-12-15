#pragma once
#include "ClickPolicy.h"
#include <windows.h>
#include <atomic>
#include <string>
#include <string_view>
#include <thread>

namespace cinnaclick {
inline std::uint64_t timeMs(FILETIME file) {
    return ((std::uint64_t(file.dwHighDateTime)<<32)|file.dwLowDateTime)/10000;
}

class HandMonitor {
    // One atomic publishes the timestamp, selected slot and hand together.
    // Mouse/keyboard hooks never open files, block on a lock or wait for a mod.
    std::atomic<std::uint64_t> sample_{0};
    HANDLE stop_=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    HANDLE changed_=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    std::thread thread_;

    static std::uint64_t read(const std::wstring& path) {
        HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
            nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file==INVALID_HANDLE_VALUE) return 0;
        FILETIME stamp{}; char data[20]{}; DWORD size=0;
        const bool ok=GetFileTime(file,nullptr,nullptr,&stamp) &&
            ReadFile(file,data,sizeof(data),&size,nullptr) && size==19;
        CloseHandle(file);
        if(!ok) return 0;
        const std::string_view value(data,size);
        if(value.substr(0,8)!=R"({"hand":)" || value.substr(9,8)!=R"(,"slot":)" || data[18]!='}'
            || data[8]<'0' || data[8]>'2' || data[17]<'1' || data[17]>'9') return 0;
        return (timeMs(stamp)<<6)|(unsigned(data[17]-'0')<<2)|unsigned(data[8]-'0');
    }
    void watch(std::wstring folder) {
        const auto path=folder+L"\\CinnaClickHand.settings.json";
        HANDLE changes=INVALID_HANDLE_VALUE;
        for(;;) {
            if(changes==INVALID_HANDLE_VALUE) {
                changes=FindFirstChangeNotificationW(folder.c_str(),FALSE,
                    FILE_NOTIFY_CHANGE_FILE_NAME|FILE_NOTIFY_CHANGE_LAST_WRITE);
            }
            const auto next=read(path);
            if(sample_.exchange(next)!=next) SetEvent(changed_);
            HANDLE events[]={stop_,changes};
            const DWORD result=WaitForMultipleObjects(changes==INVALID_HANDLE_VALUE?1:2,events,FALSE,1000);
            if(result==WAIT_OBJECT_0 || result==WAIT_FAILED) break;
            if(result==WAIT_OBJECT_0+1 && !FindNextChangeNotification(changes)) {
                FindCloseChangeNotification(changes);changes=INVALID_HANDLE_VALUE;
            }
        }
        if(changes!=INVALID_HANDLE_VALUE) FindCloseChangeNotification(changes);
    }
public:
    HandMonitor()=default;
    HandMonitor(const HandMonitor&)=delete;
    HandMonitor& operator=(const HandMonitor&)=delete;
    bool start(const std::wstring& folder) {
        if(!stop_ || !changed_ || folder.empty() || thread_.joinable()) return false;
        thread_=std::thread(&HandMonitor::watch,this,folder);
        return true;
    }
    ~HandMonitor() {
        if(stop_) SetEvent(stop_);
        if(thread_.joinable()) thread_.join();
        if(changed_) CloseHandle(changed_);
        if(stop_) CloseHandle(stop_);
    }
    HANDLE event() const {return changed_;}
    Equipment current(std::uint64_t processStart=0) const {
        const auto sample=sample_.load();
        const auto written=sample>>6;
        FILETIME now{};GetSystemTimeAsFileTime(&now);
        // Never reuse a previous game process's companion. The mod refreshes
        // a known hand every 4 seconds, so tolerate one missed refresh.
        if(!written || written<processStart || timeMs(now)-written>9500) return {};
        return {static_cast<Hand>(sample&3),unsigned((sample>>2)&15)};
    }
};
}
