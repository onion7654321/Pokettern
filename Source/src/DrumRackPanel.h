#pragma once
#include "Icons.h"

namespace pp {
class DrumRackPanel final : public Component, public DragAndDropTarget, public FileDragAndDropTarget {
public:
    DrumRackPanel(){
        addAndMakeVisible(bank);addAndMakeVisible(close);
        for(int i=0;i<8;++i)bank.addItem(noteName(i*16)+" – "+noteName(i*16+15),i+1);
        bank.setSelectedId(3,dontSendNotification);
        bank.onChange=[this]{select(base());};
        close.onClick=[this]{if(dismiss)dismiss();};
        close.getProperties().set("smallIcon",true);
        addAndMakeVisible(selection);
        selection.setFont(ui::font(12,true));
        control(gain,"Vol",-60,12," dB",&SampleEdit::gain);
        control(pan,"Pan",-100,100,"",&SampleEdit::pan);
        control(pitch,"Pitch",-24,24," st",&SampleEdit::tune);
        addAndMakeVisible(channels);
        channels.getProperties().set("solid",true);
        channels.setClickingTogglesState(true);
        channels.onClick=[this]{
            if(auto config=current()) {config->mono=channels.getToggleState();apply(*config);}
        };
        setSize(445,447);
        select(36);
    }
    std::function<void()> dismiss;
    std::function<void(int)> listen,browse,clear;
    std::function<void(int,const File&)> load;
    std::function<String(int)> name;
    std::function<std::optional<SampleEdit>(int)> settings;
    std::function<void(int,SampleEdit)> change;
    std::function<bool()> editable;
    void refresh(){
        const auto config=current();
        const bool active=config.has_value() && (!editable || editable());
        const auto sample=name?name(selected):String{};
        selection.setText(noteName(selected)+"   "+(sample.isEmpty()?String("Empty pad"):sample),dontSendNotification);
        channels.setToggleState(config && config->mono,dontSendNotification);
        channels.setEnabled(active);
        for(auto* slider:{&gain,&pan,&pitch})slider->setEnabled(active);
        gain.setValue(config?config->gain:0.,dontSendNotification);
        pan.setValue(config?config->pan:0.,dontSendNotification);
        pitch.setValue(config?config->tune:0.,dontSendNotification);
        repaint();
    }
    void resized() override {
        auto top=getLocalBounds().removeFromTop(31).reduced(6,2);
        close.setBounds(top.removeFromRight(27));
        bank.setBounds(top.removeFromRight(115));
        auto footer=getLocalBounds().removeFromBottom(controlHeight).reduced(9,3);
        selection.setBounds(footer.removeFromTop(23));
        footer.removeFromTop(18);
        auto row=footer.removeFromTop(65);
        channels.setBounds(row.removeFromRight(67).withSizeKeepingCentre(63,27));
        int left=3;
        for(auto* option:{&gain,&pan,&pitch})
            option->setBounds(row.removeFromLeft(row.getWidth()/left--).reduced(2,1));
    }
    void paint(Graphics& g) override {
        g.fillAll(ui::panel);g.setColour(ui::line);g.drawRect(getLocalBounds());
        g.setColour(ui::text);g.setFont(ui::font(14,true));
        g.drawText("Drum Rack",12,0,180,31,Justification::centredLeft);
        for(int i=0;i<16;++i){
            auto cell=cellBounds(i).reduced(3);
            const int key=base()+i;
            const auto title=name?name(key):String{};
            g.setColour(i==hover || key==selected?ui::mint.withAlpha(.35f):title.isEmpty()?ui::raised:ui::accent.withAlpha(.25f));
            g.fillRoundedRectangle(cell.toFloat(),4);
            g.setColour(ui::subtle);g.setFont(ui::font(10,true));
            g.drawText(noteName(key),cell.removeFromTop(22).reduced(5,0),Justification::centredLeft);
            g.setColour(ui::text);g.setFont(ui::font(11));
            g.drawText(title.isEmpty()?"Drop sample":title,cell.reduced(5,0),Justification::centredLeft,true);
        }
        g.setColour(ui::text);g.setFont(ui::font(11));
        for(const auto* knob:{&gain,&pan,&pitch})
            g.drawText(knob->getName(),knob->getBounds().translated(0,-16).withHeight(16),Justification::centred);
        g.setColour(ui::subtle);g.setFont(ui::font(10));
        g.drawText("Click to preview · Double-click to load · Right-click to remove",getLocalBounds().removeFromBottom(26),Justification::centred);
    }
    void mouseDown(const MouseEvent& e) override {
        if(e.y<31 && e.mods.isLeftButtonDown()){
            dragging=true;dragOrigin=getPosition();return;
        }
        const int pad=at(e.getPosition());if(pad<0)return;
        const int key=base()+pad;
        select(key);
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
    void mouseDrag(const MouseEvent& e) override {
        if(!dragging)return;
        if(const auto* parent=getParentComponent()){
            const auto next=dragOrigin+e.getOffsetFromDragStart();
            setTopLeftPosition(jlimit(0,std::max(0,parent->getWidth()-getWidth()),next.x),
                               jlimit(0,std::max(0,parent->getHeight()-getHeight()),next.y));
        }
    }
    void mouseUp(const MouseEvent&) override {dragging=false;}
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
        if(const int pad=at({x,y});pad>=0 && isInterestedInFileDrag(files) && load){
            select(base()+pad);load(selected,File(files[0]));
        }
    }
private:
    TextButton close{"Close"};
    ComboBox bank;
    Label selection;
    static constexpr int controlHeight=136;
    TextButton channels{"Mono"};
    Slider gain,pan,pitch;
    bool dragging=false;
    Point<int> dragOrigin;
    int hover=-1,selected=36;
    std::optional<SampleEdit> current() const {return settings?settings(selected):std::nullopt;}
    void select(int key){selected=key;refresh();}
    void apply(SampleEdit config){if(change)change(selected,config);refresh();}
    void control(Slider& slider,String title,double min,double max,String unit,float SampleEdit::*member){
        addAndMakeVisible(slider);slider.setName(title);
        slider.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);slider.setRange(min,max,.1);
        slider.setTextBoxStyle(Slider::TextBoxBelow,false,72,19);
        slider.getProperties().set("mixKnob",true);
        slider.setDoubleClickReturnValue(true,0);
        slider.setChangeNotificationOnlyOnRelease(true);
        slider.setTooltip(title);
        slider.setTextValueSuffix(unit);
        slider.onValueChange=[this,&slider,member]{
            if(auto config=current()){(*config).*member=float(slider.getValue());apply(*config);}
        };
    }
    int base() const {return jlimit(0,7,bank.getSelectedId()-1)*16;}
    Rectangle<int> cellBounds(int pad) const {
        const auto area=getLocalBounds().reduced(7).withTrimmedTop(29).withTrimmedBottom(controlHeight);
        const int w=area.getWidth()/4,h=area.getHeight()/4;
        return {area.getX()+pad%4*w,area.getY()+(3-pad/4)*h,w,h};
    }
    int at(Point<int> p) const {
        for(int i=0;i<16;++i)if(cellBounds(i).contains(p))return i;
        return -1;
    }
};
}
