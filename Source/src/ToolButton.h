#pragma once
#include "Icons.h"

namespace pp {
class ToolMenuIcon final : public PopupMenu::CustomComponent {
public:
    ToolMenuIcon(String symbol,bool active) : icon(std::move(symbol)),selected(active) {}
    void getIdealSize(int& width,int& height) override {width=38;height=34;}
    void paint(Graphics& g) override {
        if(isItemHighlighted()){
            g.setColour(ui::surface(0xff365143));
            g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(2),3);
        }
        ui::drawIcon(g,icon,getLocalBounds().withSizeKeepingCentre(20,20).toFloat(),selected?ui::mint:ui::text);
    }
private:
    String icon;
    bool selected;
};
inline void addToolMenuIcon(PopupMenu& menu,int id,const String& icon,const String& title,bool selected) {
    menu.addCustomItem(id,std::make_unique<ToolMenuIcon>(icon,selected),nullptr,title);
}

class ToolButton final : public TextButton {
public:
    std::function<void()> menuAction;
    void mouseDown(const MouseEvent& e) override {
        openingMenu=menuAction && (e.mods.isPopupMenu() || (e.mods.isLeftButtonDown() && getProperties().contains("dropdown") && e.x>=getWidth()-13));
        if(openingMenu)return;
        TextButton::mouseDown(e);
    }
    void mouseUp(const MouseEvent& e) override {
        if(std::exchange(openingMenu,false)){
            if(menuAction && getLocalBounds().contains(e.getPosition()) && e.getDistanceFromDragStart()<=12)menuAction();
            return;
        }
        TextButton::mouseUp(e);
    }
private:
    bool openingMenu=false;
};
}
