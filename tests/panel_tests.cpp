#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "../src/Panel.h"
#include <iostream>
using namespace cinnaclick;
using namespace cinnaclick::ui;
#define CHECK(x) do { if(!(x)) {std::cerr<<"Failure at line "<<__LINE__<<": " #x "\n"; return 1;} } while(false)

int testPanel(int argc,wchar_t**argv) {
    Preferences prefs;
    if(argc>1)prefs=loadPreferences(argv[1]);
    prefs.side[0].active=true;prefs.side[1].active=true;
    prefs.side[0].perfectHit=true;prefs.side[0].drag.enabled=true;
    prefs.side[0].smart.enabled=false;prefs.limiter.enabled=false;
    Panel panel(prefs);
    panel.key=L"4";
    CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
    auto draw=[&](const wchar_t* name=nullptr,float mx=0,float my=0,float scale=1.f) {
        Gdiplus::Bitmap bmp(INT(panel.width*scale),INT(panel.height*scale),PixelFormat32bppPARGB);
        {
            Gdiplus::Graphics g(&bmp);g.ScaleTransform(scale,scale);panel.paint(g,mx,my);
        }
        if(argc>2 && name) return bmp.Save((std::wstring(argv[2])+L"\\"+name+L".png").c_str(),&png)==Gdiplus::Ok;
        return true;
    };
    CHECK(draw(L"modules"));
    CHECK(panel.get(Anticipate).id && panel.get(Field+Peak).id);
    CHECK(!panel.get(Field+LeftMin).id && panel.get(Field+RightMin).id);
    // Changing the preference is immediate. Motion only changes presentation.
    const auto turn=[&](int id){panel.startMotion(id);panel.act(id);};
    const auto step=[&](int ms){panel.motion.advance(panel,ms/1000.f);};
    const auto amount=[&](int id){return panel.motion.button(Toggle+id,panel.active(id));};
    const auto fold=[&](int id){return panel.motion.expansion(panel,id);};
    const float row=panel.get(Toggle+Inventory).b.y;
    turn(Toggle+Smart);
    CHECK(prefs.side[0].smart.enabled && panel.motion.running && amount(Smart)==0);
    CHECK(draw() && panel.get(Toggle+Inventory).b.y==row && !panel.get(Adaptive).id);
    step(25);
    CHECK(draw(L"opening") && !panel.get(Field+EndMax).id);
    CHECK(amount(Smart)>0 && amount(Smart)<0.5f && fold(Smart)>0 && fold(Smart)<1);
    auto nextCard=panel.get(Toggle+Inventory).b;
    CHECK(nextCard.y>row && nextCard.y<row+panel.extra(Smart));
    CHECK(panel.hit(nextCard.cx(),nextCard.cy())==Toggle+Inventory);
    step(25);CHECK(draw(L"half") && std::abs(amount(Smart)-0.5f)<0.001f);
    const float mid=fold(Smart);
    turn(Toggle+Smart);
    CHECK(!prefs.side[0].smart.enabled && fold(Smart)==mid && amount(Smart)==0.5f);
    step(10);CHECK(amount(Smart)<0.5f && fold(Smart)<mid);
    CHECK(draw() && !panel.get(Field+StartMin).id);
    turn(Toggle+Smart);
    turn(Toggle+Pick);
    step(100);CHECK(draw(L"settling") && amount(Smart)==1 && amount(Pick)==0);
    CHECK(panel.motion.running && fold(Smart)<1);
    step(500);CHECK(draw() && !panel.motion.running && panel.get(Adaptive).id);
    CHECK(panel.get(Toggle+Inventory).b.y+panel.scroll==row+panel.extra(Smart));
    turn(Expand+Smart);step(40);
    CHECK(draw() && !panel.get(Adaptive).id && panel.active(Smart));
    CHECK(amount(Smart)==1 && fold(Smart)<1);
    turn(Expand+Smart);step(600);
    CHECK(panel.active(Smart) && fold(Smart)==1 && !panel.motion.running);
    turn(Adaptive);turn(Anticipate);turn(Journal);
    step(50);
    CHECK(panel.motion.button(Adaptive,prefs.side[0].smart.adaptive)==0.5f);
    CHECK(panel.motion.button(Anticipate,prefs.side[0].anticipate)==0.5f);
    CHECK(panel.motion.button(Journal,prefs.journal)==0.5f);
    step(50);CHECK(!panel.motion.running);
    turn(Adaptive);turn(Anticipate);turn(Journal);turn(Toggle+Pick);turn(Toggle+Smart);
    step(600);CHECK(draw() && !panel.motion.running && panel.scroll==0);
    // One long frame and 12 short frames must give the same pose.
    turn(Expand+Limit);auto other=panel.motion;
    step(96);
    for(int i=0;i<12;i++)other.advance(panel,0.008f);
    CHECK(std::abs(fold(Limit)-other.expansion(panel,Limit))<0.0001f);
    turn(Expand+Limit);step(600);CHECK(draw() && !panel.motion.running);
    panel.hover=Toggle+Perfect;
    panel.tooltip=true;
    auto b=panel.get(panel.hover).b;
    CHECK(draw(L"hover",b.x+90,b.cy()));
    CHECK(panel.hit(b.x+90,b.cy())==Toggle+Perfect);
    CHECK(panel.hit(b.right()-20,b.cy())==Expand+Perfect);
    panel.tooltip=false;panel.hover=0;
    CHECK(panel.act(Toggle+Perfect));CHECK(!prefs.side[0].perfectHit && !panel.open[Perfect]);
    CHECK(draw() && !panel.get(Anticipate).id);
    CHECK(panel.act(Toggle+Perfect));CHECK(prefs.side[0].perfectHit && panel.open[Perfect]);
    CHECK(!panel.act(Expand+Perfect));CHECK(prefs.side[0].perfectHit && !panel.open[Perfect]);
    CHECK(panel.act(Toggle+Smart));CHECK(panel.open[Smart] && prefs.side[0].smart.enabled);
    CHECK(panel.act(Toggle+Limit));CHECK(panel.open[Limit] && prefs.limiter.enabled);
    panel.act(Nav+Combat);
    CHECK(draw(L"combat"));CHECK(!panel.get(Toggle+Drag).id && panel.get(Adaptive).id);
    CHECK(panel.set(StartMax,10) || panel.value(StartMax)==panel.value(EndMin)-1);
    CHECK(panel.value(StartMax)<panel.value(EndMin));
    CHECK(panel.set(Chance,0));CHECK(panel.act(ResetSmart) && panel.value(Chance)==100 && panel.active(Smart));
    CHECK(panel.act(Toggle+Drag));panel.act(Nav+Clicks);
    CHECK(draw(L"clics"));CHECK(panel.get(Field+LeftMin).id && !panel.get(Track+Peak).id);
    CHECK(panel.set(LeftMin,38) && panel.value(LeftMax)>=38);
    CHECK(panel.set(LeftMax,11) && panel.value(LeftMin)==11);
    CHECK(panel.act(ClearLeft) && !prefs.side[0].slots);
    CHECK(panel.act(Slot+8) && prefs.side[0].slots==256);
    CHECK(panel.act(ToggleAllRight) && prefs.side[1].slots==AllSlots);
    CHECK(panel.act(Toggle+Inventory) && prefs.side[0].noInventory==prefs.side[1].noInventory);
    panel.query=L"DrAg Click";CHECK(draw());CHECK(panel.get(Toggle+Drag).id && !panel.get(Toggle+Right).id);
    panel.query.clear();panel.act(Nav+All);
    for(int i=0;i<Pick;++i)panel.open[i]=true;
    panel.width=760;panel.height=630;
    CHECK(draw() && panel.maxScroll>0);panel.bringIntoView(Toggle+Inventory);
    CHECK(draw(L"scrolled"));CHECK(panel.get(Toggle+Inventory).b.bottom()<=panel.height);
    CHECK(panel.hit(300,30)==None);
    CHECK(draw(L"scaled",0,0,1.5f));
    return 0;
}
int wmain(int argc,wchar_t**argv) {
    ULONG_PTR token=0;Gdiplus::GdiplusStartupInput startup;
    if(Gdiplus::GdiplusStartup(&token,&startup,nullptr)!=Gdiplus::Ok)return 2;
    const int result=testPanel(argc,argv);
    Gdiplus::GdiplusShutdown(token);return result;
}
