#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <string>
#include <thread>
#include <mutex>
#include "ClickPolicy.h"
#include "HandMonitor.h"
#include "Preferences.h"
#include "CombatLog.h"
#include <shellapi.h>

using namespace cinnaclick;
namespace {
constexpr UINT Refresh=WM_APP+1,Configure=WM_APP+2,QuitWorker=WM_APP+3,Binding=WM_APP+4;
constexpr int BindId=101,RightId=102,InventoryId=103,StopId=104,PickaxeId=105;
constexpr int PerfectId=106,LeadId=107;
constexpr int JournalId=108,ReportId=109,FolderId=144;
constexpr int SmartId=146,SmartOptionsId=147;
constexpr int ClassicId=148,DragId=149,DragOptionsId=150;
constexpr int LimiterId=151,LimitSliderId=152;
constexpr int RateBase=110,SlotBase=120,AllBase=140,ClearBase=142;
constexpr ULONG_PTR InputTag=0x43494E4E41434C4BULL;
constexpr COLORREF Background=RGB(15,20,29),Card=RGB(23,31,43),Ink=RGB(230,237,245),Muted=RGB(147,164,185),Mint=RGB(123,231,201);
HWND window=nullptr,bindButton=nullptr,rateEdit[4]{},inventoryBox=nullptr,rightBox=nullptr,pickaxeBox=nullptr;
HWND perfectBox=nullptr,leadBox=nullptr;
HWND journalBox=nullptr,smartBox=nullptr;
HWND dragOptions=nullptr;
HWND limiterBox=nullptr,limitSlider=nullptr;
combat::Journal journal;
HFONT bodyFont=nullptr,titleFont=nullptr,statusFont=nullptr;
HBRUSH backgroundBrush=nullptr,cardBrush=nullptr;
std::atomic<DWORD> inputThreadId{0};
std::atomic<bool> capture{false},enabled{false},gameFocused{false},cursorHidden{false},failed{false};
std::atomic<bool> holding[2]{};
std::atomic<bool> quitRequested{false};
HandMonitor handMonitor;
std::atomic<std::uint64_t> repeats[2]{};
std::atomic<std::uint64_t> assisted{0}, firstAdvances{0},smartFiltered{0};
std::atomic<std::uint64_t> limited{0};
std::atomic<unsigned> outputCps[2]{};
std::wstring iniPath;
ClickPolicy policy[2]; // Owned by the input thread.
Preferences prefs,config,pending; // UI, input and transfer snapshot respectively.
std::mutex pendingMutex;
void readConfig() {std::lock_guard<std::mutex> lock(pendingMutex);config=pending;}
HHOOK mouseHook=nullptr,keyHook=nullptr;
LARGE_INTEGER frequency{};

std::int64_t micros() {
    LARGE_INTEGER t{};QueryPerformanceCounter(&t);
    return t.QuadPart/frequency.QuadPart*1000000+(t.QuadPart%frequency.QuadPart)*1000000/frequency.QuadPart;
}
std::wstring keyName(unsigned vk) {
    wchar_t text[64]{};UINT scan=MapVirtualKeyW(vk,MAPVK_VK_TO_VSC);
    LONG parameter=static_cast<LONG>(scan<<16);
    if(vk==VK_INSERT || vk==VK_DELETE || vk==VK_HOME || vk==VK_END || vk==VK_PRIOR || vk==VK_NEXT || (vk>=VK_LEFT && vk<=VK_DOWN)) parameter|=1<<24;
    if(GetKeyNameTextW(parameter,text,64)) return text;
    return L"Touche "+std::to_wstring(vk);
}
bool validBinding(unsigned vk) {
    return vk>=VK_BACK && vk<=0xFE && vk!=VK_ESCAPE && vk!=VK_LWIN && vk!=VK_RWIN
        && vk!=VK_SHIFT && vk!=VK_CONTROL && vk!=VK_MENU
        && vk!=VK_LSHIFT && vk!=VK_RSHIFT && vk!=VK_LCONTROL && vk!=VK_RCONTROL && vk!=VK_LMENU && vk!=VK_RMENU;
}
Context context() {
    const HWND foreground=GetForegroundWindow();DWORD pid=0;
    if(foreground) GetWindowThreadProcessId(foreground,&pid);
    static HWND cached=nullptr;static DWORD cachedPid=0;static bool target=false;
    static std::uint64_t gameStart=0;
    if(foreground!=cached || pid!=cachedPid) {
        cached=foreground;cachedPid=pid;target=false;gameStart=0;
        const HANDLE process=pid?OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid):nullptr;
        if(process) {
            wchar_t path[32768]{};DWORD size=32768;
            if(QueryFullProcessImageNameW(process,0,path,&size)) {
                const wchar_t* name=wcsrchr(path,L'\\');name=name?name+1:path;
                target=_wcsicmp(name,L"cinnabar.exe")==0;
                FILETIME start{},exitTime{},kernel{},user{};
                if(target && GetProcessTimes(process,&start,&exitTime,&kernel,&user)) gameStart=timeMs(start);
            }
            CloseHandle(process);
        }
    }
    wchar_t title[128]{};
    if(target) GetWindowTextW(foreground,title,128);
    // Restrict input to the actual desktop game window, never a launcher child
    // or an unrelated executable whose title happens to mention Minecraft.
    const bool game=target && wcscmp(title,L"Cinnabar")==0;
    CURSORINFO cursor{sizeof(cursor)};
    const bool hidden=game && GetCursorInfo(&cursor) && !(cursor.flags&CURSOR_SHOWING);
    gameFocused=game;cursorHidden=hidden;
    const auto item=game && gameStart?handMonitor.current(gameStart):Equipment{};
    const auto& left=config.side[0];
    const auto hit=game && gameStart && (left.perfectHit || left.smart.enabled || config.journal)?handMonitor.hit(gameStart,micros()):HitWindow{};
    return {game,hidden,item.hand,item.slot,hit};
}
bool inject(unsigned side,bool down) {
    INPUT event{};event.type=INPUT_MOUSE;
    event.mi.dwFlags=side?(down?MOUSEEVENTF_RIGHTDOWN:MOUSEEVENTF_RIGHTUP):(down?MOUSEEVENTF_LEFTDOWN:MOUSEEVENTF_LEFTUP);
    event.mi.dwExtraInfo=InputTag;
    return SendInput(1,&event,sizeof(event))==1;
}
void release() {
    journal.close();
    for(unsigned i=0;i<2;++i) {
        if(policy[i].ownsDown()) inject(i,false);
        policy[i].cancel();holding[i]=false;
    }
}
void publish() {
    const auto now=micros();
    enabled=policy[0].enabled;
    limited=policy[0].limited+policy[1].limited;
    assisted=policy[0].assisted;
    smartFiltered=policy[0].filtered;
    for(unsigned i=0;i<2;++i) {
        holding[i]=policy[i].physicallyHeld;
        repeats[i]=policy[i].emitted;
        outputCps[i]=policy[i].outputCps(now);
    }
}
void disable() {
    release();
    for(auto& button:policy) button.enabled=false;
    publish();
}
LRESULT CALLBACK mouseProc(int code,WPARAM message,LPARAM data) {
    if(code==HC_ACTION) {
        const auto* event=reinterpret_cast<const MSLLHOOKSTRUCT*>(data);
        if(!(event->flags&LLMHF_INJECTED) && event->dwExtraInfo!=InputTag) {
            const unsigned i=message==WM_RBUTTONDOWN || message==WM_RBUTTONUP ? 1u:0u;
            if(message==WM_LBUTTONDOWN || message==WM_RBUTTONDOWN) {
                const auto where=context();
                policy[i].physicalDown(micros(),where,config.side[i]);
                journal.sync(config.journal && policy[0].enabled,where,config.side[0],config.limiter.cap());
                if(policy[i].permitted(where,config.side[i]))
                    journal.click(i,true,where,config.side[i],config.side[0]);
                publish();
            } else if(message==WM_LBUTTONUP || message==WM_RBUTTONUP) {
                if(!i && policy[0].physicallyHeld)
                    journal.holdRelease(config.side[0]);
                policy[i].physicalUp();publish();
            }
        }
    }
    return CallNextHookEx(nullptr,code,message,data);
}
LRESULT CALLBACK keyProc(int code,WPARAM message,LPARAM data) {
    if(code==HC_ACTION) {
        const auto* event=reinterpret_cast<const KBDLLHOOKSTRUCT*>(data);
        // This hook observes only the chosen shortcut. No text is recorded.
        static ShortcutLatch latch;
        const bool down=message==WM_KEYDOWN || message==WM_SYSKEYDOWN;
        if(!down) latch.update(event->vkCode,false);
        if(capture.load() && down && GetForegroundWindow()==window) {
            if(event->vkCode==VK_ESCAPE) {capture=false;PostMessageW(window,Binding,0,0);return 1;}
            if(validBinding(event->vkCode)) {
                capture=false;latch.update(event->vkCode,true);
                PostMessageW(window,Binding,event->vkCode,0);return 1;
            }
        }
        if(event->vkCode==config.key) {
            if(down && latch.update(event->vkCode,true)) {
                const auto where=context();
                if(where.gameFocused && !(event->flags&LLKHF_ALTDOWN)
                    && !(GetAsyncKeyState(VK_CONTROL)&0x8000) && !(GetAsyncKeyState(VK_LWIN)&0x8000) && !(GetAsyncKeyState(VK_RWIN)&0x8000)) {
                    if(policy[0].enabled) release();
                    for(auto& button:policy) button.toggle(where);
                    publish();PostMessageW(window,Refresh,0,0);return 1;
                }
            }
        }
    }
    return CallNextHookEx(nullptr,code,message,data);
}
void inputMain() {
    MSG message{};PeekMessageW(&message,nullptr,0,0,PM_NOREMOVE);
    inputThreadId=GetCurrentThreadId();
    readConfig();
    const unsigned seed=unsigned(micros())^GetCurrentProcessId();
    policy[0].seed(seed);policy[1].seed(seed^0x9e3779b9u);
    mouseHook=SetWindowsHookExW(WH_MOUSE_LL,mouseProc,GetModuleHandleW(nullptr),0);
    keyHook=SetWindowsHookExW(WH_KEYBOARD_LL,keyProc,GetModuleHandleW(nullptr),0);
    HANDLE timer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
    if(!timer) timer=CreateWaitableTimerW(nullptr,FALSE,nullptr);
    if(!mouseHook || !keyHook || !timer) {failed=true;PostMessageW(window,Refresh,0,0);}
    bool running=mouseHook && keyHook && timer;
    while(running && !quitRequested.load()) {
        while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) {
            if(message.message==QuitWorker) {running=false;break;}
            if(message.message==Configure) {
                release();readConfig();
            } else if(message.message==WM_APP+10) {
                disable();
            } else {TranslateMessage(&message);DispatchMessageW(&message);}
        }
        if(!running) break;
        const auto now=micros();
        const auto where=context();
        const unsigned cap=config.limiter.cap();
        journal.sync(config.journal && policy[0].enabled,where,config.side[0],cap);
        std::int64_t deadline=0;
        for(unsigned i=0;i<2;++i) {
            auto& button=policy[i];
            const auto& settings=config.side[i];
            auto edge=button.update(now,where,settings);
            auto checked=where;
            if(edge==ClickPolicy::Edge::Down || edge==ClickPolicy::Edge::RestoreHold) {
                checked=context();
                const auto before=button.filtered;
                const auto priorLimited=button.limited;
                edge=button.checkPress(edge,checked,settings,cap);
                if(button.filtered!=before) journal.filtered(checked,settings);
                if(button.limited!=priorLimited) journal.limited(i,checked,config.side[0]);
            }
            if(edge!=ClickPolicy::Edge::None && !inject(i,edge!=ClickPolicy::Edge::Up)) {
                if(edge==ClickPolicy::Edge::Down) button.discardPress();
                disable();failed=true;PostMessageW(window,Refresh,0,0);break;
            }
            if(edge==ClickPolicy::Edge::Down) {
                button.delivered(micros());
                journal.sync(config.journal && policy[0].enabled,checked,config.side[0],cap);
                if(button.firstAdvanced()) ++firstAdvances;
                journal.click(i,false,checked,settings,config.side[0],button.advancedUs(),button.preparing(),button.firstAdvanced());
            }
            const auto dueAt=button.deadline(where,settings);
            if(dueAt && (!deadline || dueAt<deadline)) deadline=dueAt;
        }
        publish();
        // No busy loop and no Sleep-based startup. The hook passes the first
        // click immediately. A high-resolution timer services later edges.
        const auto until=deadline?std::clamp<std::int64_t>(deadline-micros(),100,2000):50000;
        LARGE_INTEGER due{};due.QuadPart=-until*10;
        if(!SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE)) {failed=true;break;}
        HANDLE events[]={timer,handMonitor.event()};
        MsgWaitForMultipleObjectsEx(events[1]?2:1,events,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    }
    disable();
    if(mouseHook) UnhookWindowsHookEx(mouseHook);
    if(keyHook) UnhookWindowsHookEx(keyHook);
    if(timer) CloseHandle(timer);
    inputThreadId=0;
}
void save() {
    if(!savePreferences(iniPath,prefs)) {
        MessageBoxW(window,L"Impossible d'enregistrer CinnaClick.ini dans ce dossier.",L"CinnaClick",MB_OK|MB_ICONERROR);
    }
    {std::lock_guard<std::mutex> lock(pendingMutex);pending=prefs;}
    if(const auto thread=inputThreadId.load()) PostThreadMessageW(thread,Configure,0,0);
}
void text(HDC dc,const wchar_t* value,int x,int y,int width,int height,COLORREF color,HFONT font,UINT flags=DT_LEFT|DT_VCENTER|DT_SINGLELINE) {
    SelectObject(dc,font);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,color);
    RECT rect{x,y,x+width,y+height};DrawTextW(dc,value,-1,&rect,flags);
}
void fill(HDC dc,int x,int y,int width,int height,COLORREF color) {
    RECT rect{x,y,x+width,y+height};const auto brush=CreateSolidBrush(color);FillRect(dc,&rect,brush);DeleteObject(brush);
}
unsigned countSlots(unsigned mask) {
    unsigned n=0;
    while(mask) {mask&=mask-1;++n;}
    return n;
}
constexpr int panelTop(unsigned i) {return 128+int(i)*144;}
std::wstring status(Equipment item) {
    if(failed.load()) return L"Erreur d’entrée Windows";
    if(capture.load()) return L"Appuie sur la touche choisie";
    if(!enabled.load()) return L"Désactivé";
    if(!gameFocused.load()) return L"En pause · Cinnabar en arrière-plan";
    if(prefs.side[0].noInventory && !cursorHidden.load()) return L"En pause · inventaire ou menu";
    if(!item.slot) return L"En pause · case inconnue";
    const bool left=prefs.side[0].allows(item.slot) && (!prefs.side[0].noPickaxe || item.hand==Hand::Other);
    const bool right=prefs.side[1].active && prefs.side[1].allows(item.slot);
    if(left && holding[0] && right && holding[1]) return L"Actif · gauche et droit";
    if(left && holding[0]) return L"Actif · clic gauche";
    if(right && holding[1]) return L"Actif · clic droit";
    if(!left && !right) {
        if(prefs.side[0].allows(item.slot) && prefs.side[0].noPickaxe)
            return item.hand==Hand::Pickaxe?L"En pause · pioche en main":L"En pause · objet inconnu";
        return L"En pause · case non autorisée";
    }
    return left?(right?L"Prêt · gauche et droit":L"Prêt · clic gauche"):L"Prêt · clic droit";
}
const wchar_t* hitStatus() {
    if(!prefs.side[0].perfectHit) return L"Perfect Hit avance le premier clic sur joueur et les reprises après un dégât.";
    switch(handMonitor.hit().signal) {
        case Hit::Blocked: return L"Perfect Hit indisponible sur ce serveur.";
        case Hit::Unavailable: return L"Signal absent  ·  Vérifie le module CinnaClickHit dans Cinnabar.";
        case Hit::Ready: return L"Cible sous le viseur  ·  Fenêtre de frappe ouverte.";
        case Hit::Lead: return prefs.side[0].anticipate?L"Fin estimée du flash  ·  Anticipation.":L"Attente de la fin du flash.";
        case Hit::Hurt: return L"Cible touchée  ·  Flash en cours.";
        default: return L"Clic gauche  ·  En attente d’une cible sous le viseur.";
    }
}
void paint(HDC dc) {
    RECT client{};GetClientRect(window,&client);FillRect(dc,&client,backgroundBrush);
    text(dc,L"CINNACLICK",24,7,270,42,Ink,titleFont);
    text(dc,L"Raccourci commun",276,11,142,36,Muted,bodyFont);
    fill(dc,24,59,578,59,Card);fill(dc,24,59,4,59,enabled.load()?Mint:Muted);
    const auto item=handMonitor.current();
    const auto state=status(item);
    text(dc,state.c_str(),42,62,540,28,enabled.load()?Mint:Ink,statusFont);
    std::wstring hint=L"En attente de la barre rapide de Cinnabar";
    if(item.slot) {
        hint=L"Case "+std::to_wstring(item.slot);
        hint+=item.hand==Hand::Other?L"   ·   Autre objet ou main vide":
              item.hand==Hand::Pickaxe?L"   ·   Pioche":L"   ·   Objet inconnu";
    }
    text(dc,hint.c_str(),42,89,536,24,Muted,bodyFont);
    for(unsigned i=0;i<2;++i) {
        const int y=panelTop(i);
        fill(dc,24,y,578,134,Card);
        if(!i) text(dc,L"Clic gauche",44,y+9,112,30,Ink,statusFont);
        const auto count=prefs.side[i].active?std::to_wstring(repeats[i].load())+L" répétitions":L"Désactivé";
        if(i)text(dc,count.c_str(),165,y+9,164,30,Muted,bodyFont);
        else text(dc,count.c_str(),258,y+46,165,28,Muted,bodyFont,DT_RIGHT|DT_VCENTER|DT_SINGLELINE);
        const auto& d=prefs.side[i].drag;
        if(!i && d.enabled) {
            const auto peak=std::to_wstring(d.peak)+L" CPS · "+std::to_wstring(d.length)+L" clics";
            text(dc,peak.c_str(),342,y+9,126,30,Mint,bodyFont,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        }else{
            text(dc,L"CPS min",337,y+9,65,30,Ink,bodyFont);
            text(dc,L"max",472,y+9,42,30,Ink,bodyFont);
        }
        const auto label=L"Cases autorisées   ·   "+std::to_wstring(countSlots(prefs.side[i].slots))+L" / 9";
        text(dc,label.c_str(),44,y+46,210,28,Muted,bodyFont);
    }
    fill(dc,24,416,578,102,Card);
    const auto n=assisted.load();
    const auto count=std::to_wstring(n)+(n==1?L" clic avancé":L" clics avancés");
    text(dc,count.c_str(),421,422,158,28,prefs.side[0].perfectHit?Mint:Muted,bodyFont,DT_RIGHT|DT_VCENTER|DT_SINGLELINE);
    const auto openings=firstAdvances.load();
    const auto firstStatus=std::to_wstring(openings)+
        (openings==1?L" clic avancé automatiquement à l’ouverture":L" clics avancés automatiquement à l’ouverture");
    const auto signal=handMonitor.hit().signal;
    const bool showCount=prefs.side[0].perfectHit && signal!=Hit::Unavailable && signal!=Hit::Blocked;
    text(dc,showCount?firstStatus.c_str():hitStatus(),44,450,535,24,Muted,bodyFont);
    const auto& smart=prefs.side[0].smart;
    const auto motion=handMonitor.hit().motion;
    std::wstring smartLabel=L"Filtre les répétitions inutiles";
    if(smart.enabled) {
        const auto countFiltered=smartFiltered.load();
        if(motion==SmartMotion::Blocked) smartLabel=L"Indisponible sur ce serveur";
        else if(motion==SmartMotion::Legacy) smartLabel=L"Vérifie CinnaClickHit 1.7";
        else smartLabel=std::to_wstring(countFiltered)+(countFiltered==1?L" clic filtré":L" clics filtrés")+
            L"  ·  "+std::to_wstring(smart.chance)+L" %";
    }
    text(dc,smartLabel.c_str(),215,480,240,28,smart.enabled?Mint:Muted,bodyFont);
    fill(dc,24,528,578,62,Card);
    const auto ceiling=std::to_wstring(SendMessageW(limitSlider,TBM_GETPOS,0,0))+L" CPS max";
    text(dc,ceiling.c_str(),468,533,111,26,prefs.limiter.enabled?Mint:Muted,statusFont,DT_RIGHT|DT_VCENTER|DT_SINGLELINE);
    text(dc,L"Par bouton · sur 1 s",44,560,166,24,Muted,bodyFont);
    const auto output=L"Gauche "+std::to_wstring(outputCps[0].load())+L"   ·   Droit "+std::to_wstring(outputCps[1].load())+
        L"   ·   "+std::to_wstring(limited.load())+L" écartés au total";
    text(dc,output.c_str(),214,560,365,24,Muted,bodyFont,DT_RIGHT|DT_VCENTER|DT_SINGLELINE);
    const auto label=!prefs.journal?L"Journal désactivé":
        journal.failed.load()?L"Erreur d’écriture du journal":
        journal.lost.load()?L"Journal incomplet":
        !journal.receiving.load()?L"En attente de CinnaClickHit 1.7":
        !enabled.load()?L"Prêt · auto désactivé":L"Actif en jeu · horodatage en ms";
    text(dc,label,173,621,278,32,Muted,bodyFont);
    text(dc,L"Cinnabar   /   1.9.0",26,657,220,36,Muted,bodyFont);
}
void redraw(bool all=false) {
    if(all) {
        const auto caption=capture.load()?L"Appuie sur une touche…":keyName(prefs.key);
        SetWindowTextW(bindButton,caption.c_str());
        RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
    } else InvalidateRect(window,nullptr,FALSE);
}
void refreshRates(unsigned side) {
    const auto& s=prefs.side[side];
    SetWindowTextW(rateEdit[2*side],std::to_wstring(s.minCps).c_str());
    SetWindowTextW(rateEdit[2*side+1],std::to_wstring(s.maxCps).c_str());
}
void commitRate(unsigned index) {
    wchar_t value[12]{};GetWindowTextW(rateEdit[index],value,12);
    auto& s=prefs.side[index/2];
    if(*value) {
        const auto n=static_cast<unsigned>(std::clamp(wcstoul(value,nullptr,10),1ul,40ul));
        const auto old=s;
        if(index%2) {s.maxCps=n;s.minCps=std::min(s.minCps,n);}
        else {s.minCps=n;s.maxCps=std::max(s.maxCps,n);}
        if(s.minCps!=old.minCps || s.maxCps!=old.maxCps) save();
    }
    refreshRates(index/2);
}
void drawButton(DRAWITEMSTRUCT& item) {
    const unsigned id=item.CtlID;
    const bool down=(item.itemState&ODS_SELECTED)!=0;
    const bool cell=id>=SlotBase && id<SlotBase+18;
    const bool chosen=(cell && prefs.side[(id-SlotBase)/9].allows((id-SlotBase)%9+1))
        || (id==ClassicId && !prefs.side[0].drag.enabled) || (id==DragId && prefs.side[0].drag.enabled);
    const auto back=chosen?(down?RGB(73,186,159):Mint):
        down?RGB(40,67,78):cell?RGB(38,49,66):RGB(33,45,62);
    const int width=item.rcItem.right,height=item.rcItem.bottom;
    fill(item.hDC,0,0,width,height,back);
    wchar_t label[100]{};GetWindowTextW(item.hwndItem,label,100);
    text(item.hDC,label,2,0,width-4,height,chosen?Background:cell?Muted:Mint,
        cell?statusFont:bodyFont,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    if(item.itemState&ODS_FOCUS) DrawFocusRect(item.hDC,&item.rcItem);
}
void refreshMode() {
    const bool drag=prefs.side[0].drag.enabled;
    for(unsigned i=0;i<2;++i) ShowWindow(rateEdit[i],drag?SW_HIDE:SW_SHOWNA);
    ShowWindow(dragOptions,drag?SW_SHOWNA:SW_HIDE);
}
DragSettings dragValues(HWND dialog) {
    const auto value=[&](int id){return unsigned(SendDlgItemMessageW(dialog,id,TBM_GETPOS,0,0));};
    return {true,value(410),value(411),value(412)};
}
void refreshDrag(HWND dialog) {
    const auto d=dragValues(dialog);
    SetDlgItemTextW(dialog,413,(std::to_wstring(d.peak)+L" CPS").c_str());
    SetDlgItemTextW(dialog,414,(std::to_wstring(d.length)+L" clics").c_str());
    SetDlgItemTextW(dialog,415,(std::to_wstring(d.pauseMs)+L" ms").c_str());
    const double cycle=(d.length-1)*1000.0/(d.peak-2)+d.pauseMs;
    const auto tenths=unsigned(10000.0*d.length/cycle+0.5);
    const auto average=L"≈ "+std::to_wstring(tenths/10)+L","+std::to_wstring(tenths%10)+L" CPS en moyenne";
    SetDlgItemTextW(dialog,417,average.c_str());
    InvalidateRect(GetDlgItem(dialog,416),nullptr,FALSE);
}
void drawDrag(HWND dialog,DRAWITEMSTRUCT& item) {
    const auto d=dragValues(dialog);
    const int width=item.rcItem.right,height=item.rcItem.bottom;
    fill(item.hDC,0,0,width,height,Card);
    for(int q=1;q<4;++q)fill(item.hDC,q*width/4,4,1,height-8,RGB(56,72,93));
    DragPattern pattern;
    std::minstd_rand preview(42);
    for(std::int64_t t=0;t<1000000;t+=pattern.afterPress(d,preview,0,0)) {
        const int x=7+int(t*(width-18)/1000000);
        fill(item.hDC,x,8,3,height-16,Mint);
    }
}
INT_PTR CALLBACK dragDialog(HWND dialog,UINT msg,WPARAM w,LPARAM l) {
    auto display=[&](DragSettings d) {
        const unsigned values[]={d.peak,d.length,d.pauseMs};
        const unsigned lo[]={25,3,70},hi[]={40,10,450};
        for(int i=0;i<3;++i) {
            SendDlgItemMessageW(dialog,410+i,TBM_SETRANGE,FALSE,MAKELONG(lo[i],hi[i]));
            SendDlgItemMessageW(dialog,410+i,TBM_SETPAGESIZE,0,i==2?10:1);
            SendDlgItemMessageW(dialog,410+i,TBM_SETPOS,TRUE,values[i]);
        }
        refreshDrag(dialog);
    };
    switch(msg) {
    case WM_INITDIALOG: {
        const BOOL dark=TRUE;DwmSetWindowAttribute(dialog,20,&dark,sizeof(dark));
        display(prefs.side[0].drag);return TRUE;
    }
    case WM_HSCROLL:refreshDrag(dialog);return TRUE;
    case WM_CTLCOLORSTATIC:case WM_CTLCOLORBTN:case WM_CTLCOLORDLG: {
        const auto id=GetDlgCtrlID(reinterpret_cast<HWND>(l));
        SetTextColor(reinterpret_cast<HDC>(w),id>=413 && id<=417?Mint:Ink);
        SetBkColor(reinterpret_cast<HDC>(w),Background);
        return reinterpret_cast<INT_PTR>(backgroundBrush);
    }
    case WM_DRAWITEM: {
        auto& item=*reinterpret_cast<DRAWITEMSTRUCT*>(l);
        if(item.CtlID==416)drawDrag(dialog,item);else drawButton(item);
        return TRUE;
    }
    case WM_COMMAND:
        if(LOWORD(w)==IDCANCEL){EndDialog(dialog,IDCANCEL);return TRUE;}
        if(LOWORD(w)==418){display(DragSettings{});return TRUE;}
        if(LOWORD(w)==IDOK){
            prefs.side[0].drag=dragValues(dialog);
            EndDialog(dialog,IDOK);return TRUE;
        }
    }
    return FALSE;
}
INT_PTR CALLBACK smartDialog(HWND dialog,UINT msg,WPARAM w,LPARAM l) {
    auto display=[&](const SmartSettings& s) {
        const unsigned values[]={s.start.low,s.start.high,s.end.low,s.end.high,
                                 s.duration.low,s.duration.high,s.chance};
        for(int i=0;i<7;++i) {
            SendDlgItemMessageW(dialog,300+i,EM_SETLIMITTEXT,i==6?3:2,0);
            SetDlgItemInt(dialog,300+i,values[i],FALSE);
        }
        CheckDlgButton(dialog,307,s.adaptive?BST_CHECKED:BST_UNCHECKED);
    };
    switch(msg) {
    case WM_INITDIALOG: {
        const BOOL dark=TRUE;DwmSetWindowAttribute(dialog,20,&dark,sizeof(dark));
        display(prefs.side[0].smart);return TRUE;
    }
    case WM_CTLCOLORSTATIC:case WM_CTLCOLORBTN:case WM_CTLCOLOREDIT:case WM_CTLCOLORDLG:
        SetTextColor(reinterpret_cast<HDC>(w),Ink);
        SetBkColor(reinterpret_cast<HDC>(w),msg==WM_CTLCOLOREDIT?Card:Background);
        return reinterpret_cast<INT_PTR>(msg==WM_CTLCOLOREDIT?cardBrush:backgroundBrush);
    case WM_DRAWITEM:drawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(l));return TRUE;
    case WM_COMMAND:
        if(LOWORD(w)==IDCANCEL){EndDialog(dialog,IDCANCEL);return TRUE;}
        if(LOWORD(w)==308){display(SmartSettings{});return TRUE;}
        if(LOWORD(w)==IDOK) {
            unsigned v[7]{};
            for(int i=0;i<7;++i) {
                BOOL valid=FALSE;
                v[i]=GetDlgItemInt(dialog,300+i,&valid,FALSE);
                if(!valid || v[i]>(i==6?100u:10u) || (i%2 && v[i]<v[i-1])) {
                    MessageBoxW(dialog,L"Indique des plages croissantes de 0 à 10 ticks et une probabilité de 0 à 100 %.",L"Smart Clicking",MB_ICONWARNING);
                    SetFocus(GetDlgItem(dialog,300+i));return TRUE;
                }
            }
            if(v[1]>=v[2]) {
                MessageBoxW(dialog,L"Le seuil bas doit rester inférieur au seuil haut.",L"Smart Clicking",MB_ICONWARNING);
                return TRUE;
            }
            auto& s=prefs.side[0].smart;
            s.start={v[0],v[1]};s.end={v[2],v[3]};s.duration={v[4],v[5]};
            s.chance=v[6];s.adaptive=IsDlgButtonChecked(dialog,307)==BST_CHECKED;
            EndDialog(dialog,IDOK);return TRUE;
        }
    }
    return FALSE;
}
bool showReport(bool folder) {
    const auto& file=journal.path();
    if(file.empty() || journal.failed.load()) return false;
    auto destination=file.parent_path();
    if(!folder) {
        const auto info=FindResourceW(nullptr,MAKEINTRESOURCEW(201),RT_RCDATA);
        const auto resource=info?LoadResource(nullptr,info):nullptr;
        const auto data=resource?static_cast<const char*>(LockResource(resource)):nullptr;
        if(!data) return false;
        std::string html(data,SizeofResource(nullptr,info));
        const auto marker=html.find("{{CSV}}");
        if(marker==std::string::npos) return false;
        std::ifstream in(file,std::ios::binary);
        if(!in) return false;
        destination=file;destination.replace_extension(L".html");
        std::ofstream out(destination,std::ios::binary);
        out.write(html.data(),marker);
        std::string line;
        while(std::getline(in,line)) {
            if(line.size()>512 || line.find_first_not_of("0123456789;abcdefghijklmnopqrstuvwxyz_")!=std::string::npos)
                return false;
            out<<line<<'\n';
        }
        out<<html.substr(marker+7);
        out.close();
        if(!out || in.bad()) return false;
    }
    return reinterpret_cast<INT_PTR>(ShellExecuteW(window,L"open",destination.c_str(),nullptr,nullptr,SW_SHOW))>32;
}
LRESULT CALLBACK windowProc(HWND hwnd,UINT message,WPARAM w,LPARAM l) {
    switch(message) {
    case WM_CREATE: {
        window=hwnd;
        const auto make=[&](const wchar_t* type,const wchar_t* title,DWORD style,int x,int y,int width,int height,int id) {
            auto child=CreateWindowExW(0,type,title,WS_CHILD|WS_VISIBLE|WS_TABSTOP|style,x,y,width,height,hwnd,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
            SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(bodyFont),TRUE);return child;
        };
        bindButton=make(L"BUTTON",keyName(prefs.key).c_str(),BS_OWNERDRAW,414,11,188,36,BindId);
        for(unsigned i=0;i<2;++i) {
            const int y=panelTop(i);
            if(i) {
                rightBox=make(L"BUTTON",L"Clic droit",BS_AUTOCHECKBOX,44,y+9,112,30,RightId);
                SendMessageW(rightBox,WM_SETFONT,reinterpret_cast<WPARAM>(statusFont),TRUE);
                SendMessageW(rightBox,BM_SETCHECK,prefs.side[1].active?BST_CHECKED:BST_UNCHECKED,0);
            }
            for(unsigned k=0;k<2;++k) {
                const auto ix=2*i+k;
                rateEdit[ix]=make(L"EDIT",L"",ES_NUMBER|ES_CENTER|WS_BORDER|ES_AUTOHSCROLL,k?520:402,y+13,60,24,RateBase+int(ix));
                SendMessageW(rateEdit[ix],EM_SETLIMITTEXT,2,0);
            }
            refreshRates(i);
            make(L"BUTTON",L"Tout",BS_OWNERDRAW,432,y+46,69,27,AllBase+int(i));
            make(L"BUTTON",L"Aucun",BS_OWNERDRAW,509,y+46,71,27,ClearBase+int(i));
            for(int j=0;j<9;++j)
                make(L"BUTTON",std::to_wstring(j+1).c_str(),BS_OWNERDRAW,44+j*60,y+83,56,39,SlotBase+9*int(i)+j);
        }
        make(L"BUTTON",L"Classique",BS_OWNERDRAW,150,panelTop(0)+9,87,30,ClassicId);
        make(L"BUTTON",L"Drag Click",BS_OWNERDRAW,239,panelTop(0)+9,90,30,DragId);
        dragOptions=make(L"BUTTON",L"Personnaliser",BS_OWNERDRAW,470,panelTop(0)+9,110,30,DragOptionsId);
        refreshMode();
        perfectBox=make(L"BUTTON",L"Perfect Hit",BS_AUTOCHECKBOX,44,422,148,28,PerfectId);
        SendMessageW(perfectBox,WM_SETFONT,reinterpret_cast<WPARAM>(statusFont),TRUE);
        SendMessageW(perfectBox,BM_SETCHECK,prefs.side[0].perfectHit?BST_CHECKED:BST_UNCHECKED,0);
        leadBox=make(L"BUTTON",L"Anticipation · 460 ms",BS_AUTOCHECKBOX,211,422,194,28,LeadId);
        SendMessageW(leadBox,BM_SETCHECK,prefs.side[0].anticipate?BST_CHECKED:BST_UNCHECKED,0);
        EnableWindow(leadBox,prefs.side[0].perfectHit);
        smartBox=make(L"BUTTON",L"Smart Clicking",BS_AUTOCHECKBOX,44,480,167,28,SmartId);
        SendMessageW(smartBox,WM_SETFONT,reinterpret_cast<WPARAM>(statusFont),TRUE);
        SendMessageW(smartBox,BM_SETCHECK,prefs.side[0].smart.enabled?BST_CHECKED:BST_UNCHECKED,0);
        make(L"BUTTON",L"Réglages",BS_OWNERDRAW,462,479,117,30,SmartOptionsId);
        limiterBox=make(L"BUTTON",L"CPS Limiter",BS_AUTOCHECKBOX,44,532,167,28,LimiterId);
        SendMessageW(limiterBox,WM_SETFONT,reinterpret_cast<WPARAM>(statusFont),TRUE);
        SendMessageW(limiterBox,BM_SETCHECK,prefs.limiter.enabled?BST_CHECKED:BST_UNCHECKED,0);
        limitSlider=make(TRACKBAR_CLASSW,L"",TBS_HORZ|TBS_NOTICKS,212,535,248,23,LimitSliderId);
        SendMessageW(limitSlider,TBM_SETRANGE,FALSE,MAKELONG(1,40));
        SendMessageW(limitSlider,TBM_SETPAGESIZE,0,1);
        SendMessageW(limitSlider,TBM_SETPOS,TRUE,prefs.limiter.maximum);
        inventoryBox=make(L"BUTTON",L"Pause en inventaire ou coffre",BS_AUTOCHECKBOX,26,593,287,26,InventoryId);
        SendMessageW(inventoryBox,BM_SETCHECK,prefs.side[0].noInventory?BST_CHECKED:BST_UNCHECKED,0);
        pickaxeBox=make(L"BUTTON",L"Pause du clic gauche avec une pioche",BS_AUTOCHECKBOX,314,593,294,26,PickaxeId);
        SendMessageW(pickaxeBox,BM_SETCHECK,prefs.side[0].noPickaxe?BST_CHECKED:BST_UNCHECKED,0);
        journalBox=make(L"BUTTON",L"Journal local",BS_AUTOCHECKBOX,26,623,144,28,JournalId);
        SendMessageW(journalBox,BM_SETCHECK,prefs.journal?BST_CHECKED:BST_UNCHECKED,0);
        make(L"BUTTON",L"Dossier CSV",BS_OWNERDRAW,460,621,142,30,FolderId);
        make(L"BUTTON",L"Comparer",BS_OWNERDRAW,310,657,142,36,ReportId);
        make(L"BUTTON",L"Tout arrêter",BS_OWNERDRAW,460,657,142,36,StopId);
        SetTimer(hwnd,1,200,nullptr);return 0;
    }
    case WM_HSCROLL:
        if(reinterpret_cast<HWND>(l)!=limitSlider)break;
        if(LOWORD(w)!=TB_THUMBTRACK) {
            const auto v=unsigned(SendMessageW(limitSlider,TBM_GETPOS,0,0));
            if(v!=prefs.limiter.maximum){prefs.limiter.maximum=v;save();}
        }
        redraw();return 0;
    case WM_COMMAND: {
        const int id=LOWORD(w);
        if(id>=RateBase && id<RateBase+4 && HIWORD(w)==EN_KILLFOCUS) {
            commitRate(unsigned(id-RateBase));return 0;
        }
        if(HIWORD(w)!=BN_CLICKED) break;
        if(id==BindId) {capture=true;redraw(true);SetFocus(hwnd);return 0;}
        if(id==StopId) {if(const auto tid=inputThreadId.load())PostThreadMessageW(tid,WM_APP+10,0,0);return 0;}
        if(id==ReportId || id==FolderId) {
            if(!showReport(id==FolderId)) MessageBoxW(hwnd,L"Le journal local est inaccessible.",L"CinnaClick",MB_OK|MB_ICONERROR);
            return 0;
        }
        if(id==ClassicId || id==DragId) {
            if(prefs.side[0].drag.enabled==(id==DragId))return 0;
            prefs.side[0].drag.enabled=id==DragId;
            refreshMode();
        }else if(id==DragOptionsId) {
            if(DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(203),hwnd,dragDialog,0)!=IDOK)return 0;
        }
        else if(id==LimiterId) prefs.limiter.enabled=SendMessageW(limiterBox,BM_GETCHECK,0,0)==BST_CHECKED;
        else if(id==JournalId) prefs.journal=SendMessageW(journalBox,BM_GETCHECK,0,0)==BST_CHECKED;
        else if(id==RightId) prefs.side[1].active=SendMessageW(rightBox,BM_GETCHECK,0,0)==BST_CHECKED;
        else if(id==PerfectId) {
            prefs.side[0].perfectHit=SendMessageW(perfectBox,BM_GETCHECK,0,0)==BST_CHECKED;
            EnableWindow(leadBox,prefs.side[0].perfectHit);
        }
        else if(id==SmartId) prefs.side[0].smart.enabled=SendMessageW(smartBox,BM_GETCHECK,0,0)==BST_CHECKED;
        else if(id==SmartOptionsId) {
            if(DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(202),hwnd,smartDialog,0)!=IDOK) return 0;
        }
        else if(id==LeadId) prefs.side[0].anticipate=SendMessageW(leadBox,BM_GETCHECK,0,0)==BST_CHECKED;
        else if(id==InventoryId) prefs.side[0].noInventory=prefs.side[1].noInventory=SendMessageW(inventoryBox,BM_GETCHECK,0,0)==BST_CHECKED;
        else if(id==PickaxeId) prefs.side[0].noPickaxe=SendMessageW(pickaxeBox,BM_GETCHECK,0,0)==BST_CHECKED;
        else if(id>=SlotBase && id<SlotBase+18) prefs.side[(id-SlotBase)/9].slots^=slotBit((id-SlotBase)%9+1);
        else if(id>=AllBase && id<AllBase+2) prefs.side[id-AllBase].slots=AllSlots;
        else if(id>=ClearBase && id<ClearBase+2) prefs.side[id-ClearBase].slots=0;
        else break;
        save();redraw(true);return 0;
    }
    case Binding: if(w){prefs.key=static_cast<unsigned>(w);save();}redraw(true);return 0;
    case Refresh:case WM_TIMER: redraw();return 0;
    case WM_CTLCOLORBTN:case WM_CTLCOLORSTATIC: {
        const auto control=reinterpret_cast<HWND>(l);
        const bool panel=control && (control==rightBox || control==perfectBox || control==leadBox || control==smartBox
            || control==limiterBox || control==limitSlider);
        SetTextColor(reinterpret_cast<HDC>(w),Ink);SetBkColor(reinterpret_cast<HDC>(w),panel?Card:Background);
        return reinterpret_cast<LRESULT>(panel?cardBrush:backgroundBrush);
    }
    case WM_CTLCOLOREDIT:
        SetTextColor(reinterpret_cast<HDC>(w),Ink);SetBkColor(reinterpret_cast<HDC>(w),Background);return reinterpret_cast<LRESULT>(backgroundBrush);
    case WM_DRAWITEM:drawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(l));return TRUE;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};const auto dc=BeginPaint(hwnd,&ps);RECT r{};GetClientRect(hwnd,&r);
        const auto buffer=CreateCompatibleDC(dc);const auto bitmap=CreateCompatibleBitmap(dc,r.right,r.bottom);const auto old=SelectObject(buffer,bitmap);
        paint(buffer);BitBlt(dc,0,0,r.right,r.bottom,buffer,0,0,SRCCOPY);SelectObject(buffer,old);DeleteObject(bitmap);DeleteDC(buffer);EndPaint(hwnd,&ps);return 0;
    }
    case WM_CLOSE:
        for(unsigned i=0;i<4;++i) if(GetFocus()==rateEdit[i]) commitRate(i);
        DestroyWindow(hwnd);return 0;
    case WM_DESTROY:quitRequested=true;KillTimer(hwnd,1);PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(hwnd,message,w,l);
}
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int show) {
    const HANDLE single=CreateMutexW(nullptr,TRUE,L"Local\\CinnaClick.1");
    if(!single || GetLastError()==ERROR_ALREADY_EXISTS) {if(single)CloseHandle(single);MessageBoxW(nullptr,L"CinnaClick est deja ouvert.",L"CinnaClick",MB_OK);return 0;}
    QueryPerformanceFrequency(&frequency);
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_BAR_CLASSES};
    if(!InitCommonControlsEx(&controls))return 1;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED);
    wchar_t path[32768]{};GetModuleFileNameW(nullptr,path,32768);iniPath=path;
    iniPath=iniPath.substr(0,iniPath.find_last_of(L"\\/")+1)+L"CinnaClick.ini";
    prefs=loadPreferences(iniPath);
    migrateOpeningSetting(iniPath);
    if(!validBinding(prefs.key))prefs.key=VK_F6;
    pending=prefs;
    if(GetPrivateProfileIntW(L"Left",L"MinCPS",0,iniPath.c_str())==0) save();
    wchar_t local[32768]{};
    const auto length=GetEnvironmentVariableW(L"LOCALAPPDATA",local,32768);
    if(length && length<32768) {
        const auto mods=std::wstring(local)+L"\\Cinnabar\\mods";
        handMonitor.start(mods);
        journal.start(std::wstring(local)+L"\\CinnaClick\\Combats",mods+L"\\CinnaClickHit.settings.json");
    } else journal.failed=true;
    HDC screen=GetDC(nullptr);const auto dpi=GetDeviceCaps(screen,LOGPIXELSY);ReleaseDC(nullptr,screen);
    const auto font=[&](int size,int weight){return CreateFontW(-MulDiv(size,dpi,72),0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");};
    bodyFont=font(10,FW_NORMAL);titleFont=font(23,FW_BOLD);statusFont=font(12,FW_SEMIBOLD);
    backgroundBrush=CreateSolidBrush(Background);cardBrush=CreateSolidBrush(Card);
    WNDCLASSEXW type{sizeof(type)};type.lpfnWndProc=windowProc;type.hInstance=instance;type.lpszClassName=L"CinnaClickWindow";type.hCursor=LoadCursorW(nullptr,IDC_ARROW);type.hIcon=LoadIconW(nullptr,IDI_APPLICATION);
    RegisterClassExW(&type);
    RECT size{0,0,626,708};const DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_CLIPCHILDREN;AdjustWindowRectEx(&size,style,FALSE,0);
    window=CreateWindowExW(0,type.lpszClassName,L"CinnaClick - AutoClicker Cinnabar",style,CW_USEDEFAULT,CW_USEDEFAULT,size.right-size.left,size.bottom-size.top,nullptr,nullptr,instance,nullptr);
    if(!window) return 1;
    const BOOL dark=TRUE;DwmSetWindowAttribute(window,20,&dark,sizeof(dark));
    ShowWindow(window,show);UpdateWindow(window);
    std::thread input(inputMain);MSG message{};
    while(GetMessageW(&message,nullptr,0,0)>0) {
        if(!IsDialogMessageW(window,&message)){TranslateMessage(&message);DispatchMessageW(&message);}
    }
    if(const auto id=inputThreadId.load()) PostThreadMessageW(id,QuitWorker,0,0);
    input.join();journal.finish();DeleteObject(bodyFont);DeleteObject(titleFont);DeleteObject(statusFont);DeleteObject(backgroundBrush);DeleteObject(cardBrush);CloseHandle(single);return 0;
}
