#include "Roll.h"
#include "RangeEditing.h"

namespace pp {
using namespace ui;

void Roll::showEnvelope(EnvelopeTarget next,int fallback,int valueSteps,StringArray labels) {
    if(target!=next){
        ++editGesture;
        if(envelopeDraft || mode==Mode::marquee)mode=Mode::idle;
        envelopeDraft.reset();
        clearEnvelopeSelection();
        dragParameterText.clear();
    }
    target=std::move(next);
    envelopeBaseline=fallback;
    parameterValueSteps=valueSteps;
    parameterLabels=std::move(labels);
    repaint(parameterBounds());
}

void Roll::updateEnvelopeBaseline(int value) {
    if(envelopeBaseline==value)return;
    envelopeBaseline=value;
    repaint(velocityArea());
}

void Roll::setParameterTool(ParameterTool next,bool takeFocus) {
    parameterTool=next;
    if(takeFocus && (hasEnvelope() || hasVelocityLane()))envelopeFocused=true;
    updateCursor(getMouseXYRelative(),ModifierKeys::getCurrentModifiers());
}

void Roll::clearEnvelopeSelection() {
    envelopeSelection.clear();
    envelopeSelectionAtDown.clear();
    envelopeArea={};armEnvelopeArea=false;
    envelopeFocused=false;
}

AutomationCurve Roll::currentEnvelope() const {
    return pattern && hasEnvelope()?pattern->envelopeSnapshot(lane,target):AutomationCurve{};
}

float Roll::envelopeY(double value) const {
    const auto v=velocityArea();
    return v.getBottom()-8-float(value/envelopeValueMax)*std::max(1,v.getHeight()-16);
}

int Roll::valueAtY(int y) const {
    const auto v=velocityArea();
    return jlimit(0,envelopeValueMax,roundToInt((v.getBottom()-8-y)*double(envelopeValueMax)/std::max(1,v.getHeight()-16)));
}

int Roll::legalEnvelopeValue(int value) const {
    value=jlimit(0,envelopeValueMax,value);
    const int divisions=std::min(16383,parameterValueSteps)-1;
    return divisions>0?roundToInt(roundToInt(value*double(divisions)/envelopeValueMax)*double(envelopeValueMax)/divisions):value;
}

String Roll::envelopePointText(int value) const {
    return formatEnvelopePoint?formatEnvelopePoint(target,value):String(value);
}
void Roll::showParameterDrag(Point<int> at,String label) {
    dragParameterAt=at;dragParameterText=std::move(label);
    repaint(velocityArea());
}
void Roll::copyEnvelope() {
    if(!pattern)return;
    if(hasVelocityLane()){
        velocityClipboard.clear();
        int first=envelopeArea.valid()?envelopeArea.start:length();
        for(size_t i=0;i<notes().size();++i){
            const auto& note=notes()[i];
            const int tick=noteParameterTick(note);
            if(envelopeArea.valid()?(tick<envelopeArea.start || tick>=envelopeArea.end):!selection.contains(i))continue;
            first=std::min(first,tick);
            velocityClipboard.push_back({tick,note.key,noteVelocity(note)});
        }
        for(auto& value:velocityClipboard)value.tick-=first;
        if(!velocityClipboard.empty()){
            clipboardKind=0;
            if(onHint)onHint("Velocity values copied.");
        }
        return;
    }
    if(!hasEnvelope())return;
    const auto source=pattern->viewEnvelope(lane,target);
    auto area=envelopeArea;
    if(!area.valid() && envelopeSelection.empty())return;
    const bool ranged=area.valid();
    if(!ranged)area={*envelopeSelection.begin(),*envelopeSelection.rbegin()+1};
    AutomationCurve copied;
    copied.enabled=source.enabled;
    for(auto it=source.points.lower_bound(area.start);it!=source.points.end() && it->first<area.end;++it){
        if(!ranged && !envelopeSelection.contains(it->first))continue;
        copied.points[it->first-area.start]=it->second;
        setSegment(copied.shapes,it->first-area.start,pointSegment(source.shapes,it->first));
    }
    if(copied.points.empty())return;
    envelopeClipboard=std::move(copied);
    envelopeClipboardLength=area.end-area.start;
    clipboardKind=4;
    if(onHint && !envelopeClipboard.points.empty())onHint("Parameter values copied.");
}
void Roll::pasteEnvelope(int tick) {
    if(!pattern || readOnly || !isPositiveAndBelow(tick,length()))return;
    if(hasVelocityLane()){
        if(clipboardKind!=0 || velocityClipboard.empty())return;
        std::map<std::pair<int,int>,int> values;
        for(const auto& value:velocityClipboard)values[{tick+value.tick,value.key}]=value.value;
        auto old=notes();
        int end=-1;
        for(auto& n:notes())if(const auto it=values.find({noteParameterTick(n),n.key});it!=values.end()){
            (releaseVelocity()?n.releaseVelocity:n.velocity)=jlimit(releaseVelocity()?0:1,127,it->second);
            end=std::max(end,it->first.first);
        }
        edited(std::move(old));
        if(end>=0)advanceAfterPaste(end);
        return;
    }
    if(!hasEnvelope() || clipboardKind!=4 || envelopeClipboard.points.empty())return;
    auto curve=currentEnvelope();
    auto clip=envelopeClipboard;
    for(auto& [offset,value]:clip.points)value=legalEnvelopeValue(value);
    if(parameterValueSteps>1)for(auto [t,v]:clip.points)setSegment(clip.shapes,t,EnvelopeShape::hold);
    pasteCurveRange(curve,clip,tick,envelopeClipboardLength,length());
    envelopeArea={tick,std::min(length(),tick+envelopeClipboardLength)};
    envelopeSelection.clear();
    for(auto it=curve.points.lower_bound(tick);it!=curve.points.end() && it->first<envelopeArea.end;++it)
        envelopeSelection.insert(it->first);
    const int end=envelopeSelection.empty()?-1:*envelopeSelection.rbegin();
    commitEnvelope(std::move(curve));
    if(end>=0)advanceAfterPaste(end);
    repaint(velocityArea());
}
void Roll::selectAllParameterPoints(){
    if(!pattern)return;
    int first=length(),last=-1;
    if(hasEnvelope()){
        const auto& points=pattern->viewEnvelope(lane,target).points;
        if(envelopeSelection.empty())for(const auto& [tick,value]:points)envelopeSelection.insert(tick);
        if(!envelopeSelection.empty()){first=*envelopeSelection.begin();last=*envelopeSelection.rbegin();}
    }else if(hasVelocityLane()){
        for(size_t i=0;i<notes().size();++i){
            if(!selection.empty() && !selection.contains(i))continue;
            const int tick=noteParameterTick(notes()[i]);
            first=std::min(first,tick);last=std::max(last,tick);
        }
    }
    envelopeArea=last>=first?LoopRegion{first,last+1}:LoopRegion{};
    if(envelopeArea.valid())anchor=first;
    envelopeFocused=true;
    armEnvelopeArea=false;
    repaint(velocityArea());
}
void Roll::selectParameterRange(int tick) {
    mode=Mode::area;armEnvelopeArea=false;areaAnchor=tick;anchor=tick;
    envelopeArea={tick,tick};envelopeSelection.clear();envelopeFocused=true;
    repaint(velocityArea());
}

int Roll::envelopeTick(float x,const ModifierKeys& mods) const {
    return std::min(length()-1,loopTickAt(x,snapParameterTime && !mods.isAltDown()));
}

int Roll::pointAt(Point<int> p,EnvelopeView curve,float radius) const {
    const int margin=roundToInt(radius)+1;
    const int first=loopTickAt(p.x-margin,false),last=loopTickAt(p.x+margin,false);
    float distance=radius;
    int nearest=-1;
    for(auto it=curve.points.lower_bound(first);it!=curve.points.end() && it->first<=last;++it){
        const auto d=p.toFloat().getDistanceFrom({xAt(it->first),envelopeY(it->second)});
        if(d<distance){nearest=it->first;distance=d;}
    }
    return nearest;
}

bool Roll::onEnvelopeLine(Point<int> point,EnvelopeView curve) const {
    const double tick=leftTick+(point.x-keyboardWidth())/pixelsPerTick;
    return std::abs(envelopeY(envelopeValue(curve.points,curve.shapes,tick,envelopeBaseline))-point.y)<=6.f;
}

std::pair<int,int> Roll::envelopeSegmentAt(int x,EnvelopeView curve) const {
    const auto next=curve.points.upper_bound(loopTickAt(x,false));
    if(next==curve.points.begin() || next==curve.points.end())return {-1,-1};
    return {std::prev(next)->first,next->first};
}

void Roll::drawEnvelope(Graphics& g,EnvelopeView curve,Colour colour,bool ghost) const {
    if(!curve.enabled)colour=Colour(0xff9397a0).withAlpha(ghost?.4f:.82f);
    const auto v=velocityArea();
    const auto clip=g.getClipBounds().expanded(6,0).getIntersection(v);
    if(clip.isEmpty())return;
    const double left=leftTick+(clip.getX()-keyboardWidth())/pixelsPerTick;
    const double right=leftTick+(clip.getRight()-keyboardWidth())/pixelsPerTick;
    const auto yAt=[&](double t){return envelopeY(envelopeValue(curve.points,curve.shapes,t,envelopeBaseline));};
    const auto xPos=[&](double t){return float(keyboardWidth())+float(t-leftTick)*pixelsPerTick;};
    Path path;
    path.startNewSubPath(xPos(left),yAt(left));
    auto next=curve.points.upper_bound(int(left));
    double from=left;
    while(from<right){
        const auto until=next==curve.points.end()?right:std::min(right,double(next->first));
        const auto segment=next==curve.points.begin() || next==curve.points.end()
            ?EnvelopeSegment{}:pointSegment(curve.shapes,std::prev(next)->first);
        const float x=xPos(until);
        if(segment.shape==EnvelopeShape::hold)path.lineTo(x,yAt(from));
        else if(segment.shape!=EnvelopeShape::linear || segment.bend!=0){
            const int parts=jlimit(2,128,roundToInt((until-from)*pixelsPerTick/6.f));
            for(int j=1;j<parts;++j){
                const auto t=from+(until-from)*j/parts;
                path.lineTo(xPos(t),yAt(t));
            }
        }
        path.lineTo(x,yAt(until));
        from=until;
        if(next!=curve.points.end())++next;
    }
    g.setColour(colour.withAlpha(curve.points.empty()?.45f:colour.getFloatAlpha()));
    g.strokePath(path,PathStrokeType(ghost?1.f:1.55f));
    for(auto it=curve.points.lower_bound(int(left)-1);it!=curve.points.end() && it->first<=right+1;++it){
        const auto [at,value]=*it;
        const float x=xAt(at),y=envelopeY(value);
        const bool selected=!ghost && envelopeSelection.contains(at);
        const float radius=selected?4.5f:ghost?2.f:3.4f;
        g.setColour(ghost?colour:selected?Colour(0xffbbef76):text);
        const Rectangle<float> dot{x-radius,y-radius,radius*2,radius*2};
        const bool hold=!ghost && pointShape(curve.shapes,at)==EnvelopeShape::hold;
        if(hold)g.fillRoundedRectangle(dot,1.f);else g.fillEllipse(dot);
        if(!ghost){
            g.setColour(Colour(0xff222326));
            if(hold)g.drawRoundedRectangle(dot,1.f,1.f);else g.drawEllipse(dot,1.f);
        }
    }
}

void Roll::setPoint(AutomationCurve& curve,int tick,int value,EnvelopeShape profile){
    if(curve.points.size()>=maxAutomationPoints && !curve.points.contains(tick))return;
    curve.points[tick]=value;
    setSegment(curve.shapes,tick,parameterValueSteps>1?EnvelopeShape::hold:profile);
}

void Roll::commitEnvelope(AutomationCurve curve){
    if(!pattern || !hasEnvelope() || readOnly)return;
    if(parameterValueSteps>1)for(auto& [tick,value]:curve.points){
        value=legalEnvelopeValue(value);setSegment(curve.shapes,tick,EnvelopeShape::hold);
    }
    std::erase_if(envelopeSelection,[&](int tick){return !curve.points.contains(tick);});
    const auto saved=pattern->viewEnvelope(lane,target);
    if(curve.points!=saved.points || curve.shapes!=saved.shapes || curve.enabled!=saved.enabled){
        if(automationChanged)automationChanged(target,std::move(curve));
    }
    repaint(velocityArea());
}

void Roll::eraseEnvelopeSweep(Point<int> from,Point<int> to) {
    auto& curve=*envelopeDraft;
    constexpr int radius=13;
    const int first=loopTickAt(std::min(from.x,to.x)-radius-1,false);
    const int last=loopTickAt(std::max(from.x,to.x)+radius+1,false);
    const Line<float> sweep(from.toFloat(),to.toFloat());
    auto it=curve.points.lower_bound(first);
    const auto end=curve.points.upper_bound(last);
    bool removed=false;
    while(it!=end){
        const Point<float> point{xAt(it->first),envelopeY(it->second)};
        Point<float> nearest;
        const float distance=from==to?point.getDistanceFrom(from.toFloat()):sweep.getDistanceFromPoint(point,nearest);
        if(distance<=radius){
            envelopeSelection.erase(it->first);
            curve.shapes.erase(it->first);
            it=curve.points.erase(it);
            removed=true;
        }else ++it;
    }
    if(removed)repaint(velocityArea());
}

void Roll::paintEnvelopeStroke(int tick,int value) {
    auto& curve=*envelopeDraft;
    constexpr auto profile=EnvelopeShape::spline;
    drewEnvelopeStroke=true;
    if(strokeTick!=tick){
        const int low=std::min(strokeTick,tick),high=std::max(strokeTick,tick);
        curve.points.erase(curve.points.upper_bound(low),curve.points.lower_bound(high));
        curve.shapes.erase(curve.shapes.upper_bound(low),curve.shapes.lower_bound(high));
        setSegment(curve.shapes,strokeTick,parameterValueSteps>1?EnvelopeShape::hold:profile);
        const int step=std::max(1,roundToInt(7.f/pixelsPerTick));
        const int direction=tick>strokeTick?1:-1;
        for(int at=strokeTick+direction*step;at>low && at<high && curve.points.size()<maxAutomationPoints;at+=direction*step){
            const double progress=double(at-strokeTick)/(tick-strokeTick);
            const int v=roundToInt(strokeValue+(value-strokeValue)*progress);
            setPoint(curve,at,legalEnvelopeValue(v),profile);
        }
    }
    setPoint(curve,tick,value,profile);
    strokeTick=tick;strokeValue=value;
    strokeFirst=std::min(strokeFirst,tick);strokeLast=std::max(strokeLast,tick);
    envelopeSelection={tick};
    repaint(velocityArea());
}

void Roll::simplifySmoothStroke(AutomationCurve& curve) const {
    auto& points=curve.points;
    const auto begin=points.lower_bound(strokeFirst),end=points.upper_bound(strokeLast);
    if(begin==end)return;
    for(auto it=std::next(begin);it!=end;){
        const auto previous=std::prev(it),next=std::next(it);
        if(next==end)break;
        const double mix=double(it->first-previous->first)/(next->first-previous->first);
        const double estimate=previous->second+(next->second-previous->second)*mix;
        const auto smooth=[&](int tick){return pointSegment(curve.shapes,tick)==EnvelopeSegment{EnvelopeShape::spline};};
        if(smooth(previous->first) && smooth(it->first) && smooth(next->first)
            && std::abs(envelopeY(it->second)-envelopeY(estimate))<1.2f){
            curve.shapes.erase(it->first);it=points.erase(it);
        }else ++it;
    }
}

void Roll::moveEnvelopePoints(int tickDelta,int valueDelta) {
    const auto& points=envelopeBefore.points;
    const auto& picked=envelopeSelectionAtDown;
    int minimum=-length(),maximum=length();
    for(int tick:picked){
        const auto it=points.find(tick);
        if(it==points.end())continue;
        minimum=std::max(minimum,-tick);
        maximum=std::min(maximum,length()-1-tick);
        if(it!=points.begin() && !picked.contains(std::prev(it)->first))
            minimum=std::max(minimum,std::prev(it)->first+1-tick);
        const auto next=std::next(it);
        if(next!=points.end() && !picked.contains(next->first))
            maximum=std::min(maximum,next->first-1-tick);
    }
    const int move=jlimit(minimum,maximum,tickDelta);
    auto& draft=*envelopeDraft;
    draft=envelopeBefore;
    for(int tick:picked){draft.points.erase(tick);draft.shapes.erase(tick);}
    envelopeSelection.clear();
    for(int tick:picked){
        const auto it=points.find(tick);
        if(it==points.end())continue;
        const int next=tick+move;
        draft.points[next]=valueDelta==0?it->second:legalEnvelopeValue(it->second+valueDelta);
        setSegment(draft.shapes,next,pointSegment(envelopeBefore.shapes,tick));
        envelopeSelection.insert(next);
    }
}

void Roll::startEnvelopeEdit(const MouseEvent& e) {
    envelopeFocused=true;
    const auto curve=pattern->viewEnvelope(lane,target);
    const int hit=pointAt(start,curve);
    if(e.mods.isPopupMenu()){
        envelopeMenu(e);
        return;
    }
    if(!e.mods.isLeftButtonDown())return;
    anchor=envelopeTick(e.x,e.mods);
    if(e.getNumberOfClicks()==2 && parameterTool!=ParameterTool::erase){
        auto draft=currentEnvelope();
        const int at=hit>=0?hit:anchor;
        const int centre=parameterValueSteps==2?0:legalEnvelopeValue(8192);
        setPoint(draft,at,centre,hit>=0?pointShape(draft.shapes,at):EnvelopeShape::linear);
        envelopeSelection={at};
        commitEnvelope(std::move(draft));return;
    }
    if(hit<0 && !e.mods.isShiftDown())envelopeArea={};
    lastEnvelopePointer=start;
    if(parameterTool==ParameterTool::erase){
        mode=Mode::pointErase;
        envelopeDraft=currentEnvelope();
        const int nearest=pointAt(start,curve,13.f);
        if(nearest>=0){
            envelopeDraft->points.erase(nearest);envelopeDraft->shapes.erase(nearest);
            envelopeSelection.erase(nearest);repaint(velocityArea());
        }
        return;
    }
    const bool free=e.mods.isAltDown();
    if(parameterTool==ParameterTool::pencil && (hit<0 || free)){
        mode=Mode::stroke;
        drewEnvelopeStroke=false;
        envelopeDraft=currentEnvelope();
        strokeTick=envelopeTick(e.x,e.mods);
        strokeValue=legalEnvelopeValue(valueAtY(e.y));
        strokeFirst=strokeLast=strokeTick;
        if(!free && onEnvelopeLine(start,curve))
            strokeValue=roundToInt(envelopeValue(curve.points,curve.shapes,strokeTick,envelopeBaseline));
        if(const auto existing=envelopeDraft->points.find(strokeTick);existing!=envelopeDraft->points.end() && !free)
            strokeValue=existing->second;
        else setPoint(*envelopeDraft,strokeTick,strokeValue,EnvelopeShape::linear);
        envelopeSelection={strokeTick};repaint(velocityArea());
        return;
    }
    if(hit>=0){
        if(e.mods.isShiftDown() && parameterTool==ParameterTool::select){
            if(envelopeSelection.erase(hit)>0){repaint(velocityArea());return;}
            envelopeSelection.insert(hit);
        }else if(!envelopeSelection.contains(hit))envelopeSelection={hit};
        grabbedPoint=hit;
        envelopeSelectionAtDown=envelopeSelection;
        envelopeBefore=currentEnvelope();
        envelopeDraft=envelopeBefore;
        mode=Mode::point;
        setMouseCursor(MouseCursor::DraggingHandCursor);
    }else{
        auto [first,last]=envelopeSegmentAt(e.x,curve);
        const bool near=onEnvelopeLine(start,curve);
        const bool chosen=envelopeSelection.contains(first) && envelopeSelection.contains(last);
        if(first>=0 && (near || (free && chosen))){
            if(free && parameterValueSteps>1)return;
            segmentFirst=first;segmentLast=last;
            envelopeBefore=currentEnvelope();envelopeDraft=envelopeBefore;
            mode=free?Mode::bend:Mode::segment;
            setMouseCursor(MouseCursor::UpDownResizeCursor);
        }else{
            if(!e.mods.isShiftDown())envelopeSelection.clear();
            envelopeSelectionAtDown=envelopeSelection;
            mode=Mode::marquee;
        }
    }
    repaint(velocityArea());
}

void Roll::dragEnvelope(const MouseEvent& e) {
    if(mode==Mode::pointErase){
        if(lastEnvelopePointer!=endDrag)eraseEnvelopeSweep(lastEnvelopePointer,endDrag);
        lastEnvelopePointer=endDrag;
        return;
    }
    if(!e.mouseWasDraggedSinceMouseDown())return;
    if(mode==Mode::area){
        const int at=envelopeTick(e.x,e.mods);
        envelopeArea={std::min(at,areaAnchor),std::min(length(),std::max(at,areaAnchor)+1)};
        envelopeSelection.clear();
        if(hasEnvelope()){
            const auto& points=pattern->viewEnvelope(lane,target).points;
            for(auto it=points.lower_bound(envelopeArea.start);it!=points.end() && it->first<envelopeArea.end;++it)
                envelopeSelection.insert(it->first);
        }
    }else if(mode==Mode::marquee){
        envelopeSelection=envelopeSelectionAtDown;
        const auto box=Rectangle<int>(start,endDrag).getIntersection(velocityArea()).toFloat();
        const auto& points=pattern->viewEnvelope(lane,target).points;
        const auto first=loopTickAt(box.getX(),false),last=loopTickAt(box.getRight(),false);
        for(auto it=points.lower_bound(first);it!=points.end() && it->first<=last;++it)
            if(box.contains(xAt(it->first),envelopeY(it->second)))envelopeSelection.insert(it->first);
    }else if(mode==Mode::stroke){
        if(e.mods.isAltDown())
            paintEnvelopeStroke(envelopeTick(e.x,e.mods),legalEnvelopeValue(valueAtY(e.y)));
        return;
    }else if(mode==Mode::point){
        const bool vertical=e.mods.isCtrlDown() || e.mods.isCommandDown();
        const int ticks=e.x==start.x || vertical?0:
            envelopeTick(xAt(grabbedPoint)+e.x-start.x,e.mods)-grabbedPoint;
        int offset=valueAtY(e.y)-valueAtY(start.y);
        const auto old=envelopeBefore.points.find(grabbedPoint);
        if(old!=envelopeBefore.points.end() && vertical){
            const int step=e.mods.isShiftDown()?2:1;
            const int raw=legalEnvelopeValue(old->second+offset);
            const auto native=target.builtin==4 && parameterValueSteps<=1 && snapPluginPoint
                ?snapPluginPoint(target,old->second,raw,step):std::nullopt;
            const double factor=parameterValueSteps>1?(std::min(16383,parameterValueSteps)-1)/double(envelopeValueMax):
                target.builtin==3?24./8192.:target.builtin==2?100./8192.:target.builtin==1?1.:100./envelopeValueMax;
            const double zero=target.builtin>=1 && target.builtin<=3?8192.:0.;
            const auto origin=std::round((old->second-zero)*factor);
            const auto value=origin+step*std::round(((raw-zero)*factor-origin)/step);
            offset=legalEnvelopeValue(native.value_or(roundToInt(zero+value/factor)))-old->second;
        }
        moveEnvelopePoints(ticks,offset);
        if(old!=envelopeBefore.points.end())showParameterDrag(e.getPosition(),envelopePointText(legalEnvelopeValue(old->second+offset)));
    }else {
        auto& draft=*envelopeDraft;
        const int first=envelopeBefore.points.at(segmentFirst),last=envelopeBefore.points.at(segmentLast);
        if(mode==Mode::bend || (mode==Mode::segment && e.mods.isAltDown() && parameterValueSteps<=1)){
            mode=Mode::bend;
            draft.points[segmentFirst]=first;draft.points[segmentLast]=last;
            const int direction=first<=last?1:-1;
            const int old=pointSegment(envelopeBefore.shapes,segmentFirst).bend;
            const int bend=jlimit(-100,100,old+roundToInt((start.y-e.y)*2.5f)*direction);
            setSegment(draft.shapes,segmentFirst,{EnvelopeShape::linear,bend});
        }else if(mode==Mode::segment){
            const auto delta=jlimit(-std::min(first,last),envelopeValueMax-std::max(first,last),valueAtY(e.y)-valueAtY(start.y));
            draft.points[segmentFirst]=legalEnvelopeValue(first+delta);
            draft.points[segmentLast]=legalEnvelopeValue(last+delta);
            showParameterDrag(e.getPosition(),envelopePointText(draft.points[segmentFirst]));
        }
    }
    repaint(velocityArea());
}

void Roll::envelopeMenu(const MouseEvent& e){
    const auto curve=pattern->viewEnvelope(lane,target);
    const int hit=pointAt(e.getPosition(),curve);
    const int tick=hit>=0?hit:envelopeTick(e.x,e.mods),value=hit>=0?curve.points.at(hit):legalEnvelopeValue(valueAtY(e.y));
    const int lineTick=tick;
    const int segment=hit>=0?hit:envelopeSegmentAt(e.x,curve).first;
    if(hit>=0 && envelopeSelection.empty() && !envelopeArea.valid())envelopeSelection={hit};
    const bool available=!curve.points.empty();
    const bool selected=!envelopeSelection.empty();
    const bool editableShape=segment>=0 && curve.points.upper_bound(segment)!=curve.points.end();
    PopupMenu menu,shapes;
    const StringArray names{"Hold","Linear","Smoothstep","Ease in","Ease out","Smooth"};
    for(int i=0;i<names.size();++i)
        shapes.addItem(20+i,names[i],parameterValueSteps<=1 || i==0,
                       editableShape && pointShape(curve.shapes,segment)==EnvelopeShape(i));
    if(hit>=0)
        menu.addItem(10,"Hold",parameterValueSteps<=1,pointShape(curve.shapes,hit)==EnvelopeShape::hold);
    else if(onEnvelopeLine(e.getPosition(),curve))
        menu.addItem(9,"Add value point",!curve.points.contains(lineTick) && curve.points.size()<maxAutomationPoints);
    menu.addItem(1,"Add point at cursor");
    menu.addItem(11,"Insert value point...",bool(inputEnvelopePoint));
    menu.addItem(12,"Copy",selected || envelopeArea.valid());
    menu.addItem(13,"Paste",clipboardKind==4 && !envelopeClipboard.points.empty());
    menu.addItem(14,"Create select area");
    menu.addItem(15,"Unselect area",envelopeArea.valid() || armEnvelopeArea);
    menu.addItem(2,"Delete selected points",selected);
    menu.addSubMenu("Curve shape",shapes,editableShape);
    menu.addSeparator();
    menu.addItem(3,"Flip in time",available);
    menu.addItem(4,"Clone points",selected);
    menu.addItem(5,"Invert values",available);
    menu.addItem(6,"Simplify",curve.points.size()>=3);
    menu.addItem(7,"Smooth",curve.points.size()>=2 && parameterValueSteps<=1);
    menu.addSeparator();
    menu.addItem(8,curve.enabled?"Deactivate envelope":"Reactivate envelope",available);
    menu.setLookAndFeel(&getLookAndFeel());
    repaint(velocityArea());
    menu.showMenuAsync(PopupMenu::Options().withTargetScreenArea({e.getScreenX(),e.getScreenY(),1,1}),
        [safe=Component::SafePointer<Roll>(this),gesture=editGesture,tick,lineTick,value,segment,hit](int id){
            if(!safe || safe->editGesture!=gesture || id==0 || safe->readOnly)return;
            if(id>=2 && id<=7){safe->editEnvelope(EnvelopeCommand(id-2));return;}
            if(id==12){safe->copyEnvelope();return;}
            if(id==13){safe->pasteEnvelope(safe->pastePosition?safe->pastePosition():tick);return;}
            if(id==14){
                safe->selectAllParameterPoints();
                return;
            }
            if(id==15){safe->envelopeArea={};safe->envelopeSelection.clear();safe->armEnvelopeArea=false;safe->repaint(safe->velocityArea());return;}
            if(id==11 && safe->inputEnvelopePoint){
                safe->inputEnvelopePoint(safe->target,value,[safe,gesture,tick](int amount){
                    if(!safe || safe->editGesture!=gesture || safe->readOnly)return;
                    auto draft=safe->currentEnvelope();
                    const auto prior=pointSegment(draft.shapes,tick);
                    safe->setPoint(draft,tick,safe->legalEnvelopeValue(amount),prior.shape);
                    if(draft.points.contains(tick))setSegment(draft.shapes,tick,prior);
                    safe->envelopeSelection={tick};
                    safe->commitEnvelope(std::move(draft));
                });
                return;
            }
            auto curve=safe->currentEnvelope();
            if(id==1){
                safe->setPoint(curve,tick,value,EnvelopeShape::linear);
                safe->envelopeSelection={tick};
            }else if(id==9){
                if(!insertValuePoint(curve,lineTick,safe->envelopeBaseline))return;
                safe->envelopeSelection={lineTick};
            }else if(id==10 && curve.points.contains(hit)){
                const auto shape=pointShape(curve.shapes,hit);
                setSegment(curve.shapes,hit,shape==EnvelopeShape::hold?EnvelopeShape::linear:EnvelopeShape::hold);
            }else if(id==8){
                curve.enabled=!curve.enabled;
            }else if(segment>=0 && id>=20){
                setSegment(curve.shapes,segment,EnvelopeShape(id-20));
            }
            safe->commitEnvelope(std::move(curve));
        });
}
void Roll::velocityMenu(const MouseEvent& e) {
    const int index=findVelocity(e.getPosition());
    const int value=jlimit(releaseVelocity()?0:1,127,
        roundToInt((velocityArea().getBottom()-6-e.y)*127./(velocityArea().getHeight()-17)));
    const int at=envelopeTick(e.x,e.mods);
    PopupMenu menu;
    menu.addItem(1,"Insert value point...",index>=0 && bool(inputEnvelopePoint));
    menu.addItem(2,"Add point at cursor",index>=0);
    menu.addItem(3,"Copy",envelopeArea.valid() || !selection.empty() || index>=0);
    menu.addItem(4,"Paste",clipboardKind==0 && !velocityClipboard.empty());
    menu.addItem(5,"Create select area");
    menu.addItem(6,"Unselect area",envelopeArea.valid() || armEnvelopeArea);
    menu.setLookAndFeel(&getLookAndFeel());
    menu.showMenuAsync(PopupMenu::Options().withTargetScreenArea({e.getScreenX(),e.getScreenY(),1,1}),
        [safe=Component::SafePointer<Roll>(this),gesture=editGesture,index,at,value](int id){
            if(!safe || id==0 || gesture!=safe->editGesture || !safe->hasVelocityLane() || safe->readOnly)return;
            const auto write=[safe,gesture,index](int amount){
                if(!safe || gesture!=safe->editGesture || index<0 || index>=int(safe->notes().size()))return;
                auto old=safe->notes();
                auto& note=safe->notes()[size_t(index)];
                (safe->releaseVelocity()?note.releaseVelocity:note.velocity)=jlimit(safe->releaseVelocity()?0:1,127,amount);
                safe->edited(std::move(old));
            };
            if(id==1)safe->inputEnvelopePoint(safe->target,value,write);
            if(id==2)write(value);
            if(id==3){
                if(!safe->envelopeArea.valid() && safe->selection.empty() && index>=0)safe->selection={size_t(index)};
                safe->copyEnvelope();
            }
            if(id==4)safe->pasteEnvelope(safe->pastePosition?safe->pastePosition():at);
            if(id==5)safe->selectAllParameterPoints();
            if(id==6){safe->envelopeArea={};safe->armEnvelopeArea=false;safe->repaint(safe->velocityArea());}
        });
}

void Roll::editEnvelope(EnvelopeCommand command,bool onlySelected) {
    if(!pattern || !hasEnvelope() || readOnly)return;
    auto curve=currentEnvelope();
    if(curve.points.empty())return;
    auto& pts=curve.points;
    const bool entire=!onlySelected || envelopeSelection.empty();
    std::set<int> selected=entire?std::set<int>{}:envelopeSelection;
    if(entire)for(const auto& [t,v]:pts)selected.insert(t);
    std::erase_if(selected,[&](int t){return !pts.contains(t);});
    if(selected.empty())return;
    const int first=*selected.begin(),last=*selected.rbegin();
    switch(command){
        case EnvelopeCommand::erase:
            for(int tick:selected){pts.erase(tick);curve.shapes.erase(tick);}
            break;
        case EnvelopeCommand::invert:
            for(int tick:selected)pts[tick]=legalEnvelopeValue(envelopeValueMax-pts[tick]);
            break;
        case EnvelopeCommand::smooth:
            if(parameterValueSteps>1)return;
            for(int tick:selected){
                const auto end=pts.upper_bound(tick);
                if(end!=pts.end() && selected.contains(end->first))setSegment(curve.shapes,tick,EnvelopeShape::spline);
            }
            break;
        case EnvelopeCommand::simplify:
            for(auto it=std::next(pts.begin());it!=pts.end();){
                const auto a=std::prev(it),b=std::next(it);
                if(b==pts.end())break;
                const auto left=pointSegment(curve.shapes,a->first),right=pointSegment(curve.shapes,it->first);
                const double fraction=double(it->first-a->first)/(b->first-a->first);
                const auto expected=a->second+fraction*(b->second-a->second);
                const bool linear=left==EnvelopeSegment{EnvelopeShape::linear} && right==left
                    && std::abs(it->second-expected)<90.;
                const bool held=left.shape==EnvelopeShape::hold && right.shape==EnvelopeShape::hold && a->second==it->second;
                if(selected.contains(it->first) && (linear || held)){
                    curve.shapes.erase(it->first);it=pts.erase(it);
                }else ++it;
            }
            break;
        case EnvelopeCommand::clone: {
            if(entire)return;
            const int offset=last-first+(snapParameterTime?gridAt(last).second:1);
            if(last+offset>=length() || pts.size()+selected.size()>maxAutomationPoints
                || std::any_of(selected.begin(),selected.end(),[&](int t){return pts.contains(t+offset);})){
                if(onHint)onHint("Make room after these points to clone them");
                return;
            }
            envelopeSelection.clear();
            for(int tick:selected){
                pts.emplace(tick+offset,pts.at(tick));
                setSegment(curve.shapes,tick+offset,pointSegment(curve.shapes,tick));
                envelopeSelection.insert(tick+offset);
            }
            break;
        }
        case EnvelopeCommand::flip: {
            if(std::any_of(selected.begin(),selected.end(),[&](int t){
                const int mapped=first+last-t;
                return pts.contains(mapped) && !selected.contains(mapped);
            })){
                if(onHint)onHint("Select the points in between before flipping");
                return;
            }
            const auto original=curve;
            envelopeSelection.clear();
            for(int tick:selected){pts.erase(tick);curve.shapes.erase(tick);}
            for(int tick:selected){
                const int mapped=first+last-tick;
                const auto from=original.points.find(tick);
                pts[mapped]=from->second;
                if(from!=original.points.begin() && selected.contains(std::prev(from)->first)){
                    auto segment=pointSegment(original.shapes,std::prev(from)->first);
                    segment.bend=-segment.bend;
                    if(segment.shape==EnvelopeShape::easeIn)segment.shape=EnvelopeShape::easeOut;
                    else if(segment.shape==EnvelopeShape::easeOut)segment.shape=EnvelopeShape::easeIn;
                    setSegment(curve.shapes,mapped,segment);
                }
                if(!entire)envelopeSelection.insert(mapped);
            }
            setSegment(curve.shapes,last,pointSegment(original.shapes,last));
            break;
        }
    }
    commitEnvelope(std::move(curve));
}
}
