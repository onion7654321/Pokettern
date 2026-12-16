#pragma once
#include "Roll.h"
namespace pp {
class SectionGrip final : public Component {
public:
    std::function<void(int)> drag;
    std::function<void()> begin,reset,end;
    explicit SectionGrip(bool heightGrip=false) : adjustHeight(heightGrip) {
        setMouseCursor(adjustHeight?MouseCursor::UpDownResizeCursor:MouseCursor::LeftRightResizeCursor);
    }
    void mouseDown(const MouseEvent& e) override {start=coordinate(e);if(e.getNumberOfClicks()<2 && begin)begin();}
    void mouseDrag(const MouseEvent& e) override {if(drag)drag(coordinate(e)-start);}
    void mouseUp(const MouseEvent& e) override {if(e.mouseWasDraggedSinceMouseDown() && end)end();}
    void mouseDoubleClick(const MouseEvent&) override {if(reset)reset();}
    void mouseEnter(const MouseEvent&) override {repaint();}
    void mouseExit(const MouseEvent&) override {repaint();}
    void paint(Graphics& g) override {
        g.setColour(isMouseOverOrDragging()?ui::mint.withAlpha(.58f):ui::line);
        if(adjustHeight)g.fillRect(getWidth()/2-22,getHeight()/2-1,44,2);
        else g.fillRect(getWidth()/2,getHeight()/2-20,2,40);
    }
private:
    int coordinate(const MouseEvent& e) const {return adjustHeight?e.getScreenY():e.getScreenX();}
    bool adjustHeight=false;
    int start=0;
};
}
