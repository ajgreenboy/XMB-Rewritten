// TV overscan (src/overscan.h): the percentage -> picture rectangle mapping and the row's value range.
#include "overscan.h"
#include <cstdio>
using namespace xmb::overscan;
static int failures=0;
static void check(bool ok,int line,const char* what){if(!ok){std::printf("FAIL line %d: %s\n",line,what);++failures;}}
#define CHECK(c) check((c),__LINE__,#c)
static bool same(Rect a,Rect b){return a.x==b.x&&a.y==b.y&&a.w==b.w&&a.h==b.h;}
int main() {
    CHECK(levelCount==11 && defaultPercent==0 && maxPercent==10);
    CHECK(clampPercent(0)==0 && clampPercent(10)==10 && clampPercent(5)==5);
    CHECK(clampPercent(-1)==0 && clampPercent(11)==0 && clampPercent(1000)==0);

    // 0 % is exactly the whole output, for every size, so existing users see no change.
    for(auto [w,h]:{std::pair{1920,1080},{3840,2160},{960,540},{1280,720},{1,1}})
        CHECK(same(insetRect(w,h,0),Rect{0,0,w,h}));
    // An out-of-range value is also the whole output.
    CHECK(same(insetRect(1920,1080,99),Rect{0,0,1920,1080}));

    // 5 % on 1920x1080: 2.5 % margins, 48 x 27 px, picture 1824 x 1026 (95 %).
    CHECK(same(insetRect(1920,1080,5),Rect{48,27,1824,1026}));
    // 10 % on 3840x2160: 5 % margins.
    CHECK(same(insetRect(3840,2160,10),Rect{192,108,3456,1944}));
    // 1 % on 1920x1080: 0.5 % margins, 9.6 -> 10 px and 5.4 -> 5 px.
    CHECK(same(insetRect(1920,1080,1),Rect{10,5,1900,1070}));

    // The picture is centred (equal margins), inside the output, and shrinks monotonically with the percentage.
    for(auto [w,h]:{std::pair{1920,1080},{1366,768},{2561,1441},{800,450},{7,5}}) {
        int lastW=w+1,lastH=h+1;
        for(int p=0;p<levelCount;++p) {
            const Rect r=insetRect(w,h,p);
            CHECK(r.w>=1 && r.h>=1 && r.x>=0 && r.y>=0);
            CHECK(r.x+r.w<=w && r.y+r.h<=h);
            CHECK(r.x==w-(r.x+r.w) && r.y==h-(r.y+r.h));
            CHECK(r.w<=lastW && r.h<=lastH);
            lastW=r.w;lastH=r.h;
        }
    }
    // A degenerate output never yields an empty picture.
    CHECK(insetRect(0,0,10).w==1 && insetRect(2,2,10).w>=1);

    // The row's value: share of the screen the picture fills.
    CHECK(screenSizePercent(0)==100 && screenSizePercent(5)==95 && screenSizePercent(10)==90 && screenSizePercent(-3)==100);

    if(failures){std::printf("%d failure(s)\n",failures);return 1;}
    std::printf("overscan tests passed\n");
    return 0;
}
