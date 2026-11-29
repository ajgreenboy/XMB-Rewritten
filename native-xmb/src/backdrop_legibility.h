#pragma once
#include <algorithm>
#include <cmath>
namespace xmb::legibility {
// Backdrop Dimming: an OPTIONAL legibility aid for the focused game's PIC1 / artwork backdrop. The console draws that art
// at full brightness under the same white XMB text (audit/BOOT-AND-BACKDROP-2026-11-22.md section B), so this is a
// deliberate deviation from it, not a measurement of it (audit/BACKDROP-LEGIBILITY.md). Off draws exactly what the console
// draws; Low and Medium darken the backdrop by a constant factor and add a soft scrim behind the text areas.
//
// This unit is pure: the level -> factor mapping, the scrim's shape in 1920x1080 design space, and a contrast heuristic.
// view.cpp turns scrimAlpha() into a small texture and draws it; the tests call the same functions.
inline constexpr int levelCount=3;
inline constexpr int levelOff=0,levelLow=1,levelMedium=2;
inline constexpr int defaultLevel=levelLow;

constexpr int clampLevel(int level) { return level<0?defaultLevel:level>=levelCount?defaultLevel:level; }
constexpr const char* levelLabel(int level) {
    switch(level) { case levelOff:return "Off"; case levelLow:return "Low"; case levelMedium:return "Medium"; default:return "Low"; }
}

// The constant darkening: black laid over the backdrop at this alpha (0.12 = 12 % darker, in the encoded values the
// compositor blends in).
constexpr double dimFactor(int level) {
    switch(level) { case levelLow:return .12; case levelMedium:return .25; default:return 0.; }
}
// The scrim's peak alpha at the middle of its region; zero at Off.
constexpr double scrimPeak(int level) {
    switch(level) { case levelLow:return .16; case levelMedium:return .30; default:return 0.; }
}

// The text region the scrim sits behind, in 1920x1080 design space: the column labels under the category icons and the
// focused row's title and info line (and the longer titles that run toward the right). Edges ease out over the fade
// widths, so no hard line shows on the art.
struct Region { double x0,x1,y0,y1,fadeX,fadeY; };
inline constexpr Region textRegion{.x0=120.,.x1=1640.,.y0=150.,.y1=870.,.fadeX=420.,.fadeY=280.};

// 0 outside the ramp, 1 inside, smoothstep between: v is the distance past the outer edge in units of the fade width.
constexpr double ease(double t) { t=std::clamp(t,0.,1.); return t*t*(3.-2.*t); }
constexpr double band(double v,double lo,double hi,double fade) {
    return std::min(ease((v-lo)/fade),ease((hi-v)/fade));
}
// The scrim's alpha at a design-space point.
constexpr double scrimAlpha(int level,double x,double y) {
    const double peak=scrimPeak(level);
    if(peak<=0.)return 0.;
    return peak*band(x,textRegion.x0,textRegion.x1,textRegion.fadeX)*band(y,textRegion.y0,textRegion.y1,textRegion.fadeY);
}

// A backdrop sample v (0..1, display-encoded) after the dim and the scrim, both blended as black at their alpha. Off
// returns v unchanged, bit for bit, because both alphas are exactly 0.
constexpr double compositeBlack(double v,double alpha) { return alpha<=0.?v:v*(1.-alpha); }
constexpr double effectiveSample(int level,double v,double x,double y) {
    return compositeBlack(compositeBlack(v,dimFactor(level)),scrimAlpha(level,x,y));
}

// Relative luminance (WCAG) of a display-encoded grey level 0..1.
inline double luminance(double encoded) {
    const double v=std::clamp(encoded,0.,1.);
    return v<=.04045?v/12.92:std::pow((v+.055)/1.055,2.4);
}
// WCAG contrast ratio of text against a ground, 1 (invisible) to 21.
inline double contrastRatio(double textLuminance,double groundLuminance) {
    const double hi=std::max(textLuminance,groundLuminance),lo=std::min(textLuminance,groundLuminance);
    return (hi+.05)/(lo+.05);
}
// The contrast of the XMB's white text over a backdrop of this display-encoded level at a design-space point.
inline double whiteTextContrast(int level,double backdrop,double x,double y) {
    return contrastRatio(1.,luminance(effectiveSample(level,backdrop,x,y)));
}
// Mean effective luminance of a flat backdrop over a design-space rectangle (a coarse grid; the test's "region behind the text").
inline double meanLuminanceBehind(int level,double backdrop,double x0,double y0,double x1,double y1,int steps=16) {
    double sum=0;
    for(int j=0;j<steps;++j)for(int i=0;i<steps;++i)
        sum+=luminance(effectiveSample(level,backdrop,x0+(x1-x0)*(i+.5)/steps,y0+(y1-y0)*(j+.5)/steps));
    return sum/(steps*steps);
}
}
