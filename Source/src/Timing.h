#pragma once
#include "Project.h"
#include <cmath>

namespace pp {
enum class Grid : int {
    adaptive, bar, half, quarter, eighth, sixteenth, thirtySecond, sixtyFourth,
    halfTriplet, quarterTriplet, eighthTriplet, sixteenthTriplet, thirtySecondTriplet, fourBars, twoBars, oneTwentyEighth, sixtyFourthTriplet, oneTwentyEighthTriplet, count
};
inline const std::array<const char*,int(Grid::count)> gridLabels{
    "Adaptive", "1 bar", "1/2", "1/4", "1/8", "1/16", "1/32", "1/64",
    "1/2T", "1/4T", "1/8T", "1/16T", "1/32T", "4 bars", "2 bars", "1/128", "1/64T", "1/128T"
};
inline constexpr std::array<int,int(Grid::count)> fixedGridTicks{
    0,0,ppq*2,ppq,ppq/2,ppq/4,ppq/8,ppq/16,
    ppq*4/3,ppq*2/3,ppq/3,ppq/6,ppq/12,0,0,ppq/32,ppq/24,ppq/48
};

inline constexpr std::array straightGrids{Grid::fourBars,Grid::twoBars,Grid::bar,Grid::half,Grid::quarter,
    Grid::eighth,Grid::sixteenth,Grid::thirtySecond,Grid::sixtyFourth,Grid::oneTwentyEighth};
inline constexpr std::array tripletGrids{Grid::halfTriplet,Grid::quarterTriplet,Grid::eighthTriplet,
    Grid::sixteenthTriplet,Grid::thirtySecondTriplet,Grid::sixtyFourthTriplet,Grid::oneTwentyEighthTriplet};

inline int gridDivision(Grid mode, Meter meter) {
    if(mode==Grid::fourBars)return meter.measure()*4;
    if(mode==Grid::twoBars)return meter.measure()*2;
    if(mode==Grid::bar)return meter.measure();
    if(mode==Grid::adaptive)return meter.beat();
    return fixedGridTicks[size_t(mode)];
}

inline int alignGrid(double tick, int origin, int step, bool nearest) {
    const double index=(tick-origin)/step;
    return origin+(nearest?roundToInt(index):int(std::floor(index)))*step;
}

struct ClickChoice { const char* label; Grid grid; };
inline const std::array<ClickChoice,10> clickChoices{{
    {"Auto",Grid::adaptive},{"1 bar",Grid::bar},
    {"1/2",Grid::half},{"1/2T",Grid::halfTriplet},
    {"1/4",Grid::quarter},{"1/4T",Grid::quarterTriplet},
    {"1/8",Grid::eighth},{"1/8T",Grid::eighthTriplet},
    {"1/16",Grid::sixteenth},{"1/16T",Grid::sixteenthTriplet}
}};
inline int clickDivision(int rhythm,Meter meter) {
    const auto mode=clickChoices[size_t(jlimit(0,int(clickChoices.size())-1,rhythm))].grid;
    const int ticks=mode==Grid::adaptive?meter.beat():gridDivision(mode,meter);
    return meter.measure()%ticks==0?ticks:meter.beat();
}
inline bool availableClickDivision(int rhythm,Meter meter) {
    const auto mode=clickChoices[size_t(rhythm)].grid;
    return mode==Grid::adaptive || meter.measure()%gridDivision(mode,meter)==0;
}

inline LoopRegion fitLoop(LoopRegion region,int length) {
    region.start=jlimit(0,length,region.start);
    region.end=jlimit(0,length,region.end);
    return region.valid()?region:LoopRegion{};
}
enum class LoopHandle { none, left, right, body };
inline LoopHandle loopHandleAt(Point<int> pos,int y,float start,float end) {
    if(pos.y<y || pos.y>=y+13) return LoopHandle::none;
    const float margin=std::min(8.f,std::max(2.f,(end-start)*.34f));
    if(std::abs(pos.x-start)<=margin) return LoopHandle::left;
    if(std::abs(pos.x-end)<=margin) return LoopHandle::right;
    return pos.x>start && pos.x<end ? LoopHandle::body : LoopHandle::none;
}
inline LoopRegion dragLoop(LoopRegion initial,LoopHandle handle,int anchor,int tick,int length) {
    switch(handle) {
        case LoopHandle::left: return {std::min(tick,initial.end-1),initial.end};
        case LoopHandle::right: return {initial.start,std::max(tick,initial.start+1)};
        case LoopHandle::body: {
            const int width=initial.end-initial.start;
            const int from=jlimit(0,std::max(0,length-width),initial.start+tick-anchor);
            return {from,from+width};
        }
        case LoopHandle::none: return {std::min(tick,anchor),std::max(tick,anchor)};
    }
    return {};
}
}
