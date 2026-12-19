#pragma once
#include "ToolButton.h"

namespace pp {
class FxPanel final : public Component, private ListBoxModel {
public:
    enum Filter { all=1,effects,instruments,favourites,creators };
    std::function<void(const PluginDescription&)> load;
    std::function<void()> scan,browse,favouritesChanged;

    FxPanel() {
        heading.setFont(ui::font(11,true));
        heading.setColour(Label::textColourId,ui::subtle);
        heading.setText("VST BROWSER",dontSendNotification);
        addAndMakeVisible(heading);
        addAndMakeVisible(list);
        list.setRowHeight(39);
        list.setColour(ListBox::backgroundColourId,ui::panel);
        list.getVerticalScrollBar().setColour(ScrollBar::thumbColourId,ui::surface(0xff53565c));
        list.setModel(this);

        search.setFont(ui::font(12));
        search.setTextToShowWhenEmpty("Ctrl+F to find",ui::dim);
        search.onTextChange=[this]{updateResults();};
        search.onReturnKey=[this]{
            const int row=list.getSelectedRow();
            if(pluginAt(row)){openRow(row);return;}
            for(int i=0;i<getNumRows();++i)if(pluginAt(i)){openRow(i);return;}
        };
        addAndMakeVisible(search);
        for(const auto pair:std::array<std::pair<int,const char*>,5>{
            {{all,"All"},{instruments,"Instrument"},{effects,"Effect"},{favourites,"Favourite"},{creators,"Creator"}}})
            kind.addItem(pair.second,pair.first);
        kind.setSelectedId(all,dontSendNotification);
        kind.onChange=[this]{resized();updateResults();};
        addAndMakeVisible(kind);

        creator.onChange=[this]{updateResults();};
        creator.setTooltip("Filter by the creator listed in the plug-in metadata");
        addChildComponent(creator);

        scanButton.setButtonText("Scan");
        scanButton.setTooltip("Scan for new or updated VST plug-ins. Right-click to open a file.");
        scanButton.getProperties().set("solid",true);
        scanButton.onClick=[this]{if(scan)scan();};
        scanButton.menuAction=[this]{askToBrowse();};
        addAndMakeVisible(scanButton);
    }
    ~FxPanel() override {list.setModel(nullptr);}
    void setFilter(int id) {
        kind.setSelectedId(id,dontSendNotification);
        resized();updateResults();
    }
    void focusSearch(){search.grabKeyboardFocus();search.selectAll();}
    void setCanLoad(bool enabled){canLoad=enabled;}
    const StringArray& favouriteIds() const {return starred;}
    void setFavourites(StringArray ids){starred=std::move(ids);updateResults();}

    void setPlugins(Array<PluginDescription> types) {
        catalog=std::move(types);
        std::sort(catalog.begin(),catalog.end(),[](const auto& a,const auto& b){
            const int group=creatorName(a).compareNatural(creatorName(b));
            return group!=0?group<0:a.name.compareNatural(b.name)<0;
        });
        const auto previous=creator.getText();
        StringArray names;
        for(const auto& type:catalog)
            if(type.isInstrument || isAudioEffect(type))names.addIfNotAlreadyThere(creatorName(type),true);
        names.sortNatural();
        creator.clear(dontSendNotification);
        creator.addItem("All creators",1);
        creator.addItemList(names,2);
        const int index=names.indexOf(previous,true);
        creator.setSelectedId(index<0?1:index+2,dontSendNotification);
        updateResults();
    }
    const PluginDescription* findPlugin(const String& id) const {
        for(const auto& type:catalog)if(keyFor(type)==id)return &type;
        return nullptr;
    }
    void paint(Graphics& g) override {g.fillAll(ui::panel);}
    void resized() override {
        auto area=getLocalBounds().reduced(8,6);
        auto top=area.removeFromTop(24);
        scanButton.setBounds(top.removeFromRight(48));
        heading.setBounds(top);
        area.removeFromTop(8);
        auto filters=area.removeFromTop(28);
        kind.setBounds(filters.removeFromRight(jlimit(86,109,filters.getWidth()*2/5)));
        search.setBounds(filters.withTrimmedRight(4));
        const bool showCreator=kind.getSelectedId()==creators;
        creator.setVisible(showCreator);
        if(showCreator){
            area.removeFromTop(5);
            creator.setBounds(area.removeFromTop(28));
        }
        area.removeFromTop(7);
        list.setBounds(area);
    }
private:
    Label heading;
    TextEditor search;
    ComboBox kind,creator;
    ToolButton scanButton;
    ListBox list;
    Array<PluginDescription> catalog;
    struct Row {int plugin=-1;String heading;bool collapsed=false;};
    std::vector<Row> matches;
    StringArray starred,collapsedCreators;
    bool canLoad=false;

    static String keyFor(const PluginDescription& type){return type.createIdentifierString();}
    static String creatorName(const PluginDescription& type){
        return type.manufacturerName.trim().isEmpty()?String("Unknown creator"):type.manufacturerName;
    }
    const PluginDescription* pluginAt(int row) const {
        if(!isPositiveAndBelow(row,int(matches.size())))return nullptr;
        const int index=matches[size_t(row)].plugin;
        return index>=0?&catalog.getReference(index):nullptr;
    }
    const Row* headingAt(int row) const {
        if(!isPositiveAndBelow(row,int(matches.size())))return nullptr;
        const auto& item=matches[size_t(row)];
        return item.plugin<0?&item:nullptr;
    }
    void updateResults(const String& selectCreator={}) {
        matches.clear();
        const auto query=search.getText().trim();
        const auto filter=kind.getSelectedId();
        String previous;
        bool collapsed=false;
        int selectedHeader=-1;
        for(int i=0;i<catalog.size();++i){
            const auto& type=catalog.getReference(i);
            if(!type.isInstrument && !isAudioEffect(type))continue;
            if(filter==effects && !isAudioEffect(type))continue;
            if(filter==instruments && !type.isInstrument)continue;
            if(filter==favourites && !starred.contains(keyFor(type)))continue;
            if(filter==creators && creator.getSelectedId()>1 && !creatorName(type).equalsIgnoreCase(creator.getText()))continue;
            if(query.isNotEmpty() && !type.name.containsIgnoreCase(query) && !creatorName(type).containsIgnoreCase(query))continue;
            const auto group=creatorName(type);
            if(!group.equalsIgnoreCase(previous)) {
                collapsed=collapsedCreators.contains(group,true);
                if(group==selectCreator)selectedHeader=int(matches.size());
                matches.push_back({-1,group,collapsed});
                previous=group;
            }
            if(!collapsed)matches.push_back({i,{}});
        }
        list.deselectAllRows();list.updateContent();
        if(selectedHeader>=0)list.selectRow(selectedHeader);
        list.repaint();
    }
    void toggleCreator(int row) {
        const auto* header=headingAt(row);
        if(!header)return;
        const auto name=header->heading;
        if(header->collapsed)collapsedCreators.removeString(name,true);
        else collapsedCreators.add(name);
        updateResults(name);
    }
    void toggleFavourite(const String& id) {
        if(starred.contains(id))starred.removeString(id);
        else starred.add(id);
        if(kind.getSelectedId()==favourites)updateResults();else list.repaint();
        if(favouritesChanged)favouritesChanged();
    }
    int getNumRows() override {return int(matches.size());}
    void paintListBoxItem(int row,Graphics& g,int w,int h,bool selected) override {
        g.fillAll(ui::panel);
        const auto* type=pluginAt(row);
        if(!type){
            const auto* header=headingAt(row);
            if(!header)return;
            g.setColour(selected?ui::surface(0xff364740):ui::raised);
            g.fillRect(0,7,w,h-7);
            const float x=13.f,y=(h+7.f)*.5f;
            Path arrow;
            if(header->collapsed){
                arrow.startNewSubPath(x-1.5f,y-3.5f);arrow.lineTo(x+2.f,y);arrow.lineTo(x-1.5f,y+3.5f);
            }else{
                arrow.startNewSubPath(x-3.5f,y-1.5f);arrow.lineTo(x,y+2.f);arrow.lineTo(x+3.5f,y-1.5f);
            }
            g.setColour(ui::subtle);g.strokePath(arrow,PathStrokeType(1.25f));
            g.setColour(ui::subtle);g.setFont(ui::font(11.5f,true));
            g.drawText(header->heading,26,7,w-33,h-7,Justification::centredLeft,true);
            return;
        }
        if(selected){
            g.setColour(ui::surface(0xff364740));
            g.fillRoundedRectangle(1,0,float(w-2),float(h-1),3);
        }
        const bool favourite=starred.contains(keyFor(*type));
        g.setColour(ui::text);g.setFont(ui::font(12.f,true));
        g.drawText(type->name,7,2,w-38,17,Justification::centredLeft,true);
        g.setColour(ui::subtle);g.setFont(ui::font(10.5f));
        g.drawText(String(type->isInstrument?"Instrument":"Effect")+"  /  "+type->pluginFormatName,
                   7,19,w-38,15,Justification::centredLeft,true);
        ui::drawIcon(g,favourite?"Favourite filled":"Favourite",
            Rectangle<float>(float(w-25),float(h-16)*.5f,16,16),favourite?ui::accent:ui::dim);
    }
    String getTooltipForRow(int row) override {
        if(const auto* type=pluginAt(row))return type->name+" / "+creatorName(*type)+" / Click the star to favourite";
        if(const auto* header=headingAt(row))return (header->collapsed?"Expand ":"Collapse ")+header->heading;
        return {};
    }
    void openRow(int row){
        if(const auto* type=pluginAt(row);type && canLoad && load)load(*type);
    }
    void listBoxItemDoubleClicked(int row,const MouseEvent& e) override {
        if(e.x<list.getViewport()->getViewWidth()-29)openRow(row);
    }
    void returnKeyPressed(int row) override {if(headingAt(row))toggleCreator(row);else openRow(row);}
    void listBoxItemClicked(int row,const MouseEvent& e) override {
        const auto* type=pluginAt(row);
        if(!type){
            if(!e.mods.isPopupMenu() && e.getNumberOfClicks()==1)toggleCreator(row);
            return;
        }
        const auto id=keyFor(*type);
        if(e.mods.isPopupMenu()){
            PopupMenu menu;
            menu.addItem(1,"Load on selected track",canLoad);
            menu.addItem(2,starred.contains(id)?"Remove from favourites":"Add to favourites");
            menu.setLookAndFeel(&getLookAndFeel());
            menu.showMenuAsync(PopupMenu::Options().withTargetScreenArea({e.getScreenX(),e.getScreenY(),1,1}),
                [safe=Component::SafePointer<FxPanel>(this),id](int choice){
                    if(!safe)return;
                    if(choice==1 && safe->canLoad && safe->load)
                        if(const auto* plugin=safe->findPlugin(id))safe->load(*plugin);
                    if(choice==2)safe->toggleFavourite(id);
                });
        }else if(e.x>=list.getViewport()->getViewWidth()-29)toggleFavourite(id);
    }
    var getDragSourceDescription(const SparseSet<int>& selected) override {
        if(selected.size()>0)
            if(const auto* type=pluginAt(selected[0]))return "PocketPlugin:"+keyFor(*type);
        return {};
    }
    void askToBrowse(){
        PopupMenu menu;
        menu.addItem(1,"Scan plug-ins",bool(scan));
        menu.addItem(2,"Open VST file...",canLoad && bool(browse));
        menu.setLookAndFeel(&getLookAndFeel());
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(scanButton),
            [safe=Component::SafePointer<FxPanel>(this)](int choice){
                if(!safe)return;
                if(choice==1 && safe->scan)safe->scan();
                if(choice==2 && safe->canLoad && safe->browse)safe->browse();
            });
    }
};
}
