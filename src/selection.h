#pragma once
#include "session.h"
#include "paint.h"
#include <shellscalingapi.h>

namespace mirra {
inline float monitorScale(HMONITOR display) {
    UINT dx=96,dy=96;
    if (FAILED(GetDpiForMonitor(display,MDT_EFFECTIVE_DPI,&dx,&dy))) return 1;
    return dx/96.f;
}
inline RECT monitorRect(HMONITOR display,bool work=false) {
    MONITORINFO m{sizeof(m)};
    GetMonitorInfoW(display,&m);
    return work?m.rcWork:m.rcMonitor;
}
inline POINT cursor() { POINT p{}; GetCursorPos(&p); return p; }
inline RECT virtualScreen() {
    LONG x=GetSystemMetrics(SM_XVIRTUALSCREEN), y=GetSystemMetrics(SM_YVIRTUALSCREEN);
    return {x,y,x+GetSystemMetrics(SM_CXVIRTUALSCREEN),y+GetSystemMetrics(SM_CYVIRTUALSCREEN)};
}
enum Stage { Aim, Drawing, Ready, Swiping };
enum Choice { None, ChooseH, ChooseV, Cancel };

struct Selection {
    HMONITOR display = nullptr;
    RECT desktop{}, screen{}, area{};
    POINT start{}, current{};
    Stage stage = Aim;
    float scale=1;
    bool tooSmall=false;
    Choice over=None, pressed=None;
    bool fixed() const { return stage==Ready || stage==Swiping; }
    bool dragging() const { return stage==Drawing || stage==Swiping; }
    void locate(POINT p) {
        HMONITOR next = MonitorFromPoint(p,MONITOR_DEFAULTTONEAREST);
        if (next != display) {
            display=next;
            screen=monitorRect(display);
            scale=std::min(monitorScale(display),float(screen.right-screen.left)/522.f);
        }
    }
    void init(POINT p) {
        *this = Selection{};
        desktop=virtualScreen();
        current=p;
        locate(p);
    }
    Point local(POINT p) const {
        return {(p.x-desktop.left)/scale,(p.y-desktop.top)/scale};
    }
    Rect local(RECT r) const {
        return {(r.left-desktop.left)/scale,(r.top-desktop.top)/scale,
                (r.right-desktop.left)/scale,(r.bottom-desktop.top)/scale};
    }
    Rect toolbar() const {
        Rect m = local(screen);
        if (!fixed()) return box(center(m).x-216,m.top+26,432,50);
        Rect r=local(area);
        float x=std::clamp(center(r).x-246,m.left+12,m.right-504);
        float y=r.top-76;
        if (y<m.top+10) y=r.bottom+14;
        if (y>m.bottom-72) y=m.top+22;
        return box(x,y,492,62);
    }
    Rect action(Choice which) const {
        auto b=toolbar();
        return box(b.right-52-(Cancel-which)*47.f,center(b).y-19,40,38);
    }
    Choice hit(POINT p) const {
        if (stage==Drawing || stage==Swiping) return None;
        Point q=local(p);
        if (fixed()) {
            if (inside(action(ChooseH),q)) return ChooseH;
            if (inside(action(ChooseV),q)) return ChooseV;
        }
        if (inside(action(Cancel),q)) return Cancel;
        return None;
    }
    unsigned direction() const {
        return swipe(start,current,std::max(5,int(13*scale)));
    }
    void resize(POINT p) {
        POINT q{std::clamp(p.x,screen.left,screen.right-1),
                std::clamp(p.y,screen.top,screen.bottom-1)};
        area=normalized(start,q);
        area.right++;
        area.bottom++;
    }
    bool move(POINT p) {
        current=p;
        if (stage==Drawing) { resize(p); return true; }
        if (stage==Swiping) return true;
        HMONITOR prev=display;
        if (stage==Aim && !pressed) locate(p);
        Choice old=over;
        over=hit(p);
        return prev!=display || over!=old;
    }
    void down(POINT p) {
        if (dragging()) return;
        start=current=p;
        pressed=hit(p);
        over=pressed;
        if (pressed) return;
        if (stage==Ready && PtInRect(&area,p)) {
            stage=Swiping;
        } else {
            tooSmall=false;
            locate(p);
            stage=Drawing;
            resize(p);
        }
    }
    Choice up(POINT p) {
        current=p;
        if (pressed) {
            Choice was=pressed;
            pressed=None;
            return was==hit(p)?was:None;
        }
        if (stage==Drawing) {
            resize(p);
            tooSmall=(area.right-area.left)<4 || (area.bottom-area.top)<4;
            stage=tooSmall?Aim:Ready;
        } else if (stage==Swiping) {
            stage=Ready;
            return Choice(direction());
        }
        return None;
    }
    void draw(Canvas& c, unsigned defaultAxes) const {
        c.begin();
        c.rt->SetTransform(Matrix::Scale(scale,scale));
        Rect all=local(desktop), m=local(screen), r=local(area);
        constexpr unsigned shade=0x070B15;
        if (stage==Aim) c.fill(all,shade,0,.37f);
        else {
            // A nonzero alpha lets even the bright part of a layered window take
            // the next swipe. No frozen snapshot is drawn in the opening.
            c.fill(all,shade,0,1.0f/255);
            float opacity=stage==Drawing?.44f:.34f;
            c.fill({0,0,all.right,r.top},shade,0,opacity);
            c.fill({0,r.bottom,all.right,all.bottom},shade,0,opacity);
            c.fill({0,r.top,r.left,r.bottom},shade,0,opacity);
            c.fill({r.right,r.top,all.right,r.bottom},shade,0,opacity);
            c.border(grow(r,1.f),0x07121A,2,3,.6f);
            c.border(grow(r,.65f),mint,1,1.45f);
            c.brackets(r,std::min(16.f,std::min(r.right-r.left,r.bottom-r.top)/3),mint,3.8f);
        }
        if (stage==Drawing) {
            std::wstring dims=std::to_wstring(area.right-area.left)+L" × "+std::to_wstring(area.bottom-area.top);
            float x=std::clamp(center(r).x-57,m.left+6,m.right-120);
            float y=r.top-42;
            if (y<m.top+6) y=std::min(m.bottom-38,r.bottom+10);
            Rect chip=box(x,y,114,32);
            c.fill(chip,baseColor,9,.96f);
            c.text(dims,chip,14,bright,semi,middle);
            return;
        }
        if (stage==Swiping) {
            Point from=local(start), to=local(current);
            c.line(from,to,baseColor,6,.76f);
            c.line(from,to,mint,2.4f);
            c.dot(from,4,mint); c.dot(to,6,mint);
            c.dot(to,3,baseColor);
        }
        Rect bar=toolbar();
        float x=bar.left,y=bar.top;
        c.shadow(bar,14);
        c.fill(bar,baseColor,14,.98f);
        c.border(grow(bar,-.5f),0x404754,13.5f);
        if (!fixed()) {
            c.mark({x+15,y+13},24);
            c.text(tooSmall? L"Выделите область побольше" : L"Выделите область, удерживая ЛКМ",
                   box(x+53,y,271,49),15,bright,semi);
            Rect key=box(x+335,y+12,39,26);
            c.fill(key,card,6);
            c.text(L"Esc",key,13,muted,semi,middle);
        } else {
            std::wstring title = L"Проведите по области с зажатой ЛКМ";
            if (stage==Swiping && direction())
                title=direction()==Horizontal?L"Отразить по горизонтали":L"Отразить по вертикали";
            c.text(title,box(x+17,y+5,319,26),15.5f,bright,semi);
            std::wstring axis = defaultAxes==3?L"обе оси":defaultAxes==2?L"по вертикали":L"по горизонтали";
            c.text(L"Enter — "+axis+L"     Esc — отмена",box(x+17,y+30,318,24),13.5f,muted);
            for (Choice a:{ChooseH,ChooseV}) {
                Rect b=action(a);
                bool selected=over==a || (stage==Swiping && direction()==unsigned(a));
                Tint accent=a==ChooseH?mint:lilac;
                c.fill(b,selected?accent:card,9);
                c.arrow(center(b),a==ChooseV,selected?baseColor:accent);
            }
        }
        auto cancel=action(Cancel);
        if (over==Cancel) c.fill(cancel,0x513039,8);
        c.cross(center(cancel),over==Cancel?bright:muted,5);
    }
};
}
