#pragma once
#include "PanelModel.h"
#include <cmath>

namespace cinnaclick::ui {
// Presentation state only. The input thread always gets the committed settings.
struct PanelMotion {
    std::array<float,ModuleCount> switches{};
    std::array<float,Pick> folds{}; // modules with a settings section
    float journal=0,anticipate=0,adaptive=0;
    bool running=false;

    static float smooth(float u) {return u*u*(3.f-2.f*u);}
    static bool animates(int id) {
        return (id>=Toggle && id<Toggle+ModuleCount) || (id>=Expand && id<Expand+Pick)
            || id==Journal || id==Anticipate || id==Adaptive || id==ResetSmart || id==ShowDrag;
    }
    void begin(const Model& m) {
        if(running)return; // reverse from the current pose, even midway through another card
        for(int i=0;i<ModuleCount;i++)switches[i]=float(m.active(i));
        for(int i=0;i<Pick;i++)folds[i]=float(m.open[i]);
        journal=float(m.p.journal);
        anticipate=float(m.p.side[0].anticipate);
        adaptive=float(m.p.side[0].smart.adaptive);
        running=true;
    }
    float button(int id,bool on) const {
        if(!running)return float(on);
        if(id==Journal)return smooth(journal);
        if(id==Anticipate)return smooth(anticipate);
        if(id==Adaptive)return smooth(adaptive);
        return smooth(switches[id-Toggle]);
    }
    float expansion(const Model& m,int i) const {
        return !running || i>=Pick ? float(m.open[i]) : smooth(folds[i]);
    }
    void advance(const Model& m,float seconds) {
        if(!running)return;
        // A 100 ms travel time for a full switch. Changing direction preserves
        // both the knob position and the remaining travel distance.
        const float step=std::max(0.f,seconds)*10.f;
        bool moving=false;
        auto move=[&](float& x,bool on) {
            x=std::clamp(x+(on?step:-step),0.f,1.f);
            if(std::abs(x-float(on))<0.00001f)x=float(on);
            moving|=x!=float(on);
        };
        for(int i=0;i<ModuleCount;i++)move(switches[i],m.active(i));
        move(journal,m.p.journal);
        move(anticipate,m.p.side[0].anticipate);
        move(adaptive,m.p.side[0].smart.adaptive);
        // Skid approaches the target by 12 * dt, then applies smoothstep.
        // Match its 60 Hz curve at any refresh rate, including missed frames.
        const float remaining=std::pow(1.f-12.f/60.f,60.f*std::max(0.f,seconds));
        for(int i=0;i<Pick;i++){
            const float target=float(m.open[i]);
            float& x=folds[i];
            x=target+(x-target)*remaining;
            if(std::abs(x-target)<0.002f)x=target;
            moving|=x!=target;
        }
        running=moving;
    }
};
}
