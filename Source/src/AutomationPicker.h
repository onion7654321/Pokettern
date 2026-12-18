#pragma once
#include "Engine.h"
#include "Typography.h"

namespace pp {
class AutomationPicker final : public Component, private ListBoxModel {
public:
    AutomationPicker(std::vector<PluginParameterInfo> source,std::set<FxParameterKey> automated,std::function<void(const PluginParameterInfo&)> pick)
        : parameters(std::move(source)),used(std::move(automated)),chosen(std::move(pick)) {
        setSize(536,435);
        addAndMakeVisible(filter);
        filter.setFont(ui::font(13.f));
        filter.setTextToShowWhenEmpty("Search plug-in or parameter",Colour(0xff9fa4af));
        filter.onTextChange=[this]{applyFilter();};
        filter.onReturnKey=[this]{choose(list.getSelectedRow());};
        addAndMakeVisible(list);
        list.setRowHeight(32);
        list.setColour(ListBox::backgroundColourId,Colour(0xff1d1e21));
        use.setButtonText("Show envelope");
        use.onClick=[this]{choose(list.getSelectedRow());};
        addAndMakeVisible(use);
        addAndMakeVisible(summary);
        summary.setFont(ui::font(12.f));
        summary.setColour(Label::textColourId,Colour(0xffb8bdc7));
        applyFilter();
    }
    ~AutomationPicker() override {list.setModel(nullptr);}
    void resized() override {
        auto area=getLocalBounds().reduced(16);
        filter.setBounds(area.removeFromTop(34));
        area.removeFromTop(9);
        auto footer=area.removeFromBottom(34);
        use.setBounds(footer.removeFromRight(150));
        summary.setBounds(footer);
        area.removeFromBottom(8);
        list.setBounds(area);
    }
private:
    std::vector<PluginParameterInfo> parameters;
    std::set<FxParameterKey> used;
    std::vector<size_t> visible;
    std::function<void(const PluginParameterInfo&)> chosen;
    TextEditor filter;
    ListBox list{{},this};
    Label summary;
    TextButton use;
    int getNumRows() override {return int(visible.size());}
    void paintListBoxItem(int row,Graphics& g,int w,int h,bool selected) override {
        if(!isPositiveAndBelow(row,int(visible.size())))return;
        const auto& param=parameters[visible[size_t(row)]];
        if(selected)g.fillAll(Colour(0xff334c42));
        else if(row%2)g.fillAll(Colour(0xff222327));
        const int split=w*2/5;
        g.setFont(ui::font(12.f));
        g.setColour(Colour(0xffb9bec8));
        g.drawText(param.pluginName,10,0,split-17,h,Justification::centredLeft,true);
        g.setColour(Colour(0xffeff0f2));
        g.drawText(param.name,split+12,0,w-split-70,h,Justification::centredLeft,true);
        if(used.contains(param.key)){g.setColour(ui::mint);g.fillEllipse(float(split),h*.5f-3.f,6.f,6.f);}
        g.setColour(Colour(0xffb9bec8));
        g.drawText(String(roundToInt(param.value*100./envelopeValueMax))+"%",w-54,0,43,h,Justification::centredRight,true);
    }
    void applyFilter() {
        const auto query=filter.getText().trim();
        visible.clear();
        for(size_t i=0;i<parameters.size();++i){
            const auto& param=parameters[i];
            if(query.isEmpty() || (param.pluginName+" "+param.name).containsIgnoreCase(query))visible.push_back(i);
        }
        list.updateContent();
        if(!visible.empty())list.selectRow(0);
        use.setEnabled(!visible.empty());
        summary.setText(String(visible.size())+" parameter(s)",dontSendNotification);
        list.repaint();
    }
    void listBoxItemDoubleClicked(int row,const MouseEvent&) override {choose(row);}
    void returnKeyPressed(int row) override {choose(row);}
    void choose(int row) {
        if(!isPositiveAndBelow(row,int(visible.size())))return;
        if(auto* window=findParentComponentOfClass<DialogWindow>())window->exitModalState(0);
        if(chosen)chosen(parameters[visible[size_t(row)]]);
    }
};
}
