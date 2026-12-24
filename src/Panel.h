#pragma once
#include "PanelMotion.h"
#include "PanelCanvas.h"
#include <vector>

namespace cinnaclick::ui {
struct Area {int id=0; Box b{}; std::wstring tip;};
struct Panel:Model {
    using Model::Model;
    using I=Canvas;
    static constexpr float rail=202, top=86, gap=13;
    std::vector<Area> areas;
    PanelMotion motion;
    int follow=-1;
    float settingsBottom=0;
    void startMotion(int id) {
        if(PanelMotion::animates(id))motion.begin(*this);
        if(id==ShowDrag)follow=Drag;
        else if(id>=Toggle && id<Toggle+Pick)follow=active(id-Toggle)?-1:id-Toggle;
        else if(id>=Expand && id<Expand+Pick)follow=open[id-Expand]?-1:id-Expand;
        else if(id>=Nav && id<=Nav+Filters)follow=-1;
    }
    float width=974,height=654,scroll=0,maxScroll=0,thumbTravel=0;
    int hover=0,focus=0,editing=0;
    bool tooltip=false,armed=false,listening=false,alert=false;
    std::wstring state=L"Désactivé",detail,key=L"F6",logState;
    void add(int id,Box b,const std::wstring& tip=L"") {
        // A clipped control must never steal input from the card below it.
        if(settingsBottom==0 || b.bottom()<=settingsBottom)areas.push_back({id,b,tip});
    }
    Area get(int id) const {
        for(auto& a:areas)if(a.id==id)return a;
        return {};
    }
    int hit(float x,float y) const {
        for(auto it=areas.rbegin();it!=areas.rend();++it) {
            if(it->b.contains(x,y) && (it->b.x<rail || it->id<=ClearSearch || y>=top-2))return it->id;
        }
        return None;
    }
    void bringIntoView(int id) {
        auto b=get(id).b;
        if(!b.w || b.x<rail || id<=ClearSearch)return;
        if(b.y<top)scroll-=top-b.y;
        else if(b.bottom()>height-12)scroll+=b.bottom()-height+12;
        scroll=std::clamp(scroll,0.f,maxScroll);
    }
    void toggle(Canvas& d,Box b,float amount,bool hot) const {
        const Tone off=hot?0x4c5970:0x353f51;
        const float x=b.x+b.h/2+amount*(b.w-b.h);
        d.round(b,b.h/2,blend(off,hot?0xa9d0ff:0x91bdff,amount),0,blend(off,0x699ef6,amount));
        d.dot(x,b.cy()+0.75f,b.h/2-2.6f,blend(0x293241,0x5886c6,amount));
        d.dot(x,b.cy(),b.h/2-3,blend(0xb8c3d6,0xffffff,amount));
    }
    void action(Canvas& d,int id,Box b,const wchar_t* name,I::Icon icon,const std::wstring& hint) {
        const bool hot=hover==id;
        add(id,b,hint);
        if(hot)d.round(b,8,0x1a2130);
        d.icon(icon,b.x+19,b.cy(),hot?White:Muted);
        d.text(name,{b.x+39,b.y,b.w-43,b.h},14,hot?White:Soft,true);
    }
    void sidebar(Canvas& d) {
        d.fill({0,0,rail,height},Rail);d.line(rail,0,rail,height,0x212835);
        d.logo(20,23,36);
        d.text(L"CinnaClick",{67,18,129,25},19,White,true);
        d.text(L"C I N N A B A R",{68,43,123,15},10,Muted,true);
        d.text(L"MODULES",{23,82,140,21},11,Dim,true);
        static constexpr I::Icon glyphs[]={I::Grid,I::Mouse,I::Aim,I::Sliders};
        for(int i=0;i<4;i++) {
            const bool selected=i==group && query.empty(),hot=hover==Nav+i;
            Box b{13,110+43.f*i,rail-26,38};
            add(Nav+i,b);
            if(selected||hot)d.round(b,9,selected?0x1d304d:0x161e2c,0,selected?0x192841:0);
            if(selected)d.round({b.x,b.y+9,3,20},1.5f,Accent,0,Blue);
            d.icon(glyphs[i],b.x+20,b.cy(),selected?Accent:hot?White:Muted);
            d.text(groups[i],{b.x+40,b.y,b.w-41,b.h},14,selected?Accent:hot?White:Soft,true);
        }
        d.line(22,293,rail-22,293,Line);
        d.text(L"OUTILS",{23,306,140,21},11,Dim,true);
        Box b{13,336,rail-26,37};
        add(Journal,b,L"Enregistre localement les clics et les dégâts pour comparer les sessions."+logState);
        if(hover==Journal)d.round(b,8,0x1a2130);
        d.icon(I::Book,b.x+19,b.cy(),alert?0xff927d:Muted);
        d.text(L"Journal local",{b.x+39,b.y,98,b.h},14,Soft,true);
        toggle(d,{b.right()-38,b.cy()-8,30,16},motion.button(Journal,p.journal),hover==Journal);
        action(d,Compare,{13,377,rail-26,37},L"Comparer",I::Chart,L"Ouvre le rapport de la session en cours.");
        action(d,Folder,{13,418,rail-26,37},L"Dossier CSV",I::Directory,L"Ouvre le dossier de tes combats.");
        d.line(22,height-164,rail-22,height-164,Line);
        b={14,height-148,rail-28,37};
        add(Bind,b,L"Choisis la touche de bascule dans Cinnabar. Échap annule la sélection.");
        d.icon(I::Key,31,b.cy(),Muted);
        if(listening) {
            d.round(b,8,OnFill,OnLine);d.text(L"Appuie sur une touche",{b.x,b.y,b.w,b.h},13,Accent,true,1);
        } else {
            d.text(L"Raccourci",{50,b.y,70,b.h},14,Soft,true);
            Box keycap{119,b.y+5,62,27};
            d.round(keycap,6,hover==Bind?OnFill:FieldBg,hover==Bind?Blue:Line);
            d.text(key,keycap,key.size()>6?11.f:13.f,Accent,true,1);
        }
        add(Stop,{17,height-56,rail-34,36},L"Désactive immédiatement les deux boutons.");
        const bool hot=hover==Stop;
        d.round(get(Stop).b,8,hot?0x44202c:0x241923,hot?0x9b485a:0x422734);
        d.icon(I::Power,48,height-38,0xff929f,17);
        d.text(L"Tout arrêter",{66,height-56,110,36},14,0xffa4af,true);
        const auto lamp=armed?0x7fdfc5:Muted;
        d.dot(29,height-84,7,armed?0x1b3736:0x1f2734);d.dot(29,height-84,3.4f,lamp);
        d.text(state,{43,height-102,149,36},13,lamp,true);
        add(StateTip,{18,height-103,166,37},detail);
    }
    void header(Canvas& d) {
        const wchar_t* title=query.empty()?(group==All?L"Modules":groups[group]):L"Recherche";
        d.text(title,{rail+25,14,width-rail-384,55},25,White,true);
        const Box box{width-351,24,244,36};
        const bool hot=editing==Search || hover==Search;
        d.round(box,9,FieldBg,editing==Search?Blue:hot?OnLine:Line);
        d.icon(I::Lens,box.x+19,box.cy(),hot?Accent:Muted,17);
        add(Search,box);
        if(editing!=Search)d.text(query.empty()?L"Rechercher un module":query,
            {box.x+36,box.y,box.w-66,box.h},13,query.empty()?Muted:White);
        if(!query.empty()) {
            add(ClearSearch,{box.right()-31,box.y,31,box.h});
            d.icon(I::Exit,box.right()-16,box.cy(),hover==ClearSearch?White:Muted,15);
        }
        for(int id:{Minimize,Close}) {
            Box r{width-(id==Close?51.f:89.f),26,32,32};
            add(id,r);
            if(hover==id)d.round(r,7,id==Close?0xb03d54:Line);
            d.icon(id==Close?I::Exit:I::Minus,r.cx(),r.cy(),hover==id?White:Muted,18);
        }
    }
    void numeric(Canvas& d,int n,Box b,const std::wstring& unit=L"") {
        bool hot=hover==Field+n || editing==Field+n;
        d.round(b,6,FieldBg,hot?Blue:0x34435c);
        if(editing!=Field+n)d.text(std::to_wstring(value(n))+unit,b,13,Accent,true,1);
        add(Field+n,b,L"Clique pour saisir la valeur. Les flèches permettent un réglage précis.");
    }
    void slider(Canvas& d,int n,const wchar_t* label,const wchar_t* unit,Box row) {
        d.text(label,{row.x,row.y,99,row.h},13,Soft,true);
        const auto limits=bounds(n);
        Box b{row.x+101,row.y+1,row.w-182,row.h-2};
        const float u=float(value(n)-limits.min)/std::max(1u,limits.max-limits.min);
        const float xx=b.x+u*b.w;
        d.round({b.x,b.cy()-2,b.w,4},2,0x39475d);
        if(u>0)d.round({b.x,b.cy()-2,u*b.w,4},2,0x618fe7,0,Accent);
        d.dot(xx,b.cy(),hover==Track+n?8.f:6.f,0x324669);
        d.dot(xx,b.cy(),5.3f,Accent);d.dot(xx,b.cy(),2.6f,0xebf4ff);
        add(Track+n,b.pad(-4));
        numeric(d,n,{row.right()-65,row.cy()-13,65,26},unit);
    }
    void clicks(Canvas& d,int side,Box body) {
        float x=body.x,y=body.y+10,r=body.right();
        bool locked=side==0 && p.side[0].drag.enabled;
        if(locked) {
            d.text(L"Cadence",{x,y,90,27},13,Soft,true);
            Box jump{r-122,y,122,27};
            d.round(jump,6,hover==ShowDrag?0x2d456c:0x243857);
            d.icon(I::Wave,jump.x+16,jump.cy(),Accent,15);
            d.text(L"DragClick",{jump.x+32,y,72,27},13,Accent,true);
            d.icon(I::Arrow,r-14,jump.cy(),Accent,14);
            add(ShowDrag,jump,L"Ouvre les réglages de DragClick. Désactive ce module pour retrouver la plage de CPS classique.");
        } else {
            d.text(L"CPS min",{x,y,65,27},13,Soft,true);numeric(d,2*side,{x+68,y,59,27});
            d.text(L"CPS max",{r-137,y,70,27},13,Soft,true);numeric(d,2*side+1,{r-59,y,59,27});
        }
        y+=40;
        d.text(L"Cases autorisées",{x,y,155,22},13,Soft,true);
        for(int j=0;j<2;j++) {
            Box b{r-(j?50.f:98.f),y-1,j?56.f:43.f,24};
            int id=(j?ClearLeft:ToggleAllLeft)+side;
            add(id,b);d.text(j?L"Aucun":L"Tout",b,12,hover==id?White:Accent,true,1);
        }
        y+=29;
        const float w=(body.w-40)/9;
        for(int i=0;i<9;i++) {
            Box b{x+i*(w+5),y,w,30};
            int id=Slot+9*side+i;
            bool on=p.side[side].allows(i+1);
            d.round(b,6,on?0x95c1ff:hover==id?0x2a3952:FieldBg,on?0xa0c9ff:hover==id?Blue:Line,on?0x6da2fa:0);
            d.text(std::to_wstring(i+1),b,13,on?0x0d1b32:hover==id?White:Soft,true,1);add(id,b);
        }
    }
    static float extra(int m) {
        switch(m) {
        case Left:case Right:return 126;
        case Drag:return 155;
        case Perfect:return 52;
        case Limit:return 57;
        case Smart:return 259;
        default:return 0;
        }
    }
    void option(Canvas& d,int id,Box b,const wchar_t* label,bool on,const wchar_t* tip) {
        add(id,b,tip);
        d.text(label,b,13,hover==id?White:Soft,true);
        toggle(d,{b.right()-32,b.cy()-8.5f,32,17},motion.button(id,on),hover==id);
    }
    void settings(Canvas& d,int m,Box body) {
        const float x=body.x,y=body.y,r=body.right(),w=body.w;
        d.line(x,y,r,y,0x303e55);
        if(m==Left || m==Right)clicks(d,m,body);
        if(m==Perfect)option(d,Anticipate,{x,y+5,w,40},L"Anticipation",p.side[0].anticipate,
            L"Prépare la reprise du clic en fonction du dernier dégât observé.");
        if(m==Limit)slider(d,Ceiling,L"Plafond",L" CPS",{x,y+8,w,40});
        if(m==Drag) {
            slider(d,Peak,L"Pic de CPS",L"",{x,y+7,w,36});
            slider(d,Length,L"Rafale",L" clics",{x,y+44,w,36});
            slider(d,Pause,L"Pause",L" ms",{x,y+81,w,36});
            DragPattern preview;std::minstd_rand rng(42);
            for(std::int64_t t=0;t<1000000;t+=preview.afterPress(p.side[0].drag,rng,0,0))
                d.round({x+t*(w-40)/1000000.f,y+126,2.4f,14},1,Blue);
        }
        if(m==Smart) {
            d.text(L"Dégâts (ticks)",{x,y+7,w-143,24},12,Muted,true);
            d.text(L"Min",{r-131,y+7,59,24},12,Muted,true,1);
            d.text(L"Max",{r-59,y+7,59,24},12,Muted,true,1);
            static constexpr const wchar_t* labels[]={L"Seuil bas exclu",L"Seuil haut inclus",L"Durée"};
            for(int i=0;i<3;i++) {
                float yy=y+36+i*35.f;
                d.text(labels[i],{x,yy,w-137,26},13,Soft,true);
                numeric(d,StartMin+i*2,{r-131,yy,59,26});numeric(d,StartMin+i*2+1,{r-59,yy,59,26});
            }
            slider(d,Chance,L"Probabilité",L" %",{x,y+139,w,37});
            option(d,Adaptive,{x,y+179,w,36},L"Smart Hurt Time",p.side[0].smart.adaptive,
                   L"Adapte le filtrage à la succession des contacts et des périodes de récupération.");
            d.text(L"Par défaut",{r-107,y+222,74,24},12,hover==ResetSmart?White:Muted,true,2);
        }
        if(m==Drag || m==Smart) {
            int id=m==Drag?ResetDrag:ResetSmart;
            Box btn{r-26,body.bottom()-35,26,26};
            add(id,m==Smart?Box{r-107,btn.y,107,btn.h}:btn,L"Rétablir les réglages par défaut de ce module.");
            if(hover==id)d.round(btn,6,OnLine);
            d.icon(I::Undo,btn.cx(),btn.cy(),hover==id?White:Muted,16);
        }
    }
    void card(Canvas& d,int m,Box b) {
        const auto& info=modules[m];
        const bool on=active(m),hot=hover==Toggle+m || hover==Expand+m;
        const float y=b.y+27;
        static constexpr I::Icon symbols[]={I::LeftButton,I::RightButton,I::Wave,I::Crosshair,I::Gauge,I::Pulse,I::Pickaxe,I::Chest};
        const float amount=motion.button(Toggle+m,on);
        const Tone off=hot?0x202838:Card;
        const Tone tint=blend(off,hot?0x253858:0x1e2d45,amount);
        d.round(b,11,tint,blend(hot?0x404c60:Line,hot?0x6593d9:OnLine,amount),
                amount>0?blend(off,0x181f2d,amount):0);
        if(amount>0.01f)d.round({b.x+1,y-13*amount,3,26*amount},1.5f,blend(tint,Accent,amount),0,blend(tint,Blue,amount));
        d.icon(symbols[m],b.x+28,y,blend(Muted,Accent,amount),19);
        d.text(info.name,{b.x+48,b.y,b.w-142,54},15,White,true);
        const float toggleX=b.right()-(m<Pick?81.f:54.f);
        toggle(d,{toggleX,y-9.5f,36,19},amount,hot);
        add(Toggle+m,{b.x,b.y,b.w,54},info.tip);
        if(m<Pick) {
            Box arrow{b.right()-37,b.y+11,30,32};
            if(hover==Expand+m)d.round(arrow,6,0x354763);
            const float angle=motion.expansion(*this,m)*1.57079633f;
            const float c=std::cos(angle),s=std::sin(angle);
            auto pt=[&](float dx,float dy){return PointF(arrow.cx()+dx*c-dy*s,y+dx*s+dy*c);};
            d.lines({pt(-2,-4),pt(2,0),pt(-2,4)},hot?White:Muted);
            add(Expand+m,{b.right()-40,b.y,40,54},info.tip);
        }
        if(b.h>54) {
            // Lay out at full height, then reveal progressively. Bottom-aligned
            // controls stay at their real position as the panel opens.
            const auto prior=d.g.Save();
            d.g.SetClip(RectF(b.x,b.y+54,b.w,b.h-54),CombineModeIntersect);
            settingsBottom=open[m]?b.bottom():-1.f;
            settings(d,m,{b.x+18,b.y+54,b.w-36,extra(m)});
            settingsBottom=0;
            d.g.Restore(prior);
        }
    }
    void popup(Canvas& d,const std::wstring& msg,float mx,float my) {
        if(msg.empty())return;
        Font font(&d.normal,13,FontStyleRegular,UnitPixel);
        StringFormat fmt(StringFormat::GenericTypographic());
        RectF bounds;d.g.MeasureString(msg.c_str(),-1,&font,RectF(0,0,264,180),&fmt,&bounds);
        float w=std::min(300.f,std::ceil(bounds.Width)+32),h=std::ceil(bounds.Height)+25;
        float x=std::clamp(mx+13,9.f,width-w-9),y=my+23;
        if(y+h>height-9)y=my-13-h;
        Box b{x,y,w,h};d.round({x+1,y+4,w,h},9,0x0b1019);d.round(b,9,0x26354d,0x5577a6);
        SolidBrush brush(color(White));
        d.g.DrawString(msg.c_str(),-1,&font,RectF(x+14,y+11,w-26,h-18),&fmt,&brush);
    }
    void paint(Graphics& g,float mx=-1,float my=-1) {
        areas.clear();Canvas d(g);g.Clear(color(Bg));
        sidebar(d);header(d);
        const float content=width-rail-50;
        const int cols=content>=636?2:1;
        const float w=(content-gap*(cols-1))/cols;
        float bottoms[]={top,top};
        int count=0;std::array<Box,ModuleCount> cards{};
        for(int i=0;i<ModuleCount;i++)if(visible(i)){
            int col=count++%cols;
            float h=54+extra(i)*motion.expansion(*this,i);
            cards[i]={rail+25+col*(w+gap),bottoms[col],w,h};
            bottoms[col]+=h+gap;
        }
        maxScroll=std::max(0.f,std::max(bottoms[0],bottoms[1])-gap+24-height);
        if(follow>=0 && cards[follow].w>0 && open[follow]) {
            // Follow only the part that has actually unfolded past the viewport.
            scroll=std::max(scroll,cards[follow].bottom()+16-height);
        }
        if(!motion.running)follow=-1;
        scroll=std::clamp(scroll,0.f,maxScroll);
        auto stateBefore=g.Save();
        g.SetClip(RectF(rail+2,top-2,width-rail-2,height-top+2));
        for(int i=0;i<ModuleCount;i++)if(cards[i].w>0){
            cards[i].y-=scroll;
            card(d,i,cards[i]);
        }
        if(count==0)d.text(L"Aucun module trouvé",{rail+25,top+42,content,36},15,Muted,true,1);
        g.Restore(stateBefore);
        if(maxScroll>0) {
            const float available=height-top-14;
            const float thumb=available*available/(available+maxScroll);
            thumbTravel=available-thumb;
            const float y=top+thumbTravel*scroll/maxScroll;
            d.round({width-12,y,4,thumb},2,hover==Scroll?Blue:0x445470);
            add(Scroll,{width-18,y,16,thumb});
        }
        if(focus && focus!=editing) {
            const auto b=get(focus).b;
            if(b.w && (b.y>=top || b.x<rail || focus<=ClearSearch))d.round(b.pad(-2),8,0,Accent);
        }
        if(tooltip && !editing)popup(d,get(hover).tip,mx,my);
    }
};
}
