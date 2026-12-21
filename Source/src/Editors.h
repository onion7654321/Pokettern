#pragma once
#include "Roll.h"

namespace pp {
inline constexpr std::array<uint32,48> editorColours{
    0xffbbef76,0xfff1f2f4,0xff151619,0xffc2c5cc,0xff848994,0xff525961,0xff373a43,0xffd8c9b8,
    0xffeb5457,0xffe36b44,0xfff39746,0xffffbd52,0xfff7e45e,0xfff6e9a3,0xffa87a56,0xff714d43,
    0xffc3df55,0xff86c847,0xff4eae51,0xff288049,0xff2f9d71,0xff68d2a7,0xffaddfc4,0xffd7edac,
    0xff56c3b8,0xff3a9d9f,0xff53bccf,0xff92dce7,0xff53a6e8,0xff497ad8,0xff3453a2,0xff9dbeef,
    0xff7770d5,0xff9c80e1,0xffc6a9ff,0xffd3bbe9,0xffa861c4,0xff79398c,0xffb062a4,0xffdd85c6,
    0xffed86b0,0xfff3549c,0xffc63e7d,0xffffa8bf,0xffe86e75,0xffedaa8b,0xffffc3a2,0xffe7b3d1
};
class ColourPalette final : public Component {
    struct Swatch final : Button {
        const Colour colour;
        const bool defaultSwatch;
        bool selected=false;
        Swatch(Colour value,const String& name,bool isDefault)
            : Button(name),colour(value),defaultSwatch(isDefault) {setTitle(name);setTooltip(name);}
        void paintButton(Graphics& g,bool over,bool down) override {
            const auto area=getLocalBounds().reduced(2).toFloat();
            g.setColour(down?colour.darker(.25f):colour);g.fillRoundedRectangle(area,2.f);
            if(over || selected || hasKeyboardFocus(false)){
                g.setColour(colour.contrasting());g.drawRoundedRectangle(area.reduced(.8f),2.f,1.5f);
            }
            if(defaultSwatch){
                g.setColour(colour.contrasting());g.setFont(ui::font(11.f,true));
                g.drawText("D",getLocalBounds().reduced(7,4),Justification::bottomLeft);
            }
        }
    };
public:
    ColourPalette(uint32 value,bool forTrack,std::function<void(uint32)> change) {
        const auto add=[this,value,change](uint32 arg,Colour swatchColour,bool isDefault){
            const auto name=isDefault?String("Default colour"):"#"+String::toHexString(int(arg&0xffffff)).paddedLeft('0',6);
            auto swatch=std::make_unique<Swatch>(swatchColour,name,isDefault);
            swatch->selected=arg==value;
            swatch->onClick=[this,arg,change]{
                change(arg);
                if(auto* box=findParentComponentOfClass<CallOutBox>())box->dismiss();
            };
            addAndMakeVisible(*swatch);swatches.push_back(std::move(swatch));
        };
        add(forTrack?0:editorColours[0],Colour(forTrack?0xff888e99:editorColours[0]),true);
        for(auto colour:editorColours)if(forTrack || colour!=editorColours[0])add(colour,Colour(colour),false);
        setSize(12+columns*tileWidth,12+int((swatches.size()+columns-1)/columns)*tileHeight);
    }
    void paint(Graphics& g) override {g.fillAll(ui::panel);}
    void resized() override {
        for(size_t i=0;i<swatches.size();++i)
            swatches[i]->setBounds(6+int(i%columns)*tileWidth,6+int(i/columns)*tileHeight,tileWidth,tileHeight);
    }
private:
    static constexpr int columns=7,tileWidth=45,tileHeight=35;
    std::vector<std::unique_ptr<Swatch>> swatches;
};

class ShortcutTable final : public Component, private TableListBoxModel {
public:
    std::function<void(int)> change;
    std::function<void()> restore;
    std::function<String(int)> value;
    ShortcutTable(StringArray names,std::function<String(int)> keys)
        : value(std::move(keys)),commands(std::move(names)) {
        addAndMakeVisible(search);search.setFont(ui::font(14));
        search.setTextToShowWhenEmpty("Search commands or shortcuts",ui::subtle);
        search.onTextChange=[this]{refresh();};
        table.setModel(this);
        table.setRowHeight(35);
        table.getHeader().addColumn("Command",1,350);
        table.getHeader().addColumn("Shortcut",2,185);
        addAndMakeVisible(table);
        edit.setButtonText("Change shortcut");defaults.setButtonText("Restore defaults");
        edit.onClick=[this]{editRow(table.getSelectedRow());};
        defaults.onClick=[this]{if(restore)restore();refresh();};
        addAndMakeVisible(edit);addAndMakeVisible(defaults);
        setSize(600,440);refresh();
    }
    ~ShortcutTable() override {table.setModel(nullptr);}
    void refresh() {
        rows.clear();
        for(int i=0;i<commands.size();++i)
            if(commands[i].isNotEmpty() && (commands[i].containsIgnoreCase(search.getText()) || value(i+1).containsIgnoreCase(search.getText())))rows.push_back(i);
        table.updateContent();table.repaint();
        edit.setEnabled(isPositiveAndBelow(table.getSelectedRow(),getNumRows()));
    }
    void resized() override {
        auto area=getLocalBounds().reduced(17);
        search.setBounds(area.removeFromTop(34));area.removeFromTop(8);
        auto bottom=area.removeFromBottom(36);edit.setBounds(bottom.removeFromRight(147));defaults.setBounds(bottom.removeFromLeft(145));
        table.setBounds(area.withTrimmedBottom(8));
        table.getHeader().setColumnWidth(1,int(table.getWidth()*.65f));
        table.getHeader().setColumnWidth(2,int(table.getWidth()*.31f));
    }
private:
    StringArray commands;
    std::vector<int> rows;
    TextEditor search;
    TableListBox table;
    TextButton edit,defaults;
    int getNumRows() override {return int(rows.size());}
    void paintRowBackground(Graphics& g,int row,int,int,bool selected) override {
        g.fillAll(selected?(ui::lightTheme?Colour(0xffb2cbb4):Colour(0xff394c35)):row%2?ui::panel:ui::surface(0xff292b2d));
    }
    void paintCell(Graphics& g,int row,int column,int w,int h,bool) override {
        if(!isPositiveAndBelow(row,getNumRows()))return;
        const auto command=rows[size_t(row)];
        g.setFont(ui::font(14));g.setColour(column==1?ui::text:ui::mint);
        g.drawFittedText(column==1?commands[command]:value(command+1),11,0,w-19,h,Justification::centredLeft,1);
    }
    void selectedRowsChanged(int i) override {edit.setEnabled(isPositiveAndBelow(i,getNumRows()));}
    void cellDoubleClicked(int i,int,const MouseEvent&) override {editRow(i);}
    void returnKeyPressed(int i) override {editRow(i);}
    void editRow(int i) {if(change && isPositiveAndBelow(i,getNumRows()))change(rows[size_t(i)]+1);}
};

class MoveMidiPanel final : public Component {
public:
    MoveMidiPanel(StringArray patternNames,int activePattern,int activeTrack,bool selected,
                  std::function<bool(int,int,bool,bool)> move,std::function<StringArray(int)> listTracks)
          : destinationTracks(std::move(listTracks)) {
        names[0].setText("Destination pattern",dontSendNotification);
        names[1].setText("Destination MIDI track",dontSendNotification);
        for(auto& label:names){label.setFont(ui::font(14));addAndMakeVisible(label);}
        for(int i=0;i<patternNames.size();++i)
            pattern.addItem(patternNames[i],i+1);
        addAndMakeVisible(pattern);addAndMakeVisible(track);
        pattern.onChange=[this]{refreshTracks();};
        pattern.setSelectedId(activePattern+1,dontSendNotification);refreshTracks();
        track.setSelectedId(activeTrack+1,dontSendNotification);
        if(track.getSelectedId()==0)track.setSelectedItemIndex(0,dontSendNotification);
        selection.setButtonText("Move only selected notes");
        selection.setEnabled(selected);selection.setToggleState(selected,dontSendNotification);
        clone.setButtonText("Keep MIDI on the source track");
        clone.onClick=[this]{apply.setButtonText(clone.getToggleState()?"Copy":"Move");};
        addAndMakeVisible(clone);addAndMakeVisible(selection);addAndMakeVisible(apply);
        apply.getProperties().set("solid",true);
        apply.onClick=[this,move]{
            if(pattern.getSelectedId()>0 && track.getSelectedId()>0 &&
               move(pattern.getSelectedId()-1,track.getSelectedId()-1,selection.getToggleState(),clone.getToggleState()))
                if(auto* dialog=findParentComponentOfClass<DialogWindow>())dialog->exitModalState(1);
        };
        setSize(448,218);
    }
    void resized() override {
        auto area=getLocalBounds().reduced(16);
        for(size_t i=0;i<2;++i){
            auto row=area.removeFromTop(40).reduced(0,4);
            names[i].setBounds(row.removeFromLeft(153));(i==0?pattern:track).setBounds(row);
        }
        selection.setBounds(area.removeFromTop(33));clone.setBounds(area.removeFromTop(33));
        apply.setBounds(area.removeFromBottom(32).removeFromRight(100));
    }
private:
    ComboBox pattern,track;
    std::array<Label,2> names;
    ToggleButton selection,clone;
    TextButton apply{"Move"};
    std::function<StringArray(int)> destinationTracks;
    void refreshTracks() {
        track.clear(dontSendNotification);
        if(!pattern.getSelectedId())return;
        auto choices=destinationTracks(pattern.getSelectedId()-1);
        for(int i=0;i<choices.size();++i)if(choices[i].isNotEmpty())track.addItem(choices[i],i+1);
        track.setSelectedItemIndex(0,dontSendNotification);
        apply.setEnabled(track.getNumItems()>0);
    }
};
}
