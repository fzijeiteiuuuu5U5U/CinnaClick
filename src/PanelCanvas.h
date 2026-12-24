#pragma once
#include <objidl.h>
#include <gdiplus.h>
#include <cmath>
#include <initializer_list>
#include <string>

namespace cinnaclick::ui {
using namespace Gdiplus;
using Tone=unsigned;
constexpr Tone Bg=0x10141d, Rail=0x0c1018, Card=0x191f2c, FieldBg=0x101622,
    Line=0x2a3241, White=0xf1f5ff, Soft=0xc4cfe0, Muted=0x919fb5, Dim=0x728198,
    Accent=0x92beff, Blue=0x71a4fa, OnLine=0x3e5a80, OnFill=0x202f47;
inline Tone blend(Tone a,Tone b,float fraction) {
    auto channel=[&](unsigned shift) {
        const float u=float((a>>shift)&255),v=float((b>>shift)&255);
        return Tone(u+(v-u)*fraction+0.5f)<<shift;
    };
    return channel(16)|channel(8)|channel(0);
}
struct Box {
    float x=0,y=0,w=0,h=0;
    float right() const {return x+w;}
    float bottom() const {return y+h;}
    float cx() const {return x+w/2;}
    float cy() const {return y+h/2;}
    bool contains(float a,float b) const {return x<=a && a<right() && y<=b && b<bottom();}
    Box pad(float d) const {return {x+d,y+d,w-d*2,h-d*2};}
    RectF rect() const {return {x,y,w,h};}
};
inline Color color(Tone c){return Color(0xff000000u|c);}
struct Canvas {
    Graphics& g;
    FontFamily normal{L"Segoe UI"},strong{L"Segoe UI Semibold"};
    explicit Canvas(Graphics& graphics):g(graphics) {
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    }
    static void path(GraphicsPath& p,Box b,float r) {
        float d=std::min(2*r,std::min(b.w,b.h));
        p.AddArc(b.x,b.y,d,d,180,90);p.AddArc(b.right()-d,b.y,d,d,270,90);
        p.AddArc(b.right()-d,b.bottom()-d,d,d,0,90);p.AddArc(b.x,b.bottom()-d,d,d,90,90);
        p.CloseFigure();
    }
    void fill(Box b,Tone c) {
        SolidBrush brush(color(c));g.FillRectangle(&brush,b.rect());
    }
    void round(Box b,float r,Tone c,Tone border=0,Tone end=0) {
        GraphicsPath p;path(p,b,r);
        if(end) {
            LinearGradientBrush brush(PointF(b.x-1,b.y),PointF(b.right()+1,b.bottom()),color(c),color(end));
            g.FillPath(&brush,&p);
        } else if(c) {SolidBrush brush(color(c));g.FillPath(&brush,&p);}
        if(border){Pen pen(color(border),1.0f);g.DrawPath(&pen,&p);}
    }
    void dot(float x,float y,float radius,Tone c,float stroke=0) {
        RectF r(x-radius,y-radius,radius*2,radius*2);
        if(stroke){Pen pen(color(c),stroke);g.DrawEllipse(&pen,r);}
        else {SolidBrush brush(color(c));g.FillEllipse(&brush,r);}
    }
    void lines(std::initializer_list<PointF> pts,Tone c,float width=1.6f) {
        Pen pen(color(c),width);pen.SetLineJoin(LineJoinRound);
        pen.SetStartCap(LineCapRound);pen.SetEndCap(LineCapRound);
        g.DrawLines(&pen,pts.begin(),INT(pts.size()));
    }
    void line(float x,float y,float x2,float y2,Tone c,float width=1) {
        lines({{x,y},{x2,y2}},c,width);
    }
    void text(const std::wstring& s,Box b,float size,Tone c,bool bold=false,int align=0) {
        if(s.empty() || b.w<1)return;
        Font font(bold?&strong:&normal,size,FontStyleRegular,UnitPixel);
        StringFormat fmt(StringFormat::GenericTypographic());
        fmt.SetFormatFlags(StringFormatFlagsNoWrap);
        fmt.SetAlignment(StringAlignment(align));fmt.SetLineAlignment(StringAlignmentCenter);
        fmt.SetTrimming(StringTrimmingEllipsisCharacter);
        SolidBrush brush(color(c));g.DrawString(s.c_str(),-1,&font,b.rect(),&fmt,&brush);
    }
    void logo(float x,float y,float size) {
        const auto state=g.Save();g.TranslateTransform(x,y);g.ScaleTransform(size/36,size/36);
        round({0,0,36,36},10,0x94caff,0x96befc,0x5485ec);
        Pen pen(color(0x101e38),3.7f);
        pen.SetStartCap(LineCapRound);pen.SetEndCap(LineCapRound);
        g.DrawArc(&pen,8.0f,8.0f,20.0f,20.0f,79.0f,239.0f);
        PointF ptr[]={{16,15},{30,20},{24,22},{28,28},{25,30},{21,24},{18,29}};
        SolidBrush brush(color(0x101e38));g.FillPolygon(&brush,ptr,7);
        g.Restore(state);
    }
    enum Icon {Grid,Mouse,Aim,Sliders,Book,Chart,Directory,Key,Power,Lens,LeftButton,RightButton,
               Wave,Crosshair,Gauge,Pulse,Pickaxe,Chest,Undo,Lock,Exit,Minus,Arrow};
    void icon(Icon type,float x,float y,Tone c,float size=18) {
        auto state=g.Save();g.TranslateTransform(x,y);g.ScaleTransform(size/20,size/20);
        auto l=[&](float a,float b,float d,float e){line(a,b,d,e,c,1.55f);};
        auto box=[&](Box b,float r){GraphicsPath p;path(p,b,r);Pen pen(color(c),1.5f);g.DrawPath(&pen,&p);};
        switch(type){
        case Grid:for(int i=0;i<4;i++)box({-8.f+9.5f*(i%2),-8.f+9.5f*(i/2),6.5f,6.5f},1.6f);break;
        case LeftButton:case RightButton:case Mouse:
            box({-6.4f,-9,12.8f,18},6.25f);l(-6.3f,-1,6.3f,-1);l(0,-8.8f,0,-1);
            if(type!=Mouse)round({type==LeftButton?-4.6f:1.2f,-6.2f,3.4f,3.8f},1.4f,c);break;
        case Aim:case Crosshair:
            dot(0,0,6.8f,c,1.5f);dot(0,0,1.8f,c);
            for(int i=0;i<4;i++){l(0,-9,0,-5);g.RotateTransform(90);}break;
        case Sliders:
            for(int i=0;i<3;i++){float yy=-6.f+6*i,xx=i==1?3.f:-3.f;
                l(-8,yy,xx-2,yy);l(xx+2,yy,8,yy);dot(xx,yy,1.9f,c,1.4f);}break;
        case Chart:l(-7,7,-7,0);l(-1,7,-1,-7);l(5,7,5,-3);l(-9,8,9,8);break;
        case Book:box({-7,-8,14,16},2);l(-3,-8,-3,8);l(0,-3,4,-3);l(0,0,3,0);break;
        case Directory:lines({{-8,6},{-8,-6},{-2,-6},{0,-4},{8,-4},{8,6},{-8,6}},c);l(-8,-1,8,-1);break;
        case Key:dot(-3,3,4.2f,c,1.6f);l(0,0,8,-8);l(4,-4,7,-1);l(7,-7,9,-5);break;
        case Power:{Pen pen(color(c),1.7f);g.DrawArc(&pen,-7,-7,14,14,-53,286);l(0,-9,0,0);break;}
        case Lens:dot(-1.6f,-1.6f,6.2f,c,1.7f);l(3,3,8,8);break;
        case Wave:for(int i=-3;i<=3;i++){float a=static_cast<float>(2+(i==0?7:std::abs(i)==2?4:1));l(i*3.f,-a,i*3.f,a);}break;
        case Gauge:{Pen pen(color(c),1.7f);g.DrawArc(&pen,-8,-6,16,16,154,232);l(0,2,4,-2);dot(0,2,1.7f,c);break;}
        case Pulse:lines({{-9,0},{-5,0},{-2,-7},{2,7},{5,0},{9,0}},c,1.8f);break;
        case Pickaxe:lines({{-5,-7},{0,-7},{4,-5},{7,-1},{8,5},{3,-1},{-5,-7}},c);
            lines({{-1,-3},{-8,6},{-6,8},{2,-1}},c);break;
        case Chest:box({-8,-6,16,13},2);l(-8,-1,-2,-1);l(2,-1,8,-1);box({-1.6f,-2,3.2f,4},0.8f);break;
        case Undo:{Pen pen(color(c),1.6f);g.DrawArc(&pen,-7,-7,14,14,166,320);lines({{-8,-4},{-7,1},{-2,0}},c);break;}
        case Lock:box({-6,-1,12,9},2);box({-4,-8,8,7},3);break;
        case Exit:l(-5,-5,5,5);l(-5,5,5,-5);break;
        case Minus:l(-5,0,5,0);break;
        case Arrow:lines({{-2,-4},{2,0},{-2,4}},c);break;
        }
        g.Restore(state);
    }
};
}
