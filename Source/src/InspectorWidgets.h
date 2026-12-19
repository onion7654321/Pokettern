#pragma once
#include "Icons.h"

namespace pp {
class InspectorSurface final : public Component {
public:
    Rectangle<int> sourceCard;
    Colour sourceColour{0xff292a2d};
    void paint(Graphics& g) override {
        g.fillAll(ui::panel);
        g.setColour(ui::lightTheme?ui::surface(sourceColour.getARGB()):sourceColour);g.fillRoundedRectangle(sourceCard.toFloat(),7.f);
    }
};

class InspectorSection final : public Button {
public:
    explicit InspectorSection(const String& label) : Button(label) {
        setButtonText(label);
        setClickingTogglesState(true);
        setWantsKeyboardFocus(false);
    }
    String summary;
    void paintButton(Graphics& g,bool hot,bool pressed) override {
        auto area=getLocalBounds().toFloat().reduced(.5f);
        g.setColour(ui::raised.brighter(pressed?.13f:hot?.07f:0.f));
        g.fillRoundedRectangle(area,5.f);
        g.setColour(ui::line);g.drawRoundedRectangle(area,5.f,1.f);
        area=area.reduced(10.f,0.f);
        const auto mark=area.removeFromRight(11.f).getCentre();
        Path arrow;
        if(getToggleState()){
            arrow.startNewSubPath(mark.x-3.f,mark.y-1.5f);arrow.lineTo(mark.x,mark.y+1.5f);arrow.lineTo(mark.x+3.f,mark.y-1.5f);
        }else{
            arrow.startNewSubPath(mark.x-1.5f,mark.y-3.f);arrow.lineTo(mark.x+1.5f,mark.y);arrow.lineTo(mark.x-1.5f,mark.y+3.f);
        }
        g.setColour(ui::subtle);g.strokePath(arrow,PathStrokeType(1.25f,PathStrokeType::curved,PathStrokeType::rounded));
        g.setFont(ui::font(12,true));g.setColour(ui::text);
        const float titleWidth=GlyphArrangement::getStringWidth(ui::font(12,true),getButtonText())+8.f;
        g.drawText(getButtonText(),area.removeFromLeft(titleWidth),Justification::centredLeft);
        g.setFont(ui::font(11));g.setColour(ui::subtle);
        g.drawText(summary,area.withTrimmedRight(5.f),Justification::centredLeft,true);
    }
};

class InspectorInsertRow final : public Component, public SettableTooltipClient {
public:
    std::function<void()> open,toggle;
    std::function<void(Point<int>)> menu;
    std::function<void(Point<int>,bool)> reorder;
    bool insertBefore=false,insertAfter=false;
    void display(int position,const String& title,bool enabled) {
        number=position;name=title;active=enabled;
        setTooltip(title+" / Drag to reorder / Right-click to rename");
        repaint();
    }
    void paint(Graphics& g) override {
        const auto bounds=getLocalBounds().toFloat();
        g.setColour(ui::surface(isMouseOver()?0xff313236:0xff292a2d));g.fillRoundedRectangle(bounds,5.f);
        g.setFont(ui::font(11));g.setColour(ui::subtle);
        g.drawText(String(number),bounds.withWidth(27.f),Justification::centred);
        g.setFont(ui::font(12));g.setColour(ui::text);
        g.drawText(name,bounds.withTrimmedLeft(32.f).withTrimmedRight(47.f),Justification::centredLeft,true);
        const auto track=bounds.withTrimmedRight(10.f).removeFromRight(27.f).withSizeKeepingCentre(27.f,14.f);
        g.setColour(active?Colour(0xffa5e66c):ui::surface(0xff4d4e51));g.fillRoundedRectangle(track,7.f);
        g.setColour(active?ui::surface(0xff213323):ui::surface(0xff28292d));
        g.fillEllipse(track.getX()+(active?15.f:3.f),track.getY()+2.5f,9.f,9.f);
        if(insertBefore || insertAfter){
            g.setColour(ui::mint);
            g.fillRect(2,insertBefore?0:getHeight()-2,getWidth()-4,2);
        }
    }
    void mouseEnter(const MouseEvent&) override {repaint();}
    void mouseExit(const MouseEvent&) override {repaint();}
    void mouseDrag(const MouseEvent& e) override {
        if(e.mods.isLeftButtonDown() && e.getMouseDownX()<getWidth()-43 && e.mouseWasDraggedSinceMouseDown() && reorder){
            dragging=true;
            setMouseCursor(MouseCursor::DraggingHandCursor);
            reorder(e.getScreenPosition(),false);
        }
    }
    void mouseUp(const MouseEvent& e) override {
        setMouseCursor(MouseCursor::NormalCursor);
        if(std::exchange(dragging,false)){
            if(reorder)reorder(e.getScreenPosition(),true);
            return;
        }
        if(e.mods.isPopupMenu()){if(menu)menu(e.getScreenPosition());return;}
        if(!e.mods.isLeftButtonDown() || e.mouseWasDraggedSinceMouseDown() || !getLocalBounds().contains(e.getPosition()))return;
        if(e.x>=getWidth()-43){if(toggle)toggle();}
        else if(open)open();
    }
private:
    int number=0;
    String name;
    bool active=false,dragging=false;
};

class InspectorMeter final : public Component {
public:
    InspectorMeter(){setInterceptsMouseClicks(false,false);}
    void display(bool large,int dbFloor,bool numeric) {
        if(large!=detailed){held.fill(0);holdUntil.fill(0);}
        detailed=large;floor=dbFloor;labels=numeric;repaint();
    }
    void update(float left,float right){
        const std::array next{left,right};
        bool repaintNeeded=next!=values;
        const auto now=Time::getMillisecondCounter();
        if(detailed)for(size_t i=0;i<values.size();++i){
            if(next[i]>=held[i] || int32(now-holdUntil[i])>=0){
                repaintNeeded|=next[i]!=held[i];
                held[i]=next[i];holdUntil[i]=now+1250;
            }
        }
        if(!repaintNeeded)return;
        values=next;repaint();
    }
    void paint(Graphics& g) override {
        auto bounds=getLocalBounds().toFloat();
        auto scale=bounds.removeFromLeft(detailed?30.f:0.f);
        auto head=bounds.removeFromTop(detailed?19.f:0.f);
        auto readout=bounds.removeFromBottom(detailed && labels?21.f:0.f);
        if(detailed){
            scale.setY(bounds.getY());scale.setHeight(bounds.getHeight());
            g.setColour(ui::subtle);g.setFont(ui::font(10.f));
            for(int db:{0,-6,-12,-18,-24,-36,-48,-60,-72,-84})if(db>=floor){
                const auto y=scale.getY()+scale.getHeight()*db/floor;
                g.drawText(String(db),scale.withY(y-6.f).withHeight(12.f).withTrimmedRight(8.f),Justification::centredRight);
                g.drawHorizontalLine(roundToInt(y),scale.getRight()-6.f,scale.getRight()-1.f);
            }
        }
        for(size_t i=0;i<values.size();++i){
            const float columnWidth=detailed?(i==0?bounds.getWidth()*.5f:bounds.getWidth()):10.f;
            const auto area=bounds.removeFromLeft(columnWidth).reduced(detailed?3.f:2.f,0.f);
            const float value=values[i];
            g.setColour(ui::surface(0xff18191b));g.fillRoundedRectangle(area,3.f);
            const auto height=[&](float gain){
                return jlimit(0.f,1.f,(Decibels::gainToDecibels(gain,float(floor))-floor)/(-floor));
            };
            const float level=height(value);
            if(level>.005f){
                if(detailed){
                    ColourGradient colours(Colour(0xffff825f),area.getCentreX(),area.getY(),Colour(0xff50b67d),area.getCentreX(),area.getBottom(),false);
                    colours.addColour(.17,Colour(0xffc9e878));g.setGradientFill(colours);
                }else g.setColour(value>=1.f?ui::orange:Colour(0xffa6e274));
                g.fillRoundedRectangle(area.withTrimmedTop(area.getHeight()*(1.f-level)),3.f);
            }
            if(detailed){
                g.setColour(held[i]>=1.f?Colours::salmon:ui::subtle);g.setFont(ui::font(11,true));
                g.drawText(i==0?"L":"R",head.removeFromLeft(columnWidth),Justification::centred);
                const auto peak=height(held[i]);
                if(peak>.005f)g.fillRect(area.getX(),area.getBottom()-std::max(2.f,area.getHeight()*peak),area.getWidth(),1.5f);
                if(labels)g.drawText(held[i]>0?String(Decibels::gainToDecibels(held[i],float(floor)),1):String::fromUTF8("-∞"),
                    readout.removeFromLeft(columnWidth),Justification::centred);
            }
        }
    }
private:
    std::array<float,2> values{};
    std::array<float,2> held{};
    std::array<uint32,2> holdUntil{};
    int floor=-60;
    bool detailed=false,labels=true;
};
}
