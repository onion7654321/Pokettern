#pragma once
#include "PianoTools.h"
#include "Icons.h"

namespace pp {
class PianoGeneratorPanel final : public Component {
    class Switch final : public Button {
    public:
        Switch(String caption,String detail={}) : Button(caption), subtext(std::move(detail)) {
            setButtonText(caption);
            setClickingTogglesState(true);
        }
        void paintButton(Graphics& g,bool hot,bool) override {
            auto area=getLocalBounds().toFloat();
            const auto toggle=area.removeFromRight(34.f).withSizeKeepingCentre(31.f,17.f);
            g.setColour(getToggleState()?Colour(0xffa5e271):ui::surface(0xff4d5056));
            g.fillRoundedRectangle(toggle,8.5f);
            g.setColour(getToggleState()?ui::surface(0xff24321c):ui::subtle);
            g.fillEllipse(toggle.getX()+(getToggleState()?17.f:3.f),toggle.getY()+3.f,11.f,11.f);
            g.setFont(ui::font(11.8f));
            g.setColour(hot?ui::text:ui::subtle);
            if(subtext.isNotEmpty()){
                g.setColour(ui::text);
                g.drawText(getButtonText(),area.removeFromTop(19.f),Justification::centredLeft,true);
                g.setFont(ui::font(10.f));g.setColour(ui::subtle);
                g.drawText(subtext,area,Justification::centredLeft,true);
            }else g.drawText(getButtonText(),area,Justification::centredLeft,true);
        }
    private:
        String subtext;
    };
public:
    static constexpr int panelWidth=306;
    using BuildDraft=std::function<PianoToolDraft(const PianoToolOptions&)>;
    PianoGeneratorPanel(PianoTool tool,String laneName,
                        bool selected,BuildDraft build)
        : mode(tool),trackName(std::move(laneName)),
          hasSelection(selected),buildDraft(std::move(build)) {
        initial.selectedOnly=selected;
        options=initial;
        setWantsKeyboardFocus(true);
        close.getProperties().set("smallIcon",true);
        close.setTooltip("Close Generator");
        close.onClick=[this]{if(onClose)onClose();};
        reset.getProperties().set("inspectorButton",true);
        reset.onClick=[this]{options=initial;buildControls();refreshDraft();};
        apply.getProperties().set("solid",true);
        apply.setColour(TextButton::buttonColourId,Colour(0xffa5e271));
        apply.setColour(TextButton::textColourOffId,Colour(0xff20281a));
        apply.onClick=[this]{if(draft.changed && onApply)onApply(draft.notes);};
        preview.setToggleState(true,dontSendNotification);
        preview.onClick=[this]{showDraft();};
        listen.getProperties().set("smallIcon",true);
        listen.onClick=[this]{
            preview.setToggleState(true,dontSendNotification);
            showDraft();
            if(onListen)onListen();
        };
        notice.setFont(ui::font(10.5f));
        notice.setColour(Label::textColourId,ui::subtle);
        notice.setJustificationType(Justification::centredLeft);
        notice.setBorderSize({});
        for(auto* item:std::array<Component*,7>{&viewport,&preview,&listen,&reset,&apply,&close,&notice})addAndMakeVisible(*item);
        viewport.setScrollBarsShown(true,false);
        viewport.setScrollBarThickness(8);
        viewport.setViewedComponent(&body,false);
        buildControls();
        setSize(panelWidth,preferredHeight());
    }
    ~PianoGeneratorPanel() override {
        building=true;
        viewport.setViewedComponent(nullptr,false);
    }
    std::function<void()> onClose,onListen;
    std::function<void(Notes)> onApply;
    std::function<void(const Notes*)> onPreview;
    PianoTool tool() const {return mode;}
    int preferredHeight() const {return body.getHeight()+header+footer+2;}
    void refreshDraft() {
        if(building || !buildDraft)return;
        draft=buildDraft(options);
        notice.setText(draft.message,dontSendNotification);
        notice.setTooltip(draft.message);
        apply.setEnabled(draft.changed);
        if(diagram)diagram->repaint();
        showDraft();
    }
    void paint(Graphics& g) override {
        const auto bounds=getLocalBounds().toFloat().reduced(.5f);
        g.setColour(ui::panel);g.fillRoundedRectangle(bounds,8.f);
        g.setColour(ui::line);g.drawRoundedRectangle(bounds,8.f,1.f);
        g.drawHorizontalLine(header,1.f,float(getWidth()-1));
        g.drawHorizontalLine(getHeight()-footer-1,1.f,float(getWidth()-1));
        const int titleSpace=getWidth()-126;
        g.setColour(ui::text);g.setFont(ui::font(14,true));
        g.drawText(pianoToolNames[int(mode)],14,9,titleSpace,19,Justification::centredLeft,true);
        g.setColour(ui::subtle);g.setFont(ui::font(10.5f));
        g.drawText(trackName+" / Piano roll",14,28,titleSpace,14,Justification::centredLeft,true);
    }
    bool wasMoved() const {return moved;}
    void mouseDown(const MouseEvent& e) override {
        if(e.mods.isLeftButtonDown() && e.y<header){
            dragOrigin=e.getScreenPosition();dragPosition=getPosition();dragging=true;
            setMouseCursor(MouseCursor::DraggingHandCursor);
        }
    }
    void mouseDrag(const MouseEvent& e) override {
        const auto* parent=getParentComponent();
        if(!dragging || !parent || !e.mouseWasDraggedSinceMouseDown())return;
        const auto at=dragPosition+e.getScreenPosition()-dragOrigin;
        setTopLeftPosition(jlimit(0,jmax(0,parent->getWidth()-getWidth()),at.x),
                           jlimit(0,jmax(0,parent->getHeight()-getHeight()),at.y));
        moved=true;
    }
    void mouseUp(const MouseEvent&) override {dragging=false;setMouseCursor(MouseCursor::NormalCursor);}
    void resized() override {
        auto area=getLocalBounds().reduced(1);
        auto top=area.removeFromTop(header-1).reduced(8,0);
        close.setBounds(top.removeFromRight(24).withSizeKeepingCentre(23,25));
        top.removeFromRight(5);
        preview.setBounds(top.removeFromRight(86).withSizeKeepingCentre(86,25));
        listen.setBounds(top.removeFromRight(28).withSizeKeepingCentre(25,25));
        auto bottom=area.removeFromBottom(footer).reduced(13,7);
        notice.setBounds(bottom.removeFromTop(15));
        reset.setBounds(bottom.removeFromLeft(64));
        apply.setBounds(bottom.removeFromRight(100));
        viewport.setBounds(area);
    }
private:
    bool dragging=false,moved=false;
    Point<int> dragOrigin,dragPosition;
    class Diagram final : public Component {
    public:
        explicit Diagram(PianoGeneratorPanel& owner):panel(owner){}
        void paint(Graphics& g) override {
            const auto area=getLocalBounds().reduced(1).toFloat();
            g.setColour(ui::surface(0xff45474c));g.fillRoundedRectangle(area.withHeight(8.f),2.f);
            const int count=panel.options.chop.byLength?jlimit(2,8,ppq/panel.options.chop.length):panel.options.chop.parts;
            const auto width=area.getWidth()/count;
            for(int i=0;i<count;++i){
                g.setColour(ui::tone(Colour(0xffa5e271),ui::panel,3.f).withMultipliedBrightness(1.f-i*.045f));
                const float gap=jmax(1.f,width*panel.options.chop.gap*.01f);
                g.fillRoundedRectangle(area.getX()+i*width,area.getY()+15.f,width-gap,12.f,2.f);
            }
        }
    private:
        PianoGeneratorPanel& panel;
    };

    static constexpr int header=52,footer=62;
    static constexpr int gutter=14,contentWidth=panelWidth-10,controlWidth=contentWidth-2*gutter;
    PianoTool mode;
    String trackName;
    bool hasSelection,building=false;
    BuildDraft buildDraft;
    PianoToolOptions options,initial;
    PianoToolDraft draft;
    Component body;
    Viewport viewport;
    std::vector<std::unique_ptr<Component>> fields;
    Diagram* diagram=nullptr;
    int y=10;
    Switch preview{"Preview"};
    TextButton listen{"Play"};
    TextButton reset{"Reset"},apply{"Apply"},close{"Close"};
    Label notice;

    template<class T,class... Args>
    T& put(Rectangle<int> bounds,Args&&... args) {
        auto item=std::make_unique<T>(std::forward<Args>(args)...);
        auto& result=*item;
        result.setBounds(bounds);
        body.addAndMakeVisible(result);
        fields.push_back(std::move(item));
        return result;
    }
    Rectangle<int> line(int height) {
        const Rectangle<int> bounds{gutter,y,controlWidth,height};
        y+=height+7;
        return bounds;
    }
    Label& caption(Rectangle<int> bounds,String title,Colour colour=ui::text,float size=12.f) {
        auto& label=put<Label>(bounds);
        label.setText(title,dontSendNotification);label.setFont(ui::font(size));
        label.setColour(Label::textColourId,colour);
        label.setJustificationType(Justification::centredLeft);label.setBorderSize({});
        return label;
    }
    void section(String name) {
        y+=5;
        caption(line(15),name,ui::tone(Colour(0xffa5e271)),10.5f).setFont(ui::font(10.5f,true));
    }
    ComboBox& choice(Rectangle<int> bounds,const String& name,const StringArray& values,int selected,std::function<void(int)> set) {
        auto& box=put<ComboBox>(bounds);
        box.addItemList(values,1);box.setSelectedId(selected+1,dontSendNotification);
        box.setName(name);box.setTooltip(name);
        box.onChange=[this,&box,set=std::move(set)]{
            if(box.getSelectedId()<=0)return;
            set(box.getSelectedId()-1);refreshDraft();
        };
        return box;
    }
    ComboBox& choiceRow(String name,const StringArray& values,int& selected) {
        auto row=line(31).reduced(0,2);
        const int width=jmax(118,row.getWidth()/2);
        auto box=row.removeFromRight(width);
        caption(row,name);
        return choice(box,name,values,selected,[&selected](int next){selected=next;});
    }
    void segments(String name,const StringArray& values,int selected,std::function<void(int)> set,bool disableFirst=false) {
        caption(line(15),name,ui::text,11.3f);
        auto row=line(26);
        std::vector<TextButton*> toggles;
        for(int i=0;i<values.size();++i){
            auto& button=put<TextButton>(row.removeFromLeft(row.getWidth()/(values.size()-i)).reduced(1,0),values[i]);
            button.getProperties().set("settingsSegment",true);
            button.setToggleState(selected==i,dontSendNotification);
            button.setEnabled(!(disableFirst && i==0));
            button.setTooltip(name+" / "+values[i]);
            toggles.push_back(&button);
        }
        for(int i=0;i<int(toggles.size());++i)
            toggles[size_t(i)]->onClick=[this,toggles,i,set]{
                set(i);
                for(int j=0;j<int(toggles.size());++j)toggles[size_t(j)]->setToggleState(i==j,dontSendNotification);
                refreshDraft();
            };
    }
    template<size_t N>
    void values(String name,const StringArray& labels,const std::array<int,N>& choices,int& target) {
        const auto index=std::find(choices.begin(),choices.end(),target)-choices.begin();
        segments(name,labels,int(index),[&target,choices](int selected){target=choices[size_t(selected)];});
    }
    void toggle(String name,bool& value,String detail={}) {
        auto& box=put<Switch>(line(detail.isNotEmpty()?35:25),name,std::move(detail));
        box.setToggleState(value,dontSendNotification);
        box.onClick=[this,&box,&value]{value=box.getToggleState();refreshDraft();};
    }
    void number(String name,int& value,int minimum,int maximum,String detail={},bool allowReroll=false) {
        auto row=line(detail.isNotEmpty()?35:30);
        auto controls=row.removeFromRight(allowReroll?125:66);
        auto box=controls.removeFromLeft(allowReroll?59:66).withSizeKeepingCentre(allowReroll?59:63,25);
        const int height=detail.isNotEmpty()?18:row.getHeight();
        caption(row.removeFromTop(height),name);
        if(detail.isNotEmpty())caption(row,detail,ui::subtle,10.f);
        auto& editor=put<TextEditor>(box);
        editor.setFont(ui::font(12));
        editor.setJustification(Justification::centredRight);
        editor.setInputRestrictions(9,minimum<0?"-0123456789":"0123456789");
        editor.setName(name);
        editor.setText(String(value),false);
        editor.onTextChange=[this,&editor,&value,minimum,maximum]{
            const auto content=editor.getText();
            if(content.isEmpty() || content=="-")return;
            value=jlimit(minimum,maximum,content.getIntValue());
            refreshDraft();
        };
        editor.onFocusLost=[&editor,&value]{editor.setText(String(value),false);};
        editor.onReturnKey=[&editor,&value]{editor.setText(String(value),false);};
        editor.onEscapeKey=[this]{if(onClose)onClose();};
        if(allowReroll){
            auto& button=put<TextButton>(controls.withTrimmedLeft(5).withSizeKeepingCentre(60,25),"Reroll");
            button.getProperties().set("inspectorButton",true);
            button.onClick=[this,&editor,&value,maximum]{
                value=1+Random::getSystemRandom().nextInt(maximum);
                editor.setText(String(value),false);refreshDraft();
            };
        }
    }
    void noteLength(String name,int& length) {
        const StringArray labels{"1/8","1/16","1/32","1/64","1/128"};
        const std::array lengths{ppq/2,ppq/4,ppq/8,ppq/16,ppq/32};
        auto row=line(31).reduced(0,2);
        auto box=row.removeFromRight(controlWidth/2);
        caption(row,name);
        const auto selected=std::find(lengths.begin(),lengths.end(),length)-lengths.begin();
        choice(box,name,labels,int(selected),[&length,lengths](int next){length=lengths[size_t(next)];});
    }
    void makeChop() {
        auto& control=options.chop;
        diagram=&put<Diagram>(line(32),*this);
        int modeRow=y;
        segments("Chop by",{"Parts","Length"},control.byLength?1:0,[this,&control,modeRow](int next){
            control.byLength=next==1;
            // Rebuild after the current button callback has returned.
            MessageManager::callAsync([safe=Component::SafePointer<PianoGeneratorPanel>(this),modeRow]{
                if(!safe)return;
                const int scroll=jmin(modeRow,safe->viewport.getViewPositionY());
                safe->buildControls();
                safe->viewport.setViewPosition(0,scroll);
                safe->refreshDraft();
            });
        });
        if(control.byLength)noteLength("Length",control.length);
        else values("Parts",{"2","3","4","6","8"},chopParts,control.parts);
        number("Gap (%)",control.gap,0,95,"Silence after each piece");
        number("Velocity change (%)",control.velocity,-100,100,"Per piece, negative fades");
        noteLength("Minimum piece",control.minimum);
    }
    void buildControls() {
        building=true;
        fields.clear();diagram=nullptr;y=12;
        segments("Apply to",{"Selected notes","All track notes"},options.selectedOnly?0:1,
                     [this](int next){options.selectedOnly=next==0;},!hasSelection);
        switch(mode){
            case PianoTool::chop: makeChop();break;
            case PianoTool::strum: {
                auto& control=options.strum;
                segments("Direction",{"Down","Up","Alt","Random"},control.direction,[&control](int next){control.direction=next;});
                section("TIMING");
                number("Delay per note (ms)",control.delayMs,0,500,"Gap between chord notes");
                segments("Curve",{"Linear","Ease in","Ease out"},control.curve,[&control](int next){control.curve=next;});
                section("DYNAMICS");
                number("Velocity slope (%)",control.velocity,-100,100,"Negative softens later notes");
                toggle("Keep original end time",control.keepEnds,"Delayed notes retain their end time");
                break;
            }
            case PianoTool::randomVelocity: break;
        }
        body.setSize(contentWidth,y);
        building=false;
    }
    void showDraft() {if(onPreview)onPreview(preview.getToggleState() && draft.changed?&draft.notes:nullptr);}
};
}
