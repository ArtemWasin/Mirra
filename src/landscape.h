#pragma once

#include <windows.h>
#include <d2d1.h>
#include <wrl/client.h>
#include <cmath>
#include <initializer_list>

namespace alpine_preview {
using Microsoft::WRL::ComPtr;
using Point = D2D1_POINT_2F;
using D2D1::ColorF;

struct Scene {
    ID2D1RenderTarget* rt;
    ComPtr<ID2D1Factory> factory;
    ComPtr<ID2D1SolidColorBrush> paint;

    explicit Scene(ID2D1RenderTarget* target) : rt(target) {
        rt->GetFactory(factory.GetAddressOf());
        rt->CreateSolidColorBrush(ColorF(0x182940), paint.GetAddressOf());
    }

    ID2D1Brush* color(UINT32 rgb, float alpha = 1) {
        paint->SetColor(ColorF(rgb, alpha));
        return paint.Get();
    }

    ComPtr<ID2D1LinearGradientBrush> wash(Point from, Point to, UINT32 a, UINT32 b) {
        const D2D1_GRADIENT_STOP stops[] = {{0, ColorF(a)}, {1, ColorF(b)}};
        ComPtr<ID2D1GradientStopCollection> palette;
        ComPtr<ID2D1LinearGradientBrush> brush;
        if (SUCCEEDED(rt->CreateGradientStopCollection(stops, 2, palette.GetAddressOf())))
            rt->CreateLinearGradientBrush({from, to}, palette.Get(), brush.GetAddressOf());
        return brush;
    }

    void glow(Point p, float rx, float ry, UINT32 rgb, float alpha) {
        const D2D1_GRADIENT_STOP stops[] = {{0, ColorF(rgb, alpha)}, {1, ColorF(rgb, 0)}};
        ComPtr<ID2D1GradientStopCollection> palette;
        ComPtr<ID2D1RadialGradientBrush> brush;
        if (SUCCEEDED(rt->CreateGradientStopCollection(stops, 2, palette.GetAddressOf())) &&
            SUCCEEDED(rt->CreateRadialGradientBrush({p, {0,0}, rx, ry}, palette.Get(), brush.GetAddressOf())))
            rt->FillEllipse({p, rx, ry}, brush.Get());
    }

    void shape(ID2D1Brush* brush, std::initializer_list<Point> points) {
        ComPtr<ID2D1PathGeometry> path;
        ComPtr<ID2D1GeometrySink> sink;
        if (!brush || FAILED(factory->CreatePathGeometry(path.GetAddressOf())) ||
            FAILED(path->Open(sink.GetAddressOf()))) return;
        sink->BeginFigure(*points.begin(), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLines(points.begin() + 1, static_cast<UINT>(points.size() - 1));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        if (SUCCEEDED(sink->Close())) rt->FillGeometry(path.Get(), brush);
    }

    void sky() {
        auto dusk = wash({134,-10}, {145,77}, 0x7F82C0, 0xFFB098);
        rt->FillRectangle({0,0,400,166}, dusk ? dusk.Get() : color(0xEDAEAD));
        glow({297,71}, 197,107,0xFFCD95,.87f);
        auto sun = wash({0,22}, {0,80}, 0xFFF9DC, 0xFFDD99);
        rt->FillEllipse({{298,57},31,31}, sun ? sun.Get() : color(0xFFE7AF));

        // Thin bands of backlit cloud.
        shape(color(0xFFDBCD,.48f), {{0,18},{56,23},{81,26},{39,25},{61,28},{0,26}});
        shape(color(0xFFD8BC,.52f), {{400,25},{366,29},{348,33},{333,35},{362,34},
              {377,32},{400,33}});
        shape(color(0xFFE7C6,.7f), {{230,58},{257,55},{278,55},{249,58}});
        shape(color(0xFFCB9B,.8f), {{289,64},{321,62},{337,60},{375,59},{351,64}});
        shape(color(0xFFEED4,.58f), {{158,42},{197,40},{211,41},{182,43}});

        auto gull = [&](float x, float y, float s) {
            shape(color(0x423958), {{x-6*s,y-1.6f*s},{x-3*s,y-1.8f*s},{x,y},
                {x+2.3f*s,y-2.6f*s},{x+5*s,y-3.1f*s},{x+2.7f*s,y-1.6f*s},
                {x+.1f*s,y+1.6f*s},{x-3*s,y-.6f*s}});
        };
        gull(205,29,1.04f);
        gull(221,22,.75f);
        gull(226,34,.55f);
    }

    void mountains() {
        auto distant = wash({0,47}, {0,111}, 0x9D739A, 0xFFB490);
        shape(distant.Get(), {{0,69},{46,46},{57,54},{76,40},{98,58},{170,59},{178,53},
            {186,60},{191,57},{195,58},{209,49},{214,51},{229,67},{235,65},{254,75},
            {268,68},{283,79},{304,71},{308,73},{337,48},{341,51},{358,42},{400,66},
            {400,112},{0,112}});
        shape(color(0xFFCAAA,.8f), {{209,49},{214,51},{229,67},{219,61},{215,56},
            {215,60},{210,53},{204,57}});
        shape(color(0xDA9493,.8f), {{338,48},{332,60},{326,62},{327,59},{299,83},
            {288,80},{308,73}});
        auto range = wash({0,29}, {0,107}, 0x4C508C, 0xC39BB1);
        shape(range.Get(), {{0,70},{43,72},{71,50},{79,53},{88,46},{96,47},{110,36},
            {115,35},{127,23},{136,30},{139,30},{146,40},{150,39},{161,54},{168,55},
            {180,64},{188,66},{203,78},{215,75},{220,77},{230,74},{245,82},{253,81},
            {271,92},{314,109},{0,111}});

        // Facets on the sunlit side of the main summit.
        auto light = wash({0,24},{0,83},0xFFC19D,0xC685A0);
        shape(light.Get(), {{127,23},{136,30},{139,30},{146,40},{150,39},{161,54},
            {168,55},{180,64},{188,66},{203,78},{174,69},{163,67},{149,54},{151,60},
            {140,51},{136,51},{129,40},{136,43},{130,34}});
        shape(color(0xFFDFC4), {{103,42},{110,36},{115,35},{127,23},{136,30},{139,30},
            {146,40},{135,32},{132,33},{125,28},{123,36},{120,34},{111,46},{114,38}});
        shape(color(0xFFE1C6,.89f), {{143,44},{150,39},{161,54},{151,45},{149,46},{149,43}});
        shape(color(0x7878AF), {{97,59},{111,46},{108,53},{122,41},{113,60},{120,55},
            {103,76},{79,77}});
        shape(color(0x65659C), {{135,49},{139,57},{144,59},{153,70},{140,64},
            {134,57},{135,63},{125,55},{129,42}});
        shape(color(0x905E8F,.4f), {{153,69},{162,71},{158,66},{176,75},{180,79},
            {190,79},{207,88},{171,84}});

        auto eastern = wash({0,29},{0,108},0x424B86,0xAF8DB0);
        shape(eastern.Get(), {{236,105},{274,90},{289,91},{309,86},{330,73},{339,74},
            {358,59},{363,60},{380,39},{385,41},{400,30},{400,111},{236,111}});
        shape(color(0xEAA3A5,.73f), {{329,77},{358,59},{363,60},{380,39},{369,62},
            {362,66},{364,63},{354,65},{343,76},{339,75}});
        auto mist = wash({0,62},{0,111},0x416698,0x99CCC7);
        shape(mist.Get(), {{0,61},{49,69},{74,62},{83,69},{95,73},{103,72},{114,79},
            {143,71},{156,79},{168,81},{184,87},{196,86},{222,95},{243,98},{251,95},
            {260,96},{276,103},{287,102},{309,94},{321,95},{349,81},{358,82},{374,72},
            {388,67},{400,68},{400,111},{0,111}});
        glow({279,111},103,36,0xF9CCC2,.64f);
        auto ridge = wash({0,31},{0,111},0x213766,0x418899);
        shape(ridge.Get(), {{0,28},{29,47},{38,47},{54,59},{80,67},{93,76},{122,82},
            {132,88},{155,91},{179,100},{209,104},{216,108},{0,111}});
        shape(ridge.Get(), {{298,110},{321,105},{338,99},{348,98},{358,92},
            {386,80},{400,67},{400,111}});
    }

    void lake(float t) {
        auto deep = wash({0,109},{0,166},0x9CE8DC,0x226282);
        rt->FillRectangle({0,108,400,166}, deep ? deep.Get() : color(0x58ADB5));
        glow({294,108},120,34,0xFFDFB4,1);
        glow({298,113},37,65,0xFFB496,.52f);
        shape(color(0x285485,.38f), {{0,108},{217,108},{199,111},{205,113},{177,116},
            {185,118},{133,124},{149,126},{109,128},{82,138},{0,141}});
        shape(color(0x285485,.4f), {{400,108},{313,108},{350,111},{327,114},{362,117},
            {355,118},{400,128}});
        for (int i = 0; i < 38; ++i) {
            const float y = 110.f + (i*37 % 55);
            const float w = 3.f + (i*19 % 24);
            const float x = 70.f + (i*113 % 330) + 2.4f*std::sin(.58f*t+i);
            rt->FillRectangle({x,y,x+w,y+.8f}, color(0xBFFFF1, .2f + .07f*(i%4)));
        }
        for (int i = 0; i < 21; ++i) {
            const float wave = std::sin(i*4.4f + t*1.25f);
            const float y = 109.f + 1.15f*i + .074f*i*i;
            const float cx = 291.f + (i*5 % 17) + 3*wave;
            const float w = 16.f - .63f*i + 1.9f*wave;
            rt->FillEllipse({{cx,y},w,.62f + .015f*i}, color(0xFFF6D6,.93f-.024f*i));
        }
    }

    void sailing(float t) {
        const float x = 231.f + 8.f*std::sin(t*.19f);
        const float y = 137.f + .46f*std::sin(t*1.3f);
        rt->FillEllipse({{x,y+3},22,1.3f}, color(0x16385C,.43f));
        shape(color(0xFFF7D6,.28f), {{x-10,y+5},{x,y+5},{x-2,y+22},
            {x-5,y+18},{x-1,y+14},{x-8,y+13},{x-6,y+9},{x-12,y+7}});
        shape(color(0xFFC2AA,.4f), {{x+2,y+5},{x+13,y+5},{x+5,y+9},
            {x+8,y+11},{x+2,y+15}});
        rt->DrawLine({x,y},{x,y-34},color(0x354361),1);
        shape(color(0xFFF6DA), {{x-1,y-32},{x-1,y-3},{x-14,y-3},{x-8,y-13}});
        shape(color(0xFF9771), {{x+1,y-25},{x+13,y-4},{x+1,y-3}});
        shape(color(0xF86054), {{x,y-34},{x-7,y-32},{x,y-31}});
        shape(color(0x132A49), {{x-17,y-1},{x+17,y-1},{x+12,y+3},{x-12,y+3}});
        rt->DrawLine({x-25,y+3},{x-10,y+3},color(0xBFFFF3,.75f),.8f);
        rt->DrawLine({x+10,y+3},{x+20,y+3},color(0xBFFFF3,.75f),.8f);
    }

    void pine(float x, float y, float h, float w, UINT32 rgb) {
        auto p = [&](float dx,float dy) -> Point {return {x+dx*w,y-h*dy};};
        const auto brush = color(rgb);
        rt->FillRectangle({x-.055f*w,y-h*.64f,x+.055f*w,y},brush);
        shape(brush, {p(0,1),p(.21f,.78f),p(.09f,.81f),p(.38f,.64f),p(.19f,.68f),
            p(.52f,.52f),p(.29f,.55f),p(.71f,.38f),p(.41f,.43f),p(.84f,.26f),
            p(.39f,.31f),p(1,.12f),p(.61f,.18f),p(.78f,.1f),p(.11f,.16f),p(0,.14f),
            p(-.31f,.16f),p(-1,.09f),p(-.52f,.24f),p(-.91f,.19f),p(-.43f,.39f),
            p(-.76f,.34f),p(-.39f,.49f),p(-.6f,.46f),p(-.28f,.62f),p(-.42f,.6f),
            p(-.16f,.74f),p(-.26f,.71f)});
    }

    void shore() {
        shape(color(0x295976), {{0,67},{45,75},{88,94},{138,103},{151,109},{172,112},
              {158,114},{101,114},{90,117},{0,112}});
        shape(color(0x244E6B), {{400,88},{387,88},{369,100},{359,102},{351,107},
            {335,109},{343,111},{400,113}});
        for (int i=0; i<15; ++i) {
            const float x = 39.f + 8*i;
            pine(x,79.f + 3.21f*i-.068f*i*i + 3, 10.f + (i*13%9) - .53f*i,
                 4.5f - .17f*i, 0x295976);
        }
        shape(color(0x162E50), {{0,90},{22,109},{49,114},{63,121},{82,123},{106,129},
            {133,131},{124,134},{89,136},{51,144},{0,133}});
        pine(11,130,101,18,0x162E50);
        pine(55,126,56,11,0x162E50);
        pine(72,128,34,8,0x162E50);
        pine(81,128,21,5,0x162E50);
        pine(88,130,27,6,0x162E50);
        pine(100,130,16,5,0x162E50);
        shape(color(0x10243F), {{400,104},{389,115},{387,120},{361,127},{348,128},
            {364,131},{400,131}});
        pine(391,124,39,9,0x10243F);
        pine(380,126,22,6,0x10243F);
        pine(375,128,18,4,0x10243F);
        shape(color(0x0B1935), {{0,124},{29,136},{48,137},{56,143},{76,147},{83,150},
            {107,153},{116,158},{149,162},{159,166},{0,166}});
        pine(5,146,78,16,0x0B1935);
        pine(36,144,122,22,0x0B1935);
        pine(63,154,66,14,0x0B1935);
        pine(78,154,47,10,0x0B1935);
        pine(99,159,27,7,0x0B1935);
        pine(110,159,19,4,0x0B1935);
        shape(color(0x10243F), {{400,149},{393,148},{371,153},{363,158},{346,160},
            {331,166},{400,166}});
    }
};
} // namespace alpine_preview

inline void DrawLandscape(ID2D1RenderTarget* rt, float seconds) {
    alpine_preview::Scene scene(rt);
    if (!scene.paint || !scene.factory) return;
    rt->PushAxisAlignedClip({0,0,400,166}, D2D1_ANTIALIAS_MODE_ALIASED);
    scene.sky();
    scene.mountains();
    scene.lake(seconds);
    scene.sailing(seconds);
    scene.shore();
    rt->PopAxisAlignedClip();
}
