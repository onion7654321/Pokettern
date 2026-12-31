#pragma once
#include "Roll.h"

namespace pp {
class TransportReadout final : public Component, public SettableTooltipClient {
public:
    TransportReadout(int count,bool stepButtons) : parts(count),steppers(stepButtons) {
        addChildComponent(editor);
        editor.setFont(ui::lexend(14,ui::Weight::semibold));
        editor.setSelectAllWhenFocused(true);
        editor.setJustification(Justification::centred);
        editor.setInputRestrictions(9,count==1?"0123456789.":"0123456789");
        editor.onReturnKey=[this]{endEdit(true);};
        editor.onEscapeKey=[this]{endEdit(false);};
        editor.onFocusLost=[this]{endEdit(true);};
        setMouseCursor(MouseCursor::UpDownResizeCursor);
        setTitle(count==1?"Tempo":"Playhead position");
    }
    ~TransportReadout() override { stopWatchingClicks(); }
    void allowText(const String& characters) {editor.setInputRestrictions(9,characters);}
    std::function<void(int,int,bool)> dragValue;
    std::function<void(int,String)> inputValue;
    std::function<void()> options,dragFinished;
    void display(std::array<String,3> value) {
        if(values!=value){values=std::move(value);repaint();}
    }
    void paint(Graphics& g) override {
        auto box=getLocalBounds().toFloat().reduced(.5f);
        g.setColour(ui::surface(0xff303236));g.fillRoundedRectangle(box,3.f);
        g.setColour(ui::surface(0xff43464a));g.drawRoundedRectangle(box,3.f,1.f);
        g.setFont(ui::lexend(parts==1?16.f:14.f,ui::Weight::semibold));
        g.setColour(ui::text);
        for(int i=0;i<parts;++i)
            g.drawText(values[size_t(i)],field(i),Justification::centred);
        if(parts>1) {
            g.setColour(ui::subtle);
            for(int i=1;i<parts;++i)g.drawText(".",field(i).getX()-3,0,6,getHeight(),Justification::centred);
        }
        if(steppers) {
            auto strip=getLocalBounds().removeFromRight(16);
            g.setColour(ui::surface(0xff25272a));g.fillRect(strip.reduced(1));
            for(int i=0;i<2;++i){
                auto region=strip.removeFromTop(getHeight()/2);
                const auto centre=region.getCentre().toFloat();
                const float dir=i==0?-1.f:1.f;
                Path arrow;
                arrow.startNewSubPath(centre.x-3,centre.y-dir*1.5f);
                arrow.lineTo(centre.x,centre.y+dir*2.f);
                arrow.lineTo(centre.x+3,centre.y-dir*1.5f);
                g.setColour(ui::text);g.strokePath(arrow,PathStrokeType(1.1f));
            }
        }
    }
    void resized() override { if(editing>=0)editor.setBounds(field(editing).reduced(1,1)); }
    void mouseMove(const MouseEvent& e) override {
        setMouseCursor(steppers && e.x>=getWidth()-16?MouseCursor::PointingHandCursor:MouseCursor::UpDownResizeCursor);
    }
    void mouseDown(const MouseEvent& e) override {
        if(e.mods.isPopupMenu()){if(options)options();return;}
        if(!e.mods.isLeftButtonDown())return;
        if(steppers && e.x>=getWidth()-16){
            if(dragValue)dragValue(0,e.y<getHeight()/2?1:-1,true);
            return;
        }
        if(e.getNumberOfClicks()>1){
            beginEdit(fieldAt(e.x));return;
        }
        dragPart=fieldAt(e.x);
        lastStep=0;
        needsBaseline=true;
    }
    void mouseDrag(const MouseEvent& e) override {
        if(dragPart<0 || !dragValue)return;
        const auto distance=e.getOffsetFromDragStart();
        const int travel=std::abs(distance.y)>=std::abs(distance.x)?-distance.y:distance.x;
        const int steps=travel/4;
        if(steps!=lastStep){
            dragValue(dragPart,steps-lastStep,needsBaseline);
            needsBaseline=false;
            lastStep=steps;
        }
    }
    void mouseUp(const MouseEvent&) override {
        const bool moved=dragPart>=0 && !needsBaseline;
        dragPart=-1;
        if(moved && dragFinished)dragFinished();
    }
private:
    int parts;
    bool steppers;
    int editing=-1,dragPart=-1,lastStep=0;
    bool needsBaseline=false;
    std::array<String,3> values;
    TextEditor editor;
    struct OutsideClick final : MouseListener {
        explicit OutsideClick(TransportReadout& field):owner(field){}
        void mouseDown(const MouseEvent& event) override {
            auto* target=event.eventComponent;
            if(target==&owner.editor || (target && owner.editor.isParentOf(target)))return;
            owner.endEdit(true);
        }
        TransportReadout& owner;
    } outsideClick{*this};
    bool watchingClicks=false;
    void stopWatchingClicks(){
        if(std::exchange(watchingClicks,false))Desktop::getInstance().removeGlobalMouseListener(&outsideClick);
    }
    Rectangle<int> field(int index) const {
        const int width=getWidth()-(steppers?16:0);
        const int x=index*width/parts;
        return {x,0,(index+1)*width/parts-x,getHeight()};
    }
    int fieldAt(int x) const {return jlimit(0,parts-1,x*parts/std::max(1,getWidth()-(steppers?16:0)));}
    void beginEdit(int index) {
        dragPart=-1;editing=index;
        editor.setText(values[size_t(index)],false);
        editor.setBounds(field(index).reduced(1,1));
        editor.setVisible(true);editor.grabKeyboardFocus();editor.selectAll();
        if(!std::exchange(watchingClicks,true))Desktop::getInstance().addGlobalMouseListener(&outsideClick);
    }
    void endEdit(bool commit) {
        if(editing<0)return;
        const auto index=std::exchange(editing,-1);
        stopWatchingClicks();
        const auto value=editor.getText();
        editor.setVisible(false);
        if(commit && value.isNotEmpty() && inputValue)inputValue(index,value);
    }
};
}
