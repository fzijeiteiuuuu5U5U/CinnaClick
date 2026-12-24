#pragma once
#include "ClickPolicy.h"
#include <windows.h>
#include <atomic>
#include <charconv>
#include <string>
#include <string_view>
#include <thread>

namespace cinnaclick {
inline std::uint64_t timeMs(FILETIME file) {
    return ((std::uint64_t(file.dwHighDateTime)<<32)|file.dwLowDateTime)/10000;
}

// Packed time (Unix ms), target generation and observer phase. Expire
// against observation time, not the asynchronous file's write time.
struct HitSample {
    static constexpr std::uint64_t epochDelta=11644473600000ULL;
    static std::uint64_t parse(std::string_view value,std::uint64_t* observed=nullptr,std::uint64_t* entry=nullptr,
                               SmartMotion* motion=nullptr,std::uint64_t* reserve=nullptr) {
        // 1.4 keeps the timing fields first. The desktop logger parses the
        // rolling combat buffer separately, outside the input path.
        const auto extra=value.find(R"(,"log":[)");
        if(extra!=std::string_view::npos) value=value.substr(0,extra);
        const auto take=[&](std::string_view prefix,std::uint64_t& number) {
            if(value.substr(0,prefix.size())!=prefix) return false;
            value.remove_prefix(prefix.size());
            const auto part=std::from_chars(value.data(),value.data()+value.size(),number);
            if(part.ec!=std::errc{}) return false;
            value.remove_prefix(part.ptr-value.data());
            return true;
        };
        std::uint64_t signal=0,seq=0,stamp=0,onset=0,opened=0,miss=0;
        std::uint64_t smart=unsigned(SmartMotion::Legacy);
        if(!take(R"({"hit":)",signal) || !take(R"(,"seq":)",seq) || !take(R"(,"ms":)",stamp)
            || (value.substr(0,9)==R"(,"start":)" && !take(R"(,"start":)",onset))
            || (value.substr(0,9)==R"(,"entry":)" && !take(R"(,"entry":)",opened))
            || (value.substr(0,9)==R"(,"smart":)" && (!take(R"(,"smart":)",smart) || smart>3))
            || (value.substr(0,11)==R"(,"reserve":)" && !take(R"(,"reserve":)",miss))
            || (miss && (signal!=0 || miss>stamp || stamp-miss>=500))
            || (opened && (signal!=2 || opened>stamp || stamp-opened>=100))
            || (onset && ((signal!=1 && signal!=3) || onset>stamp || stamp-onset>=500))
            || (extra==std::string_view::npos?value!="}":!value.empty()) || signal>5 || seq>8191 || !stamp || stamp>=(1ULL<<48)
            || ((signal>=1 && signal<=3)!=(seq!=0))) return 0;
        if(entry) *entry=opened;
        if(motion) *motion=static_cast<SmartMotion>(smart);
        if(observed) *observed=onset;
        if(reserve) *reserve=miss;
        return (stamp<<16)|(seq<<3)|signal;
    }
    static HitWindow decode(std::uint64_t bits,std::uint64_t processStart,std::uint64_t now) {
        const auto stamp=(bits>>16)+epochDelta;
        const auto signal=static_cast<Hit>(bits&7);
        const auto ttl=signal==Hit::Lead?50u:signal==Hit::Ready?180u:9500u;
        if(!bits || stamp<processStart || stamp>now || now-stamp>=ttl) return {};
        return {signal,unsigned((bits>>3)&8191)};
    }
    static HitWindow timed(std::uint64_t bits,std::uint64_t onset,std::uint64_t processStart,
                           std::uint64_t fileUs,std::int64_t monotonicUs,std::uint64_t reserve=0) {
        const auto now=fileUs/1000;
        auto result=decode(bits,processStart,now);
        if(reserve && result.signal==Hit::Idle) {
            const auto start=reserve+epochDelta;
            if(start>=processStart && start<=now && now-start<500 && now-(bits>>16)-epochDelta<150)
                result.reserveUs=monotonicUs+HitWindow::AimUs-std::int64_t(fileUs-start*1000);
        }
        if(!onset || !result.sequence) return result;
        const auto start=onset+epochDelta;
        if(start<processStart || now<start || now-start>=500 || now-(bits>>16)-epochDelta>=150)
            return {};
        result.onsetMs=onset;
        result.targetUs=monotonicUs+HitWindow::AimUs-std::int64_t(fileUs-start*1000);
        return result;
    }
};

class HandMonitor {
    // One atomic publishes the timestamp, selected slot and hand together.
    // Mouse/keyboard hooks never open files, block on a lock or wait for a mod.
    std::atomic<std::uint64_t> sample_{0};
    std::atomic<std::uint64_t> hit_{0};
    std::atomic<std::uint64_t> onset_{0},entry_{0},reserve_{0};
    std::atomic<SmartMotion> motion_{SmartMotion::Legacy};
    std::atomic<unsigned> version_{0};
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
    static std::uint64_t readHit(const std::wstring& path,std::uint64_t& onset,std::uint64_t& entry,SmartMotion& motion,std::uint64_t& reserve) {
        HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
            nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file==INVALID_HANDLE_VALUE) return 0;
        char data[160]{};DWORD size=0;
        const bool ok=ReadFile(file,data,sizeof(data),&size,nullptr);
        CloseHandle(file);
        return ok?HitSample::parse(std::string_view(data,size),&onset,&entry,&motion,&reserve):0;
    }
    void watch(std::wstring folder) {
        const auto path=folder+L"\\CinnaClickHand.settings.json";
        const auto hitPath=folder+L"\\CinnaClickHit.settings.json";
        HANDLE changes=INVALID_HANDLE_VALUE;
        for(;;) {
            if(changes==INVALID_HANDLE_VALUE) {
                changes=FindFirstChangeNotificationW(folder.c_str(),FALSE,
                    FILE_NOTIFY_CHANGE_FILE_NAME|FILE_NOTIFY_CHANGE_LAST_WRITE);
            }
            const auto next=read(path);
            std::uint64_t onset=0,entry=0,reserve=0;
            SmartMotion motion=SmartMotion::Legacy;
            const auto hit=readHit(hitPath,onset,entry,motion,reserve);
            const bool handChanged=sample_.exchange(next)!=next;
            const bool hitChanged=hit_.load()!=hit || onset_.load()!=onset || entry_.load()!=entry || motion_.load()!=motion || reserve_.load()!=reserve;
            if(hitChanged) {
                ++version_;
                hit_=hit;onset_=onset;entry_=entry;motion_=motion;reserve_=reserve;
                ++version_;
            }
            if(hitChanged || handChanged) SetEvent(changed_);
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
    HitWindow hit(std::uint64_t processStart=0,std::int64_t monotonicUs=0) const {
        const auto v=version_.load();
        const auto bits=hit_.load(),onset=onset_.load(),entry=entry_.load(),reserve=reserve_.load();
        const auto motion=motion_.load();
        if((v&1) || v!=version_.load()) return {};
        FILETIME now{};GetSystemTimePreciseAsFileTime(&now);
        const auto fileUs=((std::uint64_t(now.dwHighDateTime)<<32)|now.dwLowDateTime)/10;
        auto result=HitSample::timed(bits,onset,processStart,fileUs,monotonicUs,reserve);
        if(result.signal!=Hit::Unavailable) result.motion=motion;
        const auto opened=entry+HitSample::epochDelta;
        if(result.signal==Hit::Ready && entry && opened>=processStart && fileUs/1000>=opened && fileUs/1000-opened<100) result.entryMs=entry;
        return result;
    }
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
