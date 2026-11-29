// Backdrop Dimming (src/backdrop_legibility.h): the level -> factor mapping, the scrim shape and the contrast heuristic.
// Proves that over a synthetic near-white PIC1 the luminance behind the text region drops by the intended amount, and that
// Off reproduces the old pixels exactly.
#include "backdrop_legibility.h"
#include <cmath>
#include <cstdio>
using namespace xmb::legibility;
static int failures=0;
static void check(bool ok,int line,const char* what){if(!ok){std::printf("FAIL line %d: %s\n",line,what);++failures;}}
#define CHECK(c) check((c),__LINE__,#c)
static bool near(double a,double b,double e=1e-9){return std::abs(a-b)<e;}
int main() {
    // The mapping: three levels, Low is the default, out-of-range values fall back to Low (an older or hand-edited file).
    CHECK(levelCount==3 && defaultLevel==levelLow);
    CHECK(clampLevel(0)==0 && clampLevel(1)==1 && clampLevel(2)==2 && clampLevel(-1)==levelLow && clampLevel(3)==levelLow);
    CHECK(near(dimFactor(levelOff),0.) && near(dimFactor(levelLow),.12) && near(dimFactor(levelMedium),.25));
    CHECK(scrimPeak(levelOff)==0. && scrimPeak(levelLow)<scrimPeak(levelMedium));
    CHECK(levelLabel(0)[0]=='O' && levelLabel(1)[0]=='L' && levelLabel(2)[0]=='M');

    // Off draws the old pixels: no dim, no scrim anywhere, every sample bit-identical.
    for(double v:{0.,.1,.5,.95,1.})for(double x:{0.,300.,900.,1500.,1919.})for(double y:{0.,300.,505.,700.,1079.}) {
        CHECK(scrimAlpha(levelOff,x,y)==0.);
        CHECK(effectiveSample(levelOff,v,x,y)==v);
    }

    // The scrim's shape: strongest in the middle of the text region, eased to 0 at and beyond its edges, 0 far away.
    {
        const double cx=(textRegion.x0+textRegion.x1)/2,cy=(textRegion.y0+textRegion.y1)/2;
        CHECK(near(scrimAlpha(levelMedium,cx,cy),scrimPeak(levelMedium)));
        CHECK(scrimAlpha(levelMedium,textRegion.x0,cy)==0. && scrimAlpha(levelMedium,cx,textRegion.y1)==0.);
        CHECK(scrimAlpha(levelMedium,1800.,1000.)==0. && scrimAlpha(levelMedium,50.,50.)==0.);
        // Soft: monotone ramp across the left fade, no step larger than a few percent of the peak per 10 px.
        double previous=0,worst=0;
        for(double x=textRegion.x0;x<=textRegion.x0+textRegion.fadeX;x+=10.) {
            const double a=scrimAlpha(levelMedium,x,cy);CHECK(a>=previous-1e-12);worst=std::max(worst,a-previous);previous=a;
        }
        CHECK(worst<.08*scrimPeak(levelMedium));
        // Both text areas the aid is for sit inside the region at full strength: the focused row (title at 740..1130,
        // y 490..545 in the layout) and the column label rows under the category icons (x 300, y ~340).
        CHECK(scrimAlpha(levelMedium,900.,510.)>.95*scrimPeak(levelMedium));
        CHECK(scrimAlpha(levelMedium,305.,340.)>.3*scrimPeak(levelMedium));
    }

    // A synthetic near-white PIC1 (display-encoded 0.95, heavy white lights) behind the focused row's title and info.
    {
        const double white=.95;
        const double x0=740,y0=480,x1=1130,y1=550;
        const double off=meanLuminanceBehind(levelOff,white,x0,y0,x1,y1);
        const double low=meanLuminanceBehind(levelLow,white,x0,y0,x1,y1);
        const double med=meanLuminanceBehind(levelMedium,white,x0,y0,x1,y1);
        CHECK(near(off,luminance(white)));                       // Off: the backdrop as it was
        // The intended amount, from the constants: the row's own point is inside the full-strength core, so the encoded
        // value is v * (1 - dim) * (1 - peak) and the luminance follows the WCAG curve.
        const double lowExpected=luminance(white*(1-.12)*(1-.16)),medExpected=luminance(white*(1-.25)*(1-.30));
        CHECK(near(low,lowExpected,.01*lowExpected));
        CHECK(near(med,medExpected,.01*medExpected));
        CHECK(low<off*.75);                                      // Low removes at least a quarter of the luminance
        CHECK(med<off*.40);                                      // Medium removes at least 60 %
        CHECK(med<low);
        // White text contrast over it improves with each level (WCAG ratio; 1 is invisible).
        const double cOff=whiteTextContrast(levelOff,white,900,510),cLow=whiteTextContrast(levelLow,white,900,510),cMed=whiteTextContrast(levelMedium,white,900,510);
        std::printf("white text over near-white PIC1: contrast Off %.2f  Low %.2f  Medium %.2f (luminance %.3f / %.3f / %.3f)\n",cOff,cLow,cMed,off,low,med);
        CHECK(cOff<1.2 && cLow>cOff*1.4 && cMed>cLow*1.4 && cMed>3.);
        // Outside the text region only the constant dim applies.
        CHECK(near(effectiveSample(levelLow,white,1800,1000),white*(1-.12)));
        CHECK(near(effectiveSample(levelMedium,white,1800,1000),white*(1-.25)));
    }

    // A dark backdrop is never lifted, and black stays black.
    for(int level=0;level<levelCount;++level) {
        CHECK(effectiveSample(level,0.,900,510)==0.);
        CHECK(effectiveSample(level,.2,900,510)<=.2);
    }
    if(failures){std::printf("%d failures\n",failures);return 1;}
    std::printf("backdrop legibility tests passed\n");return 0;
}
