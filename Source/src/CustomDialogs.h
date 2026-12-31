#pragma once
#include "Roll.h"

namespace pp {
class ActionPage final : public Component {
public:
    ActionPage() {setSize(530,340);}
    void action(const String& caption,std::function<void()> fn){
        auto item=std::make_unique<TextButton>(caption);
        item->onClick=std::move(fn);
        item->getProperties().set("solid",true);
        addAndMakeVisible(*item);rows.push_back(std::move(item));resized();
    }
    void toggle(const String& caption,bool enabled,std::function<void(bool)> fn){
        auto box=std::make_unique<ToggleButton>(caption);
        box->setToggleState(enabled,dontSendNotification);
        box->onClick=[ptr=box.get(),fn=std::move(fn)]{fn(ptr->getToggleState());};
        addAndMakeVisible(*box);rows.push_back(std::move(box));resized();
    }
    void text(const String& content){
        auto reading=std::make_unique<Label>();
        reading->setFont(ui::font(12));
        reading->setText(content,dontSendNotification);
        reading->setJustificationType(Justification::centredLeft);
        addAndMakeVisible(*reading);rows.push_back(std::move(reading));resized();
    }
    void resized() override{
        auto space=getLocalBounds().reduced(20,10);
        for(auto& item:rows)item->setBounds(space.removeFromTop(38).reduced(0,3));
    }
private:
    std::vector<std::unique_ptr<Component>> rows;
};

class NoteToolPanel final : public Component {
public:
    NoteToolPanel(NoteCommand command,std::function<void(NoteEditOptions)> submit) {
        const bool split=command==NoteCommand::split;
        const bool strum=command==NoteCommand::strum;
        const bool legato=command==NoteCommand::legato;
        const bool quantize=command==NoteCommand::quantize;
        const bool swing=command==NoteCommand::swing;
        const bool withGrid=!strum && !legato;
        if(withGrid) {
            setupLabel(gridLabel,split?"Grid for cuts":"Resolution");
            grid.addItem("Current grid",1);
            for(size_t i=2;i<fixedGridTicks.size();++i)grid.addItem(gridLabels[i],int(i)+2);
            grid.setSelectedId(1,dontSendNotification);
            addAndMakeVisible(grid);
        }
        if(strum || split){
            setupLabel(modeLabel,strum?"Direction":"Cut mode");
            mode.addItemList(strum?StringArray{"Low to high","High to low"}:StringArray{"Equal parts","On grid"},1);
            mode.setSelectedId(1,dontSendNotification);addAndMakeVisible(mode);
        }
        setupLabel(amountLabel,quantize?"Strength":strum?"Note spacing":split?"Parts per note":
                  legato?"Gate":swing?"Swing":"Length in steps");
        amount.setSliderStyle(Slider::LinearHorizontal);
        amount.setTextBoxStyle(Slider::TextBoxRight,false,88,26);
        if(quantize || legato){amount.setRange(quantize?0:10,100,1);amount.setValue(100);amount.setTextValueSuffix(" %");}
        else if(strum){amount.setRange(0,96,1);amount.setValue(4);amount.setTextValueSuffix(" ticks");}
        else if(split){amount.setRange(2,32,1);amount.setValue(2);}
        else if(swing){amount.setRange(50,75,1);amount.setValue(58);amount.setTextValueSuffix(" %");}
        else {amount.setRange(1,16,1);amount.setValue(1);}
        addAndMakeVisible(amount);
        if(quantize || strum){
            extra.setButtonText(quantize?"Quantize note ends as well":"Keep original end when possible");
            extra.setToggleState(strum,dontSendNotification);
            addAndMakeVisible(extra);
        }
        if(split){
            grid.setEnabled(false);
            mode.onChange=[this]{
                const bool gridMode=mode.getSelectedId()==2;
                grid.setEnabled(gridMode);amount.setEnabled(!gridMode);
            };
        }
        apply.getProperties().set("solid",true);
        apply.setColour(TextButton::buttonColourId,ui::surface(0xff2d6042));
        apply.onClick=[this,split,submit=std::move(submit)]{
            const int index=grid.getSelectedId()-2;
            const int division=isPositiveAndBelow(index,int(fixedGridTicks.size()))?fixedGridTicks[size_t(index)]:0;
            apply.setEnabled(false);
            submit({division,int(amount.getValue()),std::max(0,mode.getSelectedId()-1),
                    extra.getToggleState(),split && mode.getSelectedId()==2});
            if(auto* dialog=findParentComponentOfClass<DialogWindow>())dialog->exitModalState(1);
        };
        addAndMakeVisible(apply);
        setSize(430,70+35*(1+int(withGrid)+int(strum || split)+int(quantize || strum)));
    }
    void resized() override {
        auto space=getLocalBounds().reduced(16,12);
        const auto field=[&](Label& label,Component& ctrl){
            if(!ctrl.isVisible())return;
            auto line=space.removeFromTop(35).reduced(0,3);
            label.setBounds(line.removeFromLeft(130));
            ctrl.setBounds(line);
        };
        field(modeLabel,mode);field(gridLabel,grid);field(amountLabel,amount);
        if(extra.isVisible())extra.setBounds(space.removeFromTop(29));
        apply.setBounds(space.removeFromBottom(31).removeFromRight(105));
    }
private:
    Label gridLabel,modeLabel,amountLabel;
    ComboBox grid,mode;
    Slider amount;
    ToggleButton extra;
    TextButton apply{"Apply"};
    void setupLabel(Label& label,const String& name) {
        label.setText(name,dontSendNotification);label.setFont(ui::font(13));
        addAndMakeVisible(label);
    }
};

struct ExportSettingsData {
    int format=1,scope=1,startTick=0,endTick=0,rate=44100,source=0;
    bool mono=false,normalize=false,effects=true;
};

struct ExportTimeline {
    String name;
    std::vector<int> patterns;
    std::vector<std::pair<int,Meter>> bars;
    int length=0,start=0,end=0;
    String position(int tick) const {
        if(tick==length)return String(int(bars.size())+1)+".1.0";
        auto next=std::upper_bound(bars.begin(),bars.end(),tick,[](int t,const auto& bar){return t<bar.first;});
        if(next==bars.begin())return "1.1.0";
        const auto& [at,meter]=*std::prev(next);
        return String(int(next-bars.begin()))+"."+String((tick-at)/meter.beat()+1)+"."+String((tick-at)%meter.beat());
    }
    std::optional<int> tick(String input) const {
        const auto parts=StringArray::fromTokens(input.trim(),".","");
        if(parts.size()!=3)return {};
        for(const auto& part:parts)if(part.isEmpty() || part.length()>7 || !part.containsOnly("0123456789"))return {};
        const auto bar=parts[0].getIntValue(),beat=parts[1].getIntValue(),sub=parts[2].getIntValue();
        if(bar==int(bars.size())+1 && beat==1 && sub==0)return length;
        if(!isPositiveAndBelow(bar-1,int(bars.size())))return {};
        const auto [at,meter]=bars[size_t(bar-1)];
        if(!isPositiveAndBelow(beat-1,meter.numerator) || !isPositiveAndBelow(sub,meter.beat()))return {};
        return at+(beat-1)*meter.beat()+sub;
    }
};

class ExportSettingsPanel final : public Component {
public:
    ExportSettingsPanel(bool quick,std::vector<ExportTimeline> options,std::function<void(ExportSettingsData)> submit)
        : timelines(std::move(options)) {
        static const StringArray captions{"Source","Tracks","Start position","End position","Sample rate","Channels","Export type"};
        for(int i=0;i<captions.size();++i){
            labels[size_t(i)].setText(captions[i],dontSendNotification);
            labels[size_t(i)].setFont(ui::font(13));
            addAndMakeVisible(labels[size_t(i)]);
        }
        for(int i=0;i<int(timelines.size());++i)source.addItem(timelines[size_t(i)].name,i+1);
        source.setSelectedId(1,dontSendNotification);
        source.onChange=[this]{setRange();};
        for(auto* position:{&first,&last}){
            position->setFont(ui::font(13));
            position->setInputRestrictions(24,"0123456789.");
            position->setTooltip("Enter bar.beat.tick, for example 2.1.0");
        }
        addAndMakeVisible(rangeError);
        rangeError.setFont(ui::font(11));
        rangeError.setColour(Label::textColourId,Colours::salmon);
        setRange();
        for(auto* c:std::array<Component*,9>{&source,&scope,&first,&last,&rate,&channels,&normalize,&effects,&save})
            addAndMakeVisible(*c);
        for(int h:{44100,48000,88200,96000})rate.addItem(String(h)+" Hz",h);
        rate.setSelectedId(44100,dontSendNotification);
        channels.addItemList({"Stereo","Mono"},1);channels.setSelectedId(1,dontSendNotification);
        effects.setToggleState(true,dontSendNotification);
        const StringArray names{"WAV","MP3","MIDI","OGG"};
        for(int i=0;i<names.size();++i){
            auto& option=formats[size_t(i)];
            option.setButtonText(names[i]);
            option.setRadioGroupId(1,dontSendNotification);
            option.onClick=[this,i,quick]{
                format=std::array{1,4,3,2}[size_t(i)];
                updateFormat(quick,scope.getSelectedId());
            };
            addAndMakeVisible(option);
        }
        format=quick?3:1;
        formats[quick?2:0].setToggleState(true,dontSendNotification);
        updateFormat(quick,quick?2:1);
        save.getProperties().set("solid",true);
        save.setColour(TextButton::buttonColourId,ui::surface(0xff2d6042));
        save.onClick=[this,submit=std::move(submit)]{
            const bool audio=format!=3;
            const auto index=std::max(0,source.getSelectedId()-1);
            const auto& timeline=timelines[size_t(index)];
            const auto from=timeline.tick(first.getText()),to=timeline.tick(last.getText());
            if(!from || !to || *from>=*to){
                rangeError.setText("Enter a valid start and end as bar.beat.tick.",dontSendNotification);
                return;
            }
            submit({format,scope.getSelectedId(),*from,*to,rate.getSelectedId(),index,
                    channels.getSelectedId()==2,audio && normalize.getToggleState(),
                    !audio || effects.getToggleState()});
        };
        setSize(501,367);
    }
    void resized() override {
        auto rows=getLocalBounds().reduced(23,15);
        auto field=[&](int fieldIndex,Component& widget){
            auto row=rows.removeFromTop(36).reduced(0,4);
            labels[size_t(fieldIndex)].setBounds(row.removeFromLeft(117));widget.setBounds(row);
        };
        field(0,source);
        field(1,scope);
        auto time=rows.removeFromTop(36).reduced(0,4);
        labels[2].setBounds(time.removeFromLeft(117));first.setBounds(time.removeFromLeft(98));
        time.removeFromLeft(12);labels[3].setBounds(time.removeFromLeft(88));last.setBounds(time.removeFromLeft(98));
        auto checkboxes=rows.removeFromTop(36);
        effects.setBounds(checkboxes.removeFromLeft(155).withSizeKeepingCentre(155,24));
        normalize.setBounds(checkboxes.removeFromLeft(130).withSizeKeepingCentre(130,24));
        field(4,rate);
        field(5,channels);
        auto choices=rows.removeFromTop(41).reduced(0,2);
        labels[6].setBounds(choices.removeFromLeft(117));
        const int optionWidth=choices.getWidth()/4;
        for(auto& option:formats)option.setBounds(choices.removeFromLeft(optionWidth));
        auto bottom=rows.removeFromBottom(33);
        save.setBounds(bottom.removeFromRight(112));
        rangeError.setBounds(bottom);
    }
private:
    void updateFormat(bool quick,int selectedScope) {
        const bool midi=format==3;
        scope.clear(dontSendNotification);
        scope.addItem(midi?"All tracks in one MIDI file":"Master",1);
        scope.addItem(midi?(quick?"Current track":"Selected tracks (one MIDI file each)"):"Selected track",2);
        scope.addItem(midi?"All tracks (one MIDI file each)":"All tracks as stems",3);
        scope.setSelectedId(selectedScope,dontSendNotification);
        for(auto* c:std::array<Component*,4>{&rate,&channels,&normalize,&effects})c->setEnabled(!midi);
    }
    int format=1;
    std::array<Label,7> labels;
    std::vector<ExportTimeline> timelines;
    Label rangeError;
    ComboBox source,scope,rate,channels;
    TextEditor first,last;
    void setRange(){
        const auto& timeline=timelines[size_t(std::max(0,source.getSelectedId()-1))];
        first.setText(timeline.position(timeline.start),false);
        last.setText(timeline.position(timeline.end),false);
        rangeError.setText({},dontSendNotification);
    }
    std::array<ToggleButton,4> formats;
    ToggleButton normalize{"Normalize"},effects{"Include effects"};
    TextButton save{"Export..."};
};
}
