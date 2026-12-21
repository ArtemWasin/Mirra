#include "paint.h"
#include <array>
#include <fstream>
#include <vector>
using namespace mirra;
#pragma pack(push,2)
struct IconHeader { WORD reserved=0,type=1,count; };
struct Entry {
    BYTE width,height,colors=0,reserved=0;
    WORD planes=1,bits=32;
    DWORD size,offset;
};
#pragma pack(pop)
int main() {
    Graphics graphics;
    if (!graphics.init()) return 1;
    Canvas c(graphics);
    constexpr int sizes[]={16,20,24,32,40,48,64,128,256};
    constexpr int count=sizeof(sizes)/sizeof(int);
    IconHeader head{0,1,count};
    std::array<Entry,count> entries{};
    std::ofstream out("mirra.ico",std::ios::binary);
    out.write(reinterpret_cast<char*>(&head),sizeof(head));
    out.write(reinterpret_cast<char*>(entries.data()),sizeof(entries));
    int i=0;
    for (int n:sizes) {
        int f=4;
        if (!c.allocate(n*f,n*f)) return 1;
        c.begin();
        c.rt->SetTransform(Matrix::Scale(n*f/40.f,n*f/40.f));
        c.fill({0,0,40,40},baseColor,10);
        c.mark({4,4},32);
        if (!c.finish()) return 1;
        auto* bytes=static_cast<BYTE*>(c.bits);
        int stride=((n+31)/32)*4;
        std::vector<BYTE> data(n*n*4+n*stride,0);
        for (int y=0;y<n;y++) for (int x=0;x<n;x++) {
            unsigned v[4]{};
            for(int j=0;j<f;j++) for(int k=0;k<f;k++)
                for(int l=0;l<4;l++) v[l]+=bytes[((y*f+j)*n*f+(x*f+k))*4+l];
            int a=(n-1-y)*n+x;
            if (v[3]) for(int l=0;l<3;l++) data[a*4+l]=BYTE(std::min(255u,(v[l]*255+v[3]/2)/v[3]));
            else data[n*n*4+(n-1-y)*stride+x/8] |= 128>>(x%8);
            data[a*4+3]=BYTE((v[3]+f*f/2)/(f*f));
        }
        BITMAPINFOHEADER bmp{sizeof(bmp),n,2*n,1,32,BI_RGB,DWORD(n*n*4)};
        entries[i++]={BYTE(n),BYTE(n),0,0,1,32,DWORD(data.size()+sizeof(bmp)),DWORD(out.tellp())};
        out.write(reinterpret_cast<char*>(&bmp),sizeof(bmp));
        out.write(reinterpret_cast<char*>(data.data()),data.size());
    }
    out.seekp(sizeof(head));
    out.write(reinterpret_cast<char*>(entries.data()),sizeof(entries));
    return out.good()?0:1;
}
