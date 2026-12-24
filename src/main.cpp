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
#include <memory>
#include "ClickPolicy.h"
#include "HandMonitor.h"
#include "Preferences.h"
#include "CombatLog.h"
#include <shellapi.h>
#include <windowsx.h>
#include "Panel.h"

using namespace cinnaclick;
namespace {
constexpr UINT Refresh=WM_APP+1,Configure=WM_APP+2,QuitWorker=WM_APP+3,Binding=WM_APP+4;
constexpr ULONG_PTR InputTag=0x43494E4E41434C4BULL;
HWND window=nullptr;
combat::Journal journal;
std::atomic<DWORD> inputThreadId{0};
std::atomic<bool> capture{false},enabled{false},gameFocused{false},cursorHidden{false},failed{false};
std::atomic<bool> holding[2]{};
std::atomic<bool> quitRequested{false};
HandMonitor handMonitor;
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
    enabled=policy[0].enabled;
    for(unsigned i=0;i<2;++i)holding[i]=policy[i].physicallyHeld;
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
std::wstring status(Equipment item) {
    if(failed.load()) return L"Erreur d’entrée Windows";
    if(capture.load()) return L"Appuie sur la touche choisie";
    if(!enabled.load()) return L"Désactivé";
    if(!gameFocused.load()) return L"En pause · Cinnabar en arrière-plan";
    if(prefs.side[0].noInventory && !cursorHidden.load()) return L"En pause · inventaire ou menu";
    if(!item.slot) return L"En pause · case inconnue";
    const bool left=prefs.side[0].active && prefs.side[0].allows(item.slot) && (!prefs.side[0].noPickaxe || item.hand==Hand::Other);
    const bool right=prefs.side[1].active && prefs.side[1].allows(item.slot);
    if(left && holding[0] && right && holding[1]) return L"Actif · gauche et droit";
    if(left && holding[0]) return L"Actif · clic gauche";
    if(right && holding[1]) return L"Actif · clic droit";
    if(!left && !right) {
        if(!prefs.side[0].active && !prefs.side[1].active)return L"En pause · les deux boutons sont désactivés";
        if(prefs.side[0].active && prefs.side[0].allows(item.slot) && prefs.side[0].noPickaxe)
            return item.hand==Hand::Pickaxe?L"En pause · pioche en main":L"En pause · objet inconnu";
        return L"En pause · case non autorisée";
    }
    return left?(right?L"Prêt · gauche et droit":L"Prêt · clic gauche"):L"Prêt · clic droit";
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
// Window code only. The input thread still receives complete preference snapshots.
namespace view=cinnaclick::ui;
view::Panel panel(prefs);
constexpr UINT_PTR StatusTimer=1,TipTimer=2;
float scale=1, mx=0,my=0,grabY=0;
int pressed=0;
bool trackDirty=false;
HWND numberEdit=nullptr,searchEdit=nullptr;
HFONT editFont=nullptr;
HBRUSH fieldBrush=nullptr;
int px(float x){return int(std::lround(x*scale));}
void repaint(){InvalidateRect(window,nullptr,FALSE);}
void closeTip(){
    KillTimer(window,TipTimer);
    if(panel.tooltip){panel.tooltip=false;repaint();}
}
void updateState() {
    const auto item=handMonitor.current();
    std::wstring detail=status(item);
    if(item.slot)detail+=L" · Case "+std::to_wstring(item.slot);
    if(prefs.side[0].perfectHit) {
        const auto signal=handMonitor.hit().signal;
        if(signal==Hit::Blocked)detail+=L" · Perfect Hit indisponible sur ce serveur";
        if(signal==Hit::Unavailable)detail+=L" · Signal de Perfect Hit indisponible";
    }
    const std::wstring summary=failed.load()?L"Erreur d’entrée":
        !enabled.load()?L"Désactivé":detail.find(L"En pause")==0?L"En pause":
        (holding[0] || holding[1])?L"Actif":L"Prêt";
    const std::wstring log=journal.failed.load()?L" Erreur d’écriture du journal.":
        journal.lost.load()?L" Journal incomplet.":
        !journal.receiving.load()?L" En attente du signal de CinnaClickHit.":L"";
    const bool alarm=journal.failed.load()||journal.lost.load();
    if(panel.detail!=detail || panel.state!=summary || panel.logState!=log ||
        panel.alert!=alarm || panel.listening!=capture.load() || panel.armed!=enabled.load()){
        panel.detail=detail;panel.state=summary;panel.armed=enabled.load();
        panel.logState=log;panel.alert=alarm;panel.listening=capture.load();repaint();
    }
}
void endEdit(bool accept=true) {
    const int id=panel.editing;
    if(!id)return;
    panel.editing=0;
    HWND editor=id==view::Search?searchEdit:numberEdit;
    if(id!=view::Search && accept) {
        BOOL ok=FALSE;
        const unsigned v=GetDlgItemInt(window,302,&ok,FALSE);
        if(ok && panel.set(id-view::Field,int(v)))save();
    }
    if(id==view::Search && !accept){panel.query.clear();panel.scroll=0;}
    ShowWindow(editor,SW_HIDE);
    if(GetForegroundWindow()==window)SetFocus(window);
    repaint();
}
void beginEdit(int id) {
    closeTip();endEdit();
    auto b=panel.get(id).b;
    if(!b.w)return;
    panel.focus=0;
    panel.follow=-1;
    if(id!=view::Search){
        panel.bringIntoView(id);repaint();UpdateWindow(window);b=panel.get(id).b;
    }
    const bool search=id==view::Search;
    HWND editor=search?searchEdit:numberEdit;
    const auto value=search?panel.query:std::to_wstring(panel.value(id-view::Field));
    SetWindowTextW(editor,value.c_str());
    panel.editing=id;
    SetWindowPos(editor,HWND_TOP,px(b.x+(search?36:4)),px(b.cy()-9),
        px(b.w-(search?68:8)),px(19),SWP_SHOWWINDOW);
    SetFocus(editor);SendMessageW(editor,EM_SETSEL,0,-1);
    repaint();
}
void moveFocus(bool back,bool fields=false){
    closeTip();
    std::vector<int> stops;
    for(const auto& a:panel.areas) {
        if(fields && !(a.id>=view::Field && a.id<view::Field+view::NumberCount))continue;
        if(a.id!=view::Scroll && a.id!=view::StateTip)stops.push_back(a.id);
    }
    if(stops.empty())return;
    const auto it=std::find(stops.begin(),stops.end(),panel.focus);
    int n=int(stops.size());
    int index=it==stops.end()?(back?n-1:0):(int(it-stops.begin())+(back?-1:1)+n)%n;
    panel.focus=stops[index];
    panel.bringIntoView(panel.focus);repaint();
    if(fields)beginEdit(panel.focus);
}
LRESULT CALLBACK editProc(HWND control,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR) {
    if(msg==WM_KEYDOWN && (w==VK_RETURN || w==VK_ESCAPE || w==VK_TAB)){
        int id=panel.editing;endEdit(w!=VK_ESCAPE);
        if(w==VK_TAB){panel.focus=id;moveFocus(GetKeyState(VK_SHIFT)<0,control==numberEdit);}
        return 0;
    }
    if(msg==WM_CHAR && (w==VK_RETURN || w==VK_ESCAPE || w==VK_TAB))return 0;
    if(msg==WM_KEYDOWN && w=='A' && GetKeyState(VK_CONTROL)<0) {
        SendMessageW(control,EM_SETSEL,0,-1);return 0;
    }
    if(msg==WM_KEYDOWN && control==numberEdit && (w==VK_UP || w==VK_DOWN)) {
        const int id=panel.editing-view::Field;
        if(id>=0 && id<view::NumberCount) {
            const auto v=panel.bounds(id);
            const int n=int(GetDlgItemInt(window,302,nullptr,FALSE))+(w==VK_UP?1:-1);
            SetDlgItemInt(window,302,std::clamp(n,int(v.min),int(v.max)),FALSE);
            SendMessageW(control,EM_SETSEL,0,-1);
        }
        return 0;
    }
    return DefSubclassProc(control,msg,w,l);
}
void setScale(float value) {
    scale=value;
    HFONT font=CreateFontW(-px(13),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
    for(HWND h:{numberEdit,searchEdit})if(h)SendMessageW(h,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
    if(editFont)DeleteObject(editFont);
    editFont=font;
}
// This clock is local to the window. An idle window blocks in GetMessage.
std::int64_t lastFrameUs=0;
void advanceMotion(std::int64_t now) {
    panel.motion.advance(panel,float(now-lastFrameUs)/1000000.f);
    lastFrameUs=now;
}
void startMotion(int id) {
    if(panel.motion.running)advanceMotion(micros());
    panel.startMotion(id);
    if(panel.motion.running)lastFrameUs=micros();
}
bool nextWindowMessage(MSG& message,HANDLE frameTimer) {
    constexpr std::int64_t frameUs=1000000/120;
    while(panel.motion.running) {
        const auto now=micros();
        const auto wait=frameUs-(now-lastFrameUs);
        if(wait<=0) {
            advanceMotion(now);
            repaint();
        }
        if(PeekMessageW(&message,nullptr,0,0,PM_REMOVE))return message.message!=WM_QUIT;
        if(!panel.motion.running)break;
        if(wait<=0)continue;
        LARGE_INTEGER due{};due.QuadPart=-wait*10;
        const bool armed=frameTimer && SetWaitableTimer(frameTimer,&due,0,nullptr,nullptr,FALSE);
        MsgWaitForMultipleObjectsEx(armed?1:0,armed?&frameTimer:nullptr,
            armed?INFINITE:DWORD((wait+999)/1000),QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    }
    return GetMessageW(&message,nullptr,0,0)>0;
}
void activate(int id){
    if(capture.load() && id!=view::Bind)capture=false;
    closeTip();
    if(id==view::Close){PostMessageW(window,WM_CLOSE,0,0);return;}
    if(id==view::Minimize){ShowWindow(window,SW_MINIMIZE);return;}
    if(id==view::Stop){
        if(auto tid=inputThreadId.load())PostThreadMessageW(tid,WM_APP+10,0,0);
    } else if(id==view::Bind) {
        capture=!capture.load();SetFocus(window);
    } else if(id==view::Compare || id==view::Folder){
        if(!showReport(id==view::Folder))MessageBoxW(window,L"Le journal local est inaccessible.",L"CinnaClick",MB_OK|MB_ICONERROR);
    } else if(id==view::Search || (id>=view::Field && id<view::Field+view::NumberCount)){
        beginEdit(id);return;
    } else if(id==view::ClearSearch){
        panel.query.clear();panel.scroll=0;beginEdit(view::Search);return;
    } else if(id==view::ShowDrag){
        startMotion(id);
        panel.query.clear();panel.group=view::All;panel.open[view::Drag]=true;
        repaint();UpdateWindow(window);panel.bringIntoView(view::Toggle+view::Drag);
        panel.bringIntoView(view::ResetDrag);panel.focus=view::Toggle+view::Drag;
    } else {
        if(id>=view::Nav && id<=view::Nav+view::Filters)panel.scroll=0;
        startMotion(id);
        if(panel.act(id))save();
    }
    panel.hover=0;updateState();repaint();
}
void slide(int id){
    if(id==view::Scroll){
        panel.follow=-1;
        if(panel.thumbTravel>0)panel.scroll=std::clamp((my-grabY-view::Panel::top)/panel.thumbTravel,0.f,1.f)*panel.maxScroll;
    } else if(id>=view::Track && id<view::Track+view::NumberCount) {
        auto b=panel.get(id).b.pad(4);
        if(b.w<=0)return;
        auto range=panel.bounds(id-view::Track);
        float f=std::clamp((mx-b.x)/b.w,0.f,1.f);
        trackDirty|=panel.set(id-view::Track,int(std::lround(range.min+f*(range.max-range.min))));
    } else return;
    repaint();
}
void finishPress(){
    pressed=0;
    if(GetCapture()==window)ReleaseCapture();
    if(trackDirty){trackDirty=false;save();}
}
void moveMouse(LPARAM l){
    mx=GET_X_LPARAM(l)/scale;my=GET_Y_LPARAM(l)/scale;
}
std::unique_ptr<Gdiplus::Bitmap> panelBuffer;
void paintPanel(HWND hwnd){
    PAINTSTRUCT ps{};HDC dc=BeginPaint(hwnd,&ps);
    RECT client{};GetClientRect(hwnd,&client);
    if(client.right>0 && client.bottom>0){
        panel.width=client.right/scale;panel.height=client.bottom/scale;
        if(!panelBuffer || panelBuffer->GetWidth()!=UINT(client.right) || panelBuffer->GetHeight()!=UINT(client.bottom))
            panelBuffer=std::make_unique<Gdiplus::Bitmap>(client.right,client.bottom,PixelFormat32bppPARGB);
        {
            Gdiplus::Graphics g(panelBuffer.get());g.ScaleTransform(scale,scale);
            panel.paint(g,mx,my);
        }
        if(panel.editing>=view::Field) {
            const auto field=panel.get(panel.editing).b;
            if(field.w>0)SetWindowPos(numberEdit,nullptr,px(field.x+4),px(field.cy()-9),
                0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
        }
        Gdiplus::Graphics output(dc);
        output.DrawImage(panelBuffer.get(),0,0,client.right,client.bottom);
    }
    EndPaint(hwnd,&ps);
}
LRESULT CALLBACK windowProc(HWND hwnd,UINT message,WPARAM w,LPARAM l) {
    switch(message) {
    case WM_CREATE: {
        window=hwnd;panel.resetPanels();panel.key=keyName(prefs.key);
        const auto make=[&](int id,DWORD style){
            HWND h=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|ES_AUTOHSCROLL|style,0,0,1,1,hwnd,
                reinterpret_cast<HMENU>(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);
            SetWindowSubclass(h,editProc,1,0);SendMessageW(h,EM_SETLIMITTEXT,id==301?54:3,0);
            return h;
        };
        searchEdit=make(301,ES_LEFT);numberEdit=make(302,ES_NUMBER|ES_CENTER);
        fieldBrush=CreateSolidBrush(RGB(16,22,34));setScale(scale);
        SetTimer(hwnd,StatusTimer,250,nullptr);updateState();return 0;
    }
    case WM_NCCALCSIZE:return 0;
    case WM_GETMINMAXINFO:{
        auto mm=reinterpret_cast<MINMAXINFO*>(l);
        mm->ptMinTrackSize={px(734),px(630)};return 0;
    }
    case WM_NCHITTEST:{
        POINT pt{GET_X_LPARAM(l),GET_Y_LPARAM(l)};ScreenToClient(hwnd,&pt);
        RECT r{};GetClientRect(hwnd,&r);
        const int border=px(6);
        bool west=pt.x<border,east=pt.x>=r.right-border;
        if(pt.y<border)return west?HTTOPLEFT:east?HTTOPRIGHT:HTTOP;
        if(pt.y>=r.bottom-border)return west?HTBOTTOMLEFT:east?HTBOTTOMRIGHT:HTBOTTOM;
        if(west || east)return west?HTLEFT:HTRIGHT;
        if(pt.y<px(75) && !panel.hit(pt.x/scale,pt.y/scale))return HTCAPTION;
        return HTCLIENT;
    }
    case WM_DPICHANGED:{
        const RECT r=*reinterpret_cast<RECT*>(l);
        setScale(HIWORD(w)/96.f);
        SetWindowPos(hwnd,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOZORDER|SWP_NOACTIVATE);
        return 0;
    }
    case WM_SIZE:
        if(w==SIZE_MINIMIZED){panel.motion.running=false;panel.follow=-1;}
        else {endEdit();closeTip();repaint();}
        return 0;
    case WM_NCLBUTTONDOWN:endEdit();closeTip();break;
    case WM_ACTIVATE:
        if(LOWORD(w)==WA_INACTIVE){endEdit();capture=false;closeTip();panel.hover=0;updateState();}
        break;
    case WM_COMMAND:
        if(HIWORD(w)==EN_CHANGE && LOWORD(w)==301 && panel.editing==view::Search){
            wchar_t query[56]{};GetWindowTextW(searchEdit,query,56);
            panel.query=query;panel.scroll=0;panel.hover=0;repaint();
        }
        return 0;
    case WM_CTLCOLOREDIT:{
        const auto dc=reinterpret_cast<HDC>(w);SetTextColor(dc,RGB(227,240,255));
        SetBkColor(dc,RGB(16,22,34));return reinterpret_cast<LPARAM>(fieldBrush);
    }
    case WM_LBUTTONDOWN:case WM_RBUTTONDOWN:{
        moveMouse(l);closeTip();endEdit();SetFocus(hwnd);panel.focus=0;
        int id=panel.hit(mx,my);
        if(id!=view::Bind)capture=false;
        if(message==WM_RBUTTONDOWN){
            if(id>=view::Toggle && id<view::Toggle+view::Pick)activate(view::Expand+id-view::Toggle);
            else if(id>=view::Expand && id<view::Expand+view::Pick)activate(id);
            return 0;
        }
        if(id){
            pressed=id;SetCapture(hwnd);
            if(id==view::Scroll)grabY=my-panel.get(id).b.y;
            slide(id);
        }
        repaint();return 0;
    }
    case WM_LBUTTONUP:{
        moveMouse(l);int id=pressed;
        if(!id)return 0;
        slide(id);finishPress();
        if(id==panel.hit(mx,my) && id!=view::Scroll && id!=view::StateTip &&
           !(id>=view::Track && id<view::Track+view::NumberCount))activate(id);
        return 0;
    }
    case WM_CAPTURECHANGED:case WM_CANCELMODE:if(pressed)finishPress();return 0;
    case WM_MOUSEMOVE:{
        moveMouse(l);
        if(pressed){slide(pressed);return 0;}
        TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,hwnd,0};TrackMouseEvent(&track);
        const int id=panel.hit(mx,my);
        if(panel.hover!=id){
            closeTip();panel.hover=id;
            if(id && !panel.get(id).tip.empty())SetTimer(hwnd,TipTimer,380,nullptr);
            repaint();
        }
        return 0;
    }
    case WM_MOUSELEAVE:panel.hover=0;closeTip();repaint();return 0;
    case WM_SETCURSOR:
        if(LOWORD(l)==HTCLIENT) {
            SetCursor(LoadCursorW(nullptr,panel.hover==view::Search?IDC_IBEAM:
                panel.hover>0 && panel.hover!=view::StateTip?IDC_HAND:IDC_ARROW));return TRUE;
        }
        break;
    case WM_MOUSEWHEEL:{
        closeTip();endEdit();
        if(!pressed) {
            panel.follow=-1;
            panel.scroll=std::clamp(panel.scroll-GET_WHEEL_DELTA_WPARAM(w)*64.f/WHEEL_DELTA,0.f,panel.maxScroll);
            panel.hover=0;panel.focus=0;repaint();
        }
        return 0;
    }
    case WM_KEYDOWN:{
        if(capture.load())return 0;
        if(w==VK_ESCAPE){
            if(!panel.query.empty()){panel.query.clear();panel.scroll=0;}
            panel.focus=0;closeTip();repaint();return 0;
        }
        if(w=='F' && GetKeyState(VK_CONTROL)<0){beginEdit(view::Search);return 0;}
        if(w==VK_TAB){moveFocus(GetKeyState(VK_SHIFT)<0);return 0;}
        if(w==VK_NEXT || w==VK_PRIOR){
            panel.follow=-1;
            panel.scroll=std::clamp(panel.scroll+(w==VK_NEXT?1:-1)*(panel.height-130),0.f,panel.maxScroll);
            panel.hover=panel.focus=0;closeTip();repaint();return 0;
        }
        int id=panel.focus;
        if(id && (w==VK_SPACE || w==VK_RETURN) && !(l&(1LL<<30))) {
            if(id>=view::Track && id<view::Track+view::NumberCount)id+=view::Field-view::Track;
            if(panel.get(id).id)activate(id);
            return 0;
        }
        if(id>=view::Track && id<view::Track+view::NumberCount && (w==VK_RIGHT || w==VK_LEFT)) {
            int n=id-view::Track;
            if(panel.set(n,int(panel.value(n))+(w==VK_RIGHT?1:-1))){save();repaint();}
            return 0;
        }
        break;
    }
    case Binding:if(w){prefs.key=static_cast<unsigned>(w);panel.key=keyName(prefs.key);save();}updateState();repaint();return 0;
    case Refresh:updateState();return 0;
    case WM_TIMER:
        if(w==TipTimer){
            KillTimer(hwnd,TipTimer);
            if(!pressed && panel.hover && !panel.editing && !capture.load()){panel.tooltip=true;repaint();}
        }else if(w==StatusTimer && !IsIconic(hwnd))updateState();
        return 0;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:paintPanel(hwnd);return 0;
    case WM_CLOSE:endEdit();finishPress();DestroyWindow(hwnd);return 0;
    case WM_DESTROY:panelBuffer.reset();panel.motion.running=false;quitRequested=true;KillTimer(hwnd,StatusTimer);KillTimer(hwnd,TipTimer);PostQuitMessage(0);return 0;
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
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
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
    ULONG_PTR token=0;Gdiplus::GdiplusStartupInput startup;
    if(Gdiplus::GdiplusStartup(&token,&startup,nullptr)!=Gdiplus::Ok)return 1;
    HICON icon=LoadIconW(instance,MAKEINTRESOURCEW(101));
    WNDCLASSEXW type{sizeof(type)};type.lpfnWndProc=windowProc;type.hInstance=instance;
    type.lpszClassName=L"CinnaClickWindow";type.hCursor=LoadCursorW(nullptr,IDC_ARROW);type.hIcon=icon;
    if(!RegisterClassExW(&type))return 1;
    RECT work{};SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    const int width=work.right-work.left,height=work.bottom-work.top;
    scale=std::min({GetDpiForSystem()/96.f,(width-16)/734.f,(height-16)/630.f});
    const int w=std::min(px(974),width-16),h=std::min(px(654),height-16);
    const DWORD style=WS_POPUP|WS_THICKFRAME|WS_SYSMENU|WS_MINIMIZEBOX|WS_CLIPCHILDREN;
    window=CreateWindowExW(0,type.lpszClassName,L"CinnaClick - AutoClicker Cinnabar",style,
        work.left+(width-w)/2,work.top+(height-h)/2,w,h,nullptr,nullptr,instance,nullptr);
    if(!window)return 1;
    const BOOL dark=TRUE;DwmSetWindowAttribute(window,20,&dark,sizeof(dark));
    const DWORD rounded=2;DwmSetWindowAttribute(window,33,&rounded,sizeof(rounded));
    const MARGINS frame{1,1,1,1};DwmExtendFrameIntoClientArea(window,&frame);
    ShowWindow(window,show);UpdateWindow(window);
    std::thread input(inputMain);MSG message{};
    const HANDLE frameTimer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
        TIMER_MODIFY_STATE|SYNCHRONIZE);
    while(nextWindowMessage(message,frameTimer)) {
        TranslateMessage(&message);DispatchMessageW(&message);
    }
    if(frameTimer)CloseHandle(frameTimer);
    if(const auto id=inputThreadId.load())PostThreadMessageW(id,QuitWorker,0,0);
    input.join();journal.finish();DeleteObject(editFont);DeleteObject(fieldBrush);
    Gdiplus::GdiplusShutdown(token);CloseHandle(single);return 0;
}
