#pragma once
#include "session.h"
#include "paint.h"
#include "landscape.h"

namespace mirra {
enum Control { Nothing, Artwork, FlipX, FlipY, Record, AtLogin, Start, Minimize, Close };
constexpr int margin=15, panelWidth=448, panelHeight=548;
constexpr int windowWidth=panelWidth+2*margin, windowHeight=panelHeight+2*margin;
constexpr Rect elements[] = {
    {}, {24,68,424,234}, {24,246,218,288}, {230,246,424,288},
    {221,348,424,388}, {24,398,424,444}, {24,464,424,514}, {351,15,387,51}, {394,15,430,51}
};
inline Control controlAt(Point p) {
    for (int i=Artwork; i<=Close; i++) if (inside(elements[i],p)) return Control(i);
    return Nothing;
}
struct Panel {
    Control hovered=Nothing, pressed=Nothing, focused=Nothing;
    unsigned displayAxes=0, gesture=0, preview=0, provisionalMods=0;
    unsigned binding=DefaultKey;
    bool active=false, listening=false, bound=true, autostart=false;
    std::wstring alert;
    float time=0;
    bool hovering(Control id) const { return hovered==id && (!pressed || pressed==id); }
    void tile(Canvas& c,Control id,bool enabled,Tint accent) const {
        bool v = id == FlipY;
        auto r = elements[id];
        c.fill(r,enabled ? (v ? 0x34304B : 0x203C39) : hovering(id)?0x303645:card,10);
        c.border(grow(r,-.5f),enabled ? accent : lineColor,9.5f,1,enabled?.72f:1);
        c.arrow({r.left+26,center(r).y},v,enabled?accent:muted,.94f);
        c.text(v ? L"По вертикали" : L"По горизонтали",
               {r.left+46,r.top-1,r.right-8,r.bottom},15,enabled?accent:bright,semi);
    }
    void draw(Canvas& c, float scale) const {
        c.begin();
        Matrix base=Matrix::Translation(margin,margin)*Matrix::Scale(scale,scale);
        c.rt->SetTransform(base);
        Rect panel{0,0,panelWidth,panelHeight};
        c.shadow(panel,20);
        c.fill(panel,baseColor,20);
        c.border(grow(panel,-.5f),0x383D49,19.5f);
        c.mark({24,18},31);
        c.text(L"Mirra",{66,11,166,53},25,bright,bold);
        if (active) {
            c.dot({149,34},3.5f,mint);
            c.text(L"Отражение включено",{160,14,338,52},13,mint,semi);
        }
        if (hovering(Minimize)) c.fill(elements[Minimize],card,9);
        if (hovering(Close)) c.fill(elements[Close],0x513039,9);
        c.line({363,33.5f},{375,33.5f},hovering(Minimize)?bright:muted);
        c.cross(center(elements[Close]),hovering(Close)?bright:muted,5.25f);

        auto picture = elements[Artwork];
        ComPtr<ID2D1RoundedRectangleGeometry> mask;
        ComPtr<ID2D1Layer> layer;
        if (SUCCEEDED(c.g.d2->CreateRoundedRectangleGeometry({picture,14,14},&mask)) &&
            SUCCEEDED(c.rt->CreateLayer(nullptr,&layer))) {
            c.rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(),mask.Get()),layer.Get());
            c.rt->SetTransform(Matrix::Scale((displayAxes&Horizontal)?-1.f:1.f,
                                           (displayAxes&Vertical)?-1.f:1.f,{200,83}) *
                               Matrix::Translation(picture.left,picture.top)*base);
            DrawLandscape(c.rt.Get(),time);
            c.rt->SetTransform(base);
            c.rt->PopLayer();
        }
        c.border(grow(picture,-.5f),bright,13.5f,1,.12f);
        if (pressed==Artwork) {
            Point m=center(picture);
            c.fill(box(m.x-27,m.y-20,54,40),baseColor,12,.90f);
            c.arrow(m,gesture==Vertical,gesture?mint:bright,1.32f);
        }
        tile(c,FlipX,displayAxes&Horizontal,mint);
        tile(c,FlipY,displayAxes&Vertical,lilac);
        std::wstring help;
        if (!alert.empty()) help=alert;
        else if (!bound) help=L"Горячая клавиша занята. Выберите другую.";
        else if (listening) help=L"Нажмите клавишу или сочетание. Esc для отмены.";
        else if (active) help=L"Кнопки и жесты меняют отражение на экране.";
        else help=L"Для пробы проведите по картинке с зажатой ЛКМ.";
        c.text(help,{23,293,425,326},14,(!alert.empty()||(!bound && !listening))?danger:muted,normal,middle);
        c.fill({24,332,424,333},lineColor);
        c.text(L"Горячая клавиша",{24,347,217,388},16,bright,semi);
        auto k=elements[Record];
        c.fill(k,listening?0x1B3936:hovering(Record)?0x303645:card,10);
        c.border(grow(k,-.5f),listening?mint:!bound?danger:lineColor,9.5f);
        std::wstring keys=listening?(provisionalMods?keyName(provisionalMods<<16):L"Нажмите клавишу"):keyName(binding);
        c.text(keys,{231,347,listening?414.f:382.f,388},15,listening?mint:bright,semi,middle);
        if (!listening) c.pen({402,368},hovering(Record)?bright:muted);
        auto login=elements[AtLogin];
        c.text(L"Запускать в трее при входе в Windows",
               {24,login.top,361,login.bottom},16,bright,semi);
        Rect track=box(378,409,46,24);
        c.fill(track,autostart?(hovering(AtLogin)?0xA2F4DF:mint):
                             (hovering(AtLogin)?0x576379:0x40495B),12);
        c.dot({autostart?412.f:390.f,421},8.5f,autostart?ink:bright);
        auto start=elements[Start];
        c.fill(start,pressed==Start?0x62C2B0:hovering(Start)?0xA2F4DF:mint,12);
        if (!active) {
            c.brackets({132,480,150,498},5.5f,ink,2);
            c.text(L"Выбрать область",{164,462,339,514},17,ink,bold);
        } else {
            c.fill({123,481,139,497},ink,3);
            c.text(L"Убрать отражение",{153,462,350,514},17,ink,bold);
        }
        c.text(L"При закрытии окна Mirra остаётся в трее.",{24,516,424,546},13,muted,normal,middle);
        if (focused && focused!=Artwork) c.border(grow(elements[focused],3),bright,12,1.4f);
    }
};
}
