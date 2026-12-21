#pragma once
#include "Icons.h"

namespace pp {
class DrumRackPanel final : public Component, public DragAndDropTarget, public FileDragAndDropTarget {
public:
    DrumRackPanel(){
        addAndMakeVisible(bank);addAndMakeVisible(close);
        for(int i=0;i<8;++i)bank.addItem(noteName(i*16)+" – "+noteName(i*16+15),i+1);
        bank.setSelectedId(3,dontSendNotification);
        bank.onChange=[this]{repaint();};
        close.onClick=[this]{if(dismiss)dismiss();};
        close.getProperties().set("smallIcon",true);
        setSize(420,320);
    }
    std::function<void()> dismiss;
    std::function<void(int)> listen,browse,clear;
    std::function<void(int,const File&)> load;
    std::function<String(int)> name;
    void resized() override {
        auto top=getLocalBounds().removeFromTop(31).reduced(6,2);
        close.setBounds(top.removeFromRight(27));
        bank.setBounds(top.removeFromRight(115));
    }
    void paint(Graphics& g) override {
        g.fillAll(ui::panel);g.setColour(ui::line);g.drawRect(getLocalBounds());
        g.setColour(ui::text);g.setFont(ui::font(14,true));
        g.drawText("Drum Rack",12,0,180,31,Justification::centredLeft);
        for(int i=0;i<16;++i){
            auto cell=cellBounds(i).reduced(3);
            const int key=base()+i;
            const auto title=name?name(key):String{};
            g.setColour(i==hover?ui::mint.withAlpha(.35f):title.isEmpty()?ui::raised:ui::accent.withAlpha(.25f));
            g.fillRoundedRectangle(cell.toFloat(),4);
            g.setColour(ui::subtle);g.setFont(ui::font(10,true));
            g.drawText(noteName(key),cell.removeFromTop(22).reduced(5,0),Justification::centredLeft);
            g.setColour(ui::text);g.setFont(ui::font(11));
            g.drawText(title.isEmpty()?"Drop sample":title,cell.reduced(5,0),Justification::centredLeft,true);
        }
        g.setColour(ui::subtle);g.setFont(ui::font(10));
        g.drawText("Click to preview · Double-click to load · Right-click to remove",getLocalBounds().removeFromBottom(26),Justification::centred);
    }
    void mouseDown(const MouseEvent& e) override {
        const int pad=at(e.getPosition());if(pad<0)return;
        const int key=base()+pad;
        if(e.mods.isPopupMenu()){
            PopupMenu menu;menu.addItem(1,"Load sample…");menu.addItem(2,"Remove sample",name && name(key).isNotEmpty());
            menu.showMenuAsync(PopupMenu::Options().withTargetScreenArea({e.getScreenX(),e.getScreenY(),1,1}),
                [safe=SafePointer<DrumRackPanel>(this),key](int id){
                    if(!safe)return;
                    if(id==1 && safe->browse)safe->browse(key);
                    if(id==2 && safe->clear)safe->clear(key);
                });
        }else if(e.getNumberOfClicks()==2){if(browse)browse(key);}
        else if(listen)listen(key);
    }
    bool isInterestedInDragSource(const SourceDetails& d) override {return d.description.toString().startsWith("PocketSample:");}
    void itemDragMove(const SourceDetails& d) override {hover=at(d.localPosition);repaint();}
    void itemDragExit(const SourceDetails&) override {hover=-1;repaint();}
    void itemDropped(const SourceDetails& d) override {
        filesDropped({d.description.toString().fromFirstOccurrenceOf(":",false,false)},d.localPosition.x,d.localPosition.y);
    }
    bool isInterestedInFileDrag(const StringArray& files) override {return !files.isEmpty() && File(files[0]).hasFileExtension("wav;aif;aiff;flac;ogg;mp3");}
    void fileDragMove(const StringArray&,int x,int y) override {hover=at({x,y});repaint();}
    void fileDragExit(const StringArray&) override {hover=-1;repaint();}
    void filesDropped(const StringArray& files,int x,int y) override {
        hover=-1;repaint();
        if(const int pad=at({x,y});pad>=0 && isInterestedInFileDrag(files) && load)load(base()+pad,File(files[0]));
    }
private:
    TextButton close{"Close"};
    ComboBox bank;
    int hover=-1;
    int base() const {return jlimit(0,7,bank.getSelectedId()-1)*16;}
    Rectangle<int> cellBounds(int pad) const {
        const auto area=getLocalBounds().reduced(7).withTrimmedTop(29).withTrimmedBottom(21);
        const int w=area.getWidth()/4,h=area.getHeight()/4;
        return {area.getX()+pad%4*w,area.getY()+(3-pad/4)*h,w,h};
    }
    int at(Point<int> p) const {
        for(int i=0;i<16;++i)if(cellBounds(i).contains(p))return i;
        return -1;
    }
};
}
