#include "Roll.h"

namespace pp {
using namespace ui;

namespace {
void putPitchPoint(Note& note,int offset,int cents) {
    auto& points=note.pitchCurve;
    const auto at=std::lower_bound(points.begin(),points.end(),offset,
        [](PitchPoint point,int tick){return point.offset<tick;});
    cents=jlimit(-notePitchRange,notePitchRange,cents);
    if(at!=points.end() && at->offset==offset)at->cents=cents;
    else if(points.size()<maxNotePitchPoints)points.insert(at,{offset,cents});
}
}

float Roll::notePitchY(const Note& note,int cents) const {
    return block(note).getCentreY()-float(cents)*noteHeight/100.f;
}

int Roll::pitchPointAt(const Note& note,Point<int> pos) const {
    int hit=-1;
    float nearest=7.f;
    for(const auto& point:note.pitchCurve){
        const float distance=pos.toFloat().getDistanceFrom({xAt(note.tick+point.offset),notePitchY(note,point.cents)});
        if(distance<nearest){hit=point.offset;nearest=distance;}
    }
    return hit;
}

int Roll::pitchNoteAt(Point<int> pos) const {
    const auto touchesCurve=[&](const Note& note){
        if(note.pitchCurve.empty() || pos.x<xAt(note.tick)-7 || pos.x>xAt(note.tick+note.length)+7)return false;
        if(pitchPointAt(note,pos)>=0)return true;
        const int tick=loopTickAt(pos.x,false)-note.tick;
        return isPositiveAndBelow(tick,note.length) && std::abs(notePitchY(note,notePitchAt(note,tick))-pos.y)<=5;
    };
    for(auto i:selection)if(i<notes().size() && touchesCurve(notes()[i]))return int(i);
    if(const int hit=find(pos);hit>=0)return hit;
    for(size_t i=notes().size();i>0;--i)if(touchesCurve(notes()[i-1]))return int(i)-1;
    return -1;
}

void Roll::drawNotePitch(Graphics& g,Rectangle<int> dirty) const {
    for(size_t i=0;i<notes().size();++i){
        const auto& note=notes()[i];
        const auto body=block(note);
        if(note.length<=0 || body.getRight()<dirty.getX()-5 || body.getX()>dirty.getRight()+5)continue;
        const bool selected=selection.contains(i);
        if(note.pitchCurve.empty() && !selected && !body.intersects(dirty.toFloat()))continue;
        const float neutral=body.getCentreY();
        if(selected){
            g.setColour(Colours::black.withAlpha(.30f));
            g.drawHorizontalLine(roundToInt(neutral),body.getX(),body.getRight());
        }
        Path curve;
        curve.startNewSubPath(body.getX(),notePitchY(note,notePitchAt(note,0)));
        for(const auto& point:note.pitchCurve)curve.lineTo(xAt(note.tick+point.offset),notePitchY(note,point.cents));
        curve.lineTo(xAt(note.tick+note.length),notePitchY(note,note.pitchCurve.empty()?0:note.pitchCurve.back().cents));
        g.setColour(Colour(0xff21212b));
        g.strokePath(curve,PathStrokeType(3.5f));
        g.setColour(Colour(0xffe0c8ff).withAlpha(selected?1.f:.82f));
        g.strokePath(curve,PathStrokeType(1.55f));
        const float radius=selected?3.7f:2.7f;
        for(const auto& point:note.pitchCurve){
            const float x=xAt(note.tick+point.offset),y=notePitchY(note,point.cents);
            g.fillEllipse(x-radius,y-radius,radius*2,radius*2);
        }
    }
}

void Roll::startNotePitch(const MouseEvent& e) {
    const int index=pitchNoteAt(e.getPosition());
    if(index<0){if(e.mods.isLeftButtonDown()){selection.clear();repaint(grid());}return;}
    auto& note=notes()[size_t(index)];
    selection={size_t(index)};
    const int hit=pitchPointAt(note,e.getPosition());
    if(e.mods.isPopupMenu()){
        if(hit>=0){
            auto old=notes();
            std::erase_if(note.pitchCurve,[hit](PitchPoint point){return point.offset==hit;});
            edited(std::move(old));
        }else repaint(grid());
        return;
    }
    if(!e.mods.isLeftButtonDown())return;
    before=notes();
    pitchNote=index;
    pitchPoint=hit>=0?hit:jlimit(0,note.length-1,loopTickAt(e.x,snapEnabled && !e.mods.isAltDown())-note.tick);
    pitchStartCents=e.getNumberOfClicks()==2?0:notePitchAt(note,pitchPoint);
    pitchStartX=xAt(note.tick+pitchPoint);
    putPitchPoint(note,pitchPoint,pitchStartCents);
    originalPitch=note.pitchCurve;
    mode=Mode::notePitch;
    repaint(grid());
}

void Roll::dragNotePitch(const MouseEvent& e) {
    if(!isPositiveAndBelow(pitchNote,int(notes().size())))return;
    auto& note=notes()[size_t(pitchNote)];
    const int shift=roundToInt((start.y-e.y)*100.f/noteHeight);
    int cents=jlimit(-notePitchRange,notePitchRange,pitchStartCents+shift);
    if(e.mods.isShiftDown())cents=roundToInt(cents/100.f)*100;
    const int at=e.x==start.x?pitchPoint:
        jlimit(0,note.length-1,loopTickAt(pitchStartX+e.x-start.x,snapEnabled && !e.mods.isAltDown())-note.tick);
    note.pitchCurve=originalPitch;
    std::erase_if(note.pitchCurve,[this](PitchPoint point){return point.offset==pitchPoint;});
    putPitchPoint(note,at,cents);
    if(onHint)onHint((cents>0?String("+"):String())+String(cents/100.,2)+" st");
    repaint(grid());
}
}
