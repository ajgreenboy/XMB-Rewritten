#pragma once
#include <algorithm>
#include <cmath>
namespace xmb::overscan {
// TV overscan / safe area (audit/OVERSCAN.md): some TVs crop the edges of the picture, which cuts off the clock bar and the
// outer icons. The setting shrinks the whole rendered XMB toward the centre by a whole percentage and leaves black outside.
// The console has a Screen Size / adjust-the-display-area step with the same purpose; this build's row is its own.
//
// This unit is pure: the percentage -> inset rectangle mapping and the row's labels. overscan_frame.h applies it to the
// window; the tests call the same functions.
inline constexpr int maxPercent=10;
inline constexpr int defaultPercent=0;
inline constexpr int levelCount=maxPercent+1;

// A stored value outside 0..10 (a hand-edited file) means no overscan, never a clipped picture.
constexpr int clampPercent(int percent) { return percent<0||percent>maxPercent?defaultPercent:percent; }

struct Rect { int x=0,y=0,w=0,h=0; };

// The picture rectangle inside a width x height output: the picture is (100 - percent) % of the output on each axis, so the
// black border is percent/2 % of the axis on each side. Margins round to whole pixels and never leave less than one pixel.
inline Rect insetRect(int width,int height,int percent) {
    width=std::max(width,1);height=std::max(height,1);
    const int p=clampPercent(percent);
    const auto margin=[p](int extent){
        const int m=int(std::lround(double(extent)*p/200.));
        return std::min(m,(extent-1)/2);
    };
    const int mx=margin(width),my=margin(height);
    return {mx,my,width-2*mx,height-2*my};
}

// What the row shows: the share of the screen the picture fills ("100%" is no overscan).
inline int screenSizePercent(int percent) { return 100-clampPercent(percent); }
}
