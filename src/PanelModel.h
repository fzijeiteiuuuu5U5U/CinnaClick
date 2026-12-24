#pragma once
#include "Preferences.h"
#include <array>
#include <cwctype>
#include <string>

namespace cinnaclick::ui {
enum Group { All, Clicks, Combat, Filters };
enum Module { Left, Right, Drag, Perfect, Limit, Smart, Pick, Inventory, ModuleCount };
struct Info { Group group; const wchar_t* name; const wchar_t* tip; };
inline constexpr Info modules[]={
    {Clicks,L"Clic gauche",L"Répète le clic gauche pendant le maintien, sur les cases sélectionnées."},
    {Clicks,L"Clic droit",L"Répète le clic droit pendant le maintien. Ses cases et sa cadence sont indépendantes."},
    {Clicks,L"DragClick",L"Remplace la cadence classique du clic gauche par des rafales séparées par une pause."},
    {Combat,L"Perfect Hit",L"Avance le premier clic sur un joueur et synchronise les reprises après un dégât."},
    {Clicks,L"CPS Limiter",L"Limite les clics émis par seconde pour chaque bouton, sans modifier tes réglages de cadence."},
    {Combat,L"Smart Clicking",L"Filtre les répétitions du clic gauche pendant le flash de dégâts selon le mouvement et les seuils choisis."},
    {Filters,L"Pioche",L"Suspend le clic gauche automatique quand tu tiens une pioche pour te laisser miner normalement."},
    {Filters,L"Inventaire et coffres",L"Suspend les deux boutons dans les menus, les coffres et l’inventaire quand le curseur est visible."}
};
inline constexpr const wchar_t* groups[]={L"Tous les modules",L"Clics",L"Combat",L"Filtres"};
enum Action {
    None, Minimize, Close, Search, ClearSearch, Bind, Stop, Journal, Compare, Folder, Scroll,
    Anticipate, Adaptive, ResetDrag, ResetSmart, ToggleAllLeft, ToggleAllRight, ClearLeft, ClearRight,
    StateTip, ShowDrag, Nav=30, Toggle=40, Expand=50, Slot=60, Field=80, Track=100
};
enum Number {
    LeftMin,LeftMax,RightMin,RightMax,Peak,Length,Pause,Ceiling,
    StartMin,StartMax,EndMin,EndMax,DurationMin,DurationMax,Chance,NumberCount
};
struct Range { unsigned min,max; };
struct Model {
    Preferences& p;
    std::array<bool,ModuleCount> open{};
    Group group=All;
    std::wstring query;
    explicit Model(Preferences& prefs):p(prefs) { resetPanels(); }
    void resetPanels() {
        for(int i=0;i<ModuleCount;i++)open[i]=i<Pick && active(i);
    }
    bool& active(int i) const {
        switch(i) {
        case Left:return p.side[0].active;
        case Right:return p.side[1].active;
        case Drag:return p.side[0].drag.enabled;
        case Perfect:return p.side[0].perfectHit;
        case Limit:return p.limiter.enabled;
        case Smart:return p.side[0].smart.enabled;
        case Pick:return p.side[0].noPickaxe;
        default:return p.side[0].noInventory;
        }
    }
    static std::wstring compact(const std::wstring& text) {
        std::wstring s;
        for(wchar_t c:text)if(!iswspace(c) && c!=L'-')s+=wchar_t(towlower(c));
        return s;
    }
    bool visible(int i) const {
        if(!query.empty())return compact(modules[i].name).find(compact(query))!=std::wstring::npos;
        return group==All || group==modules[i].group;
    }
    unsigned& value(int id) const {
        auto& a=p.side[0];auto& s=a.smart;
        switch(id) {
        case LeftMin:return a.minCps;
        case LeftMax:return a.maxCps;
        case RightMin:return p.side[1].minCps;
        case RightMax:return p.side[1].maxCps;
        case Peak:return a.drag.peak;
        case Length:return a.drag.length;
        case Pause:return a.drag.pauseMs;
        case Ceiling:return p.limiter.maximum;
        case StartMin:return s.start.low;
        case StartMax:return s.start.high;
        case EndMin:return s.end.low;
        case EndMax:return s.end.high;
        case DurationMin:return s.duration.low;
        case DurationMax:return s.duration.high;
        default:return s.chance;
        }
    }
    Range bounds(int id) const {
        const auto& s=p.side[0].smart;
        switch(id) {
        case Peak:return {25,40};
        case Length:return {3,10};
        case Pause:return {70,450};
        case StartMin:case StartMax:return {0,s.end.low?s.end.low-1:0};
        case EndMin:case EndMax:return {std::min(s.start.high+1,10u),10};
        case DurationMin:case DurationMax:return {0,10};
        case Chance:return {0,100};
        default:return {1,40};
        }
    }
    bool set(int id,int n) {
        const auto range=bounds(id);
        const auto v=unsigned(std::clamp(n,int(range.min),int(range.max)));
        if(value(id)==v)return false;
        value(id)=v;
        if(id<=RightMax || (id>=StartMin && id<=DurationMax)) {
            if(id%2)value(id-1)=std::min(value(id-1),v);
            else value(id+1)=std::max(value(id+1),v);
        }
        return true;
    }
    // Return true only if a preference changed. Folding and searching are UI-only.
    bool act(int id) {
        auto& a=p.side[0];
        if(id>=Toggle && id<Toggle+ModuleCount) {
            const int i=id-Toggle;
            active(i)=!active(i);
            open[i]=i<Pick && active(i);
            if(i==Inventory)p.side[1].noInventory=a.noInventory;
        } else if(id>=Expand && id<Expand+Pick) {
            open[id-Expand]=!open[id-Expand];return false;
        } else if(id>=Slot && id<Slot+18) {
            p.side[(id-Slot)/9].slots^=slotBit((id-Slot)%9+1);
        } else if(id>=Nav && id<=Nav+Filters) {
            group=Group(id-Nav);query.clear();return false;
        } else switch(id) {
            case ToggleAllLeft:case ToggleAllRight:p.side[id-ToggleAllLeft].slots=AllSlots;break;
            case ClearLeft:case ClearRight:p.side[id-ClearLeft].slots=0;break;
            case Anticipate:a.anticipate=!a.anticipate;break;
            case Adaptive:a.smart.adaptive=!a.smart.adaptive;break;
            case Journal:p.journal=!p.journal;break;
            case ResetDrag:{const bool on=a.drag.enabled;a.drag={};a.drag.enabled=on;break;}
            case ResetSmart:{const bool on=a.smart.enabled;a.smart={};a.smart.enabled=on;break;}
            default:return false;
        }
        return true;
    }
};
}
