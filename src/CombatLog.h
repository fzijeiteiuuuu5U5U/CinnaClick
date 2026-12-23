#pragma once
#include "HandMonitor.h"
#include <array>
#include <deque>
#include <filesystem>
#include <fstream>
#include <vector>
#include <cstdio>

namespace cinnaclick {
namespace combat {
using U64=std::uint64_t;
inline U64 utcMs() {
    FILETIME now{};
    GetSystemTimePreciseAsFileTime(&now);
    return timeMs(now)-HitSample::epochDelta;
}
struct Sample {
    U64 ms=0;
    const char* event=nullptr;
    unsigned slot=0,minCps=0,maxCps=0;
    bool perfect=false,lead=false;
    U64 advanceUs=0;
    Hit phase=Hit::Unavailable;
    SmartSettings smart{};
    DragSettings drag{};
    unsigned cap=0;
};
struct Event { U64 id,ms,kind,target,cm,sequence; };
struct Batch {
    U64 boot=0,stamp=0;
    bool ready=false;
    std::vector<Event> events;
    static bool parse(std::string_view raw,Batch& result) {
        const auto start=raw.find(R"(,"log":[)");
        if(start==std::string_view::npos || !HitSample::parse(raw) ||
           raw.size()<start+12 || raw.substr(raw.size()-2)!="]}") return false;
        Batch temp;
        temp.stamp=HitSample::parse(raw)>>16;
        raw.remove_prefix(start+8);
        raw.remove_suffix(2);
        auto take=[&](U64& number,bool first=false) {
            if(!first) {
                if(raw.empty() || raw[0]!=',') return false;
                raw.remove_prefix(1);
            }
            const auto part=std::from_chars(raw.data(),raw.data()+raw.size(),number);
            if(part.ec!=std::errc{}) return false;
            raw.remove_prefix(part.ptr-raw.data());
            return true;
        };
        U64 ready;
        if(!take(temp.boot,true) || !take(ready) || !temp.boot || ready>1) return false;
        temp.ready=ready!=0;
        while(!raw.empty()) {
            Event e{};
            if(!take(e.id) || !take(e.ms) || !take(e.kind) || !take(e.target)
                || !take(e.cm) || !take(e.sequence) || !e.id || !e.ms || e.ms>temp.stamp
                || e.kind<1 || e.kind>8 || temp.events.size()>=64
                || (!temp.events.empty() && temp.events.back().id+1!=e.id)) return false;
            temp.events.push_back(e);
        }
        result=std::move(temp);
        return true;
    }
};
inline bool readBatch(const std::wstring& path,Batch& result) {
    HANDLE f=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(f==INVALID_HANDLE_VALUE) return false;
    char data[16385]; DWORD size=0;
    const bool ok=ReadFile(f,data,sizeof(data),&size,nullptr) && size<sizeof(data);
    CloseHandle(f);
    return ok && Batch::parse(std::string_view(data,size),result);
}

inline constexpr auto Header="utc_ms;run;event;perfect_hit;anticipate;slot;cps_min;cps_max;target;distance_cm;advance_us;sequence;phase;first_hit"
    ";smart_clicking;smart_chance;smart_start_min;smart_start_max;smart_end_min;smart_end_max;smart_duration_min;smart_duration_max;smart_hurttime"
    ";drag_click;drag_peak;drag_length;drag_pause_ms;cps_limit";
class Ledger {
    struct Period { Sample profile; U64 run; U64 until=0; };
    std::deque<Period> periods_;
    U64 run_=0,boot_=0,last_=0;
    std::ostream& out_;
    void write(const Sample& s,U64 run,U64 id=0,U64 cm=0,U64 seq=0) {
        out_<<s.ms<<';'<<run<<';'<<s.event<<';'<<s.perfect<<';'<<s.lead<<';'
            <<s.slot<<';'<<s.minCps<<';'<<s.maxCps<<';'<<id<<';'<<cm<<';'
            // Preserve the historical first_hit column for readers of mixed CSVs.
            <<s.advanceUs<<';'<<seq<<';'<<unsigned(s.phase)<<';'<<s.perfect
            <<';'<<s.smart.enabled<<';'<<s.smart.chance<<';'<<s.smart.start.low<<';'<<s.smart.start.high
            <<';'<<s.smart.end.low<<';'<<s.smart.end.high<<';'<<s.smart.duration.low<<';'<<s.smart.duration.high
            <<';'<<s.smart.adaptive<<';'<<s.drag.enabled<<';'<<s.drag.peak
            <<';'<<s.drag.length<<';'<<s.drag.pauseMs<<';'<<s.cap<<'\n';
    }
public:
    explicit Ledger(std::ostream& out):out_(out){out_<<Header<<'\n';}
    void input(const Sample& s) {
        if(s.event==nullptr) {
            if(!periods_.empty() && !periods_.back().until) {
                auto& p=periods_.back();p.until=s.ms;
                auto end=p.profile; end.ms=s.ms; end.event="stop";write(end,p.run);
            }
        } else if(std::string_view(s.event)=="start") {
            periods_.push_back({s,++run_});write(s,run_);
        } else if(!periods_.empty() && !periods_.back().until) write(s,run_);
    }
    void gap(U64 now) {
        if(!periods_.empty() && !periods_.back().until) {
            auto line=periods_.back().profile;line.ms=now;line.event="gap";
            write(line,periods_.back().run);
        }
    }
    void observe(const Batch& b,U64 now) {
        if(b.boot!=boot_) {
            if(boot_) gap(now);
            boot_=b.boot;last_=0;
        }
        while(!periods_.empty() && periods_.front().until && now>periods_.front().until+6000)
            periods_.pop_front();
        static constexpr const char* names[]={"","attack","hurt_target","hurt_self","gap","death_target","death_self","attack_open","player_entry"};
        for(const auto& e:b.events) {
            if(e.id<=last_) continue;
            if(last_ && e.id!=last_+1) gap(now);
            last_=e.id;
            // Bind delayed snapshots to what was enabled at observation time.
            for(auto i=periods_.rbegin();i!=periods_.rend();++i) {
                if(e.ms<i->profile.ms || (i->until && e.ms>=i->until)) continue;
                auto line=i->profile;line.ms=e.ms;line.event=names[e.kind];
                write(line,i->run,e.target,e.cm,e.sequence);
                break;
            }
        }
    }
};

// One producer, the input thread. A bounded ring keeps file access, waits,
// allocations and serialization off the physical mouse and keyboard paths.
class Journal {
    static constexpr unsigned Capacity=4096;
    std::array<Sample,Capacity> ring_{};
    std::atomic<unsigned> head_{0},tail_{0};
    std::atomic<bool> stop_{false};
    std::thread worker_;
    bool active_=false;
    unsigned slot_=0,cap_=0;
    std::filesystem::path csv_;
    void enqueue(Sample sample) {
        sample.cap=cap_;
        const auto head=head_.load(std::memory_order_relaxed);
        if(head-tail_.load(std::memory_order_acquire)>=Capacity){++lost;return;}
        ring_[head%Capacity]=sample;
        head_.store(head+1,std::memory_order_release);
    }
    void drain(Ledger& ledger) {
        unsigned tail=tail_.load(std::memory_order_relaxed);
        const auto head=head_.load(std::memory_order_acquire);
        while(tail!=head) ledger.input(ring_[tail++%Capacity]);
        tail_.store(tail,std::memory_order_release);
    }
    void writeLoop(std::wstring source) {
        std::error_code ec;
        std::filesystem::create_directories(csv_.parent_path(),ec);
        if(ec || std::filesystem::exists(csv_,ec)){failed=true;return;}
        std::ofstream file(csv_,std::ios::binary);
        if(!file){failed=true;return;}
        Ledger ledger(file);
        unsigned dropped=0;
        bool previouslyLive=false;
        for(;;) {
            const bool final=stop_.load();
            Batch batch;
            const bool read=readBatch(source,batch);
            const auto now=utcMs();
            drain(ledger);
            const bool live=read && batch.ready && batch.stamp<=now+100 && batch.stamp+9500>=now;
            if(previouslyLive && !live) ledger.gap(now);
            previouslyLive=live;
            receiving=live;
            if(dropped!=lost.load()){dropped=lost.load();ledger.gap(now);}
            if(read) ledger.observe(batch,now);
            file.flush();
            if(!file){failed=true;return;}
            if(final) return;
            Sleep(75);
        }
    }
public:
    std::atomic<unsigned> lost{0};
    std::atomic<bool> failed{false},receiving{false};
    void start(const std::filesystem::path& directory,const std::wstring& source) {
        csv_=directory/(L"CinnaClick-"+std::to_wstring(utcMs())+L"-"+std::to_wstring(GetCurrentProcessId())+L".csv");
        worker_=std::thread(&Journal::writeLoop,this,source);
    }
    const std::filesystem::path& path() const {return csv_;}
    void close() {
        if(active_){enqueue({utcMs()});active_=false;}
    }
    void sync(bool armed,const Context& c,const Settings& left,unsigned cap=0) {
        const bool active=armed && c.gameFocused && c.cursorHidden;
        if(active_ && (!active || slot_!=c.slot || cap_!=cap)) close();
        if(active && !active_) {
            slot_=c.slot;cap_=cap;active_=true;
            enqueue({utcMs(),"start",slot_,left.minCps,left.maxCps,left.perfectHit,left.anticipate,0,Hit::Unavailable,left.smart,left.drag});
        }
    }
    void click(unsigned side,bool physical,const Context& c,const Settings& settings,const Settings& left,U64 us=0,bool prep=false,bool first=false) {
        if(!active_ || !c.gameFocused || !c.cursorHidden) return;
        const char* tag=side?(physical?"right_press":"right_repeat"):
            physical?"left_press":first?"left_first":!us?"left_repeat":prep?"left_prepare":
            (c.hit.timed() || c.hit.signal==Hit::Lead)?"left_lead":"left_advanced";
        enqueue({utcMs(),tag,c.slot,settings.minCps,settings.maxCps,left.perfectHit,left.anticipate,us,c.hit.signal,left.smart,left.drag});
    }
    void holdRelease(const Settings& left) {
        if(active_ && (left.drag.enabled || cap_) && left.allows(slot_))
            enqueue({utcMs(),left.drag.enabled?"drag_release":"hold_release",slot_,left.minCps,left.maxCps,left.perfectHit,left.anticipate,0,Hit::Unavailable,left.smart,left.drag});
    }
    void limited(unsigned side,const Context& c,const Settings& left) {
        if(active_ && cap_)
            enqueue({utcMs(),side?"right_limited":"cps_limited",c.slot,left.minCps,left.maxCps,left.perfectHit,left.anticipate,0,c.hit.signal,left.smart,left.drag});
    }
    void filtered(const Context& c,const Settings& left) {
        if(!active_ || !c.gameFocused || !c.cursorHidden) return;
        enqueue({utcMs(),"smart_filtered",c.slot,left.minCps,left.maxCps,left.perfectHit,left.anticipate,0,c.hit.signal,left.smart,left.drag});
    }
    void finish(){stop_=true;if(worker_.joinable())worker_.join();}
    ~Journal(){finish();}
};
} // namespace combat
} // namespace cinnaclick
