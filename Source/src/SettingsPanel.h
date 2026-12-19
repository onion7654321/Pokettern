#pragma once
#include "Roll.h"

namespace pp {
class SettingsForm final : public Component, private Timer {
    struct Cell {
        std::unique_ptr<Component> component;
        Rectangle<int> area;
    };
    struct Heading {String title; Point<int> at;};
    struct Row {String title,help; Rectangle<int> area;};
    struct Switch final : Button {
        explicit Switch(const String& title) : Button(title) {setClickingTogglesState(true);}
        void paintButton(Graphics& g,bool over,bool) override {
            const auto b=getLocalBounds().toFloat().withSizeKeepingCentre(36,20);
            const bool on=getToggleState();
            g.setColour(on?(ui::lightTheme?Colour(0xff2a8049):Colour(0xffa7e466)):ui::surface(0xff424548));
            g.fillRoundedRectangle(b,10);
            const float x=on?b.getRight()-17:b.getX()+3;
            g.setColour(ui::lightTheme?Colour(0xfffafafa):on?Colour(0xff25361c):Colour(0xffb5b8bd));g.fillEllipse(x,b.getY()+3,14,14);
            if(over || hasKeyboardFocus(false)) {g.setColour(ui::text.withAlpha(.4f));g.drawRoundedRectangle(b,10,1);}
        }
    };
public:
    std::function<void()> persist;
    SettingsForm() {startTimerHz(4);}
    void section(int column,const String& label,int gap=12) {
        auto& y=next[size_t(column)];
        headings.push_back({label,{x(column),y+gap}});y+=gap+27;
    }
    void toggle(int column,const String& title,const String& help,std::function<bool()> read,std::function<void(bool)> save) {
        auto b=std::make_unique<Switch>(title);auto* ptr=b.get();
        b->setToggleState(read(),dontSendNotification);
        b->onClick=[this,ptr,save]{save(ptr->getToggleState());committed();};
        updates.push_back([ptr,read]{ptr->setToggleState(read(),dontSendNotification);});
        const auto row=addRow(column,title,help,help.isEmpty()?38:51);
        add(std::move(b),row.withSizeKeepingCentre(row.getWidth(),28).removeFromRight(38));
    }
    void select(int column,const String& title,const StringArray& choices,int selected,
                std::function<void(int)> change,int width=170) {
        auto box=std::make_unique<ComboBox>();auto* ptr=box.get();box->setTitle(title);
        box->addItemList(choices,1);box->setSelectedId(jlimit(1,std::max(1,choices.size()),selected+1),dontSendNotification);
        box->setEnabled(!choices.isEmpty());box->onChange=[this,ptr,change]{
            if(ptr->getSelectedId()>0){change(ptr->getSelectedId()-1);committed();}
        };
        const auto row=addRow(column,title,{},49);
        add(std::move(box),row.withSizeKeepingCentre(row.getWidth(),29).removeFromRight(width));
    }
    void segmented(int column,const String& title,const StringArray& choices,int selected,
                   std::function<void(int)> change) {
        const auto row=addRow(column,title,{},49);
        int total=0;std::vector<int> widths;
        for(auto label:choices){
            const int w=std::max(34,GlyphArrangement::getStringWidthInt(ui::font(12),label)+14);
            widths.push_back(w);total+=w;
        }
        auto area=row.withSizeKeepingCentre(row.getWidth(),28).removeFromRight(total);
        fills.push_back(area);
        auto group=std::make_shared<std::vector<TextButton*>>();
        for(int i=0;i<choices.size();++i){
            auto b=std::make_unique<TextButton>(choices[i]);
            group->push_back(b.get());
            b->getProperties().set("settingsSegment",true);
            b->setToggleState(selected==i,dontSendNotification);
            b->onClick=[this,i,group,change]{
                for(size_t j=0;j<group->size();++j)(*group)[j]->setToggleState(int(j)==i,dontSendNotification);
                change(i);committed();
            };
            add(std::move(b),area.removeFromLeft(widths[size_t(i)]).reduced(1,1));
        }
    }
    void number(int column,const String& title,const String& help,int value,int min,int max,std::function<void(int)> save) {
        auto e=std::make_unique<TextEditor>();auto* ptr=e.get();
        auto current=std::make_shared<int>(value);
        e->setTitle(title);e->setFont(ui::font(13));e->setJustification(Justification::centredRight);
        e->setText(String(value));e->setSelectAllWhenFocused(true);e->setInputRestrictions(6,"-0123456789");
        auto commit=[this,ptr,current,save,min,max]{
            const auto raw=ptr->getText();
            const auto digits=raw.startsWithChar('-')?raw.substring(1):raw;
            const int n=digits.isNotEmpty() && digits.containsOnly("0123456789")?jlimit(min,max,raw.getIntValue()):*current;
            ptr->setText(String(n),false);
            if(n!=*current){*current=n;save(n);committed();}
        };
        e->onFocusLost=commit;e->onReturnKey=commit;e->onEscapeKey=[ptr,current]{ptr->setText(String(*current),false);};
        const auto row=addRow(column,title,help,help.isEmpty()?49:52);
        add(std::move(e),row.withSizeKeepingCentre(row.getWidth(),29).removeFromRight(59));
    }
    void action(int column,const String& title,const String& button,std::function<void(Component&)> click,
                std::function<String()> subtitle={},int width=124) {
        auto b=std::make_unique<TextButton>(button);auto* ptr=b.get();
        b->getProperties().set("solid",true);b->onClick=[this,ptr,click]{click(*ptr);timerCallback();};
        const auto row=addRow(column,title,subtitle?subtitle():String{},subtitle?52:48);
        if(subtitle){
            const auto index=rows.size()-1;
            updates.push_back([this,index,subtitle]{
                const auto now=subtitle();if(rows[index].help!=now){rows[index].help=now;repaint(rows[index].area);}
            });
        }
        add(std::move(b),row.withSizeKeepingCentre(row.getWidth(),28).removeFromRight(width));
    }
    void readout(int column,const String& title,std::function<String()> read,int width=182) {
        auto label=std::make_unique<Label>();auto* ptr=label.get();
        label->setFont(ui::font(13));label->setJustificationType(Justification::centredRight);
        label->setText(read(),dontSendNotification);
        updates.push_back([ptr,read]{ptr->setText(read(),dontSendNotification);});
        const auto row=addRow(column,title,{},44);
        add(std::move(label),row.withSizeKeepingCentre(row.getWidth(),29).removeFromRight(width));
    }
    void paint(Graphics& g) override {
        g.fillAll(ui::surface(0xff222325));
        for(auto& heading:headings){
            g.setColour(ui::tone(Colour(0xffa7e466),ui::surface(0xff222325)));g.setFont(ui::lexend(11,ui::Weight::bold).withExtraKerningFactor(.11f));
            g.drawText(heading.title,heading.at.x,heading.at.y,380,18,Justification::centredLeft);
        }
        for(auto& fill:fills){g.setColour(ui::surface(0xff191a1b));g.fillRoundedRectangle(fill.toFloat(),6);}
        for(auto& row:rows){
            const auto& b=row.area;
            g.setColour(ui::surface(0xff2e3032));g.drawHorizontalLine(b.getBottom()-1,float(b.getX()),float(b.getRight()));
            g.setFont(ui::font(13));g.setColour(ui::text);
            const bool help=row.help.isNotEmpty();
            int labelWidth=b.getWidth()-24;
            for(const auto& cell:cells)if(b.intersects(cell.area))labelWidth=std::min(labelWidth,cell.area.getX()-b.getX()-6);
            for(const auto& fill:fills)if(b.intersects(fill))labelWidth=std::min(labelWidth,fill.getX()-b.getX()-6);
            g.drawText(row.title,b.getX(),b.getY()+(help?6:0),std::max(1,labelWidth),help?19:b.getHeight(),Justification::centredLeft,true);
            if(help){
                g.setFont(ui::font(11));g.setColour(ui::subtle);
                g.drawText(row.help,b.getX(),b.getY()+24,labelWidth,18,Justification::centredLeft,true);
            }
        }
    }
    void resized() override {for(auto& cell:cells)cell.component->setBounds(cell.area);}
    void finish() {setSize(880,std::max(485,std::max(next[0],next[1])+6));}
private:
    std::array<int,2> next{4,4};
    std::vector<Cell> cells;
    std::vector<Heading> headings;
    std::vector<Row> rows;
    std::vector<Rectangle<int>> fills;
    std::vector<std::function<void()>> updates;
    int x(int column) const {return column?456:24;}
    Rectangle<int> addRow(int column,const String& title,const String& help,int height) {
        auto& y=next[size_t(column)];
        Rectangle<int> area(x(column),y,400,height);y+=height;
        rows.push_back({title,help,area});
        return area;
    }
    void add(std::unique_ptr<Component> c,Rectangle<int> area) {
        addAndMakeVisible(*c);cells.push_back({std::move(c),area});
    }
    void committed(){if(persist)persist();timerCallback();}
    void timerCallback() override {for(auto& fn:updates)fn();}
};

class SettingsWindow final : public Component {
public:
    std::function<std::unique_ptr<SettingsForm>(int)> makePage;
    SettingsWindow() {
        const StringArray names{"General","Audio","MIDI","Record","VST","File","Display"};
        const std::array widths{92,72,60,80,55,57,86};
        for(int i=0,x=15;i<names.size();++i){
            auto& tab=tabs[size_t(i)];tab.setButtonText(names[i]);tab.getProperties().set("settingsTab",true);
            tab.setBounds(x,0,widths[size_t(i)],51);x+=widths[size_t(i)];
            tab.onClick=[this,i]{open(i);};addAndMakeVisible(tab);
        }
        addAndMakeVisible(body);addAndMakeVisible(bottom);
        body.setScrollBarsShown(true,false,true,false);
        setSize(880,600);
    }
    void open(int index) {
        if(!makePage)return;
        for(size_t i=0;i<tabs.size();++i)tabs[i].setToggleState(int(i)==index,dontSendNotification);
        body.setViewedComponent(makePage(index).release(),true);
        body.setViewPosition(0,0);pageIndex=index;bottom.setVisible(index==0);resized();repaint();
    }
    int currentPage() const {return pageIndex;}
    void resized() override {
        body.setBounds(0,52,getWidth(),std::max(1,getHeight()-(pageIndex==0?104:53)));
        bottom.setBounds(0,getHeight()-51,getWidth(),51);
    }
    void paint(Graphics& g) override {
        g.fillAll(ui::surface(0xff222325));g.setColour(ui::surface(0xff3b3d40));
        g.drawHorizontalLine(51,0,float(getWidth()));
        if(pageIndex==0){
            g.drawHorizontalLine(getHeight()-52,0,float(getWidth()));
            g.setFont(ui::font(12));g.setColour(ui::subtle);
            g.drawText("Pocket Pattern 0.9.13  /  AGPL v3",520,getHeight()-49,336,49,Justification::centredRight);
        }
    }
    Component bottom;
    void addFooterButton(const String& caption,Rectangle<int> bounds,std::function<void()> click) {
        auto b=std::make_unique<TextButton>(caption);
        b->getProperties().set("solid",true);b->onClick=std::move(click);b->setBounds(bounds);
        bottom.addAndMakeVisible(*b);footerButtons.push_back(std::move(b));
    }
private:
    int pageIndex=0;
    std::array<TextButton,7> tabs;
    Viewport body;
    std::vector<std::unique_ptr<TextButton>> footerButtons;
};
}
