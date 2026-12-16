#pragma once
#include "Project.h"

namespace pp {
enum class TimeMarkKind { name,meter,scale };
struct TimeMark {
    TimeMarkKind kind;
    int tick,lane;
    String label;
};
inline std::vector<TimeMark> timeMarks(const Pattern& p,int lane) {
    std::vector<TimeMark> result;
    const auto markers=[&](const auto& names,const auto& meters,const auto& scales,int scope){
        for(const auto& [tick,name]:names)result.push_back({TimeMarkKind::name,tick,scope,name});
        for(const auto& [position,meter]:meters)result.push_back(
            {TimeMarkKind::meter,scope<0?p.barTick(position):position,scope,String(meter.numerator)+"/"+String(meter.denominator)});
        for(const auto& [tick,scale]:scales)result.push_back(
            {TimeMarkKind::scale,tick,scope,pitchNames()[scale.tonic]+" "+scaleNames()[scale.mode]});
    };
    markers(p.markers,p.timeSignatures,p.scaleChanges,-1);
    if(lane>=0){
        const auto& local=p.editorTimelines[size_t(lane)];
        markers(local.markers,local.meters,local.scales,lane);
    }
    std::stable_sort(result.begin(),result.end(),[](const TimeMark& a,const TimeMark& b){return a.tick<b.tick;});
    return result;
}
inline Colour markerColour(TimeMarkKind kind) {
    if(kind==TimeMarkKind::meter)return Colour(0xff9bd9b6);
    if(kind==TimeMarkKind::scale)return Colour(0xffc0a6ea);
    return Colour(0xfff0ba93);
}
inline constexpr int markerHeight=13;
inline Rectangle<int> markerBounds(const TimeMark& mark,int x,int y,int right) {
    const int width=jlimit(33,115,13+mark.label.length()*6);
    return {x,y+int(mark.kind)*markerHeight,std::max(0,std::min(width,right-x)),markerHeight};
}
template<class XAt>
std::optional<TimeMark> hitTimeMark(const Pattern& pattern,int lane,Point<int> at,int top,int right,XAt xAt) {
    const auto items=timeMarks(pattern,lane);
    for(auto it=items.rbegin();it!=items.rend();++it)
        if(markerBounds(*it,roundToInt(xAt(it->tick)),top,right).contains(at))return *it;
    return {};
}
}
