#pragma once
#include "Timing.h"
#include "Icons.h"
#include "TrackLayout.h"
#include "RulerMarkers.h"

namespace pp {
class PatternMatrix final : public Component, public SettableTooltipClient {
public:
    Project* project=nullptr;
    int selected=0,track=0;
    uint64_t pickedPatterns=0;
    struct LaneRange {int pattern=-1,lane=-1;LoopRegion ticks;};
    LaneRange range;
    std::function<void(LaneRange,int,int,int)> duplicateRange;
    bool showLoop=false,showMarkers=true;
    Grid gridMode=Grid::sixteenth;
    std::function<void(int,int,bool,const ModifierKeys&)> onCell;
    std::function<void(int)> audition;
    std::function<void(int,const ModifierKeys&)> choosePattern;
    std::function<void(int,int)> reorderPattern,resizePattern;
    std::function<void()> addPattern;
    std::function<void(int,Point<int>)> onPatternMenu;
    std::function<void(int,int,Point<int>)> onClipMenu;
    std::function<void(int,int)> seek;
    std::function<void(LoopRegion)> loopEdited;
    std::function<void(int,int,std::optional<TimeMark>,Point<int>,bool)> timelineMenu;
    std::function<void(int,const TimeMark&,int)> markerMoved;
    std::function<void(int)> foldGroup;
    std::function<void(int)> compactTrack,inspectTrack;
    static constexpr int titleHeight=31,markerTop=titleHeight+25,header=markerTop+3*markerHeight;
    const TrackLayout* layout=nullptr;
    int laneAt(int y) const {return layout?layout->laneAt(layoutY(y)):-1;}
    int labelWidth=91;
    bool snapEnabled=true;

    PatternMatrix() {
        setTooltip("Shift-click pattern titles to select several. Alt-scroll to zoom track height. Drag a track range to edit it.");
    }
    void resetZoom() { fitted=-1; zoomFactor=verticalZoom=1.f; restoreX=0; }
    void zoomHeight(float ratio) {
        auto* v=viewport();
        const auto pos=v?v->getViewPosition():Point<int>{};
        const float prior=verticalZoom;
        verticalZoom=jlimit(.65f,3.f,verticalZoom*ratio);
        updateSize(viewWidth,viewHeight);
        if(v)v->setViewPosition(pos.x,roundToInt(pos.y*verticalZoom/prior));
    }
    void updateSize(int width,int height) {
        viewWidth=std::max(120,width);
        viewHeight=std::max(1,height);
        setSize(std::max(viewWidth,addBounds().getRight()+12),
                std::max(viewHeight,contentBottom()));
        repaint();
    }
    void updateHead(int pattern,int at,bool playing,bool follow) {
        if(active==pattern && head==at && isPlaying==playing)return;
        const bool moveOnly=active==pattern && isPlaying==playing && valid(pattern);
        const int oldX=moveOnly?roundToInt(xAt(pattern,head)):0;
        active=pattern;head=at;isPlaying=playing;
        if(follow && !scrubbing && valid(pattern) && isPlaying)
            if(auto* v=viewport()){
                const int x=roundToInt(xAt(pattern,at));
                if(x<v->getViewPositionX()+labelWidth || x>=v->getViewPositionX()+viewWidth-3)
                    v->setViewPosition(std::max(0,x-viewWidth/3),v->getViewPositionY());
            }
        if(moveOnly){
            repaint(oldX-2,0,5,getHeight());
            repaint(roundToInt(xAt(pattern,head))-2,0,5,getHeight());
        }else repaint();
    }
    void revealPattern(int id,bool alignStart=false) {
        if(!valid(id))return;
        if(auto* v=viewport()){
            const int start=patternX(id)-labelWidth;
            if(alignStart || start<v->getViewPositionX() || patternX(id)+36>=v->getViewPositionX()+viewWidth)
                v->setViewPosition(start,v->getViewPositionY());
        }
    }
    int patternAtX(int x) const {
        if(!project || x<visibleX()+labelWidth)return -1;
        int left=labelWidth;
        for(int i=0;i<int(project->patterns.size());++i){
            const int right=left+patternWidth(i);
            if(x>=left && x<right)return i;
            left=right+spacing;
        }
        return -1;
    }
    int tickAt(int id,int x) const { return tickAt(id,x,false); }
    void zoom(float ratio,int pivot=-1) {
        if(pivot<0)pivot=visibleX()+viewWidth/2;
        const int slot=patternAtX(pivot);
        const int at=slot<0?0:tickAt(slot,pivot,false);
        const int offset=pivot-visibleX();
        if(fitted>=0){
            const float fit=float(patternWidth(fitted))/baseWidth(fitted);
            zoomFactor=fit;
            fitted=-1;
        }
        zoomFactor=jlimit(.65f,12.f,zoomFactor*ratio);
        updateSize(viewWidth,viewHeight);
        if(slot>=0 && viewport())viewport()->setViewPosition(roundToInt(xAt(slot,at))-offset,viewport()->getViewPositionY());
    }
    void paint(Graphics& g) override {
        g.fillAll(ui::bg);
        if(!project)return;
        const auto clip=g.getClipBounds();
        const int side=visibleX(),top=visibleY();
        if(layout)for(const auto& entry:layout->visible()){
            const int y=rowTop(entry),height=rowHeight(entry);
            const auto tint=entry.lane>=0?project->channels[size_t(entry.lane)].tint:0;
            auto row=ui::surface(entry.lane<0?0xff303a39:entry.lane%2?0xff222426:0xff282a2d);
            if(tint)row=row.interpolatedWith(Colour(tint),.24f);
            g.setColour(row);
            g.fillRect(clip.getX(),y,clip.getWidth(),height-1);
        }
        for(int id=0,x=labelWidth;id<int(project->patterns.size());++id){
            const int w=patternWidth(id);
            if(x>=clip.getRight())break;
            if(x+w>=clip.getX())paintPattern(g,id,{x,top,w,header},clip);
            x+=w+spacing;
        }
        if(auto add=addBounds();clip.intersects(add)) {
            g.setColour(ui::raised);g.fillRoundedRectangle(add.toFloat(),4.f);
            ui::drawIcon(g,"Add",add.withSizeKeepingCentre(20,20).toFloat(),ui::mint);
        }
        if(const auto preview=rangeBounds(clonePreview);!preview.isEmpty() && clip.intersects(preview)){
            g.setColour(Colour(0xff6ca7dd).withAlpha(.28f));g.fillRect(preview);
            g.setColour(Colour(0xff9fd2ff));g.drawRect(preview,2);
            g.setFont(ui::font(11,true));
            if(preview.getWidth()>46)g.drawText("Copy",preview.reduced(5,0),Justification::centredLeft);
        }
        // The names stay readable when the pattern columns move horizontally.
        g.setColour(ui::surface(0xff222427));g.fillRect(side,clip.getY(),labelWidth,clip.getHeight());
        g.setFont(ui::font(11));g.setColour(ui::subtle);
        if(layout)for(const auto& entry:layout->visible()){
            const int y=rowTop(entry),height=rowHeight(entry);
            if(y+height<=top+header)continue;
            g.setFont(ui::font(11));
            if(entry.lane>=0){
                const auto tint=project->channels[size_t(entry.lane)].tint;
                if(tint){
                    g.setColour(Colour(tint).withAlpha(.26f));g.fillRect(side,y+1,labelWidth,height-2);
                }
                g.setColour(entry.lane==track?ui::text:tint?Colour(tint).interpolatedWith(ui::text,.5f):ui::subtle);
                const int inset=entry.group>0?15:8;
                g.drawText(project->channels[entry.lane].name,side+inset,y+1,labelWidth-inset-5,height-2,Justification::centredLeft,true);
            }else{
                const auto group=std::find_if(project->groups.begin(),project->groups.end(),[&](const auto& g){return g.id==entry.group;});
                if(group!=project->groups.end()){
                    g.setColour(ui::mint);
                    g.drawText(group->collapsed?">":"v",side+5,y+1,14,height-2,Justification::centred);
                    g.setFont(ui::font(13,true));
                    g.drawText(group->name,side+22,y+1,labelWidth-26,height-2,Justification::centredLeft,true);
                }
            }
        }
        if(titleDrag>=0 && valid(titleDrag) && (draggedTitle || lengthDrag)){
            const int x=lengthDrag?dragGuide:dropPattern<0?-1:
                dropPattern>=int(project->patterns.size())?addBounds().getX():patternX(dropPattern);
            if(x>=side+labelWidth){g.setColour(ui::accent);g.fillRect(x-1,top,3,header);}
        }
        g.setColour(ui::panel);g.fillRect(side,top,labelWidth,header);
        g.setColour(ui::subtle);g.setFont(ui::font(11,true));
        g.drawText("TRACK",side+8,top+titleHeight,labelWidth-14,header-titleHeight,Justification::centredLeft);
    }
    void mouseMove(const MouseEvent& e) override {
        if(std::abs(e.x-visibleX()-labelWidth)<=4){setMouseCursor(MouseCursor::LeftRightResizeCursor);return;}
        const auto handle=currentLoopHandle(e.getPosition());
        const int id=patternAtX(e.x);
        const bool onTitle=e.y-visibleY()<titleHeight && valid(id);
        if(onTitle && e.x>=patternX(id)+patternWidth(id)-7){
            setMouseCursor(MouseCursor::LeftRightResizeCursor);return;
        }
        if(range.pattern==id && range.lane==laneAt(e.y) && range.ticks.valid() && e.y>=visibleY()+header &&
           (std::abs(e.x-xAt(id,range.ticks.start))<=5 || std::abs(e.x-xAt(id,range.ticks.end))<=5)){
            setMouseCursor(MouseCursor::LeftRightResizeCursor);return;
        }
        setMouseCursor(handle==LoopHandle::left || handle==LoopHandle::right?MouseCursor::LeftRightResizeCursor
            : handle==LoopHandle::body || markerAt(e.getPosition())?MouseCursor::DraggingHandCursor
            : onTitle || addBounds().contains(e.getPosition())?MouseCursor::PointingHandCursor:MouseCursor::NormalCursor);
    }
    void mouseDown(const MouseEvent& e) override {
        if(!project)return;
        grabKeyboardFocus();
        dragPattern=-1;titleDrag=-1;dropPattern=-1;dragGuide=-1;lengthDrag=draggedTitle=false;scrubbing=false;dragMarker.reset();
        if(e.mods.isMiddleButtonDown()) {
            if(auto* v=viewport()){
                panning=true;panFrom=e.getScreenPosition();panPosition=v->getViewPosition();
                setMouseCursor(MouseCursor::DraggingHandCursor);
            }
            return;
        }
        if(e.mods.isLeftButtonDown() && std::abs(e.x-visibleX()-labelWidth)<=4){labelDragWidth=labelWidth;return;}
        if(layout && e.x<visibleX()+labelWidth && e.y>=visibleY()+header && e.mods.isLeftButtonDown()){
            const auto* row=layout->at(layoutY(e.y));
            if(row && row->lane<0 && foldGroup)foldGroup(row->group);
            if(row && row->lane>=0 && e.getNumberOfClicks()==2){
                if(e.y>=rowTop(*row)+rowHeight(*row)-5){if(compactTrack)compactTrack(row->lane);}
                else if(inspectTrack)inspectTrack(row->lane);
            }
            return;
        }
        if(addBounds().contains(e.getPosition()) && e.x>=visibleX()+labelWidth){
            if(e.mods.isLeftButtonDown() && addPattern)addPattern();
            return;
        }
        const int atY=e.y-visibleY();
        auto handle=currentLoopHandle(e.getPosition());
        int id=handle==LoopHandle::none?patternAtX(e.x):selected;
        if(!valid(id))return;
        const int lane=laneAt(e.y);
        if(e.mods.isPopupMenu()){
            if(atY>=header && isPositiveAndBelow(lane,project->count) && onClipMenu)onClipMenu(id,lane,e.getScreenPosition());
            else if(atY>=titleHeight && atY<header && timelineMenu)
                timelineMenu(id,tickAt(id,e.x,snapEnabled && !e.mods.isAltDown()),markerAt(e.getPosition()),e.getScreenPosition(),handle!=LoopHandle::none);
            else if(onPatternMenu)onPatternMenu(id,e.getScreenPosition());
            return;
        }
        if(!e.mods.isLeftButtonDown())return;
        if(atY<titleHeight){
            const int x=e.x-patternX(id);
            if(e.mods.isShiftDown() || e.mods.isAltDown()){
                if(choosePattern)choosePattern(id,e.mods);
                return;
            }
            if(x<24){if(audition)audition(id);return;}
            if(e.getNumberOfClicks()==2){toggleFit(id);return;}
            titleDrag=id;
            lengthDrag=x>=patternWidth(id)-7;
            startBars=nextBars=project->patterns[size_t(id)].bars;
            dragGuide=patternX(id)+patternWidth(id);
            return;
        }
        if(atY<header) {
            const auto& p=project->patterns[size_t(id)];
            if(auto mark=markerAt(e.getPosition())){
                dragPattern=id;markerDraftTick=mark->tick;markerGrabX=e.x;dragMarker=std::move(mark);return;
            }
            const int at=tickAt(id,e.x,snapEnabled && !e.mods.isAltDown());
            const bool onHead=id==active && std::abs(e.x-xAt(id,head))<=4 && atY>=titleHeight+7;
            if ((handle!=LoopHandle::none && !onHead) || (id==selected && e.mods.isCommandDown())) {
                dragPattern=id;dragAnchor=tickAt(id,e.x,e.mods.isShiftDown());initial=p.overviewLoop;
                loopHandle=e.mods.isCommandDown()?LoopHandle::none:handle;
            } else if(seek){
                dragPattern=id;scrubbing=true;seek(id,at);
                setMouseCursor(MouseCursor::DraggingHandCursor);
            }
            return;
        }
        if(!isPositiveAndBelow(lane,project->count))return;
        const int at=tickAt(id,e.x,false);
        if(e.getNumberOfClicks()>1 && !e.mods.isShiftDown() && !e.mods.isAltDown()){
            if(onCell)onCell(id,lane,true,e.mods);
            return;
        }
        const bool sameCell=range.pattern==id && range.lane==lane && range.ticks.valid();
        const auto left=sameCell?xAt(id,range.ticks.start):0.f;
        const auto right=sameCell?xAt(id,range.ticks.end):0.f;
        const bool inside=sameCell && e.x>=left-5 && e.x<=right+5;
        cloneRange=e.mods.isAltDown() && inside && !e.mods.isShiftDown();
        if(!cloneRange && onCell)onCell(id,lane,false,e.mods);
        const auto oldBounds=rangeBounds(range);
        const auto& p=project->patterns[size_t(id)];
        auto ticks=fitLoop(range.ticks,p.length());
        if(!ticks.valid()){
            const int bar=p.barAt(at);
            ticks={p.barTick(bar),p.barTick(bar+1)};
        }
        range={id,lane,ticks};
        rangeAnchor=at;
        originalRange=range;
        rangeDragging=true;
        rangeEdge=!inside?LoopHandle::none:
            std::abs(e.x-left)<=5?LoopHandle::left:
            std::abs(e.x-right)<=5?LoopHandle::right:LoopHandle::body;
        repaint(oldBounds.getUnion(rangeBounds(range)).expanded(2));

    }
    void mouseDrag(const MouseEvent& e) override {
        if(rangeDragging){
            if(!e.mouseWasDraggedSinceMouseDown() || !valid(originalRange.pattern))return;
            if(cloneRange){
                const auto target=cloneDestination(e);
                if(target.pattern==clonePreview.pattern && target.lane==clonePreview.lane &&
                   target.ticks==clonePreview.ticks)return;
                const auto previous=rangeBounds(clonePreview);
                clonePreview=target;
                repaint(previous.getUnion(rangeBounds(clonePreview)).expanded(3));
                setMouseCursor(clonePreview.ticks.valid()?MouseCursor(MouseCursor::CopyingCursor):ui::prohibitedCursor());
                return;
            }
            const auto p=originalRange.pattern;
            const int raw=tickAt(p,e.x,false);
            int tick=rangeTick(p,originalRange.lane,e);
            if(rangeEdge==LoopHandle::body && e.mods.isShiftDown()){
                const int start=originalRange.ticks.start+raw-rangeAnchor;
                tick=rangeAnchor+snapRangeTick(p,originalRange.lane,start,e.mods)-originalRange.ticks.start;
            }
            const auto next=dragLoop(originalRange.ticks,rangeEdge,rangeAnchor,tick,project->patterns[size_t(p)].length());
            if(next.valid() && next!=range.ticks){
                const auto previous=rangeBounds(range);
                range.ticks=next;
                repaint(previous.getUnion(rangeBounds(range)).expanded(3));
            }
            return;
        }
        if(panning){
            if(auto* v=viewport())v->setViewPosition(panPosition+panFrom-e.getScreenPosition());
            return;
        }
        if(labelDragWidth>0){
            labelWidth=jlimit(65,std::max(100,viewWidth/2),labelDragWidth+e.getDistanceFromDragStartX());
            updateSize(viewWidth,viewHeight);return;
        }
        if(valid(titleDrag) && e.mouseWasDraggedSinceMouseDown()){
            draggedTitle=true;
            if(lengthDrag){
                const auto perBar=std::max(8.,double(patternWidth(titleDrag))/startBars);
                nextBars=jlimit(1,maxPatternBars,startBars+roundToInt(e.getDistanceFromDragStartX()/perBar));
                dragGuide=patternX(titleDrag)+roundToInt(nextBars*perBar);
                setMouseCursor(MouseCursor::LeftRightResizeCursor);
            }else{
                dropPattern=0;
                while(dropPattern<int(project->patterns.size()) &&
                      e.x>=patternX(dropPattern)+patternWidth(dropPattern)/2)++dropPattern;
                setMouseCursor(MouseCursor::DraggingHandCursor);
            }
            repaint();
            return;
        }
        if(!valid(dragPattern))return;
        if(dragMarker){
            const float x=xAt(dragPattern,dragMarker->tick)+e.x-markerGrabX;
            markerDraftTick=tickAt(dragPattern,roundToInt(x),snapEnabled && !e.mods.isAltDown());
            repaint();return;
        }
        if(scrubbing){if(seek)seek(dragPattern,tickAt(dragPattern,e.x,snapEnabled && !e.mods.isAltDown()));return;}
        if(dragPattern!=selected)return;
        const auto length=project->patterns[size_t(dragPattern)].length();
        const int tick=tickAt(dragPattern,e.x,e.mods.isShiftDown());
        const auto loop=dragLoop(initial,loopHandle,dragAnchor,tick,length);
        if(loop.valid() && loopEdited)loopEdited(loop);
    }
    void mouseUp(const MouseEvent& e) override {
        if(std::exchange(rangeDragging,false)){
            const auto target=cloneDestination(e);
            repaint(rangeBounds(clonePreview).expanded(3));
            clonePreview={};
            const bool copy=std::exchange(cloneRange,false) && e.mouseWasDraggedSinceMouseDown();
            mouseMove(e);
            if(copy && target.ticks.valid() && duplicateRange)
                duplicateRange(originalRange,target.pattern,target.lane,target.ticks.start);
            return;
        }
        if(valid(titleDrag)){
            const int from=std::exchange(titleDrag,-1);
            if(lengthDrag){if(nextBars!=startBars && resizePattern)resizePattern(from,nextBars);}
            else if(draggedTitle && dropPattern>=0){
                const int to=dropPattern-(dropPattern>from?1:0);
                if(to!=from && reorderPattern)reorderPattern(from,to);
            }else if(!lengthDrag && choosePattern){range={};choosePattern(from,e.mods);}
            repaint();return;
        }
        if(dragMarker && markerMoved && valid(dragPattern) && markerDraftTick!=dragMarker->tick){
            auto mark=std::move(*dragMarker);dragMarker.reset();
            markerMoved(dragPattern,mark,markerDraftTick);
        }
        dragMarker.reset();dragPattern=-1;scrubbing=false;panning=false;labelDragWidth=0;
        mouseMove(e.getEventRelativeTo(this));
    }
    void mouseWheelMove(const MouseEvent& e,const MouseWheelDetails& wheel) override {
        if(e.mods.isAltDown() && wheel.deltaY!=0){
            zoomHeight(std::exp(wheel.deltaY*1.5f));
        }else if(e.mods.isCommandDown()){
            const float delta=wheel.deltaY!=0?wheel.deltaY:wheel.deltaX;
            if(delta!=0)zoom(std::exp(1.5f*(e.mods.isShiftDown()?-std::abs(delta):delta)),e.x);
        } else Component::mouseWheelMove(e,wheel);
    }
private:
    int contentBottom() const {return header+(layout?roundToInt(layout->height()*verticalZoom):0);}
    int layoutY(int y) const {return int(std::floor((y-header)/verticalZoom));}
    int rowTop(const TrackRow& row) const {return header+roundToInt(row.top*verticalZoom);}
    int rowHeight(const TrackRow& row) const {return roundToInt((row.top+row.height)*verticalZoom)-roundToInt(row.top*verticalZoom);}
    bool rangeDragging=false,cloneRange=false;
    int rangeAnchor=0;
    LaneRange originalRange,clonePreview;
    LoopHandle rangeEdge=LoopHandle::none;
    Rectangle<int> rangeBounds(const LaneRange& item) const {
        if(!valid(item.pattern) || !layout || !item.ticks.valid())return {};
        if(const auto* row=layout->forLane(item.lane)){
            const int x=roundToInt(xAt(item.pattern,item.ticks.start));
            const int right=roundToInt(xAt(item.pattern,item.ticks.end));
            return {x,rowTop(*row)+2,std::max(2,right-x),rowHeight(*row)-4};
        }
        return {};
    }
    LaneRange cloneDestination(const MouseEvent& e) const {
        const int id=patternAtX(e.x),lane=laneAt(e.y);
        if(!cloneRange || !valid(id) || !isPositiveAndBelow(lane,project->count) ||
           e.y<visibleY()+header)return {};
        const auto& p=project->patterns[size_t(id)];
        auto at=tickAt(id,e.x,false)-(rangeAnchor-originalRange.ticks.start);
        at=snapRangeTick(id,lane,at,e.mods);
        const int duration=std::min(p.length(),originalRange.ticks.end-originalRange.ticks.start);
        at=jlimit(0,p.length()-duration,at);
        return {id,lane,{at,at+duration}};
    }
    int rangeTick(int id,int lane,const MouseEvent& e) const {
        return snapRangeTick(id,lane,tickAt(id,e.x,false),e.mods);
    }
    int snapRangeTick(int id,int lane,int raw,const ModifierKeys& mods) const {
        const auto& p=project->patterns[size_t(id)];
        raw=jlimit(0,p.length(),raw);
        if(!mods.isShiftDown())return raw;
        if(!mods.isAltDown()){
            const int bar=p.barAt(raw);
            return jlimit(0,p.length(),alignGrid(raw,p.barTick(bar),gridDivision(gridMode,p.meterForBar(bar)),true));
        }
        int closest=raw,distance=std::numeric_limits<int>::max();
        for(const auto& note:p.lanes[size_t(lane)])
            for(const int edge:{note.tick,note.tick+note.length}){
                const int next=std::abs(raw-edge);
                if(next<distance){closest=edge;distance=next;}
            }
        return closest;
    }
    static constexpr int spacing=5;
    int fitted=-1,restoreX=0,viewWidth=120,viewHeight=1,active=-1,head=0;
    float zoomFactor=1.f,verticalZoom=1.f;
    bool isPlaying=false,scrubbing=false,panning=false;
    Point<int> panFrom,panPosition;
    int labelDragWidth=0,titleDrag=-1,dropPattern=-1,dragGuide=-1,startBars=1,nextBars=1;
    bool lengthDrag=false,draggedTitle=false;
    int dragPattern=-1,dragAnchor=0;
    LoopHandle loopHandle=LoopHandle::none;
    LoopRegion initial;
    std::optional<TimeMark> dragMarker;
    int markerDraftTick=-1,markerGrabX=0;
    Viewport* viewport() const {return findParentComponentOfClass<Viewport>();}
    int visibleX() const {if(auto* v=viewport())return v->getViewPositionX();return 0;}
    int visibleY() const {if(auto* v=viewport())return v->getViewPositionY();return 0;}
    bool valid(int id) const {return project && isPositiveAndBelow(id,int(project->patterns.size()));}
    int baseWidth(int id) const {return std::max(156,22*project->patterns[size_t(id)].bars);}
    int patternWidth(int id) const {
        const int bars=project->patterns[size_t(id)].bars;
        if(id==fitted)return std::max(viewWidth-labelWidth-12,bars*21);
        return std::max(bars*20,roundToInt(baseWidth(id)*zoomFactor));
    }
    int patternX(int id) const {
        int x=labelWidth;
        for(int i=0;i<id;++i)x+=patternWidth(i)+spacing;
        return x;
    }
    Rectangle<int> addBounds() const {
        return {project?patternX(int(project->patterns.size()))+3:labelWidth,visibleY()+3,31,24};
    }
    float xAt(int id,int tick) const {
        return patternX(id)+float(tick)*patternWidth(id)/project->patterns[size_t(id)].length();
    }
    int tickAt(int id,int x,bool snap) const {
        const auto& p=project->patterns[size_t(id)];
        const float pixels=float(patternWidth(id))/p.length();
        const double raw=(x-patternX(id))/pixels;
        const int bar=p.barAt(int(raw));
        int origin=0;
        const auto change=p.timeSignatures.upper_bound(bar);
        if(change!=p.timeSignatures.begin())origin=p.barTick(std::prev(change)->first);
        const int step=snap?gridDivision(gridMode,p.meterForBar(bar)):1;
        return jlimit(0,p.length(),alignGrid(raw,origin,step,true));
    }
    void toggleFit(int id) {
        if(fitted==id) {
            fitted=-1;updateSize(viewWidth,viewHeight);
            if(auto* v=viewport())v->setViewPosition(restoreX,v->getViewPositionY());
        } else {
            restoreX=visibleX();fitted=id;updateSize(viewWidth,viewHeight);revealPattern(id,true);
        }
    }
    LoopHandle currentLoopHandle(Point<int> pos) const {
        if(!showLoop || !valid(selected))return LoopHandle::none;
        const auto& p=project->patterns[size_t(selected)];
        const auto region=fitLoop(p.overviewLoop,p.length());
        if(!region.valid())return LoopHandle::none;
        return loopHandleAt(pos,visibleY()+titleHeight,xAt(selected,region.start),xAt(selected,region.end));
    }
    std::optional<TimeMark> markerAt(Point<int> at) const {
        const int id=patternAtX(at.x);
        if(!showMarkers || !valid(id) || at.y<visibleY()+markerTop || at.y>=visibleY()+header)return {};
        return hitTimeMark(project->patterns[size_t(id)],-1,at,visibleY()+markerTop,patternX(id)+patternWidth(id),
            [this,id](int tick){return xAt(id,tick);});
    }
    void paintPattern(Graphics& g,int id,Rectangle<int> tab,Rectangle<int> clip) const {
        const auto& p=project->patterns[size_t(id)];
        const int x=tab.getX(),w=tab.getWidth(),top=tab.getY();
        const bool chosen=pickedPatterns?(pickedPatterns&(uint64_t{1}<<id))!=0:id==selected;
        if(layout)for(const auto& entry:layout->visible()){
            const int lane=entry.lane;
            if(lane<0)continue;
            auto cell=Rectangle<int>(x,rowTop(entry)+2,w,rowHeight(entry)-4);
            if(!clip.intersects(cell) || cell.getBottom()<=top+header)continue;
            const auto& ch=project->channels[size_t(lane)];
            const auto& ns=p.lanes[size_t(lane)];
            const auto& audio=p.frozenAudio[size_t(lane)]?p.frozenAudio[size_t(lane)]:p.recordings[size_t(lane)];
            const auto clipTint=p.clipTints[size_t(lane)];
            const auto tint=clipTint?Colour(clipTint):ch.tint?Colour(ch.tint):Colour(0xff7cae94);
            Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(cell.withTrimmedTop(std::max(0,top+header-cell.getY())));
            g.setColour((ns.empty() && !audio && !clipTint && !ch.tint)?(chosen?ui::surface(0xff35393e):ui::surface(0xff2a2c2f)):tint.withAlpha(.27f));
            g.fillRoundedRectangle(cell.toFloat(),4.f);
            if(clipTint || (chosen && lane==track)){g.setColour(tint.withAlpha(.85f));g.drawRoundedRectangle(cell.toFloat().reduced(.5f),4.f,1.f);}
            if(range.pattern==id && range.lane==lane && range.ticks.valid()){
                const float start=x+range.ticks.start*float(w)/p.length();
                const float end=x+range.ticks.end*float(w)/p.length();
                const Rectangle<float> bounds(start,float(cell.getY()),std::max(2.f,end-start),float(cell.getHeight()));
                g.setColour(ui::accent.withAlpha(.21f));g.fillRect(bounds);
                g.setColour(ui::mint);g.drawRect(bounds,1.5f);
            }
            if(ns.empty() && !audio){ui::drawIcon(g,"Add",cell.withSizeKeepingCentre(11,11).toFloat(),ui::dim.withAlpha(.5f));continue;}
            const auto opacity=ch.deactivated || p.deactivated?.40f:.9f;
            g.setColour((ui::lightTheme?tint.darker(.9f):tint).withAlpha(opacity));
            for(const auto& n:ns){
                const float px=x+n.tick*float(w)/p.length();
                const auto y=cell.getY()+3+(127-n.key)%std::max(1,cell.getHeight()-6);
                g.fillRect(px,float(y),std::max(1.5f,n.length*float(w)/p.length()),1.5f);
            }
            if(audio && w>6 && audio->audio.getNumSamples()>0){
                const SamplePlayback playback(*audio);
                const double step=p.length()*60.*audio->rate*playback.ratio/(p.tempo(project->bpm)*ppq*(w-6));
                const double scale=double(audio->waveform.size())/audio->audio.getNumSamples();
                const float height=std::max(1,cell.getHeight()-6)*.5f;
                for(int px=std::max(x+3,clip.getX());px<std::min(x+w-3,clip.getRight());++px){
                    double pos=(px-x-3)*step;
                    if(pos>=playback.length){
                        if(!playback.loop)break;
                        pos=std::fmod(pos,double(playback.length));
                    }
                    const double edge=std::min(playback.length-1.,pos+step);
                    const double left=playback.position(pos),right=playback.position(edge);
                    const int first=jlimit(0,int(audio->waveform.size())-1,int(std::min(left,right)*scale));
                    const int last=jlimit(first+1,int(audio->waveform.size()),int(std::max(left,right)*scale)+1);
                    const float peak=*std::max_element(audio->waveform.begin()+first,audio->waveform.begin()+last);
                    const float h=height*std::min(1.f,peak*playback.level);
                    g.drawVerticalLine(px,cell.getCentreY()-h,cell.getCentreY()+h);
                }
            }
        }
        auto tabColour=ui::surface(chosen?0xff3c3848:0xff2b2e32);
        if(p.tint)tabColour=tabColour.interpolatedWith(Colour(p.tint),chosen?.55f:.38f);
        g.setColour(tabColour);
        g.fillRoundedRectangle(tab.withHeight(titleHeight-3).toFloat(),4.f);
        g.setColour(ui::surface(0xff242629));g.fillRect(x,top+titleHeight,w,header-titleHeight);
        const bool playing=id==active && isPlaying;
        ui::drawIcon(g,playing?"Pause":"Play",Rectangle<float>(float(x+5),float(top+6),15,15),playing?ui::mint:ui::inkOn(tabColour));
        g.setColour(ui::inkOn(tabColour));g.setFont(ui::font(12,true));
        const int reserve=w>=134?70:0;
        g.drawText(p.name+(p.deactivated?" (Off)":""),x+24,top+2,std::max(0,w-29-reserve),titleHeight-6,Justification::centredLeft,true);
        if(reserve){
            g.setFont(ui::font(11));g.setColour(ui::inkOn(tabColour));
            g.drawText(String(p.tempo(project->bpm),1)+" BPM",x+w-reserve-8,top+2,reserve,titleHeight-6,Justification::centredRight);
        }
        for(int bar=0;bar<p.bars;++bar){
            const int start=p.barTick(bar),end=p.barTick(bar+1);
            const int px=roundToInt(x+start*float(w)/p.length());
            const int step=gridDivision(gridMode,p.meterForBar(bar));
            if(snapEnabled && step>0 && step*float(w)/p.length()>=6.f && x+end*float(w)/p.length()>=clip.getX() && px<clip.getRight()){
                g.setColour(ui::line.withAlpha(.5f));
                for(int tick=start+step;tick<end;tick+=step){
                    const auto line=roundToInt(x+tick*float(w)/p.length());
                    if(line>=clip.getX() && line<clip.getRight())g.drawVerticalLine(line,float(top+titleHeight),float(contentBottom()));
                }
            }
            g.setColour(ui::surface(0xff47494d));g.drawVerticalLine(px,float(top+titleHeight),float(contentBottom()));
            g.setColour(ui::subtle);g.setFont(ui::font(10,true));
            g.drawText(String(bar+1),px+4,top+titleHeight+6,27,19,Justification::centredLeft);
        }
        if(showMarkers){
            g.setFont(ui::font(10.5f));
            for(auto mark:timeMarks(p,-1)){
                if(dragPattern==id && dragMarker && mark.kind==dragMarker->kind && mark.tick==dragMarker->tick)mark.tick=markerDraftTick;
                const auto bounds=markerBounds(mark,roundToInt(xAt(id,mark.tick)),top+markerTop,x+w);
                const auto colour=ui::tone(markerColour(mark.kind),ui::panel,5.2f);
                g.setColour(colour.withAlpha(.38f));g.drawVerticalLine(bounds.getX(),float(bounds.getY()),float(contentBottom()));
                g.setColour(ui::panel.interpolatedWith(colour,.19f));g.fillRoundedRectangle(bounds.toFloat(),2.f);
                g.setColour(colour);g.drawText(mark.label,bounds.withTrimmedLeft(4).withTrimmedRight(2),Justification::centredLeft,true);
            }
        }
        const auto region=fitLoop(p.overviewLoop,p.length());
        if(chosen && showLoop && region.valid()) {
            const float a=xAt(id,region.start),b=xAt(id,region.end),y=float(top+titleHeight);
            g.setColour(ui::accent.withAlpha(.1f));g.fillRect(a,y,b-a,float(std::max(0,contentBottom()-top-titleHeight)));
            g.setColour(ui::accent);g.fillRect(a,y,b-a,5.f);
            g.fillRect(a,y,2.f,12.f);g.fillRect(b-2,y,2.f,12.f);
        }
        if(playing || (chosen && !isPlaying)){
            const int px=roundToInt(xAt(id,head));
            g.setColour(ui::text.withAlpha(.75f));
            g.drawVerticalLine(px,float(top+titleHeight+5),float(contentBottom()));
        }
    }
};
}
