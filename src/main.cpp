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

using namespace cinnaclick;
namespace {
constexpr UINT Refresh=WM_APP+1,Configure=WM_APP+2,QuitWorker=WM_APP+3,Binding=WM_APP+4;
constexpr int BindId=101,RightId=102,InventoryId=103,StopId=104,PickaxeId=105;
constexpr int RateBase=110,SlotBase=120,AllBase=140,ClearBase=142;
constexpr ULONG_PTR InputTag=0x43494E4E41434C4BULL;
constexpr COLORREF Background=RGB(15,20,29),Card=RGB(23,31,43),Ink=RGB(230,237,245),Muted=RGB(147,164,185),Mint=RGB(123,231,201);
HWND window=nullptr,bindButton=nullptr,rateEdit[4]{},inventoryBox=nullptr,rightBox=nullptr,pickaxeBox=nullptr;
HFONT bodyFont=nullptr,titleFont=nullptr,statusFont=nullptr;
HBRUSH backgroundBrush=nullptr,cardBrush=nullptr;
std::atomic<DWORD> inputThreadId{0};
std::atomic<bool> capture{false},enabled{false},gameFocused{false},cursorHidden{false},failed{false};
std::atomic<bool> holding[2]{};
std::atomic<bool> quitRequested{false};
HandMonitor handMonitor;
std::atomic<std::uint64_t> repeats[2]{};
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
    return {game,hidden,item.hand,item.slot};
}
bool inject(unsigned side,bool down) {
    INPUT event{};event.type=INPUT_MOUSE;
    event.mi.dwFlags=side?(down?MOUSEEVENTF_RIGHTDOWN:MOUSEEVENTF_RIGHTUP):(down?MOUSEEVENTF_LEFTDOWN:MOUSEEVENTF_LEFTUP);
    event.mi.dwExtraInfo=InputTag;
    return SendInput(1,&event,sizeof(event))==1;
}
void release() {
    for(unsigned i=0;i<2;++i) {
        if(policy[i].ownsDown()) inject(i,false);
        policy[i].cancel();holding[i]=false;
    }
}
void publish() {
    enabled=policy[0].enabled;
    for(unsigned i=0;i<2;++i) {
        holding[i]=policy[i].physicallyHeld;
        repeats[i]=policy[i].emitted;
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
                policy[i].physicalDown(micros(),context(),config.side[i]);publish();
            } else if(message==WM_LBUTTONUP || message==WM_RBUTTONUP) {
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
        std::int64_t deadline=0;
        for(unsigned i=0;i<2;++i) {
            auto& button=policy[i];
            const auto& settings=config.side[i];
            auto edge=button.update(now,where,settings);
            if(edge==ClickPolicy::Edge::Down || edge==ClickPolicy::Edge::RestoreHold)
                edge=button.checkPress(edge,context(),settings);
            if(edge!=ClickPolicy::Edge::None && !inject(i,edge!=ClickPolicy::Edge::Up)) {
                if(edge==ClickPolicy::Edge::Down) --button.emitted;
                disable();failed=true;PostMessageW(window,Refresh,0,0);break;
            }
            const auto dueAt=button.deadline();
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
constexpr int panelTop(unsigned i) {return 150+int(i)*159;}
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
void paint(HDC dc) {
    RECT client{};GetClientRect(window,&client);FillRect(dc,&client,backgroundBrush);
    text(dc,L"CINNACLICK",24,12,270,42,Ink,titleFont);
    text(dc,L"Raccourci commun",276,18,142,36,Muted,bodyFont);
    fill(dc,24,69,578,69,Card);fill(dc,24,69,4,69,enabled.load()?Mint:Muted);
    const auto item=handMonitor.current();
    const auto state=status(item);
    text(dc,state.c_str(),42,74,540,28,enabled.load()?Mint:Ink,statusFont);
    std::wstring hint=L"En attente de la barre rapide de Cinnabar";
    if(item.slot) {
        hint=L"Case "+std::to_wstring(item.slot);
        hint+=item.hand==Hand::Other?L"   ·   Autre objet ou main vide":
              item.hand==Hand::Pickaxe?L"   ·   Pioche":L"   ·   Objet inconnu";
    }
    text(dc,hint.c_str(),42,103,536,24,Muted,bodyFont);
    for(unsigned i=0;i<2;++i) {
        const int y=panelTop(i);
        fill(dc,24,y,578,147,Card);
        if(!i) text(dc,L"Clic gauche",44,y+12,112,30,Ink,statusFont);
        const auto count=prefs.side[i].active?std::to_wstring(repeats[i].load())+L" répétitions":L"Désactivé";
        text(dc,count.c_str(),165,y+12,164,30,Muted,bodyFont);
        text(dc,L"CPS min",337,y+12,65,30,Ink,bodyFont);
        text(dc,L"max",472,y+12,42,30,Ink,bodyFont);
        const auto label=L"Cases autorisées   ·   "+std::to_wstring(countSlots(prefs.side[i].slots))+L" / 9";
        text(dc,label.c_str(),44,y+51,330,28,Muted,bodyFont);
    }
    text(dc,L"Seules les cases en vert autorisent les répétitions.",26,466,569,22,Ink,bodyFont);
    text(dc,L"CPS de 1 à 40, tirés à chaque intervalle. Min = max pour une cadence fixe.",26,491,578,22,Muted,bodyFont);
    text(dc,L"Cinnabar   /   1.2.0",26,598,320,36,Muted,bodyFont);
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
    const bool chosen=cell && prefs.side[(id-SlotBase)/9].allows((id-SlotBase)%9+1);
    const auto back=chosen?(down?RGB(73,186,159):Mint):
        down?RGB(40,67,78):cell?RGB(38,49,66):RGB(33,45,62);
    const int width=item.rcItem.right,height=item.rcItem.bottom;
    fill(item.hDC,0,0,width,height,back);
    wchar_t label[100]{};GetWindowTextW(item.hwndItem,label,100);
    text(item.hDC,label,2,0,width-4,height,chosen?Background:cell?Muted:Mint,
        cell?statusFont:bodyFont,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    if(item.itemState&ODS_FOCUS) DrawFocusRect(item.hDC,&item.rcItem);
}
LRESULT CALLBACK windowProc(HWND hwnd,UINT message,WPARAM w,LPARAM l) {
    switch(message) {
    case WM_CREATE: {
        window=hwnd;
        const auto make=[&](const wchar_t* type,const wchar_t* title,DWORD style,int x,int y,int width,int height,int id) {
            auto child=CreateWindowExW(0,type,title,WS_CHILD|WS_VISIBLE|WS_TABSTOP|style,x,y,width,height,hwnd,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
            SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(bodyFont),TRUE);return child;
        };
        bindButton=make(L"BUTTON",keyName(prefs.key).c_str(),BS_OWNERDRAW,414,18,188,36,BindId);
        for(unsigned i=0;i<2;++i) {
            const int y=panelTop(i);
            if(i) {
                rightBox=make(L"BUTTON",L"Clic droit",BS_AUTOCHECKBOX,44,y+12,112,30,RightId);
                SendMessageW(rightBox,WM_SETFONT,reinterpret_cast<WPARAM>(statusFont),TRUE);
                SendMessageW(rightBox,BM_SETCHECK,prefs.side[1].active?BST_CHECKED:BST_UNCHECKED,0);
            }
            for(unsigned k=0;k<2;++k) {
                const auto ix=2*i+k;
                rateEdit[ix]=make(L"EDIT",L"",ES_NUMBER|ES_CENTER|WS_BORDER|ES_AUTOHSCROLL,k?520:402,y+16,60,24,RateBase+int(ix));
                SendMessageW(rateEdit[ix],EM_SETLIMITTEXT,2,0);
            }
            refreshRates(i);
            make(L"BUTTON",L"Tout",BS_OWNERDRAW,432,y+51,69,27,AllBase+int(i));
            make(L"BUTTON",L"Aucun",BS_OWNERDRAW,509,y+51,71,27,ClearBase+int(i));
            for(int j=0;j<9;++j)
                make(L"BUTTON",std::to_wstring(j+1).c_str(),BS_OWNERDRAW,44+j*60,y+91,56,39,SlotBase+9*int(i)+j);
        }
        inventoryBox=make(L"BUTTON",L"Suspendre les deux clics dans les inventaires et coffres",BS_AUTOCHECKBOX,26,526,570,26,InventoryId);
        SendMessageW(inventoryBox,BM_SETCHECK,prefs.side[0].noInventory?BST_CHECKED:BST_UNCHECKED,0);
        pickaxeBox=make(L"BUTTON",L"Suspendre le clic gauche avec une pioche",BS_AUTOCHECKBOX,26,556,570,26,PickaxeId);
        SendMessageW(pickaxeBox,BM_SETCHECK,prefs.side[0].noPickaxe?BST_CHECKED:BST_UNCHECKED,0);
        make(L"BUTTON",L"Tout arrêter",BS_OWNERDRAW,460,598,142,36,StopId);
        SetTimer(hwnd,1,200,nullptr);return 0;
    }
    case WM_COMMAND: {
        const int id=LOWORD(w);
        if(id>=RateBase && id<RateBase+4 && HIWORD(w)==EN_KILLFOCUS) {
            commitRate(unsigned(id-RateBase));return 0;
        }
        if(HIWORD(w)!=BN_CLICKED) break;
        if(id==BindId) {capture=true;redraw(true);SetFocus(hwnd);return 0;}
        if(id==StopId) {if(const auto tid=inputThreadId.load())PostThreadMessageW(tid,WM_APP+10,0,0);return 0;}
        if(id==RightId) prefs.side[1].active=SendMessageW(rightBox,BM_GETCHECK,0,0)==BST_CHECKED;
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
        const bool panel=rightBox && reinterpret_cast<HWND>(l)==rightBox;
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
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED);
    wchar_t path[32768]{};GetModuleFileNameW(nullptr,path,32768);iniPath=path;
    iniPath=iniPath.substr(0,iniPath.find_last_of(L"\\/")+1)+L"CinnaClick.ini";
    prefs=loadPreferences(iniPath);
    if(!validBinding(prefs.key))prefs.key=VK_F6;
    pending=prefs;
    if(GetPrivateProfileIntW(L"Left",L"MinCPS",0,iniPath.c_str())==0) save();
    wchar_t local[32768]{};
    const auto length=GetEnvironmentVariableW(L"LOCALAPPDATA",local,32768);
    if(length && length<32768) handMonitor.start(std::wstring(local)+L"\\Cinnabar\\mods");
    HDC screen=GetDC(nullptr);const auto dpi=GetDeviceCaps(screen,LOGPIXELSY);ReleaseDC(nullptr,screen);
    const auto font=[&](int size,int weight){return CreateFontW(-MulDiv(size,dpi,72),0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");};
    bodyFont=font(10,FW_NORMAL);titleFont=font(23,FW_BOLD);statusFont=font(12,FW_SEMIBOLD);
    backgroundBrush=CreateSolidBrush(Background);cardBrush=CreateSolidBrush(Card);
    WNDCLASSEXW type{sizeof(type)};type.lpfnWndProc=windowProc;type.hInstance=instance;type.lpszClassName=L"CinnaClickWindow";type.hCursor=LoadCursorW(nullptr,IDC_ARROW);type.hIcon=LoadIconW(nullptr,IDI_APPLICATION);
    RegisterClassExW(&type);
    RECT size{0,0,626,652};const DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_CLIPCHILDREN;AdjustWindowRectEx(&size,style,FALSE,0);
    window=CreateWindowExW(0,type.lpszClassName,L"CinnaClick - AutoClicker Cinnabar",style,CW_USEDEFAULT,CW_USEDEFAULT,size.right-size.left,size.bottom-size.top,nullptr,nullptr,instance,nullptr);
    if(!window) return 1;
    const BOOL dark=TRUE;DwmSetWindowAttribute(window,20,&dark,sizeof(dark));
    ShowWindow(window,show);UpdateWindow(window);
    std::thread input(inputMain);MSG message{};
    while(GetMessageW(&message,nullptr,0,0)>0) {
        if(!IsDialogMessageW(window,&message)){TranslateMessage(&message);DispatchMessageW(&message);}
    }
    if(const auto id=inputThreadId.load()) PostThreadMessageW(id,QuitWorker,0,0);
    input.join();DeleteObject(bodyFont);DeleteObject(titleFont);DeleteObject(statusFont);DeleteObject(backgroundBrush);DeleteObject(cardBrush);CloseHandle(single);return 0;
}
