#include "Roll.h"
#include <numeric>
#include <bit>
#include "RangeEditing.h"
#include "Icons.h"
#include <algorithm>

namespace pp {
using namespace ui;
Roll::Roll() {
    ghostMask.fill(~TrackMask{});setOpaque(true);setWantsKeyboardFocus(true);
    for (auto* bar : {&horizontal,&vertical}) {
        addAndMakeVisible(*bar);
        bar->setAutoHide(false);
        bar->setColour(ScrollBar::thumbColourId,ui::surface(0xff51545b));
        bar->setColour(ScrollBar::trackColourId,panel);
        bar->addListener(this);
    }
}
int Roll::parameterHeight() const {
    return jlimit(90,jmax(90,jmin(410,getHeight()-ruler-footer-95)),preferredParameterHeight);
}
int Roll::keyboardWidth() const {
    const int limit=jlimit(minDrumLabelWidth,maxDrumLabelWidth,getWidth()/3);
    return drumPads?jlimit(minDrumLabelWidth,limit,drumLabelWidth)+28:keys;
}
Rectangle<int> Roll::drumLabelGrip() const {
    return drumPads?Rectangle<int>{keyboardWidth()-30,ruler,5,grid().getHeight()}:Rectangle<int>{};
}
void Roll::resizeDrumLabels(int width) {
    const int limit=jlimit(minDrumLabelWidth,maxDrumLabelWidth,getWidth()/3);
    const int next=jlimit(minDrumLabelWidth,limit,width);
    if(next==drumLabelWidth)return;
    drumLabelWidth=next;
    resized();repaint();
    if(keyboardWidthChanged)keyboardWidthChanged();
}
void Roll::setDrumPads(const std::map<int,std::shared_ptr<Sample>>* pads) {
    if(pads==drumPads)return;
    const auto oldWidth=keyboardWidth();
    drumPads=pads;foldOffset=0;
    if(compactPitches())rebuildFold();
    if(keyboardWidth()!=oldWidth){
        resized();
        if(keyboardWidthChanged)keyboardWidthChanged();
    }
}
void Roll::drumPadsChanged() {
    if(!drumPads || !pattern)return;
    rebuildFold();
    std::erase_if(selection,[this](size_t i){return i>=notes().size() || !visiblePitch(notes()[i].key);});
    initialSelection.clear();setGuide(-1);
    adjustScroll();repaint();
}
Rectangle<int> Roll::grid() const {
    const int left=keyboardWidth();
    return {left,ruler,std::max(1,getWidth()-left-sideGutter),std::max(1,getHeight()-ruler-parameterHeight()-footer)};
}
Rectangle<int> Roll::velocityArea() const {
    const auto area = grid();
    return {keyboardWidth(),area.getBottom()+parameterHeader,area.getWidth(),parameterHeight()-parameterHeader};
}
void Roll::view(Pattern* p, int t, int r, int s, bool keepSelection) {
    ++editGesture;
    const bool changed = p != pattern || lane != t;
    if(changed){stopAudition();mode=Mode::idle;cursor=0;foldOffset=0;envelopeDraft.reset();clearEnvelopeSelection();}
    pattern = p; lane = t; root = r; scale = s;
    hoverNote=-1;hoverHint.clear();
    if(compactPitches())rebuildFold();
    if (changed || !pattern || !keepSelection) { selection.clear(); initialSelection.clear(); }
    else {
        const auto invalid=[this](size_t index){return index>=notes().size() || !visiblePitch(notes()[index].key);};
        std::erase_if(selection,invalid);std::erase_if(initialSelection,invalid);
    }
    if (changed) {
        centrePitch = true;
        centreOnNotes();
    }
    if (autoFit) fit();
    adjustScroll(); repaint();
}
void Roll::centreOnNotes() {
    if (!centrePitch || grid().getHeight()<80) return;
    centrePitch=false;
    if (!pattern || notes().empty()) {
        topKey=76;
        return;
    }
    const auto [a,b]=std::minmax_element(notes().begin(),notes().end(),
        [](const auto& l,const auto& r){return l.key<r.key;});
    topKey=jlimit(0,127,(a->key+b->key)/2 + std::max(4,grid().getHeight()/noteHeight/2));
}
void Roll::playhead(int tick,bool follow) {
    if(follow && mode==Mode::idle && tick>=0 && (xAt(tick)>=grid().getRight()-1 || xAt(tick)<keyboardWidth())) {
        leftTick=std::max(0.f,tick-grid().getWidth()*.20f/pixelsPerTick);
        adjustScroll();
        head=tick;
        repaint();
        return;
    }
    if (head==tick) return;
    const auto redraw=[this](int at) {
        if (at<0) return;
        const int x=roundToInt(xAt(at));
        if(x>=keyboardWidth() && x<grid().getRight()) repaint(x-4,0,9,velocityArea().getBottom());
    };
    redraw(head);
    head=tick;
    redraw(head);
}
void Roll::fitHeight() {
    if(compactPitches()) {
        noteHeight=jlimit(7,40,grid().getHeight()/std::max(1,int(foldedPitches.size())));
        foldOffset=0;adjustScroll();repaint();return;
    }
    if(!pattern || notes().empty()) {noteHeight=20;centrePitch=true;resized();return;}
    auto [low,high]=std::minmax_element(notes().begin(),notes().end(),
        [](const Note& a,const Note& b){return a.key<b.key;});
    noteHeight=jlimit(8,34,grid().getHeight()/std::max(8,high->key-low->key+3));
    topKey=jlimit(0,127,high->key+1);
    adjustScroll();repaint();
}
MusicalScale Roll::scaleFor(int tick,bool display) const {
    if(!pattern)return {root,scale};
    return pattern->scaleAt(lane,tick,display?MusicalScale{root,scale}:MusicalScale{pattern->tonic,pattern->mode});
}
int Roll::scaleKey(int key,int tick) const {
    const auto scale=scaleFor(tick,false);
    for(int distance=0;distance<12;++distance){
        if(key-distance>=0 && inScale(key-distance,scale.tonic,scale.mode))return key-distance;
        if(key+distance<=127 && inScale(key+distance,scale.tonic,scale.mode))return key+distance;
    }
    return key;
}
bool Roll::hasOutOfScaleNotes() const {
    return pattern && std::any_of(notes().begin(),notes().end(),[this](auto n){return scaleKey(n.key,n.tick)!=n.key;});
}
std::optional<MusicalScale> Roll::detectScale() const {
    if(!pattern)return {};
    std::array<double,12> weights{};
    const Note* first=nullptr;
    const Note* last=nullptr;
    for(size_t i=0;i<notes().size();++i){
        const auto& note=notes()[i];
        if(note.muted || (!selection.empty() && !selection.contains(i)))continue;
        weights[size_t(note.key%12)]+=std::sqrt(double(std::max(1,note.length)));
        if(!first || note.tick<first->tick || (note.tick==first->tick && note.key<first->key))first=&note;
        if(!last || note.tick>last->tick || (note.tick==last->tick && note.key<last->key))last=&note;
    }
    if(!first)return {};
    const double total=std::accumulate(weights.begin(),weights.end(),0.);
    MusicalScale best{};
    double bestScore=-1e30;
    for(int mode=0;mode<scaleNames().size();++mode)for(int tonic=0;tonic<12;++tonic){
        double outside=0;
        for(int p=0;p<12;++p)if(!inScale(p,tonic,mode))outside+=weights[size_t(p)];
        const double score=(-4.*outside+.6*weights[size_t(tonic)])/total
            +.10*(first->key%12==tonic)+.15*(last->key%12==tonic)
            -.035*(mode>=4)-.003*(mode==2 || mode==3);
        if(score>bestScore){bestScore=score;best={tonic,mode};}
    }
    return best;
}
Rectangle<int> Roll::zoomGrip(bool vertical) const {
    return {getWidth()-14,ruler+(vertical?0:31),14,29};
}
void Roll::zoom(float ratio) {zoomAt(ratio,grid().getCentreX());}
void Roll::zoomHeight(float ratio) {zoomHeightAt(ratio,grid().getCentreY());}
void Roll::zoomAt(float ratio,int x) {
    const int pivot=jlimit(0,grid().getWidth(),x-keyboardWidth());
    const float time=leftTick+pivot/pixelsPerTick;
    const float minimum=std::max(.01f,grid().getWidth()/float(length()));
    pixelsPerTick=jlimit(minimum,std::max(minimum,12.f),pixelsPerTick*ratio);
    leftTick=time-pivot/pixelsPerTick;
    autoFit=false;
    adjustScroll();repaint();
}
void Roll::zoomHeightAt(float ratio,int y) {
    const float pixel=float(jlimit(0,grid().getHeight(),y-ruler));
    const int previous=noteHeight;
    noteHeight=jlimit(7,65,roundToInt(noteHeight*ratio));
    const auto delta=roundToInt(pixel/previous-pixel/noteHeight);
    if(compactPitches())foldOffset+=delta;else topKey-=delta;
    adjustScroll();repaint();
}
void Roll::finishZoom() {
    auto area=Rectangle<int>(start,endDrag).getIntersection(grid());
    if(area.getWidth()<8 && area.getHeight()<8) {
        zoomAt(zoomOut?.8f:1.3f,start.x);
        return;
    }
    if(area.getWidth()>=8){
        const float time=leftTick+(area.getX()-keyboardWidth())/pixelsPerTick;
        const float ratio=float(grid().getWidth())/area.getWidth();
        if(zoomOut)zoomAt(1.f/ratio,area.getCentreX());
        else{
            zoomAt(ratio,area.getX());
            leftTick=time;
        }
    }
    if(area.getHeight()>=8){
        const int key=keyAt(area.getY());
        const int selectedFold=foldOffset+(area.getY()-ruler)/noteHeight;
        const float ratio=float(grid().getHeight())/area.getHeight();
        if(zoomOut)zoomHeightAt(1.f/ratio,area.getCentreY());
        else{
            zoomHeightAt(ratio,area.getY());
            if(compactPitches())foldOffset=selectedFold;else topKey=key;
        }
    }
    adjustScroll();repaint();
}
void Roll::fit() {
    autoFit = true;
    pixelsPerTick = std::max(.01f, (float)grid().getWidth() / length());
    leftTick = 0;
    adjustScroll(); repaint();
}
void Roll::adjustScroll() {
    leftTick = jlimit(0.f,std::max(0.f,length()-grid().getWidth()/pixelsPerTick),leftTick);
    const int visible = jlimit(1,128,1+grid().getHeight()/noteHeight);
    topKey = jlimit(visible-1,127,topKey);
    if(compactPitches()){
        const int rows=std::max(1,int(foldedPitches.size()));
        foldOffset=jlimit(0,std::max(0,rows-visible),foldOffset);
        vertical.setRangeLimits(0,rows,dontSendNotification);
        vertical.setCurrentRange(foldOffset,std::min(visible,rows),dontSendNotification);
    }else{
        vertical.setRangeLimits(0,128,dontSendNotification);
        vertical.setCurrentRange(127-topKey,visible,dontSendNotification);
    }
    horizontal.setRangeLimits(0,length(),dontSendNotification);
    horizontal.setCurrentRange(leftTick,std::min((float)length(),grid().getWidth()/pixelsPerTick),dontSendNotification);
}
void Roll::scrollBarMoved(ScrollBar* bar, double offset) {
    if(bar==&vertical){
        if(compactPitches())foldOffset=roundToInt(offset);else topKey=127-roundToInt(offset);
    }
    else { leftTick = (float)offset; autoFit = false; }
    repaint();
}
void Roll::resized() {
    centreOnNotes();
    const auto a=grid();
    vertical.setBounds(a.getRight(),a.getY(),sideGutter-14,a.getHeight());
    horizontal.setBounds(keyboardWidth(),getHeight()-footer,a.getWidth(),footer);
    if (autoFit) fit();
    adjustScroll();
}
int Roll::rowForPitch(int key) const {
    if(!compactPitches())return topKey-key;
    const int row=foldedRows[size_t(key)];
    return row<0?-1000:row-foldOffset;
}
Rectangle<float> Roll::block(const Note& n) const {
    return {xAt(n.tick),float(ruler+rowForPitch(n.key)*noteHeight+2),
        std::max(2.f,n.length*pixelsPerTick-1.f),float(noteHeight-3)};
}
std::pair<int,int> Roll::gridAt(int tick) const {
    const auto [origin,meter]=pattern?pattern->meterAt(lane,tick):std::pair{0,Meter{}};
    return {origin,gridDivision(displayMode==Display::steps?stepGrid:gridMode,meter)};
}
int Roll::snappedMarker(int tick) const {
    if(!snapEnabled)return jlimit(0,length()-1,tick);
    const auto [origin,step]=gridAt(tick);
    return jlimit(0,length()-1,alignGrid(tick,origin,step,true));
}
int Roll::tickAt(int x,bool free) const {
    const float t=leftTick+(x-keyboardWidth())/pixelsPerTick;
    const auto [origin,step]=gridAt(jlimit(0,length()-1,int(t)));
    return jlimit(0,length()-1,alignGrid(t,origin,free || !snapEnabled?1:step,false));
}
int Roll::loopTickAt(float x,bool onGrid) const {
    const float raw=leftTick+(x-keyboardWidth())/pixelsPerTick;
    const auto [origin,step]=gridAt(jlimit(0,length()-1,roundToInt(raw)));
    return jlimit(0,length(),alignGrid(raw,origin,onGrid?step:1,true));
}
void Roll::rebuildFold() {
    foldedRows.fill(-1);
    foldedPitches.clear();
    std::array<bool,128> present{};
    if(drumPads){
        for(const auto& [key,sample]:*drumPads)if(sample && isPositiveAndBelow(key,128))present[size_t(key)]=true;
    }else{
        if(pattern)for(const auto& note:notes())present[size_t(note.key)]=true;
        if(generatorPreview)for(const auto& note:*generatorPreview)present[size_t(note.key)]=true;
    }
    for(int key=127;key>=0;--key)if(present[size_t(key)])foldedPitches.push_back(key);
    if(!drumPads && foldedPitches.empty())
        for(int key=72;key>=48;--key)if(inScale(key,root,scale))foldedPitches.push_back(key);
    for(int row=0;row<int(foldedPitches.size());++row)foldedRows[size_t(foldedPitches[size_t(row)])]=row;
}
void Roll::showGeneratorPreview(const Notes* preview) {
    if(!preview && !generatorPreview)return;
    if(preview && !generatorPreview)previewView=PreviewView{topKey,noteHeight,foldOffset};
    generatorPreview=preview;
    if(!preview && previewView){
        topKey=previewView->top;noteHeight=previewView->height;foldOffset=previewView->foldOffset;
        previewView.reset();
    }
    if(compactPitches())rebuildFold();
    if(preview && !preview->empty() && !compactPitches()){
        const auto [low,high]=std::minmax_element(preview->begin(),preview->end(),[](const Note& a,const Note& b){return a.key<b.key;});
        if(high->key>topKey || low->key<topKey-grid().getHeight()/noteHeight+1){
            noteHeight=jlimit(7,previewView->height,grid().getHeight()/jmax(3,high->key-low->key+3));
            topKey=jmin(127,high->key+1);
        }
    }
    adjustScroll();
    repaint(grid());
}
void Roll::setFolded(bool enabled) {
    folded=enabled;foldOffset=0;
    if(compactPitches())rebuildFold();
    adjustScroll();repaint();
}
void Roll::setDisplayScale(MusicalScale display,bool enabled) {
    root=display.tonic;scale=display.mode;highlight=enabled;
    if(folded && !drumPads && pattern && notes().empty()){
        rebuildFold();adjustScroll();
    }
    repaint(grid().withLeft(0));
}
int Roll::keyAt(int y) const {
    const int row=std::max(0,y-ruler)/noteHeight;
    if(compactPitches() && !foldedPitches.empty())
        return foldedPitches[size_t(jlimit(0,int(foldedPitches.size())-1,foldOffset+row))];
    return jlimit(0,127,topKey-row);
}
bool Roll::hasPitchAt(int y) const {
    return !drumPads || (y>=ruler && foldOffset+(y-ruler)/noteHeight<int(foldedPitches.size()));
}
int Roll::draggedPitch(int key,int fromY,int toY) const {
    if(!drumPads)return key+keyAt(toY)-keyAt(fromY);
    const int row=foldedRows[size_t(key)];
    if(row<0 || foldedPitches.empty())return -1;
    const int next=row+foldedRows[size_t(keyAt(toY))]-foldedRows[size_t(keyAt(fromY))];
    return isPositiveAndBelow(next,int(foldedPitches.size()))?foldedPitches[size_t(next)]:-1;
}
void Roll::setGuide(int key) {
    if(guide==key)return;
    const auto redraw=[&](int pitch){
        if(!isPositiveAndBelow(pitch,128))return;
        const int y=ruler+rowForPitch(pitch)*noteHeight;
        const auto row=Rectangle<int>(0,y,grid().getRight(),noteHeight)
            .getIntersection({0,ruler,grid().getRight(),grid().getHeight()});
        if(!row.isEmpty())repaint(row);
    };
    redraw(guide);guide=key;redraw(guide);
}
int Roll::find(Point<int> pos) const {
    if(!pattern || !grid().contains(pos))return -1;
    const auto key=keyAt(pos.y);
    for(size_t i=notes().size();i>0;--i) {
        const auto& note=notes()[i-1];
        if(note.key!=key || note.length<=0)continue;
        const auto rect=block(note);
        if(pos.x>=rect.getX() && pos.x<rect.getRight() && pos.y<rect.getY()+noteHeight-2.f)return int(i)-1;
    }
    return -1;
}
int Roll::findVelocity(Point<int> pos) const {
    if (!pattern) return -1;
    int best = -1;
    float gap = 12.f;
    for (size_t i=0; i<notes().size(); ++i) {
        const auto d = std::abs(xAt(noteParameterTick(notes()[i]))+3-pos.x);
        if (d >= gap) continue;
        best=(int)i; gap=d;
    }
    return best;
}
int Roll::velocityPointAt(Point<int> pos) const {
    const auto laneArea=velocityArea();
    if(!pattern || !laneArea.contains(pos))return -1;
    int nearest=-1;
    float distance=8.f;
    for(size_t i=0;i<notes().size();++i){
        const auto& note=notes()[i];
        if(!visiblePitch(note.key))continue;
        const auto startX=xAt(noteParameterTick(note));
        if(startX<laneArea.getX()-6 || startX>laneArea.getRight())continue;
        const auto x=jmin(float(laneArea.getRight()-3),startX+3);
        if(std::abs(x-pos.x)>=distance)continue;
        const auto y=laneArea.getBottom()-6-noteVelocity(note)/127.f*(laneArea.getHeight()-17);
        const auto gap=pos.toFloat().getDistanceFrom({x,y});
        if(gap<distance){nearest=int(i);distance=gap;}
    }
    return nearest;
}
static String chordName(unsigned pitches,int bass) {
    if(bass>=128)return {};
    if((pitches & (pitches-1))==0)return pitchNames()[bass%12];
    if(std::popcount(pitches)==2){
        StringArray notes;
        for(int pitch=0;pitch<12;++pitch)if(pitches&(1u<<pitch))notes.add(pitchNames()[pitch]);
        return notes.joinIntoString(" + ");
    }
    constexpr unsigned root=1u;
    constexpr auto bit=[](unsigned i){return 1u<<i;};
    const std::pair<unsigned,const char*> chords[]{
        {root|bit(4)|bit(7),""},{root|bit(3)|bit(7),"m"},{root|bit(3)|bit(6),"dim"},
        {root|bit(4)|bit(8),"aug"},{root|bit(2)|bit(7),"sus2"},{root|bit(5)|bit(7),"sus4"},
        {root|bit(4)|bit(7)|bit(10),"7"},{root|bit(4)|bit(7)|bit(11),"maj7"},
        {root|bit(3)|bit(7)|bit(10),"m7"},{root|bit(3)|bit(7)|bit(11),"mMaj7"},
        {root|bit(3)|bit(6)|bit(10),"m7b5"},{root|bit(3)|bit(6)|bit(9),"dim7"},
        {root|bit(4)|bit(7)|bit(9),"6"},{root|bit(3)|bit(7)|bit(9),"m6"}
    };
    for(int i=0;i<12;++i){
        const int pitch=(bass+i)%12;
        const unsigned intervals=((pitches>>pitch)|(pitches<<(12-pitch)))&0xfffu;
        for(const auto& [patternIntervals,suffix]:chords)if(intervals==patternIntervals){
            auto name=pitchNames()[pitch]+suffix;
            if(pitch!=bass%12)name+="/"+pitchNames()[bass%12];
            return name;
        }
    }
    return "No matching chord";
}
static void staffClef(Graphics& g,float x,float middle,float gap,bool treble) {
    Path path;
    if(treble){
        path.startNewSubPath(8,36);
        path.cubicTo(15,36,16,30,13,24);
        path.cubicTo(9,14,9,0,14,-5);
        path.cubicTo(19,0,15,8,10,12);
        path.cubicTo(-2,22,1,29,10,30);
        path.cubicTo(21,31,21,18,12,18);
        path.cubicTo(6,18,6,25,11,26);
    }else{
        path.startNewSubPath(1,19);
        path.cubicTo(18,15,21,0,11,-1);
        path.cubicTo(5,-2,1,2,2,6);
    }
    const float scale=gap*(treble?.088f:.11f);
    path.applyTransform(AffineTransform::scale(scale).translated(x,middle-(treble?gap*1.9f:0.f)));
    g.strokePath(path,PathStrokeType(std::max(1.4f,gap*.19f),PathStrokeType::curved,PathStrokeType::rounded));
    if(treble)g.fillEllipse(x+6.f*scale,middle-gap*1.9f+35.f*scale,4.f*scale,4.f*scale);
    else{
        g.fillEllipse(x,middle+gap*.3f,4.f*scale,4.f*scale);
        for(int sign:{-1,1})g.fillEllipse(x+20.f*scale,middle+sign*gap*.5f-1.5f,3,3);
    }
}

void Roll::paintStaff(Graphics& g) {
    const auto area=grid().withLeft(0);
    Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(area);
    if(area.isEmpty())return;
    const auto paper=staffLight?Colour(0xfff7f6ef):Colour(0xff202831);
    const auto ink=staffLight?Colour(0xff202730):Colour(0xfff0f3f5);
    const auto line=staffLight?Colour(0xff7b858b):Colour(0xff82939f);
    const auto noteColour=staffTint.isTransparent()?ink:ui::tone(staffTint,paper,4.5f);
    g.setColour(paper);g.fillRect(area);
    const int gap=jlimit(4,14,area.getHeight()/18);
    const int treble=area.getCentreY()-gap,bass=area.getCentreY()+gap*6;
    const int x0=area.getX()+8;
    g.setColour(line);
    for(int bottom:{treble,bass})for(int i=0;i<5;++i)
        g.drawHorizontalLine(bottom-i*gap,float(x0),float(area.getRight()));
    const auto dirty=g.getClipBounds();
    const float firstX=float(jmax(keyboardWidth(),dirty.getX()-40));
    const float lastX=float(jmin(area.getRight(),dirty.getRight()+22));
    const int leftBar=pattern->barAt(tickAt(int(firstX),true));
    const int rightBar=pattern->barAt(tickAt(int(lastX),true));
    const auto meter=pattern->meterForBar(leftBar);
    g.setColour(line);
    for(int bar=leftBar;bar<=rightBar;++bar)
        g.drawVerticalLine(roundToInt(xAt(pattern->barTick(bar))),float(treble-4*gap),float(bass));
    g.setColour(ink);
    g.drawVerticalLine(x0,float(treble-gap*4),float(bass));
    for(int bottom:{treble,bass}){
        staffClef(g,float(x0+7),float(bottom-2*gap),float(gap),bottom==treble);
        g.setFont(ui::font(float(gap)*1.2f,true));
        g.drawText(String(meter.numerator),x0+30,bottom-4*gap,28,2*gap,Justification::centred);
        g.drawText(String(meter.denominator),x0+30,bottom-2*gap,28,2*gap,Justification::centred);
    }
    std::map<int,std::pair<unsigned,int>> harmony;
    std::set<int> occupiedBars;
    constexpr std::array<int,12> degree{0,0,1,1,2,3,3,4,4,5,5,6};
    constexpr unsigned accidental=(1u<<1)|(1u<<3)|(1u<<6)|(1u<<8)|(1u<<10);
    for(size_t i=0;i<notes().size();++i){
        const auto& note=notes()[i];
        const float x=xAt(note.tick)+8.f;
        if(x<firstX-12.f || x>=lastX)continue;
        occupiedBars.insert(pattern->barAt(note.tick));
        if(staffNames && !note.muted){
            auto [at,inserted]=harmony.try_emplace(note.tick,std::pair{0u,note.key});
            at->second.first|=1u<<(note.key%12);
            at->second.second=std::min(at->second.second,note.key);
        }
        const int pitch=note.key%12;
        const int diatonic=note.key/12*7+degree[size_t(pitch)];
        const bool high=note.key>=60;
        const auto bottom=high?treble:bass;
        const int position=diatonic-(high?37:25);
        const float y=float(bottom)-position*gap*.5f;
        if(y<area.getY()+2 || y>area.getBottom()-2)continue;
        const auto symbolInk=note.muted?line:selection.contains(i)?(staffLight?Colour(0xff236682):Colour(0xff86caff)):noteColour;
        g.setColour(symbolInk);
        if(position<0 || position>8)for(int ledger=position<0?-2:10;position<0?ledger>=position:ledger<=position;ledger+=position<0?-2:2)
            g.drawLine(x-3.f,float(bottom)-ledger*gap*.5f,x+12.f,float(bottom)-ledger*gap*.5f);
        const float h=std::max(4.f,gap*.7f);
        Rectangle<float> headBounds(x,y-h*.5f,h*1.38f,h);
        if(note.length>=ppq*2){
            g.setColour(paper);g.fillEllipse(headBounds);
            g.setColour(symbolInk);g.drawEllipse(headBounds,1.35f);
        }else g.fillEllipse(headBounds);
        if(note.length<ppq*4){
            const bool down=position>=4;
            const float stem=down?x+1.f:headBounds.getRight()-1.f;
            const float end=y+(down?1.f:-1.f)*gap*2.65f;
            g.drawLine(stem,y,stem,end,1.25f);
            const auto flags=note.length<=ppq/8?3:note.length<=ppq/4?2:note.length<=ppq/2?1:0;
            for(int n=0;n<flags;++n){
                const auto top=end+(down?-1.f:1.f)*n*gap*.54f;
                const float direction=down?-1.f:1.f;
                Path flag;
                flag.startNewSubPath(stem,top);
                flag.quadraticTo(stem+gap*.95f,top+direction*gap*.7f,stem+gap*.42f,top+direction*gap*1.33f);
                g.strokePath(flag,PathStrokeType(1.6f));
            }
        }
        if(accidental&(1u<<pitch)){
            g.setFont(ui::font(float(gap)+2,true));
            g.drawText("#",int(x)-10,int(y)-8,10,16,Justification::centred);
        }
        if(note.length==ppq*3/4 || note.length==ppq*3/2 || note.length==ppq*3)
            g.fillEllipse(headBounds.getRight()+3,y-1.5f,3,3);
    }
    for(int bar=leftBar;bar<=rightBar;++bar){
        const int x=roundToInt(xAt(pattern->barTick(bar)));
        if(!occupiedBars.contains(bar)){
            const float rest=(x+xAt(pattern->barTick(bar+1)))*.5f;
            g.setColour(ink);
            for(int bottom:{treble,bass})g.fillRect(rest-4,bottom-gap*3.f,8.f,gap*.46f);
        }
    }
    if(staffNames){
        const int y=std::max(area.getY()+2,treble-6*gap-5);
        g.setFont(ui::font(14,true));g.setColour(ink);
        float previous=-100.f;
        for(const auto& [tick,voicing]:harmony){
            const float x=xAt(tick)+6.f;
            if(x<previous+4.f)continue;
            const auto [mask,bottom]=voicing;
            const auto name=std::popcount(mask)==1?noteName(bottom):chordName(mask,bottom);
            if(name=="No matching chord")continue;
            const int width=GlyphArrangement::getStringWidthInt(g.getCurrentFont(),name)+4;
            g.drawText(name,int(x),y,width,19,Justification::centredLeft);
            previous=x+width;
        }
    }
    if(head>=0){
        g.setColour(staffLight?Colour(0xff247687):Colour(0xff7ce4bc));
        g.drawVerticalLine(roundToInt(xAt(head)),float(area.getY()),float(area.getBottom()));
    }
}

void Roll::paintSteps(Graphics& g) {
    const auto area=grid().withLeft(0);
    Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(area);
    g.setColour(Colour(0xff171e28));g.fillRect(area);
    if(!drumPads || foldedPitches.empty()){
        g.setFont(ui::font(13));g.setColour(ui::subtle);
        g.drawText("Load a sample on a Drum Rack pad to programme steps.",area.reduced(10),Justification::centred);
        return;
    }
    const auto clip=g.getClipBounds();
    const int left=tickAt(clip.getX()-4,true),right=tickAt(clip.getRight()+4,true);
    struct Step {int tick,end,index;};
    std::vector<Step> cells;
    for(int bar=pattern->barAt(left);bar<pattern->bars && pattern->barTick(bar)<=right;++bar){
        const int begin=pattern->barTick(bar),end=pattern->barTick(bar+1);
        const int step=gridDivision(stepGrid,pattern->meterForBar(bar));
        for(int tick=begin+std::max(0,(left-begin)/step)*step;tick<end && tick<=right;tick+=step)
            cells.push_back({tick,std::min(end,tick+step), (tick-begin)/step});
    }
    std::map<std::pair<int,int>,int> hits;
    for(const auto& note:notes())if(note.tick>=left-ppq && note.tick<=right){
        const auto [origin,step]=gridAt(note.tick);
        const auto tick=alignGrid(note.tick,origin,step,false);
        const auto key=std::pair{note.key,tick};
        const int value=note.muted?-1:note.velocity;
        if(const auto old=hits.find(key);old!=hits.end())old->second=std::max(value,old->second);
        else hits.emplace(key,value);
    }
    for(const auto key:foldedPitches){
        const int row=rowForPitch(key);
        const int y=ruler+row*noteHeight;
        if(row<0 || y>=area.getBottom() || y+noteHeight<=clip.getY() || y>=clip.getBottom())continue;
        g.setColour(row%2?Colour(0xff293641):Colour(0xff303e4b));
        auto label=Rectangle<int>(0,y+1,keyboardWidth()-2,noteHeight-2);
        g.fillRoundedRectangle(label.toFloat(),3.f);
        g.setColour(Colour(0xffd5e3ec));g.setFont(ui::font(10,true));
        g.drawText(noteName(key)+"  "+drumPads->at(key)->name,label.reduced(6,0),Justification::centredLeft,true);
        for(const auto& cell:cells){
            const float x=xAt(cell.tick),width=xAt(cell.end)-x;
            if(width<=2.f)continue;
            const Rectangle<float> bounds(x+1.f,float(y+1),width-2.f,float(noteHeight-2));
            const auto found=hits.find({key,cell.tick});
            const auto base=(cell.index/4)%2?Colour(0xff26333e):Colour(0xff334554);
            g.setColour(base);g.fillRoundedRectangle(bounds,2.5f);
            if(cell.index%4==0){
                g.setColour(Colour(0xff617b90));
                g.drawVerticalLine(roundToInt(x),float(y+2),float(y+noteHeight-2));
            }
            if(found!=hits.end()){
                const float height=bounds.getHeight()*jlimit(.28f,1.f,found->second/127.f);
                g.setColour(found->second<0?Colour(0xff758093):Colour(0xff80dfbf));
                g.fillRoundedRectangle(bounds.withY(bounds.getBottom()-height).withHeight(height).reduced(1.f),2.f);
            }
        }
    }
    if(head>=0){
        const float x=xAt(head);
        g.setColour(Colour(0xffbbf9df));g.fillRect(x,float(area.getY()),1.5f,float(area.getHeight()));
    }
}
void Roll::paint(Graphics& g) {
    g.fillAll(ui::surface(0xff191a1d));
    const auto a=grid(), v=velocityArea();
    const auto rollColour=noteTint;
    g.setColour(panel); g.fillRect(0,0,getWidth(),ruler);
    g.setColour(ui::surface(0xff191a1d));g.fillRect(0,ruler,keyboardWidth(),a.getHeight());
    const auto visibleScale=scaleFor(int(leftTick),true);
    const auto dirty=g.getClipBounds();
    std::vector<std::pair<int,MusicalScale>> regions{{0,scaleFor(0,true)}};
    if(pattern && highlight)
        for(const auto& change:pattern->editorTimelines[size_t(lane)].scales)
            if(change.first>0 && change.first<length())regions.push_back(change);
    for(int y=ruler+std::max(0,(dirty.getY()-ruler)/noteHeight)*noteHeight;
        y<std::min(a.getBottom(),dirty.getBottom());y+=noteHeight){
        const int row=(y-ruler)/noteHeight;
        if(compactPitches() && foldOffset+row>=int(foldedPitches.size()))break;
        if(!compactPitches() && row>topKey)break;
        const int key=keyAt(y);
        const bool black=(0b010101001010 & (1 << (key%12))) != 0;
        const int h=std::min(noteHeight,a.getBottom()-y);
        g.setColour(ui::surface(black?(highContrast?0xff202124:0xff25262a):(highContrast?0xff333439:0xff292a2e)));
        g.fillRect(keyboardWidth(),y,a.getWidth(),h);
        if(highlight)for(size_t i=0;i<regions.size();++i) {
            const auto [left,scale]=regions[i];
            if(!inScale(key,scale.tonic,scale.mode))continue;
            const int right=i+1==regions.size()?length():regions[i+1].first;
            const float x0=std::max(float(keyboardWidth()),xAt(left)),x1=std::min(float(a.getRight()),xAt(right));
            if(x1<=x0)continue;
            g.setColour(ui::lightTheme?Colour(0xffc1b6d5):Colour(highContrast?0xff403c53:0xff353142));
            g.fillRect(x0,float(y),x1-x0,float(h));
        }
        if(showGrid) {
            const auto base=highlight?ui::surface(0xff3c3847):ui::surface(0xff323337);
            const bool adjacentWhite=!compactPitches() && (key%12==11 || key%12==4);
            g.setColour(ui::lightTheme?line.withAlpha(highlight && adjacentWhite?.9f:.55f):highlight && adjacentWhite?base.interpolatedWith(Colour(0xff686374),.38f):base);
            g.drawHorizontalLine(y,float(keyboardWidth()),float(a.getRight()));
        }
        if(dirty.getX()>=keyboardWidth())continue;
        const bool rootRow=highlight && visibleScale.tonic==key%12;
        const bool preview=std::find(previewKeys.begin(),previewKeys.end(),key)!=previewKeys.end();
        const auto keyColour=preview?rollColour:Colour(rootRow?(black?0xff7256a9:0xffcbb7f5)
            :black?0xff272a34:0xffe4e6eb);
        const auto colour=guide==key?keyColour.contrasting(.09f):keyColour;
        if(drumPads){
            const auto pad=drumPads->find(key);
            g.setColour(colour);g.fillRoundedRectangle(float(keyboardWidth()-23),float(y),20.f,float(std::max(1,h-1)),2.f);
            if(pad!=drumPads->end()){
                g.setColour(panel);g.fillRect(0,y,keyboardWidth()-26,std::max(1,h-1));
                g.setColour(text);g.setFont(font(10.5f,true));
                g.drawText(pad->second->name,3,y,keyboardWidth()-29,h,Justification::centredLeft,true);
            }
        }else{
            g.setColour(colour);g.fillRoundedRectangle(8.f,float(y),float(keyboardWidth()-11),float(std::max(1,h-1)),2.f);
            if(showNames || folded || key%12==0 || rootRow || guide==key){
                g.setFont(font(11.f,true));
                g.setColour(black && !preview?Colours::white:Colour(0xff27272c));
                g.drawText(noteName(key),10,y,keyboardWidth()-16,h,Justification::centredRight,true);
            }
        }
    }
    g.setColour(ui::surface(0xff24262a));g.fillRect(parameterBounds());
    if(drumPads){
        const auto grip=drumLabelGrip();
        g.setColour(line);
        g.fillRect(grip);
        g.setColour(subtle.withAlpha(.7f));
        g.fillRoundedRectangle(grip.withSizeKeepingCentre(2,std::min(24,grip.getHeight())).toFloat(),1.f);
    }
    g.setColour(panel);g.fillRect(0,a.getBottom(),keyboardWidth(),getHeight()-a.getBottom());
    g.setColour(line);g.drawHorizontalLine(a.getBottom(),0.f,float(getWidth()));
    {
        Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(keyboardWidth(),0,a.getWidth(),v.getBottom());
        const int firstTick=jmax(0,int(leftTick+(dirty.getX()-keyboardWidth()-36)/pixelsPerTick));
        const int lastTick=std::min(length(),roundToInt(leftTick+(std::min(dirty.getRight(),a.getRight())-keyboardWidth()+1)/pixelsPerTick)+1);
        int pos=0,bar=1;
        const auto nextGridLines=[&](int until,Meter meter) {
            const int full=meter.measure(),beat=meter.beat(),minor=gridDivision(gridMode,meter);
            const auto draw=[&](int step,Colour colour,float start) {
                const int first=std::max(pos,alignGrid(firstTick,pos,step,false));
                g.setColour(colour);
                for(int i=first;i<until && i<=lastTick;i+=step) {
                    const auto x=roundToInt(xAt(i));
                    g.drawVerticalLine(x,start,float(a.getBottom()));
                    g.drawVerticalLine(x,float(v.getY()),float(v.getBottom()));
                }
            };
            if(showGrid && minor*pixelsPerTick>=8)draw(minor,ui::surface(0xff37383c),float(ruler));
            if(showGrid && beat*pixelsPerTick>=10)draw(beat,ui::surface(0xff474850),float(ruler));
            for(int i=std::max(pos,alignGrid(firstTick,pos,full,false));i<until && i<=lastTick;i+=full){
                const int x=roundToInt(xAt(i));
                g.setColour(ui::surface(0xff595b65));g.drawVerticalLine(x,7.f,float(a.getBottom()));
                g.setColour(ui::surface(0xff4f515a));g.drawVerticalLine(x,float(v.getY()),float(v.getBottom()));
                g.setColour(text);g.setFont(font(12,true));
                g.drawText(String(bar+(i-pos)/full),x+4,7,31,17,Justification::centredLeft);
            }
            bar+=(until-pos+full-1)/full;
        };
        auto meter=pattern?pattern->meter():Meter{};
        if(pattern)for(auto [at,next]:pattern->meterChanges(lane)) {
            if(at>length() || pos>lastTick)break;
            if(at>pos)nextGridLines(at,meter);
            pos=at;meter=next;
        }
        if(pos<=lastTick)nextGridLines(length(),meter);
    }
    if (pattern && showMarkers) {
        Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(keyboardWidth(),0,a.getWidth(),a.getBottom());
        g.setFont(font(10.5f));
        for(auto flag:timeMarks(*pattern,lane)){
            if(dragMarker && flag.kind==dragMarker->kind && flag.tick==dragMarker->tick && flag.lane==dragMarker->lane)
                flag.tick=markerDraftTick;
            const int x=roundToInt(xAt(flag.tick));
            if(x>=a.getRight() || x+115<dirty.getX() || x>dirty.getRight())continue;
            const auto mark=markerBounds(flag,x,19,a.getRight());
            const auto colour=ui::tone(markerColour(flag.kind),ui::panel,5.2f);
            g.setColour(colour.withAlpha(.33f));
            g.drawVerticalLine(x,float(mark.getY()),float(a.getBottom()));
            g.setColour(panel.interpolatedWith(colour,.18f));g.fillRoundedRectangle(mark.toFloat(),2.f);
            g.setColour(colour);g.drawText(flag.label,mark.withTrimmedLeft(4).withTrimmedRight(2),Justification::centredLeft,true);
        }
    }
    if(pattern && pattern->rollLoopEnabled && pattern->loop.valid()){
        Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(keyboardWidth(),0,a.getWidth(),a.getBottom());
        const float from=xAt(pattern->loop.start),to=xAt(pattern->loop.end);
        g.setColour(accent.withAlpha(.07f));g.fillRect(from,0.f,to-from,float(a.getBottom()));
        g.setColour(accent);g.fillRect(from,0.f,to-from,5.f);
        g.fillRect(from,0.f,2.f,12.f);g.fillRect(to-2.f,0.f,2.f,12.f);
    }
    // Draw the playhead and the keyboard edge before the notes.
    if(head>=0){
        const int x=roundToInt(xAt(head));
        if(x>=keyboardWidth() && x<a.getRight()){
            g.setColour(Colour(0xffeff6ff));
            g.fillRect(float(x),5.f,1.5f,float(v.getBottom()-5));
            g.fillRect(std::max(keyboardWidth(),x-3),3,std::min(7,x+4-keyboardWidth()),5);
        }
    }
    g.setColour(line);g.drawVerticalLine(keyboardWidth()-1,0.f,float(v.getBottom()));
    g.setColour(ui::surface(0xff26282d));
    g.fillRect(0,a.getBottom(),getWidth(),parameterHeader-1);
    const auto labels=[&]{
        switch(target.builtin){
            case 0: return StringArray{"1","64","127"};
            case 1: return StringArray{"-8192","0","+8191"};
            case 2: return StringArray{"L","C","R"};
            case 3: return StringArray{"-24 dB","0 dB","+24 dB"};
            case 4: return parameterLabels;
            case 5: return StringArray{"0","64","127"};
            default:return StringArray{};
        }
    }();
    g.setFont(font(12.f));
    for(int i=0;i<labels.size();++i){
        const int y=roundToInt(envelopeY(i*double(envelopeValueMax)/jmax(1,labels.size()-1)));
        g.setColour(ui::surface(0xff3b3d44));g.drawHorizontalLine(y,float(keyboardWidth()),float(v.getRight()));
        g.setColour(subtle);
        g.drawText(labels[i].replaceCharacter(0x2212,'-'),5,y-7,keyboardWidth()-12,14,Justification::centredRight,true);
    }
    if(target.builtin<0){
        g.setColour(subtle);
        g.drawText("Choose a plug-in parameter or use Last Tweak.",v.reduced(14,0),Justification::centredLeft);
    }
    if(pattern && displayMode==Display::staff)paintStaff(g);
    if(pattern && displayMode==Display::steps)paintSteps(g);
    if (pattern) {
        const auto noteClip=a.getIntersection(dirty).toFloat();
        if(!noteClip.isEmpty() && displayMode==Display::piano){
            Graphics::ScopedSaveState clip(g);
            g.reduceClipRegion(a);
            if (ghost) {
                g.setColour(Colour(0xff8891a3).withAlpha(.38f));
                for (int i=0;i<tracks;++i) {
                    if (i==lane || !(ghostMask[size_t(lane)] & (TrackMask{1}<<i))) continue;
                    for (const auto& n : pattern->lanes[size_t(i)]) {
                        const auto rect = block(n);
                        if (rect.intersects(noteClip)) g.fillRoundedRectangle(rect,3.f);
                    }
                }
            }
            if(generatorPreview){
                g.setColour(Colour(0xff9fa6b4).withAlpha(.28f));
                for(const auto& n:notes()){
                    const auto rect=block(n);
                    if(rect.intersects(noteClip))g.drawRoundedRectangle(rect,3.f,1.f);
                }
            }
            size_t i=0;
            const auto& visible=generatorPreview?*generatorPreview:notes();
            for (const auto& n : visible) {
                const auto rect=block(n);
                const auto index=i++;
                if(n.length<=0 || !rect.intersects(noteClip))continue;
                const bool selected=!generatorPreview && selection.contains(index);
                auto fill=n.muted?Colour(0xffb3b7be):generatorPreview?Colour(0xff80cbaf):selected?Colour(0xffffdf8c):rollColour;
                if(!selected && !n.muted && !generatorPreview)fill=ui::tone(fill,ui::surface(0xff292a2e),3.f);
                g.setColour(fill); g.fillRoundedRectangle(rect,3.f);
                const auto ink=ui::inkOn(fill);
                g.setColour(ui::lightTheme?(selected?text:fill.darker(.65f)):selected?text:rollColour.brighter(.16f));
                g.drawRoundedRectangle(rect,3.f,selected?(ui::lightTheme?1.8f:1.3f):.65f);
                if (rect.getWidth()>27.f && tool!=notePitchTool) {
                    g.setColour(ink);g.setFont(font(10.5f,true));
                    g.drawText(noteName(n.key),rect.reduced(8,0),Justification::centredLeft,false);
                }
                if(rect.getWidth()>17.f && rect.getHeight()>8.f && (selected || guide==n.key)){
                    g.setColour(ink.withAlpha(.45f));
                    for(float x:{rect.getX()+4.f,rect.getRight()-4.f})
                        g.drawVerticalLine(roundToInt(x),rect.getY()+3.f,rect.getBottom()-3.f);
                }
            }
            if(tool==notePitchTool && !generatorPreview)drawNotePitch(g,a.getIntersection(dirty));
            for(const auto& note:recordingPreview){
                auto rect=block(note);
                if(!rect.intersects(noteClip))continue;
                g.setColour(Colour(0xffbe665f));g.fillRoundedRectangle(rect,3.f);
                g.setColour(Colour(0xfff4c5b7));g.drawRoundedRectangle(rect,3.f,1.f);
                if(rect.getWidth()>28){g.setColour(ui::inkOn(Colour(0xffbe665f)));g.setFont(font(10.5f,true));g.drawText(noteName(note.key),rect.reduced(5,0),Justification::centredLeft);}
            }
        }
        if(dirty.intersects(v)){
            Graphics::ScopedSaveState clip(g);
            g.reduceClipRegion(v);
            if(envelopeArea.valid()){
                const auto first=xAt(envelopeArea.start),last=xAt(envelopeArea.end);
                g.setColour(accent.withAlpha(.16f));
                g.fillRect(first,float(v.getY()),last-first,float(v.getHeight()));
                g.setColour(accent.withAlpha(.74f));
                g.drawVerticalLine(roundToInt(first),float(v.getY()),float(v.getBottom()));
                g.drawVerticalLine(roundToInt(last),float(v.getY()),float(v.getBottom()));
            }
            if(ghostParameter){
                g.setColour(Colour(0xff9a7fcb).withAlpha(.55f));
                if(hasEnvelope()){
                    if(!ghostEnvelope.points.empty())drawEnvelope(g,ghostEnvelope.view(),Colour(0xffa58acb).withAlpha(.55f),true);
                }else if(hasVelocityLane())for(const auto& n:ghostTake){
                    if(!visiblePitch(n.key))continue;
                    const auto x=xAt(noteParameterTick(n));
                    if(x<dirty.getX()-2 || x>dirty.getRight())continue;
                    const auto h=noteVelocity(n)/127.f*(v.getHeight()-17);
                    g.fillRect(x,v.getBottom()-6-h,2.f,h);
                }
            }
            if(hasEnvelope()){
                const auto colour=ui::tone(Colour(0xff48cf66),ui::surface(0xff191a1d),3.f);
                if(envelopeDraft)drawEnvelope(g,envelopeDraft->view(),colour,false);
                else drawEnvelope(g,pattern->viewEnvelope(lane,target),colour,false);
            }else if(hasVelocityLane())for (size_t i=0;i<notes().size();++i) {
                const auto& n=notes()[i];
                if(!visiblePitch(n.key))continue;
                const auto x=jmin(float(v.getRight()-3),xAt(noteParameterTick(n))+3.f);
                if(noteParameterTick(n)>leftTick+v.getWidth()/pixelsPerTick)continue;
                if(x<jmax(v.getX(),dirty.getX())-4 || x>jmin(v.getRight(),dirty.getRight())+4)continue;
                const float h = noteVelocity(n) / 127.f * (v.getHeight()-17);
                const float y = v.getBottom()-6-h;
                g.setColour(rollColour.withAlpha(selection.contains(i)?1.f:.57f));
                g.fillRoundedRectangle(x-1,y,3,h,1.f);
                g.fillEllipse(x-2.6f,y-2.6f,6.f,6.f);
            }
            if(dragParameterText.isNotEmpty()){
                g.setFont(font(12,true));
                const int w=jlimit(45,v.getWidth(),GlyphArrangement::getStringWidthInt(g.getCurrentFont(),dragParameterText)+18);
                const Rectangle<int> rect(jlimit(v.getX(),v.getRight()-w,dragParameterAt.x+11),
                    jlimit(v.getY(),std::max(v.getY(),v.getBottom()-22),dragParameterAt.y-26),w,22);
                g.setColour(ui::surface(0xff111316));g.fillRoundedRectangle(rect.toFloat(),4.f);
                g.setColour(text);g.drawText(dragParameterText,rect,Justification::centred,true);
            }
        }
    }
    if(mode==Mode::marquee){
        const auto box=Rectangle<int>(start,endDrag).getIntersection(v).toFloat();
        g.setColour(accent.withAlpha(.13f));g.fillRect(box);
        g.setColour(accent.withAlpha(.8f));g.drawRect(box);
    }
    if(frozen) {
        g.setColour(Colour(0x305da6eb));
        g.fillRect(a);
        g.fillRect(v);
    }
    for(bool verticalGrip:{true,false}) {
        const auto grip=zoomGrip(verticalGrip);
        g.setColour(ui::surface(0xff34373d));g.fillRoundedRectangle(grip.toFloat().reduced(1.f),2.f);
        drawIcon(g,verticalGrip?"Zoom height":"Zoom width",grip.withSizeKeepingCentre(12,12).toFloat(),subtle);
    }
    if(mode==Mode::slice){
        Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(a);
        g.setColour(Colour(0xffffce7f));
        g.drawLine(Line<float>(start.toFloat(),endDrag.toFloat()),1.5f);
    }
    if (mode==Mode::select || mode==Mode::zoomBox) {
        const auto extent = Rectangle<int>(start,endDrag).getIntersection(a).toFloat();
        g.setColour(rollColour.withAlpha(.18f)); g.fillRect(extent);
        g.setColour(rollColour.withAlpha(.7f)); g.drawRect(extent,1.f);
    }
}
namespace {
const MouseCursor& zoomCursor(bool out) {
    const auto make=[](bool minus){
        Image image(Image::ARGB,24,24,true);
        Graphics g(image);
        g.setColour(Colours::black);g.drawEllipse(2,2,13,13,3);g.drawLine(13,13,20,20,4);
        g.setColour(Colours::white);g.drawEllipse(2,2,13,13,1.3f);g.drawLine(13,13,20,20,1.8f);
        g.drawLine(5,8,12,8,1.3f);
        if(!minus)g.drawLine(8.5f,4.5f,8.5f,11.5f,1.3f);
        return MouseCursor(image,8,8);
    };
    static const auto in=make(false);
    static const auto away=make(true);
    return out?away:in;
}
const MouseCursor& parameterCursor(bool erase) {
    const auto make=[](bool eraser,Colour ink){
        Image image(Image::ARGB,18,18,true);
        Graphics g(image);
        const String icon=eraser?"Erase":"Draw";
        const Rectangle<float> bounds{1,1,16,16};
        if(!eraser)for(const auto offset:{Point<float>{1,0},{-1,0},{0,1},{0,-1}})
            drawIcon(g,icon,bounds.translated(offset.x,offset.y),Colours::black);
        drawIcon(g,icon,bounds,ink,eraser);
        return eraser?MouseCursor(image,7,14):MouseCursor(image,4,15);
    };
    static const auto pencil=make(false,Colours::white);
    static const auto lightEraser=make(true,Colour(0xff17221c));
    static const auto darkEraser=make(true,Colour(0xfff0f4f2));
    return erase?(ui::lightTheme?lightEraser:darkEraser):pencil;
}
}
void Roll::stopAudition() {
    if(audition)for(int k:previewKeys)audition(k,0,false);
    previewKeys.clear();previewed=-1;
}
void Roll::listen(int key) {
    if(!notePreviewEnabled)key=-1;
    if(key==previewed)return;
    stopAudition();
    previewed=key;
    if(key>=0 && audition){previewKeys.push_back(key);audition(key,96,true);}
    repaint();
}
void Roll::auditionAt(int index,int tick) {
    if(!audition || (index<0 && !generatorPreview)){stopAudition();return;}
    std::vector<int> sounding;
    std::array<int,128> velocities{};
    for(const auto& n:generatorPreview?*generatorPreview:notes())
        if(!n.muted && n.tick<=tick && n.tick+n.length>tick && velocities[size_t(n.key)]==0){
            sounding.push_back(n.key);velocities[size_t(n.key)]=n.velocity;
        }
    for(int key:previewKeys)if(velocities[size_t(key)]==0)audition(key,0,false);
    for(int key:sounding)if(std::find(previewKeys.begin(),previewKeys.end(),key)==previewKeys.end())
        audition(key,velocities[size_t(key)],true);
    previewKeys=std::move(sounding);
    repaint();
}
Roll::Mode Roll::noteEdge(const Note& note,int x) const {
    const auto box=block(note);
    if(box.getWidth()<8.f)return Mode::move;
    const float margin=std::min(8.f,box.getWidth()*.28f);
    if(x<box.getX()+margin)return Mode::lengthLeft;
    if(x>=box.getRight()-margin)return Mode::length;
    return Mode::move;
}
std::optional<TimeMark> Roll::markerAt(Point<int> pos) const {
    if(!pattern || !showMarkers || pos.y<19 || pos.y>=ruler || pos.x<keyboardWidth() || pos.x>=grid().getRight())return {};
    return hitTimeMark(*pattern,lane,pos,19,grid().getRight(),[this](int at){return xAt(at);});
}
LoopHandle Roll::loopHandleFor(Point<int> pos) const {
    if(!pattern || !pattern->rollLoopEnabled || !pattern->loop.valid() || pos.x<keyboardWidth() || pos.x>=grid().getRight())
        return LoopHandle::none;
    return loopHandleAt(pos,0,xAt(pattern->loop.start),xAt(pattern->loop.end));
}
void Roll::updateCursor(Point<int> pos,const ModifierKeys& mods,int activeNote) {
    if(mode==Mode::hand){setMouseCursor(MouseCursor::DraggingHandCursor);return;}
    if(tool==noteEraserTool && grid().contains(pos)){
        setMouseCursor(parameterCursor(true));return;
    }
    if(mode==Mode::point || mode==Mode::segment || mode==Mode::bend
        || (mode==Mode::velocity && grabbedVelocity>=0))return;
    if(pattern && !readOnly && target.builtin>=0 && velocityArea().contains(pos)){
        const bool canGrab=parameterTool!=ParameterTool::erase
            && !(parameterTool==ParameterTool::pencil && mods.isAltDown());
        const bool onPoint=canGrab && (hasEnvelope()?pointAt(pos,pattern->viewEnvelope(lane,target))>=0:
            velocityPointAt(pos)>=0);
        if(onPoint)setMouseCursor(MouseCursor::DraggingHandCursor);
        else if(parameterTool==ParameterTool::select)setMouseCursor(MouseCursor::NormalCursor);
        else setMouseCursor(parameterCursor(parameterTool==ParameterTool::erase));
        return;
    }
    if(mode==Mode::resizeDrumLabels || drumLabelGrip().contains(pos)){setMouseCursor(MouseCursor::LeftRightResizeCursor);return;}
    if(zoomGrip(true).contains(pos)){setMouseCursor(MouseCursor::UpDownResizeCursor);return;}
    if(zoomGrip(false).contains(pos)){setMouseCursor(MouseCursor::LeftRightResizeCursor);return;}
    const auto loopGrip=loopHandleFor(pos);
    if(loopGrip==LoopHandle::left || loopGrip==LoopHandle::right){setMouseCursor(MouseCursor::LeftRightResizeCursor);return;}
    if(pos.y<ruler && pos.x>=keyboardWidth() && pos.x<grid().getRight()){setMouseCursor(MouseCursor::DraggingHandCursor);return;}
    if(tool==notePitchTool && pattern && grid().contains(pos)){
        const int note=readOnly?-1:pitchNoteAt(pos);
        setMouseCursor(note<0?MouseCursor::NormalCursor:pitchPointAt(notes()[size_t(note)],pos)>=0?
            MouseCursor::DraggingHandCursor:MouseCursor::CrosshairCursor);
        return;
    }
    if(tool==4 && grid().contains(pos)){setMouseCursor(zoomCursor(zoomOutTool!=mods.isCommandDown()));return;}
    const int idx=tool<=1 && !readOnly && !mods.isCommandDown()
        ? (activeNote==-2?find(pos):activeNote) : -1;
    const bool edge=idx>=0
        && noteEdge(notes()[size_t(idx)],pos.x)!=Mode::move;
    setMouseCursor(edge?MouseCursor::LeftRightResizeCursor:MouseCursor::NormalCursor);
}
void Roll::modifierKeysChanged(const ModifierKeys& mods) {
    if(mode==Mode::zoomBox){zoomOut=zoomOutTool!=mods.isCommandDown();setMouseCursor(zoomCursor(zoomOut));}
    else updateCursor(getMouseXYRelative(),mods);
}
void Roll::mouseMove(const MouseEvent& e) {
    const auto pos=e.getPosition();
    const auto area=grid();
    const bool onKeys=pos.y>=ruler && pos.y<area.getBottom() && pos.x<area.getRight();
    setGuide(onKeys && hasPitchAt(pos.y)?keyAt(pos.y):-1);
    const int hit=find(pos);
    String hint;
    if(zoomGrip(true).contains(pos))hint="Drag to zoom pitch. Double-click to fit height.";
    else if(zoomGrip(false).contains(pos))hint="Drag to zoom time. Double-click to fit width.";
    else if(velocityArea().contains(pos)){
        if(parameterTool==ParameterTool::erase)hint="Sweep over points to erase them";
        else if(parameterTool==ParameterTool::pencil)hint="Click to place one point. Drag a dot to move it. Alt-drag to draw.";
        else hint="Drag points. Ctrl-drag selects a time range. Alt-drag bends a segment.";
    }else if(hit>=0 && hit!=hoverNote){
        const auto& note=notes()[size_t(hit)];
        hint=noteName(note.key)+"  /  Velocity "+String(note.velocity);

    }
    if(drumPads && hasPitchAt(pos.y) && pos.x<keyboardWidth() && pos.y>=ruler && pos.y<grid().getBottom())
        if(auto it=drumPads->find(keyAt(pos.y));it!=drumPads->end())hint=it->second->name;
    if(hint.isNotEmpty() && hint!=hoverHint && onHint){hoverHint=hint;onHint(hint);}
    else if(hint.isEmpty() && hit<0)hoverHint.clear();
    hoverNote=hit;
    updateCursor(pos,e.mods,hit);
}
void Roll::mouseExit(const MouseEvent&) {
    setGuide(-1);hoverNote=-1;hoverHint.clear();
}
void Roll::mouseDown(const MouseEvent& e) {
    ++editGesture;
    if(!pattern)return;
    grabKeyboardFocus();
    start=endDrag=e.getPosition();
    lastNoteDrag.reset();
    grabbedVelocity=-1;
    const auto pos=start;
    mode=Mode::idle;justAdded=false;
    dragMarker.reset();
    dragParameterText.clear();
    if(e.mods.isMiddleButtonDown()){
        mode=Mode::hand;dragLeft=leftTick;dragTop=topKey;dragFold=foldOffset;autoFit=false;
        setMouseCursor(MouseCursor::DraggingHandCursor);
        return;
    }
    if(e.mods.isLeftButtonDown() && (zoomGrip(true).contains(pos) || zoomGrip(false).contains(pos))) {
        const bool vertical=zoomGrip(true).contains(pos);
        if(e.getNumberOfClicks()==2){
            if(vertical)fitHeight();else fit();
            return;
        }
        mode=vertical?Mode::zoomHeight:Mode::zoomWidth;
        dragPixels=pixelsPerTick;dragLeft=leftTick;dragTop=topKey;dragHeight=noteHeight;dragFold=foldOffset;
        return;
    }
    if(e.mods.isLeftButtonDown() && drumLabelGrip().contains(pos)){
        mode=Mode::resizeDrumLabels;drumLabelDragStart=keyboardWidth()-28;
        setMouseCursor(MouseCursor::LeftRightResizeCursor);
        return;
    }
    if(displayMode==Display::staff && grid().withLeft(0).contains(pos))return;
    if(e.y>=ruler && e.y<grid().getBottom() && e.x<keyboardWidth()){
        if(!hasPitchAt(e.y))return;
        const int pitch=keyAt(e.y);
        if(e.mods.isPopupMenu() && !readOnly){
            auto old=notes();
            const bool mute=std::any_of(old.begin(),old.end(),[pitch](const Note& note){return note.key==pitch && !note.muted;});
            for(auto& note:notes())if(note.key==pitch)note.muted=mute;
            if(old!=notes())edited(std::move(old));
        }else if(e.mods.isLeftButtonDown()){mode=Mode::key;listen(pitch);}
        return;
    }
    if(e.x>=keyboardWidth() && e.x<grid().getRight() && e.y<ruler){
        clearEnvelopeSelection();
        if(rulerFocused)rulerFocused();
        const int tick=std::min(length()-1,loopTickAt(e.x,snapEnabled && !e.mods.isAltDown()));
        auto hit=markerAt(pos);
        if(e.mods.isPopupMenu()){
            if(timelineMenu)timelineMenu(tick,std::move(hit),e.getScreenPosition());
            return;
        }
        if(!e.mods.isLeftButtonDown())return;
        const auto handle=loopHandleFor(pos);
        if((e.mods.isCommandDown() && !hit) || handle!=LoopHandle::none){
            mode=Mode::loop;
            loopHandle=e.mods.isCommandDown()?LoopHandle::none:handle;
            loopBeforeDrag=pattern->loop;
            loopAnchor=loopTickAt(e.x,e.mods.isShiftDown() && !e.mods.isAltDown());
            return;
        }
        if(hit && (!readOnly || hit->lane<0)){
            markerDraftTick=hit->tick;dragMarker=std::move(hit);mode=Mode::marker;return;
        }
        mode=Mode::scrub;
        cursor=anchor=loopTickAt(e.x,snapEnabled && !e.mods.isAltDown());
        if(seek)seek(cursor);
        return;
    }
    if(grid().contains(pos) && tool==4 && e.mods.isLeftButtonDown()){
        mode=Mode::zoomBox;zoomOut=zoomOutTool!=e.mods.isCommandDown();setMouseCursor(zoomCursor(zoomOut));return;
    }
    if(!grid().contains(pos) && !velocityArea().contains(pos))return;
    const int index=grid().contains(pos)?find(pos):-1;
    const int raw=tickAt(e.x,true);
    if(!velocityArea().contains(pos))clearEnvelopeSelection();
    if(grid().contains(pos))cursor=raw;
    if(tool==3 && grid().contains(pos) && e.mods.isLeftButtonDown()){
        mode=Mode::audition;auditionAt(index,raw);return;
    }
    if(grid().contains(pos) && displayMode==Display::steps && e.mods.isLeftButtonDown() &&
       !e.mods.isPopupMenu() && !readOnly && hasPitchAt(e.y)){
        if(editStarted)editStarted();
        auto old=notes();
        const auto [origin,step]=gridAt(raw);
        const int at=jlimit(0,length()-1,alignGrid(raw,origin,step,false));
        const int key=keyAt(e.y);
        const auto note=std::find_if(notes().begin(),notes().end(),[&](const Note& n){
            return n.tick>=at && n.tick<at+step && n.key==key;
        });
        if(note!=notes().end())notes().erase(note);
        else if(addRollNote(notes(),{at,std::min(step,length()-at),key,96}))listen(key);
        selection.clear();edited(std::move(old));return;
    }
    if(tool==1 && grid().contains(pos) && e.mods.isPopupMenu()){
        mode=Mode::selectMenu;
        return;
    }
    if (readOnly) {
        if(index>=0 && e.mods.isLeftButtonDown() && tool<=1) {
            selection={size_t(index)};mode=Mode::key;listen(notes()[size_t(index)].key);
        }
        repaint();return;
    }
    if(editStarted)editStarted();
    if(tool==notePitchTool && grid().contains(pos)){
        startNotePitch(e);return;
    }
    if(velocityArea().contains(pos) && e.mods.isLeftButtonDown() &&
        ((parameterTool==ParameterTool::select && e.mods.isCommandDown() &&
          !(hasEnvelope() && pointAt(pos,pattern->viewEnvelope(lane,target))>=0)) || armEnvelopeArea)){
        selectParameterRange(envelopeTick(e.x,e.mods));return;
    }
    if(velocityArea().contains(pos) && hasEnvelope()){
        startEnvelopeEdit(e);
        return;
    }
    before=notes();
    if(velocityArea().contains(pos)){
        if(!hasVelocityLane())return;
        envelopeFocused=true;anchor=envelopeTick(e.x,e.mods);
        if(e.mods.isPopupMenu()){velocityMenu(e);return;}
        if(e.mods.isLeftButtonDown()){
            mode=Mode::velocity;lastEnvelopePointer=pos;
            const int hit=findVelocity(pos);
            if(hit>=0 && e.getNumberOfClicks()==2 && e.mods.isLeftButtonDown() && parameterTool!=ParameterTool::erase){
                auto& note=notes()[size_t(hit)];
                (releaseVelocity()?note.releaseVelocity:note.velocity)=64;
                mode=Mode::idle;edited(std::move(before));return;
            }
            if(parameterTool==ParameterTool::select){
                if(hit<0){mode=Mode::idle;return;}
                if(!selection.contains(size_t(hit))){
                    if(!e.mods.isShiftDown())selection.clear();
                    selection.insert(size_t(hit));
                }
            }
            if(parameterTool==ParameterTool::pencil && e.mods.isLeftButtonDown() && !e.mods.isAltDown()){
                grabbedVelocity=velocityPointAt(pos);
                if(grabbedVelocity>=0){
                    setMouseCursor(MouseCursor::DraggingHandCursor);
                    return;
                }
            }
            applyVelocity(pos,pos,e.mods,e.mods.isPopupMenu());
        }
        return;
    }
    if(e.mods.isPopupMenu()) {
        if(index>=0 && e.getNumberOfClicks()==2){
            const auto i=size_t(index);
            selection={i};
            const auto& note=notes()[i];
            const auto [origin,step]=gridAt(note.tick);
            auto candidate=notes();
            const auto snapped=alignGrid(note.tick,origin,step,true);
            candidate[i].tick=snapped>length()-note.length
                ?alignGrid(length()-note.length,origin,step,false):snapped;
            if(candidate[i].tick>=0){
                overwriteNotes(candidate,selection);
                notes()=std::move(candidate);
            }
            edited(std::move(before));
        }
        // Defer a pencil click so a double-right-click can quantize the same note.
        else if(tool==0 && e.getNumberOfClicks()==1){
            mode=Mode::erase;
            initialSelection.clear();lastEnvelopePointer=pos;
            if(index>=0)initialSelection.insert(size_t(index));
        }
        return;
    }
    if(!e.mods.isLeftButtonDown())return;
    if(tool==noteEraserTool && grid().contains(pos)){
        mode=Mode::erase;initialSelection.clear();lastEnvelopePointer=pos;
        if(index>=0){notes().erase(notes().begin()+index);selection.clear();repaint();}
        return;
    }
    if(tool==5){mode=Mode::slice;repaint();return;}
    const bool ctrl=e.mods.isCommandDown();
    anchor=tickAt(e.x,e.mods.isAltDown());
    if(tool==2){
        if(index>=0) {
            if(selection.contains(size_t(index)))toggleNotes();
            else {notes()[size_t(index)].muted=!notes()[size_t(index)].muted;edited(std::move(before));}
        }
        return;
    }
    if(!hasPitchAt(e.y) || (drumPads && tool==0 && e.mods.isShiftDown())){
        if(tool<=1 && e.getNumberOfClicks()==1){
            initialSelection=e.mods.isShiftDown()?selection:std::set<size_t>{};
            selection=initialSelection;mode=Mode::select;repaint();
        }
        return;
    }
    const int key=lockScale && !drumPads?scaleKey(keyAt(e.y),anchor):keyAt(e.y);
    if(tool==1 && !ctrl && !e.mods.isAltDown() && e.getNumberOfClicks()==2){
        if(index>=0){notes().erase(notes().begin()+index);selection.clear();}
        else if(addRollNote(notes(),{anchor,std::min(gridAt(anchor).second,length()-anchor),key,96})){
            selection={notes().size()-1};listen(key);
        }
        edited(std::move(before));return;
    }
    if(tool==0 && paintNotes && !ctrl && !e.mods.isAltDown()){
        selection.clear();
        previousPaintTick=-1;previousPaintKey=-1;mode=Mode::paint;mouseDrag(e);return;
    }
    if(index>=0) {
        const auto i=size_t(index);
        if(!selection.contains(i)){
            if(!e.mods.isShiftDown() || ctrl)selection.clear();
            selection.insert(i);
        }
        mode=e.mods.isAltDown()?Mode::duplicateDrag:noteEdge(notes()[i],e.x);
        initialSelection=selection;
        pressedNotes=notes();listen(notes()[i].key);
    }else if(ctrl || tool==1){
        if(!e.mods.isShiftDown())selection.clear();
        initialSelection=selection;mode=Mode::select;
    }else if(tool==0 && addRollNote(notes(),{anchor,std::min(lastLength,length()-anchor),key,96})){
        selection={notes().size()-1};pressedNotes=notes();justAdded=true;
        mode=(e.mods.isAltDown() || e.mods.isShiftDown())?Mode::drawLength:Mode::add;
        listen(key);
    }
    repaint();
}
void Roll::applyVelocity(Point<int> from,Point<int> to,const ModifierKeys& mods,bool reset) {
    const auto v=velocityArea();
    const int minimum=releaseVelocity()?0:1;
    const auto velocityAt=[&](float y){
        return jlimit(minimum,127,roundToInt((v.getBottom()-6-y)*127./(v.getHeight()-17)));
    };
    const auto valueOf=[&](Note& note)->int&{return releaseVelocity()?note.releaseVelocity:note.velocity;};
    const auto draggedValue=[&](size_t index){
        const auto value=velocityAt(float(to.y));
        if(!mods.isShiftDown() || !(mods.isCtrlDown() || mods.isCommandDown()) || index>=before.size())return value;
        const int origin=releaseVelocity()?before[index].releaseVelocity:before[index].velocity;
        return jlimit(minimum,127,origin+2*roundToInt((value-origin)/2.));
    };
    if(grabbedVelocity>=0){
        auto& value=valueOf(notes()[size_t(grabbedVelocity)]);
        const auto next=draggedValue(size_t(grabbedVelocity));
        if(value==next)return;
        value=next;
        showParameterDrag(to,String(value));
    }else if(parameterTool==ParameterTool::select){
        for(auto i:selection)valueOf(notes()[i])=draggedValue(i);
        if(!selection.empty())showParameterDrag(to,String(draggedValue(*selection.begin())));
    }else{
        const auto [lo,hi]=std::minmax(from.x,to.x);
        const bool erasing=reset || parameterTool==ParameterTool::erase;
        const int radius=erasing?13:6;
        bool changed=false;
        for(auto& note:notes()){
            if(!visiblePitch(note.key))continue;
            const auto x=xAt(noteParameterTick(note))+3;
            if(x<lo-radius || x>hi+radius)continue;
            auto& value=valueOf(note);
            int next=releaseVelocity()?0:96;
            if(!erasing){
                const float fraction=from.x==to.x?1.f:jlimit(0.f,1.f,(x-from.x)/(to.x-from.x));
                next=velocityAt(from.y+(to.y-from.y)*fraction);
            }
            if(value!=next){
                value=next;changed=true;
            }
        }
        if(changed)repaint(v.getIntersection({lo-radius-4,v.getY(),hi-lo+(radius+4)*2,v.getHeight()}));
        return;
    }
    repaint(v);
}
void Roll::mouseDrag(const MouseEvent& e) {
    if(!pattern)return;
    endDrag=e.getPosition();
    const auto delta=e.getOffsetFromDragStart();
    if(mode==Mode::resizeDrumLabels){resizeDrumLabels(drumLabelDragStart+delta.x);return;}
    if(mode==Mode::hand){
        leftTick=dragLeft-delta.x/pixelsPerTick;
        const int pitches=roundToInt(float(delta.y)/noteHeight);
        if(compactPitches())foldOffset=dragFold-pitches;else topKey=dragTop+pitches;
        adjustScroll();repaint();return;
    }
    if(mode==Mode::zoomBox){zoomOut=zoomOutTool!=e.mods.isCommandDown();setMouseCursor(zoomCursor(zoomOut));repaint();return;}
    if(mode==Mode::zoomWidth || mode==Mode::zoomHeight){
        pixelsPerTick=dragPixels;leftTick=dragLeft;topKey=dragTop;noteHeight=dragHeight;foldOffset=dragFold;
        if(mode==Mode::zoomWidth)zoom(std::exp((delta.x-delta.y)*.015f));
        else zoomHeight(std::exp((delta.x-delta.y)*.015f));
        return;
    }
    if(mode==Mode::scrub){
        const auto next=loopTickAt(e.x,snapEnabled && !e.mods.isAltDown());
        if(next!=cursor){cursor=anchor=next;if(seek)seek(cursor);repaint();}
        return;
    }
    if(mode==Mode::loop){
        const int tick=loopTickAt(e.x,e.mods.isShiftDown() && !e.mods.isAltDown());
        const auto range=dragLoop(loopBeforeDrag,loopHandle,loopAnchor,tick,length());
        if(loopEdited && range.valid() && range!=pattern->loop)loopEdited(range);
        return;
    }
    if(mode==Mode::marker && dragMarker){
        const float x=xAt(dragMarker->tick)+e.x-start.x;
        markerDraftTick=std::min(length()-1,loopTickAt(x,snapEnabled && !e.mods.isAltDown()));
        repaint();
        return;
    }
    if(mode==Mode::paint){
        if(!grid().contains(endDrag) || !hasPitchAt(e.y))return;
        const int tick=tickAt(e.x),key=lockScale && !drumPads?scaleKey(keyAt(e.y),tick):keyAt(e.y);
        if(tick!=previousPaintTick || key!=previousPaintKey){
            const int step=snapEnabled?gridAt(tick).second:1;
            const int previous=previousPaintTick;
            const int first=previous<0 || previousPaintKey!=key?tick:std::min(tick,previous);
            const int end=previous<0 || previousPaintKey!=key?tick:std::max(tick,previous);
            for(int t=first;t<=end && notes().size()<maxRollNotes;t+=step)
                if(t!=previous)addRollNote(notes(),{t,std::min(snapEnabled?step:lastLength,length()-t),key,96});
            previousPaintTick=tick;previousPaintKey=key;repaint();
        }
        return;
    }
    if(mode==Mode::key){
        if(grid().withX(0).withWidth(keyboardWidth()).contains(endDrag) && hasPitchAt(e.y))listen(keyAt(e.y));else listen(-1);
        return;
    }
    if(mode==Mode::audition){
        if(grid().contains(endDrag))auditionAt(find(endDrag),tickAt(e.x,true));
        return;
    }
    if(mode==Mode::notePitch){dragNotePitch(e);return;}
    if(envelopeDraft || mode==Mode::marquee || mode==Mode::area){dragEnvelope(e);return;}
    if(mode==Mode::slice){repaint();return;}
    if(mode==Mode::erase){
        if(!e.mouseWasDraggedSinceMouseDown())return;
        if(!initialSelection.empty()){
            notes().erase(notes().begin()+*initialSelection.begin());initialSelection.clear();selection.clear();
        }
        const Line<float> stroke(lastEnvelopePointer.toFloat(),endDrag.toFloat());
        auto& laneNotes=notes();
        const auto canvas=grid().toFloat();
        if(std::erase_if(laneNotes,[&](const auto& note){return block(note).getIntersection(canvas).intersects(stroke);}))
            selection.clear();
        lastEnvelopePointer=endDrag;
    }else if(mode==Mode::velocity){
        if(grabbedVelocity>=0 || parameterTool!=ParameterTool::pencil || e.mods.isAltDown())
            applyVelocity(lastEnvelopePointer,endDrag,e.mods,e.mods.isRightButtonDown());
        lastEnvelopePointer=endDrag;
    }else if(mode==Mode::select){
        const auto bounds=Rectangle<int>(start,endDrag).getIntersection(grid()).toFloat();
        selection=initialSelection;
        for(size_t i=0;i<notes().size();++i)if(bounds.intersects(block(notes()[i])))selection.insert(i);
    }else if(mode==Mode::drawLength && !selection.empty()){
        if(e.mods.isAltDown() || e.mods.isShiftDown()){
            const auto i=*selection.begin();
            auto candidate=notes()[i];
            const auto tick=jlimit(candidate.tick+1,length(),loopTickAt(e.x,snapEnabled && !e.mods.isAltDown()));
            candidate.length=tick-candidate.tick;
            auto original=before;
            if(addRollNote(original,candidate)){notes()=std::move(original);selection={notes().size()-1};}
            lastLength=candidate.length;
        }
    }else if(mode==Mode::duplicateDrag && !initialSelection.empty()){
        const int step=!snapEnabled?1:gridAt(anchor).second;
        const int shift=roundToInt(delta.x/(pixelsPerTick*step))*step;
        const int keyShift=keyAt(e.y)-keyAt(start.y);
        const auto at=std::pair{shift,keyShift};
        if(lastNoteDrag==at)return;
        lastNoteDrag=at;
        auto candidate=pressedNotes;
        bool valid=(shift!=0 || keyShift!=0) && candidate.size()+initialSelection.size()<=maxRollNotes;
        if(valid)for(auto index:initialSelection){
            auto n=pressedNotes[index];
            n.tick+=shift;n.key=draggedPitch(n.key,start.y,e.y);
            if(n.tick<0 || n.tick+n.length>length() || n.key<0 || n.key>127){valid=false;break;}
            if(lockScale && !drumPads)n.key=scaleKey(n.key,n.tick);
            candidate.push_back(n);
        }
        if(valid){
            selection.clear();
            for(size_t i=pressedNotes.size();i<candidate.size();++i)selection.insert(i);
            overwriteNotes(candidate,selection);
            notes()=std::move(candidate);
            listen(notes()[*selection.begin()].key);
        }else{
            notes()=pressedNotes;
            selection=initialSelection;
        }
    }else if((mode==Mode::move || mode==Mode::length || mode==Mode::lengthLeft || mode==Mode::add) && !selection.empty()){
        const int step=e.mods.isAltDown() || !snapEnabled?1:gridAt(anchor).second;
        const int tickDelta=roundToInt(delta.x/(pixelsPerTick*step))*step;
        int keyDelta=keyAt(e.y)-keyAt(start.y);
        int low=-length(),high=length(),minPitch=-127,maxPitch=127;
        for(auto i:selection){
            const auto& note=pressedNotes[i];
            low=std::max(low,mode==Mode::length?1-note.length:-note.tick);
            high=std::min(high,mode==Mode::lengthLeft?note.length-1:length()-note.tick-note.length);
            minPitch=std::max(minPitch,-note.key);maxPitch=std::min(maxPitch,127-note.key);
        }
        keyDelta=jlimit(minPitch,maxPitch,keyDelta);
        const int shift=jlimit(low,high,tickDelta);
        const auto at=std::pair{shift,mode==Mode::length || mode==Mode::lengthLeft?0:keyDelta};
        if(lastNoteDrag==at)return;
        lastNoteDrag=at;
        auto candidate=pressedNotes;
        for(auto i:selection){
            auto& n=candidate[i];
            if(mode==Mode::length){
                if(shift<0)n=sliceNote(n,n.tick,n.tick+n.length+shift);
                else n.length+=shift;
            }else if(mode==Mode::lengthLeft){
                if(shift>0)n=sliceNote(n,n.tick+shift,n.tick+n.length);
                else{
                    n.tick+=shift;n.length-=shift;
                    for(auto& point:n.pitchCurve)point.offset-=shift;
                }
            }
            else{
                n.tick+=shift;
                if(drumPads){
                    const int next=draggedPitch(n.key,start.y,e.y);
                    if(next<0)return;
                    n.key=next;
                }else n.key+=keyDelta;
                if(lockScale && !drumPads)n.key=scaleKey(n.key,n.tick);
            }
        }
        if(shift!=0 || (mode!=Mode::length && mode!=Mode::lengthLeft && keyDelta!=0))overwriteNotes(candidate,selection);
        notes()=std::move(candidate);
        if(mode==Mode::length || mode==Mode::lengthLeft)lastLength=notes()[*selection.begin()].length;
        else listen(notes()[*selection.begin()].key);
    }
    repaint();
}
void Roll::compactNotes() {
    if(std::any_of(notes().begin(),notes().end(),[](const Note& n){return n.length<=0;})){
        std::set<size_t> picked;
        size_t write=0;
        for(size_t i=0;i<notes().size();++i)if(notes()[i].length>0){
            if(selection.contains(i))picked.insert(write);
            if(write!=i)notes()[write]=std::move(notes()[i]);
            ++write;
        }
        notes().resize(write);selection=std::move(picked);
    }
}
void Roll::edited(Notes old) {
    if(!pattern)return;
    if(readOnly){notes()=std::move(old);repaint();return;}
    compactNotes();
    if(old!=notes() && onCommit)onCommit(std::move(old));
    if(compactPitches()){rebuildFold();adjustScroll();}
    hoverNote=-1;
    repaint();
}
void Roll::mouseUp(const MouseEvent& e) {
    stopAudition();
    if(mode==Mode::selectMenu){
        mode=Mode::idle;
        if(e.getDistanceFromDragStart()>12 || !pattern || !selectMenu)return;
        if(!readOnly && editStarted)editStarted();
        const int hit=find(start);
        if(hit>=0 && !selection.contains(size_t(hit)))selection={size_t(hit)};
        repaint();
        selectMenu(cursor,e.getScreenPosition());
        return;
    }
    if(mode==Mode::resizeDrumLabels){
        if(keyboardResizeFinished)keyboardResizeFinished();
    }else if(mode==Mode::marker && dragMarker){
        auto flag=std::move(*dragMarker);dragMarker.reset();
        if(markerMoved && markerDraftTick!=flag.tick)markerMoved(flag,markerDraftTick);
    }else if(mode==Mode::slice && pattern && !readOnly){
        endDrag=e.getPosition();
        selection.clear();
        const bool click=!e.mouseWasDraggedSinceMouseDown();
        const int hit=click?find(start):-1;
        const auto count=notes().size();
        for(size_t i=0;i<count;++i){
            const auto rect=block(notes()[i]);
            float x=float(start.x);
            if(click){if(int(i)!=hit)continue;}
            else{
                const float y=rect.getCentreY();
                if(y<std::min(start.y,endDrag.y) || y>std::max(start.y,endDrag.y))continue;
                if(start.y!=endDrag.y)x+=(endDrag.x-start.x)*(y-start.y)/(endDrag.y-start.y);
                if(x<rect.getX() || x>rect.getRight()+1.f)continue;
            }
            const int tick=loopTickAt(roundToInt(x),snapEnabled && !e.mods.isAltDown());
            if(cutRollNote(notes(),i,tick)){selection.insert(i);selection.insert(notes().size()-1);}
        }
        edited(std::move(before));
    }else if(mode==Mode::zoomBox){
        endDrag=e.getPosition();finishZoom();
    }else if(pattern && (mode==Mode::notePitch || mode==Mode::paint || mode==Mode::erase || mode==Mode::move || mode==Mode::length
                          || mode==Mode::lengthLeft || mode==Mode::add || mode==Mode::drawLength || mode==Mode::velocity || mode==Mode::duplicateDrag)){
        stopAudition();
        if(justAdded && onHint)onHint("Note added");
        edited(std::move(before));
    }
    if(mode==Mode::erase && !initialSelection.empty() && pattern && *initialSelection.begin()<notes().size() && !e.mouseWasDraggedSinceMouseDown()){
        const size_t index=*initialSelection.begin();
        const auto original=notes()[index];
        Timer::callAfterDelay(MouseEvent::getDoubleClickTimeout()+20,
            [safe=Component::SafePointer<Roll>(this),gesture=editGesture,index,original]{
                if(!safe || safe->editGesture!=gesture || !safe->pattern || safe->readOnly
                   || index>=safe->notes().size() || !(safe->notes()[index]==original))return;
                auto old=safe->notes();
                safe->notes().erase(safe->notes().begin()+int(index));
                safe->selection.clear();
                safe->edited(std::move(old));
            });
    }
    if(envelopeDraft){
        if(mode==Mode::pointErase && lastEnvelopePointer!=e.getPosition())
            eraseEnvelopeSweep(lastEnvelopePointer,e.getPosition());
        if(mode==Mode::stroke && drewEnvelopeStroke)simplifySmoothStroke(*envelopeDraft);
        auto draft=std::move(*envelopeDraft);
        envelopeDraft.reset();
        commitEnvelope(std::move(draft));
    }
    mode=Mode::idle;justAdded=false;
    dragParameterText.clear();
    grabbedVelocity=-1;
    updateCursor(e.getPosition(),e.mods);
    repaint();
}
void Roll::mouseWheelMove(const MouseEvent& e,const MouseWheelDetails& w) {
    if(w.deltaY==0 && w.deltaX==0)return;
    if(e.mods.isCommandDown()){
        const float delta=w.deltaY!=0?w.deltaY:w.deltaX;
        zoomAt(std::exp(1.45f*(e.mods.isShiftDown()?-std::abs(delta):delta)),e.x);
    }else if(e.mods.isAltDown()){
        zoomHeightAt(std::exp(w.deltaY*1.6f),e.y);
    }else if(e.mods.isShiftDown() || std::abs(w.deltaX)>std::abs(w.deltaY)){
        leftTick-=(std::abs(w.deltaX)>std::abs(w.deltaY)?w.deltaX:w.deltaY)*350/pixelsPerTick;
    }else{
        const float travel=w.deltaY*11;
        const int steps=std::abs(travel)<1?(travel<0?-1:1):roundToInt(travel);
        if(compactPitches())foldOffset-=steps;else topKey+=steps;
    }
    adjustScroll();repaint();
}
void Roll::selectAll() {
    if (!pattern) return;
    for (size_t i=0;i<notes().size();++i)if(visiblePitch(notes()[i].key))selection.insert(i);
    repaint();
}
void Roll::deselect() { selection.clear(); clearEnvelopeSelection(); repaint(); }
void Roll::copy(bool withParameters) {
    if (!pattern || selection.empty()) return;
    clipboard.clear();
    clipboardKind=1;
    if(onMidiCopied)onMidiCopied();
    noteParameterClipboard.reset();
    int first=length(),last=0;
    for (size_t i : selection) {
        const auto& note=notes()[i];
        clipboard.push_back(note);
        first=std::min(first,note.tick);last=std::max(last,note.tick+note.length);
    }
    for (auto& n : clipboard){n.tick-=first;if(!withParameters)n.pitchCurve.clear();}
    if(withParameters){
        noteParameterClipboard=copyTakeRange(*pattern,lane,{first,last},false);
        noteClipboardDuration=last-first;
        if(onHint)onHint("Notes and Parameter values copied.");
    }
}
void Roll::advanceAfterPaste(int tick) {
    cursor=anchor=jlimit(0,length()-1,tick);
    if(pasteFinished)pasteFinished(cursor);
    else playhead(cursor);
    repaint();
}
void Roll::paste(int destination) {
    if (!pattern || clipboard.empty() || readOnly) return;
    const int at=destination>=0?destination:pastePosition?pastePosition():anchor;
    if(!isPositiveAndBelow(at,length()))return;
    int end=-1;
    auto old=notes();
    auto composite=noteParameterClipboard && pasteNoteParameters?std::optional<Take>(pattern->currentTake(lane)):std::nullopt;
    selection.clear();
    for (const auto& src : clipboard) {
        auto n=src; n.tick+=at;
        if (n.tick>=length() || notes().size()>=8000) continue;
        if(n.tick+n.length>length())n=sliceNote(n,n.tick,length());
        if(lockScale && !drumPads)n.key=scaleKey(n.key,n.tick);
        end=std::max(end,n.tick+n.length);
        selection.insert(notes().size());
        notes().push_back(std::move(n));
    }
    overwriteNotes(notes(),selection);
    if(composite && !selection.empty()){
        compactNotes();
        edited(notes());
        pasteNoteParameters(std::move(*composite),*noteParameterClipboard,at,noteClipboardDuration);
    }else edited(std::move(old));
    if(end>=0)advanceAfterPaste(end);
}
void Roll::erase() {
    if (!pattern || selection.empty()) return;
    auto old=notes();
    for (auto i=selection.rbegin();i!=selection.rend();++i) notes().erase(notes().begin()+(int)*i);
    selection.clear();
    edited(std::move(old));
}
void Roll::duplicate() {
    if (selection.empty()) return;
    copy(true); anchor=0;
    for (size_t i : selection) anchor=std::max(anchor,notes()[i].tick+notes()[i].length);
    if(snapEnabled){
        const auto [origin,step]=gridAt(anchor);
        anchor=alignGrid(anchor+step-1,origin,step,false);
    }
    paste(anchor);
}
void Roll::editNotes(NoteCommand command,NoteEditOptions options) {
    if(!pattern || readOnly)return;
    auto old=notes();
    processNotes(notes(),selection,length(),command,options,[this](int tick){return gridAt(tick);});
    if(command==NoteCommand::join)selection.clear();
    edited(std::move(old));
}
void Roll::quantize() {
    editNotes(NoteCommand::quantize);
}
void Roll::transpose(int offset) {
    if(!pattern || selection.empty() || readOnly || offset==0)return;
    auto old=notes();
    for(auto i:selection){
        auto& n=notes()[i];
        const int target=jlimit(0,127,n.key+offset);
        if(!lockScale){n.key=target;continue;}
        const auto scale=scaleFor(n.tick,false);
        for(int k=target;isPositiveAndBelow(k,128);k+=offset>0?1:-1)
            if(inScale(k,scale.tonic,scale.mode)){n.key=k;break;}
    }
    if(old!=notes())overwriteNotes(notes(),selection);
    edited(std::move(old));
}
void Roll::nudge(int direction,bool resize) {
    if (!pattern || selection.empty()) return;
    auto old=notes();
    const int step=snapEnabled?gridAt(notes()[*selection.begin()].tick).second:1;
    int shift=direction*step;
    for (auto i : selection) {
        const auto& note=notes()[i];
        shift=std::max(shift,resize ? 1-note.length : -note.tick);
        shift=std::min(shift,length()-note.tick-note.length);
    }
    for (auto i : selection) {
        if(resize){
            auto& note=notes()[i];
            if(shift<0)note=sliceNote(note,note.tick,note.tick+note.length+shift);
            else note.length+=shift;
        }
        else {
            auto& n=notes()[i];
            n.tick+=shift;
            if(lockScale && !drumPads)n.key=scaleKey(n.key,n.tick);
        }
    }
    if(old!=notes())overwriteNotes(notes(),selection);
    edited(std::move(old));
}


void Roll::toggleNotes() {
    if (!pattern || selection.empty()) return;
    auto old=notes();
    const bool mute=std::any_of(selection.begin(),selection.end(),[this](size_t i){return !notes()[i].muted;});
    for (auto i : selection) notes()[i].muted=mute;
    edited(std::move(old));
}

bool Roll::keyPressed(const KeyPress& key) {
    if(toolShortcut && toolShortcut(key))return true;
    if(!envelopeFocused && regionShortcut && regionShortcut(key))return true;
    const auto mods=key.getModifiers();
    const bool ctrl=mods.isCommandDown();
    const bool shift=mods.isShiftDown();
    const auto code=key.getKeyCode();
    const auto ch=CharacterFunctions::toLowerCase((juce_wchar)code);
    if(ctrl && !shift && !mods.isAltDown() && ch=='e' && pattern && !readOnly){
        auto before=notes();
        const int at=head>=0?head:cursor;
        for(size_t i=before.size();i-->0;){
            if((selection.empty() || selection.contains(i)) && cutRollNote(notes(),i,at) && !selection.empty())
                selection.insert(notes().size()-1);
        }
        edited(std::move(before));
        return true;
    }
    if(!ctrl && !shift && (code==KeyPress::deleteKey || code==KeyPress::backspaceKey)){
        if(envelopeFocused && hasEnvelope()){
            if(!envelopeSelection.empty())editEnvelope(EnvelopeCommand::erase);
        }else if(envelopeFocused && hasVelocityLane()){
            if(!readOnly && pattern){
                auto old=notes();
                for(size_t i=0;i<notes().size();++i){
                    auto& note=notes()[i];const int tick=noteParameterTick(note);
                    if(envelopeArea.valid()?(tick>=envelopeArea.start && tick<envelopeArea.end):selection.contains(i)){
                        if(releaseVelocity())note.releaseVelocity=0;else note.velocity=96;
                    }
                }
                edited(std::move(old));
            }
        }else erase();
        return true;
    }
    if(code==KeyPress::escapeKey && envelopeFocused){
        clearEnvelopeSelection();repaint(velocityArea());return true;
    }
    if(ctrl && envelopeFocused && hasEnvelope() && ch=='d'){
        editEnvelope(EnvelopeCommand::clone);return true;
    }
    if(ctrl && envelopeFocused && hasEnvelope() && ch=='a' && pattern){
        for(const auto& [tick,value]:pattern->viewEnvelope(lane,target).points)envelopeSelection.insert(tick);
        repaint(velocityArea());return true;
    }
    if(ctrl && envelopeFocused && (hasEnvelope() || hasVelocityLane()) && !shift){
        if(ch=='x' && !readOnly){
            copyEnvelope();
            if(hasEnvelope() && !envelopeSelection.empty())editEnvelope(EnvelopeCommand::erase);
            else if(hasVelocityLane())keyPressed(KeyPress(KeyPress::deleteKey));
            return true;
        }
        if(ch=='c'){copyEnvelope();return true;}
        if(ch=='v' && (clipboardKind==4 || clipboardKind==0)){pasteEnvelope(pastePosition?pastePosition():cursor);return true;}
    }
    if(ctrl && !shift && !mods.isAltDown() && ch=='v' && (clipboardKind==4 || clipboardKind==0)){
        pasteEnvelope(pastePosition?pastePosition():cursor);return true;
    }
    if(ctrl && shift && ch=='c' && !selection.empty()){copy(true);return true;}
    if (code==KeyPress::escapeKey) {
        if (selection.empty()) return shortcut && shortcut(key);
        deselect();return true;
    }
    if (code==KeyPress::upKey || code==KeyPress::downKey) {
        transpose((code==KeyPress::upKey ? 1 : -1) * ((shift || ctrl) ? 12 : 1)); return true;
    }
    if (!ctrl && (code==KeyPress::leftKey || code==KeyPress::rightKey)) {
        nudge(code==KeyPress::rightKey?1:-1,shift);return true;
    }
    if (!ctrl && ch=='0' && !selection.empty()) { toggleNotes();return true; }
    if (ctrl && !shift) {
        if (ch=='a') { selectAll(); return true; }
        if (ch=='c') { copy(); return true; }
        if (ch=='x') { copy(); erase(); return true; }
        if (ch=='v') { paste(); return true; }
        if (ch=='d') { duplicate(); return true; }
        if (ch=='q') { quantize(); return true; }
    }
    return shortcut && shortcut(key);
}
}
