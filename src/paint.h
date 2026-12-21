#pragma once
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <string>

namespace mirra {
using Microsoft::WRL::ComPtr;
using Tint = unsigned;
using Rect = D2D1_RECT_F;
using Point = D2D1_POINT_2F;
using Matrix = D2D1::Matrix3x2F;
using D2D1::ColorF;
constexpr Tint baseColor = 0x14171F, card = 0x222732, lineColor = 0x343A47;
constexpr Tint bright = 0xF5F7FD, muted = 0xAEB7C9, mint = 0x83E8D0, ink = 0x0C2E2B;
constexpr Tint lilac = 0xBAB5FF, danger = 0xFFA8A4;
constexpr DWRITE_FONT_WEIGHT normal = DWRITE_FONT_WEIGHT_NORMAL;
constexpr DWRITE_FONT_WEIGHT semi = DWRITE_FONT_WEIGHT_SEMI_BOLD;
constexpr DWRITE_FONT_WEIGHT bold = DWRITE_FONT_WEIGHT_BOLD;
constexpr DWRITE_TEXT_ALIGNMENT left = DWRITE_TEXT_ALIGNMENT_LEADING;
constexpr DWRITE_TEXT_ALIGNMENT middle = DWRITE_TEXT_ALIGNMENT_CENTER;
constexpr DWRITE_TEXT_ALIGNMENT right = DWRITE_TEXT_ALIGNMENT_TRAILING;
inline bool inside(Rect r, Point p) {
    return p.x >= r.left && p.x < r.right && p.y >= r.top && p.y < r.bottom;
}
inline Rect grow(Rect r, float d) {
    return {r.left-d,r.top-d,r.right+d,r.bottom+d};
}
inline Rect box(float x,float y,float w,float h) { return {x,y,x+w,y+h}; }
inline Point center(Rect r) { return {(r.left+r.right)/2,(r.top+r.bottom)/2}; }

struct Graphics {
    ComPtr<ID2D1Factory> d2;
    ComPtr<IDWriteFactory> write;
    ComPtr<ID2D1StrokeStyle> round;
    bool init() {
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2.GetAddressOf())) ||
            FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                   reinterpret_cast<IUnknown**>(write.GetAddressOf())))) return false;
        auto props = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND,D2D1_CAP_STYLE_ROUND,
                          D2D1_CAP_STYLE_ROUND,D2D1_LINE_JOIN_ROUND);
        return SUCCEEDED(d2->CreateStrokeStyle(props,nullptr,0,&round));
    }
};

struct Canvas {
    Graphics& g;
    HDC dc = nullptr;
    HBITMAP image = nullptr;
    HGDIOBJ old = nullptr;
    void* bits = nullptr;
    int w=0,h=0;
    ComPtr<ID2D1DCRenderTarget> rt;
    ComPtr<ID2D1SolidColorBrush> brush;

    explicit Canvas(Graphics& graphics) : g(graphics) {}
    Canvas(const Canvas&) = delete;
    ~Canvas() { reset(); }
    void reset() {
        brush.Reset();
        rt.Reset();
        if (old) SelectObject(dc,old);
        if (image) DeleteObject(image);
        if (dc) DeleteDC(dc);
        image=nullptr; dc=nullptr; old=nullptr; bits=nullptr; w=h=0;
    }
    bool allocate(int width,int height) {
        if (w == width && h == height && rt && brush) return true;
        reset();
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        dc = CreateCompatibleDC(nullptr);
        image = CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if (!image || !dc) return false;
        old = SelectObject(dc,image);
        auto props=D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96,96);
        RECT area{0,0,width,height};
        if (FAILED(g.d2->CreateDCRenderTarget(&props,&rt)) ||
            FAILED(rt->BindDC(dc,&area)) ||
            FAILED(rt->CreateSolidColorBrush(ColorF(0,0.0f),&brush))) return false;
        rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        w=width; h=height;
        return true;
    }
    void begin() {
        rt->BeginDraw();
        rt->SetTransform(Matrix::Identity());
        rt->Clear(ColorF(0,0.0f));
    }
    bool finish() {
        if (FAILED(rt->EndDraw())) { reset(); return false; }
        return true;
    }
    bool show(HWND window, POINT pos) {
        BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
        SIZE size{w,h}; POINT src{};
        return UpdateLayeredWindow(window,nullptr,&pos,&size,dc,&src,0,&blend,ULW_ALPHA) != FALSE;
    }
    ID2D1Brush* color(Tint c,float a=1) {
        brush->SetColor(ColorF(c,a));
        return brush.Get();
    }
    void fill(Rect r,Tint c,float radius=0,float a=1) {
        if (r.right<=r.left || r.bottom<=r.top) return;
        if (radius) rt->FillRoundedRectangle({r,radius,radius},color(c,a));
        else rt->FillRectangle(r,color(c,a));
    }
    void border(Rect r,Tint c,float radius=0,float thickness=1,float alpha=1) {
        rt->DrawRoundedRectangle({r,radius,radius},color(c,alpha),thickness);
    }
    void dot(Point p,float size,Tint c,float a=1) {
        rt->FillEllipse({p,size,size},color(c,a));
    }
    void line(Point a,Point b,Tint c,float stroke=1.6f,float alpha=1) {
        rt->DrawLine(a,b,color(c,alpha),stroke,g.round.Get());
    }
    void text(const std::wstring& str,Rect r,float size,Tint c,DWRITE_FONT_WEIGHT weight=normal,
              DWRITE_TEXT_ALIGNMENT align=left,bool fit=true) {
        if (str.empty()) return;
        ComPtr<IDWriteTextFormat> font;
        if (FAILED(g.write->CreateTextFormat(L"Segoe UI",nullptr,weight,DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,size,L"ru-RU",&font))) return;
        font->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        font->SetTextAlignment(align);
        font->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        ComPtr<IDWriteTextLayout> layout;
        float width = r.right-r.left;
        if (FAILED(g.write->CreateTextLayout(str.c_str(),UINT32(str.size()),font.Get(),
                width,r.bottom-r.top,&layout))) return;
        if (fit) {
            DWRITE_TEXT_METRICS metrics{};
            if (SUCCEEDED(layout->GetMetrics(&metrics)) && metrics.width > width)
                layout->SetFontSize(size * width / metrics.width * .99f,{0,UINT32(str.size())});
        }
        rt->DrawTextLayout({r.left,r.top},layout.Get(),color(c),D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    void shadow(Rect r,float radius) {
        for (int i=11;i>0;--i) {
            Rect b=grow(r,float(i)); b.top+=3; b.bottom+=3;
            fill(b,0x04060B,radius+i,.007f+(12-i)*.005f);
        }
    }
    void mark(Point p,float side) {
        D2D1_MATRIX_3X2_F saved;
        rt->GetTransform(&saved);
        rt->SetTransform(Matrix::Scale(side/32,side/32)*Matrix::Translation(p.x,p.y)*saved);
        for (int k=0;k<2;k++) {
            ComPtr<ID2D1PathGeometry> path;
            ComPtr<ID2D1GeometrySink> pen;
            if (FAILED(g.d2->CreatePathGeometry(&path)) || FAILED(path->Open(&pen))) continue;
            auto pt=[k](float x,float y)->Point {return {k?32-x:x,y};};
            pen->BeginFigure(pt(1,5),D2D1_FIGURE_BEGIN_FILLED);
            pen->AddBezier({pt(1,2.4f),pt(2.6f,1.8f),pt(4.5f,3.2f)});
            pen->AddLine(pt(11.5f,8));
            pen->AddBezier({pt(12.3f,8.6f),pt(12.5f,9.2f),pt(12.5f,10.5f)});
            pen->AddLine(pt(12.5f,21.5f));
            pen->AddBezier({pt(12.5f,22.8f),pt(12.3f,23.4f),pt(11.5f,24)});
            pen->AddLine(pt(4.5f,28.8f));
            pen->AddBezier({pt(2.6f,30.2f),pt(1,29.6f),pt(1,27)});
            pen->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (SUCCEEDED(pen->Close())) rt->FillGeometry(path.Get(),color(k?lilac:mint));
        }
        line({16,3.5f},{16,28.5f},bright,1.8f);
        rt->SetTransform(saved);
    }
    void cross(Point p,Tint color,float z=5,float stroke=1.6f) {
        line({p.x-z,p.y-z},{p.x+z,p.y+z},color,stroke);
        line({p.x-z,p.y+z},{p.x+z,p.y-z},color,stroke);
    }
    void brackets(Rect r,float n,Tint c,float stroke=2) {
        for (int a : {-1,1}) for (int b : {-1,1}) {
            Point v{a<0?r.left:r.right,b<0?r.top:r.bottom};
            line(v,{v.x-a*n,v.y},c,stroke);
            line(v,{v.x,v.y-b*n},c,stroke);
        }
    }
    void arrow(Point p,bool vertical,Tint c,float s=1) {
        auto v=[=](float x,float y)->Point {
            return {p.x+(vertical?y:x)*s,p.y+(vertical?x:y)*s};
        };
        line(v(-9,0),v(9,0),c,1.7f*s);
        for(int k:{-1,1}) for(int j:{-1,1})
            line(v(k*9,0),v(k*5,j*4),c,1.7f*s);
    }
    void pen(Point p,Tint c) {
        float x=p.x,y=p.y;
        line({x-6,y+6},{x-5,y+2},c,1.4f);
        line({x-6,y+6},{x-2,y+5},c,1.4f);
        line({x-5,y+2},{x+3,y-6},c,1.4f);
        line({x-2,y+5},{x+6,y-3},c,1.4f);
        line({x+3,y-6},{x+6,y-3},c,1.4f);
        line({x+1,y-4},{x+4,y-1},c,1.4f);
    }
};
}
