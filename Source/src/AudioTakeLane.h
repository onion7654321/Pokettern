#pragma once
#include "RangeEditing.h"
#include "Icons.h"

namespace pp {
class AudioTakeLane final : public Component {
public:
    static constexpr int rulerHeight=28, rowHeight=47, nameWidth=93;
    std::function<void(int,int,int)> choose;
    std::function<void(int)> seek;
    std::function<void(int)> preview;
    std::function<void(const MouseEvent&)> dragAudio;

    AudioTakeLane(){
        setOpaque(true);
        setWantsKeyboardFocus(true);
    }
    void bind(const Pattern& pattern,int track,double projectTempo,bool busy,bool canEdit) {
        active=pattern.recordings[size_t(track)];
        takes=pattern.audioTakes[size_t(track)];
        duration=pattern.length()*60./(pattern.tempo(projectTempo)*ppq);
        markers.clear();
        for(int i=0;i<pattern.bars;++i)
            markers.push_back({double(pattern.barTick(i))/pattern.length(),i+1});
        totalTicks=pattern.length();
        recording=busy;editable=canEdit;repaint();
    }
    void playhead(int tick){
        if(tick!=head){head=tick;repaint();}
    }
    int preferredHeight() const {return rulerHeight+rowHeight*int(takes.size()+1);}
    void paint(Graphics& g) override {
        g.fillAll(ui::surface(0xff202225));
        const auto dirty=g.getClipBounds();
        const int width=std::max(1,getWidth()-nameWidth);
        g.setFont(ui::font(11.f));
        for(auto [offset,bar]:markers){
            const int x=nameWidth+roundToInt(width*offset);
            if(x<dirty.getX()-26 || x>=dirty.getRight())continue;
            g.setColour(ui::line);g.drawVerticalLine(x,0.f,float(getHeight()));
            g.setColour(ui::subtle);g.drawText(String(bar),x+4,1,27,rulerHeight-1,Justification::centredLeft);
        }
        for(int row=0;row<=int(takes.size());++row){
            const auto box=Rectangle<int>(0,rulerHeight+row*rowHeight,getWidth(),rowHeight);
            if(!box.intersects(dirty))continue;
            const auto& sample=row==0?active:takes[size_t(row-1)];
            g.setColour(row==0?ui::surface(0xff2d3734):ui::surface(0xff282b2f));
            g.fillRect(box.withTrimmedBottom(2));
            g.setColour(row==0?ui::mint:ui::text);g.setFont(ui::font(12,true));
            g.drawText(row==0?"Comp":String("Take ")+String(row),4,box.getY(),nameWidth-8,
                       row==0?rowHeight:rowHeight-11,Justification::centredLeft,true);
            const auto wave=box.withTrimmedLeft(nameWidth).reduced(0,4);
            if(sample){
                drawWave(g,wave,*sample,row==0);
                if(row>0 && sample->name.isNotEmpty()){
                    g.setColour(ui::subtle);g.setFont(ui::font(10.f));
                    g.drawText(sample->name,box.withWidth(nameWidth).reduced(6,1).removeFromBottom(13),
                               Justification::centredLeft,true);
                }
            }
            else if(row==0){
                g.setColour(ui::subtle);
                g.drawText(recording?"Recording input below":"Record a take to begin",wave,Justification::centred);
            }
            if(row>0 && row==drawingRow){
                const int a=nameWidth+roundToInt(width*double(std::min(first,last))/std::max(1,totalTicks));
                const int b=nameWidth+roundToInt(width*double(std::max(first,last))/std::max(1,totalTicks));
                g.setColour(ui::mint.withAlpha(.25f));g.fillRect(a,box.getY(),std::max(1,b-a),box.getHeight()-2);
            }
        }
        if(head>=0){
            g.setColour(ui::text.withAlpha(.8f));
            const int x=nameWidth+roundToInt(width*double(head)/std::max(1,totalTicks));
            g.drawVerticalLine(x,4.f,float(getHeight()));
        }
    }
    void mouseDown(const MouseEvent& event) override {
        grabKeyboardFocus();
        const int row=rowAt(event.y);
        if(event.y<rulerHeight && event.x>=nameWidth){if(seek)seek(tickAt(event.x));return;}
        if(row<1 || row>int(takes.size()) || recording)return;
        if(event.mods.isPopupMenu()){
            if(preview)preview(row-1);
            return;
        }
        if(!editable || !event.mods.isLeftButtonDown())return;
        if(event.x<nameWidth || event.getNumberOfClicks()>1){
            if(choose)choose(row-1,0,totalTicks);
            return;
        }
        drawingRow=row;first=last=tickAt(event.x);
    }
    void mouseDrag(const MouseEvent& event) override {
        if(drawingRow>0){last=tickAt(event.x);repaint();}
        else if(rowAt(event.getMouseDownPosition().y)==0 && event.getMouseDownPosition().x<nameWidth &&
                event.mouseWasDraggedSinceMouseDown() && dragAudio)dragAudio(event);
        else if(event.getMouseDownPosition().y<rulerHeight && seek)seek(tickAt(event.x));
    }
    void mouseUp(const MouseEvent&) override {
        if(drawingRow<1)return;
        const auto take=std::exchange(drawingRow,-1)-1;
        if(last!=first && choose)choose(take,std::min(first,last),std::max(first,last));
        repaint();
    }

private:
    std::shared_ptr<Sample> active;
    std::vector<std::shared_ptr<Sample>> takes;
    std::vector<std::pair<double,int>> markers;
    double duration=0;
    int totalTicks=0,head=-1,drawingRow=-1,first=0,last=0;
    bool recording=false,editable=false;
    int rowAt(int y) const {return y<rulerHeight?-1:(y-rulerHeight)/rowHeight;}
    int tickAt(int x) const {
        return jlimit(0,totalTicks,roundToInt((x-nameWidth)*double(totalTicks)/std::max(1,getWidth()-nameWidth)));
    }
    void drawWave(Graphics& g,Rectangle<int> area,const Sample& sample,bool comp) const {
        const SamplePlayback source(sample);
        const double step=duration*sample.rate*source.ratio/std::max(1,area.getWidth());
        const double scale=double(sample.waveform.size())/std::max(1,sample.audio.getNumSamples());
        g.setColour(comp?ui::mint.withAlpha(.85f):Colour(0xff8e91ac));
        const auto dirty=g.getClipBounds().getIntersection(area);
        for(int x=dirty.getX();x<dirty.getRight();++x){
            auto cursor=(x-area.getX())*step;
            if(cursor>=source.length){
                if(!source.loop || source.length<=0)break;
                cursor=std::fmod(cursor,double(source.length));
            }
            const auto next=source.position(std::min(cursor+step,source.length-1.));
            const auto start=source.position(cursor);
            const int a=jlimit(0,int(sample.waveform.size())-1,int(std::min(start,next)*scale));
            const int b=jlimit(a+1,int(sample.waveform.size()),int(std::max(start,next)*scale)+1);
            const float peak=*std::max_element(sample.waveform.begin()+a,sample.waveform.begin()+b);
            const auto height=std::min(1.f,peak*source.level)*(area.getHeight()-2)*.5f;
            g.drawVerticalLine(x,area.getCentreY()-height,area.getCentreY()+height);
        }
    }
};
}
