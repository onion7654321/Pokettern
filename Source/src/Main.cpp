#include "DrumRackPanel.h"
#include "MacKeys.h"
#include "Engine.h"
#include "ExportProgress.h"
#include "SampleTree.h"
#include "SampleDock.h"
#include "AutomationPicker.h"
#include "RangeEditing.h"
#include "Roll.h"
#include "PluginEditorPanel.h"
#include "Brand.h"
#include "VstScan.h"
#include "Icons.h"
#include "ImportMatch.h"
#include "CustomDialogs.h"
#include "PatternMatrix.h"
#include "TransportReadout.h"
#include "ToolButton.h"
#include "SectionGrip.h"
#include "Editors.h"
#include "SettingsPanel.h"
#include "FxPanel.h"
#include "InspectorWidgets.h"
#include "PianoGeneratorPanel.h"
#include "PocketSynthPanel.h"
#include <algorithm>
#include <bit>
#include <deque>
#include <numeric>

namespace pp {
using namespace ui;
#if POCKET_PATTERN_DIAGNOSTICS
int smokeTest(const File&, const File&);
#endif

class Theme final : public LookAndFeel_V4 {
public:
    Theme(){applyPalette();}
    void applyPalette() {
        setDefaultSansSerifTypeface(font(13).getTypefacePtr());
        auto scheme=ui::lightTheme?getLightColourScheme():getDarkColourScheme();
        scheme.setUIColour(ColourScheme::UIColour::windowBackground,bg);
        scheme.setUIColour(ColourScheme::UIColour::widgetBackground,panel);
        scheme.setUIColour(ColourScheme::UIColour::defaultText,text);
        scheme.setUIColour(ColourScheme::UIColour::highlightedFill,accent.withAlpha(.25f));
        setColourScheme(scheme);
        setColour(ResizableWindow::backgroundColourId,bg);
        setColour(TextButton::buttonColourId,raised);
        setColour(TextButton::buttonOnColourId,ui::surface(0xff31463a));
        setColour(TextButton::textColourOnId,accent);
        setColour(TextButton::textColourOffId,text);
        setColour(Label::textColourId,text);
        setColour(ComboBox::backgroundColourId,raised);
        setColour(ComboBox::outlineColourId,line);
        setColour(ComboBox::textColourId,text);
        setColour(ComboBox::arrowColourId,subtle);
        setColour(TextEditor::backgroundColourId,raised);
        setColour(TextEditor::textColourId,text);
        setColour(TextEditor::outlineColourId,line);
        setColour(TextEditor::focusedOutlineColourId,accent);
        setColour(PopupMenu::backgroundColourId,panel);
        setColour(PopupMenu::textColourId,text);
        setColour(Slider::backgroundColourId,line);
        setColour(Slider::trackColourId,accent.withAlpha(.74f));
        setColour(Slider::thumbColourId,accent);
        setColour(Slider::textBoxTextColourId,text);
        setColour(Slider::textBoxBackgroundColourId,raised);
        setColour(Slider::textBoxOutlineColourId,Colours::transparentBlack);
        setColour(ScrollBar::thumbColourId,ui::surface(0xff53565c));
    }
    void drawRotarySlider(Graphics& g, int x, int y, int width, int height, float value,
                          float start, float end, Slider& slider) override {
        if (!slider.getProperties().contains("mixKnob")) {
            LookAndFeel_V4::drawRotarySlider(g,x,y,width,height,value,start,end,slider);
            return;
        }
        const float radius=std::min(22.f,std::min(width,height)*.39f);
        const Point<float> centre{float(x)+width*.5f,float(y)+height*.52f};
        Path arc;
        arc.addCentredArc(centre.x,centre.y,radius,radius,0,start,end,true);
        g.setColour(ui::surface(0xff3f4245));
        g.strokePath(arc,PathStrokeType(5.f,PathStrokeType::curved,PathStrokeType::rounded));
        const float angle=start+value*(end-start);
        const auto inner=centre.getPointOnCircumference(radius*.24f,angle);
        const auto outer=centre.getPointOnCircumference(radius*.75f,angle);
        g.setColour(ui::lightTheme?accent:Colour(0xff33c462));
        g.drawLine({inner,outer},3.f);
    }
    void drawLinearSlider(Graphics& g,int x,int y,int w,int h,float position,float min,float max,
                          Slider::SliderStyle style,Slider& slider) override {
        if(!slider.getProperties().contains("inspectorGain")){
            LookAndFeel_V4::drawLinearSlider(g,x,y,w,h,position,min,max,style,slider);return;
        }
        if(w<1 || h<1)return;
        const float centre=gainFieldCentre(slider,x,w);
        g.setColour(ui::surface(0xff3f4245));g.fillRoundedRectangle(centre-2.f,float(y),4.f,float(h),2.f);
        const float head=jlimit(float(y),float(y+h),position);
        g.setFont(font(10));g.setColour(subtle);
        for(int db:{12,0,-24,-60}){
            const auto proportion=slider.valueToProportionOfLength(double(db));
            const int at=y+roundToInt((1.-proportion)*h)-7;
            g.drawText(db>0?"+"+String(db):String(db),x,at,std::max(1,int(centre)-15-x),14,Justification::centredRight);
        }
        g.setColour(ui::lightTheme?text:Colour(0xfff5f5f6));
        g.fillRoundedRectangle(centre-9.f,head-7.f,18.f,14.f,3.f);
    }
    Slider::SliderLayout getSliderLayout(Slider& slider) override {
        auto layout=LookAndFeel_V4::getSliderLayout(slider);
        if(slider.getProperties().contains("inspectorGain")) {
            const int x=gainFieldCentre(slider,layout.sliderBounds.getX(),layout.sliderBounds.getWidth());
            layout.textBoxBounds.setCentre(x,layout.textBoxBounds.getCentreY());
        }
        return layout;
    }
    static int gainFieldCentre(Slider& slider,int x,int width) {
        const int half=jmin(slider.getTextBoxWidth()/2,slider.getWidth()/2);
        return jlimit(half,slider.getWidth()-half,x+roundToInt(width*.72f));
    }
    int getTabButtonOverlap(int) override { return 0; }
    int getTabButtonBestWidth(TabBarButton& button,int depth) override {
        if(!button.getTabbedButtonBar().isVertical())
            return std::max(70,button.getTabbedButtonBar().getWidth()/7);
        return LookAndFeel_V4::getTabButtonBestWidth(button,depth);
    }
    void drawTabButton(TabBarButton& button, Graphics& g, bool hover, bool) override {
        const auto bounds=button.getLocalBounds();
        g.fillAll(button.isFrontTab()?ui::surface(0xff484848):ui::surface(hover?0xff414141:0xff383838));
        g.setFont(lexend(14,button.isFrontTab()?Weight::semibold:Weight::regular));
        g.setColour(text);
        g.drawText(button.getButtonText(),bounds,Justification::centred);
    }
    Font getTextButtonFont(TextButton& button, int height) override {
        if(button.getProperties().contains("menuBar"))return lexend(14,Weight::medium);
        return lexend(jlimit(10.f,13.f,height*.58f),button.getToggleState() ? Weight::semibold : Weight::medium);
    }
    Font getComboBoxFont(ComboBox& box) override {
        return font(box.getProperties().contains("transportValue")?15.f:jlimit(11.f,13.f,box.getHeight()*.64f));
    }
    Font getPopupMenuFont() override { return font(14); }
    Font getTabButtonFont(TabBarButton& button, float height) override {
        return lexend(std::min(14.f,height*.63f),button.isFrontTab() ? Weight::semibold : Weight::medium);
    }
    void getIdealPopupMenuItemSize(const String& caption,bool separator,int height,int& width,int& row) override {
        LookAndFeel_V4::getIdealPopupMenuItemSize(caption,separator,height,width,row);
        if (!separator) {
            row=std::max(25,row);
            width=std::max(width,GlyphArrangement::getStringWidthInt(getPopupMenuFont(),caption)+52);
        }
    }
    Label* createSliderTextBox(Slider& slider) override {
        auto* box=LookAndFeel_V4::createSliderTextBox(slider);
        box->setFont(lexend(12,Weight::medium));
        return box;
    }
    // Settings use the same embedded typefaces as the editor.
    void drawLabel(Graphics& g,Label& label) override {
        if(label.isBeingEdited() || (!ui::lightTheme && !label.getProperties().contains("fixedTypeface"))){
            LookAndFeel_V4::drawLabel(g,label);return;
        }
        g.fillAll(label.findColour(Label::backgroundColourId));
        auto ink=label.findColour(Label::textColourId);
        if(ui::lightTheme){
            if(ink==Colour(0xffeff0f2))ink=text;
            if(ink==Colour(0xffabafb7))ink=subtle;
            if(ink==Colour(0xff858991))ink=dim;
            if(ink==Colour(0xff92d4a4))ink=mint;
        }
        if(!label.getProperties().contains("fixedTypeface")){
            g.setColour(ink.withMultipliedAlpha(label.isEnabled()?1.f:.5f));
            g.setFont(label.getFont());
            g.drawFittedText(label.getText(),label.getBorderSize().subtractedFrom(label.getLocalBounds()),
                             label.getJustificationType(),std::max(1,int(label.getHeight()/label.getFont().getHeight())),
                             label.getMinimumHorizontalScale());
            return;
        }
        g.setColour(ink.withMultipliedAlpha(label.isEnabled()?1.f:.5f));
        g.setFont(label.getFont());
        g.drawText(label.getText(),label.getBorderSize().subtractedFrom(label.getLocalBounds()),label.getJustificationType(),true);
    }
    void drawButtonText(Graphics& g, TextButton& button, bool hot, bool down) override {
        if(button.getProperties().contains("settingsTab") || button.getProperties().contains("settingsSegment")){
            const bool segment=button.getProperties().contains("settingsSegment");
            const bool active=button.getToggleState();
            const auto box=button.getLocalBounds();
            g.setFont(lexend(segment?12.f:14.f,active?Weight::semibold:Weight::regular));
            g.setColour(segment && active?Colour(0xff20281a):active?text:subtle);
            g.drawText(button.getButtonText(),box,Justification::centred);return;
        }
        if (button.getProperties().contains("verticalTab")) {
            const auto bounds=button.getLocalBounds().toFloat();
            Graphics::ScopedSaveState state(g);
            g.addTransform(AffineTransform::rotation(-MathConstants<float>::halfPi)
                               .translated(0.f,bounds.getHeight()));
            g.setFont(lexend(12,button.getToggleState()?Weight::semibold:Weight::regular));
            g.setColour(button.getToggleState()?text:subtle);
            g.drawText(button.getButtonText(),Rectangle<float>(bounds.getHeight(),bounds.getWidth()),
                       Justification::centred,false);
            return;
        }
        if (button.getProperties().contains("workspaceTab")) {
            g.setFont(getTextButtonFont(button,button.getHeight()));
            g.setColour(text);
            g.drawText(button.getButtonText(),button.getLocalBounds(),Justification::centred);
            return;
        }
        if(button.getProperties().contains("masterLabel")){
            g.setFont(lexend(13,Weight::semibold));g.setColour(text);
            g.drawText(button.getButtonText(),button.getLocalBounds(),Justification::centred);return;
        }
        if (button.getProperties().contains("folderRow")) {
            g.setFont(lexend(11,Weight::medium));g.setColour(subtle);
            g.drawText(button.getButtonText(),button.getLocalBounds().reduced(8,0),Justification::centredLeft,true);
            return;
        }
        const auto glyph=button.getProperties().contains("glyphTint")
            ?Colour(uint32(int64(button.getProperties()["glyphTint"]))):text;
        const bool recordIcon=button.getButtonText()=="Record" || button.getButtonText()=="Arm track";
        const auto colour=(button.getToggleState()?(recordIcon?Colours::salmon:accent):glyph)
            .withAlpha(button.isEnabled()?1.f:.36f);
        const float size=static_cast<float>(button.getProperties().getWithDefault("glyphSize",
                                              button.getProperties().contains("smallIcon")?15:20));
        const auto target=button.getLocalBounds().toFloat().withSizeKeepingCentre(size,size);
        if (button.getProperties().contains("moduleAdd")) {
            g.setColour(Colour(0xffa8ed58));
            g.fillEllipse(target.expanded(4.f));
            drawIcon(g,"Add",target,Colour(0xff172813));
            return;
        }
        const auto iconName=button.getButtonText()=="Maximise" && button.getToggleState() ? String("Restore") : button.getButtonText();
        if (button.getProperties().contains("dropdown")) {
            const auto iconBox=target.translated(-4.f,0.f);
            drawIcon(g,iconName,iconBox,colour);
            const float x=float(button.getWidth()-8),y=button.getHeight()*.5f;
            Path arrow;
            arrow.addTriangle(x-3.f,y-1.f,x+3.f,y-1.f,x,y+2.5f);
            g.setColour(subtle);g.fillPath(arrow);
            return;
        }
        if (drawIcon(g,iconName,target,colour)) return;
        LookAndFeel_V4::drawButtonText(g,button,hot,down);
    }
    void drawButtonBackground(Graphics& g, Button& button, const Colour& c, bool hot, bool pressed) override {
        if(button.getProperties().contains("settingsTab")){
            if(button.getToggleState()) {
                g.setColour(ui::lightTheme?accent:Colour(0xffa7e466));g.fillRect(button.getLocalBounds().removeFromBottom(2).reduced(8,0));
            }
            return;
        }
        if(button.getProperties().contains("settingsSegment")){
            if(button.getToggleState() || hot){
                g.setColour(button.getToggleState()?Colour(0xffa7e466):ui::surface(0xff353739));
                g.fillRoundedRectangle(button.getLocalBounds().toFloat(),5);
            }
            return;
        }
        if(button.getProperties().contains("envelopeBadge")){
            const auto bounds=button.getLocalBounds().toFloat().withSizeKeepingCentre(19.f,19.f);
            g.setColour(ui::surface(button.getToggleState()?0xff3a4f43:0xff34363a).brighter(hot?.10f:0.f));g.fillEllipse(bounds);
            return;
        }
        if(button.getProperties().contains("inspectorButton")){
            const auto bounds=button.getLocalBounds().toFloat().reduced(.5f);
            g.setColour(button.getToggleState()?ui::surface(0xff31463a):ui::surface(0xff2d2e31).brighter(hot?.08f:0.f));
            g.fillRoundedRectangle(bounds,5.f);
            g.setColour(ui::surface(0xff3f4245));g.drawRoundedRectangle(bounds,5.f,1.f);
            return;
        }
        if (!button.isEnabled()) return;
        const bool active=button.getToggleState();
        if (button.getProperties().contains("verticalTab")) {
            g.fillAll(ui::surface(active?0xff4d4e50:hot?0xff333436:0xff202123));
            return;
        }
        if (button.getProperties().contains("workspaceTab")) {
            if(active || hot) {
                g.setColour(active?Colour(0xff199f51):ui::surface(0xff555658));
                g.fillRoundedRectangle(button.getLocalBounds().toFloat().reduced(.5f),12.f);
            }
            return;
        }
        if (!(active || hot || pressed || button.getProperties().contains("solid"))) return;
        auto colour=active ? (button.getName()=="Record"?Colour(0xff533333):ui::surface(0xff31463a)) : c;
        if (pressed || hot) colour=colour.brighter(pressed?.15f:.08f);
        g.setColour(colour);
        g.fillRoundedRectangle(button.getLocalBounds().toFloat().reduced(.5f),3.f);
    }
    Button* createDocumentWindowButton(int type) override {
        return new TextButton(type==DocumentWindow::closeButton?"Close":
                             type==DocumentWindow::minimiseButton?"Minimise":"Maximise");
    }
    void positionDocumentWindowButtons(DocumentWindow&,int x,int y,int w,int h,Button* minimise,
            Button* maximise,Button* close,bool) override {
        auto area=Rectangle<int>(x,y,w,h);
        for(auto* button:{close,maximise,minimise}) if(button) button->setBounds(area.removeFromRight(38));
    }
    Font getLabelFont(Label& label) override { return label.getFont(); }
    Font getAlertWindowFont() override { return font(13); }
    Font getAlertWindowTitleFont() override { return lexend(17,Weight::bold); }
    Font getAlertWindowMessageFont() override { return font(14); }

};

static void label(Component& owner, Label& l, const String& name, float size=12, Colour tint=subtle, bool bold=false) {
    l.setFont(font(size,bold)); l.setText(name,dontSendNotification); l.setColour(Label::textColourId,tint);
    l.setBorderSize({0,0,0,0}); l.setInterceptsMouseClicks(false,false);
    owner.addAndMakeVisible(l);
}

// Widgets keep colours that were set when they were built; re-apply them after a theme switch.
static void refreshThemeColours(Component& c) {
    if(auto* list=dynamic_cast<ListBox*>(&c);list && list->isColourSpecified(ListBox::backgroundColourId))
        list->setColour(ListBox::backgroundColourId,panel);
    if(auto* bar=dynamic_cast<ScrollBar*>(&c)){
        if(bar->isColourSpecified(ScrollBar::thumbColourId))bar->setColour(ScrollBar::thumbColourId,ui::surface(0xff53565c));
        if(bar->isColourSpecified(ScrollBar::trackColourId))bar->setColour(ScrollBar::trackColourId,panel);
    }
    if(auto* slider=dynamic_cast<Slider*>(&c)){
        if(slider->isColourSpecified(Slider::textBoxTextColourId))slider->setColour(Slider::textBoxTextColourId,text);
        if(slider->isColourSpecified(Slider::textBoxOutlineColourId))slider->setColour(Slider::textBoxOutlineColourId,ui::surface(0xff424548));
    }
    for(auto* child:c.getChildren())refreshThemeColours(*child);
}
static void button(Component& owner, TextButton& b, const String& label, std::function<void()> action,
                   const String& help={}) {
    b.setName(label); b.setButtonText(label); b.onClick=std::move(action); b.setTooltip(help);
    b.setWantsKeyboardFocus(false); owner.addAndMakeVisible(b);
}
static void menu(Component& owner, ComboBox& b, const StringArray& items,
                 std::function<void(int)> action, const String& description) {
    b.addItemList(items,1); b.onChange=[&b,action=std::move(action)] { action(b.getSelectedId()); };
    b.setTooltip(description); owner.addAndMakeVisible(b);
}
static void slider(Component& owner, Slider& s, double min, double max, double interval,
                   const String& suffix, std::function<void(float)> cb) {
    s.setRange(min,max,interval); s.setSliderStyle(Slider::LinearHorizontal);
    s.setTextBoxStyle(Slider::TextBoxRight,false,60,23); s.setTextValueSuffix(suffix);
    s.onValueChange=[&s,cb=std::move(cb)] { cb((float)s.getValue()); };
    owner.addAndMakeVisible(s);
}
static void rowPlace(Rectangle<int>& row, Component& c, int width) {
    c.setBounds(row.removeFromLeft(width).reduced(2,1));
}
static void rowPlaceRight(Rectangle<int>& row, Component& c, int width) {
    c.setBounds(row.removeFromRight(width).reduced(2,1));
}
static StringArray soundNames() { return {"Soft keys","Warm synth","Sub bass","Drum kit","Sample","VST3 instrument","Unassigned","Supersaw","Drum Rack"}; }
static const std::array<String,fxCount> effectNames {"Compressor","EQ 8","Delay","Reverb","Limiter"};

class TrackList final : public Component, public SettableTooltipClient {
public:
    Project* project=nullptr;
    TrackLayout layout;
    int recording=-1,selected=0,hovered=-1,patternIndex=0;
    int selectedGroup=0;
    TrackMask picked=1;
    std::function<void(int)> record,arm,select,mute,solo,toggleActive,foldGroup,cardHeight,openInspector;
    std::function<void(int)> selectGroup;
    std::function<void(int,int)> resizeLane;
    std::function<void(int,int,int,int)> reorder;
    std::function<void(int,Point<int>)> context,groupContext;
    std::array<float,tracks> levels {};

    void resetSelection(int index) {
        picked=index<0?0u:TrackMask{1}<<index;
        anchor=index;repaint();
    }
    void pickLane(int index,const ModifierKeys& mods) {
        const TrackMask bit=TrackMask{1}<<index;
        if(mods.isShiftDown() && mods.isAltDown())picked|=bit;
        else if(mods.isAltDown() || (mods.isShiftDown() && mods.isCommandDown()))picked&=~bit;
        else if(mods.isShiftDown()){
            const auto* from=layout.forLane(anchor);
            const auto* to=layout.forLane(index);
            if(from && to){
                const int first=std::min(from->top,to->top),last=std::max(from->top,to->top);
                for(const auto& row:layout.visible())if(row.lane>=0 && row.top>=first && row.top<=last)
                    picked|=TrackMask{1}<<row.lane;
            }else picked|=bit;
        }else{
            if(mods.isCommandDown())picked^=bit;
            else picked=bit;
            anchor=index;
        }
        const int primary=(picked&bit)?index:picked?int(std::countr_zero(picked)):-1;
        if(select)select(primary);
        if(isShowing() && getWantsKeyboardFocus())grabKeyboardFocus();
        repaint();
    }
    void paint(Graphics& g) override {
        g.fillAll(panel);
        if(!project)return;
        for(const auto& entry:layout.visible()){
            auto row=Rectangle<int>(0,entry.top+1,getWidth(),entry.height-3);
            if(!g.getClipBounds().intersects(row))continue;
            if(entry.lane<0){paintGroup(g,entry,row);continue;}
            const int i=entry.lane;
            const auto& track=project->channels[size_t(i)];
            auto index=row.removeFromLeft(22).withSizeKeepingCentre(18,15);
            row.removeFromLeft(4+std::min(3,entry.depth)*6);
            row.removeFromRight(3);
            const bool active=(picked&(TrackMask{1}<<i))!=0;
            Colour card=ui::surface(active?0xff40514a:0xff323438);
            if(track.tint)card=card.interpolatedWith(Colour(track.tint),active?.62f:.47f);
            if(track.deactivated)card=card.interpolatedWith(bg,.48f).withMultipliedSaturation(.45f);
            if(hovered==i)card=card.brighter(.09f);
            g.setColour(card);g.fillRoundedRectangle(row.toFloat(),4);
            if(active){
                g.setColour(i==selected?mint.withAlpha(.75f):card.brighter(.32f));
                g.drawRoundedRectangle(row.toFloat().reduced(.5f),4,1.f);
            }
            g.setColour(track.deactivated?ui::surface(0xff494b50):Colour(0xff91c990));
            g.fillRoundedRectangle(index.toFloat(),2);
            g.setColour(track.deactivated?subtle:ui::lightTheme?ui::inkOn(Colour(0xff91c990)):bg);g.setFont(font(10.5f,true));
            g.drawText(String(i+1),index,Justification::centred);
            auto flags=row.withSizeKeepingCentre(row.getWidth()-6,19);
            auto flag=[&](const String& mark,bool on,Colour hue) {
                const auto b=flags.removeFromRight(20).withTrimmedLeft(2);
                g.setColour(on?hue:ui::surface(0xff121b2e));g.fillRoundedRectangle(b.toFloat(),2);
                g.setFont(font(9,true));g.setColour(on?(ui::lightTheme?ui::inkOn(hue):bg):text);
                g.drawText(mark,b,Justification::centred);
            };
            if(getWidth()>=112){
                flag("S",track.solo,mint);flag("M",track.mute,orange);
                flag("R",track.recordLane || recording==i,Colours::salmon);
            }
            const int width=std::max(12,flags.getRight()-row.getX()-8);
            g.setFont(font(12,true));g.setColour(track.mute || track.deactivated?subtle:text);
            const bool showSource=entry.height>=44;
            g.drawText(track.name,row.getX()+6,showSource?row.getY()+4:row.getY(),width,
                       showSource?17:row.getHeight(),Justification::centredLeft,true);
            if(showSource){
                const bool hasTake=isPositiveAndBelow(patternIndex,int(project->patterns.size())) &&
                                   project->patterns[size_t(patternIndex)].recordings[size_t(i)]!=nullptr;
                const auto description=recording==i?String("Recording..."):track.sampleLane ? (track.sample?track.sample->name:String("Sample"))
                    :track.sound==Sound::plug && track.plugin.name.isNotEmpty()?track.plugin.name
                    :track.sound==Sound::empty?(hasTake?String("Audio take"):track.recordAudio?String("Audio input"):String("No source")):soundNames()[(int)track.sound];
                g.setFont(font(11));g.setColour(track.deactivated?dim:ui::lightTheme?subtle:Colour(0xffe3e5e8));
                g.drawText(description,row.getX()+6,row.getY()+22,width,15,Justification::centredLeft,true);
            }
            const auto amount=jlimit(0.f,1.f,(Decibels::gainToDecibels(levels[size_t(i)],-54.f)+54.f)/54.f);
            if(amount>0){g.setColour(mint);g.fillRect(float(row.getX()+6),float(row.getBottom()-2),amount*width,1.3f);}
            if(hovered==i || resizing==i){
                g.setColour(subtle.withAlpha(.6f));
                g.drawHorizontalLine(entry.top+entry.height-1,float(row.getCentreX()-10),float(row.getCentreX()+10));
            }
        }
        if(dropPosition>=0){
            g.setColour(mint);
            g.fillRect(4,dropPosition,getWidth()-8,2);
        }
    }
    void mouseMove(const MouseEvent& e) override {
        const auto* row=layout.at(e.y);
        const int index=row?row->lane:-1;
        if(hovered!=index){hovered=index;repaint();}
        const bool edge=row && isResizeEdge(*row,e.y);
        const bool toggle=row && e.x<22;
        setTooltip(edge?"Drag to change track height.":toggle?
                   (index>=0?"Activate or deactivate tracks":"Expand or collapse group"):"");
        setMouseCursor(edge?MouseCursor::UpDownResizeCursor:toggle?MouseCursor::PointingHandCursor:MouseCursor::NormalCursor);
    }
    void mouseExit(const MouseEvent&) override {hovered=-1;repaint();}
    void mouseWheelMove(const MouseEvent& e,const MouseWheelDetails& wheel) override {
        if(auto* viewport=findParentComponentOfClass<Viewport>())viewport->useMouseWheelMoveIfNeeded(e,wheel);
    }
    void mouseDown(const MouseEvent& e) override {
        if(!project)return;
        dragLane=-1;dragGroup=0;dropPosition=-1;
        if(e.mods.isMiddleButtonDown()){
            if(auto* v=findParentComponentOfClass<Viewport>()){
                panning=true;panFrom=e.getScreenY();panPosition=v->getViewPositionY();
                setMouseCursor(MouseCursor::DraggingHandCursor);
            }
            return;
        }
        const auto* row=layout.at(e.y);
        if(!row)return;
        const int index=row->lane;
        if(index<0){
            if(e.mods.isPopupMenu()){if(groupContext)groupContext(row->group,e.getScreenPosition());return;}
            if(!e.mods.isLeftButtonDown())return;
            if(e.x<22){if(foldGroup)foldGroup(row->group);return;}
            const auto members=project->groupMembers(row->group);
            if(!members)return;
            if(e.mods.isShiftDown() && e.mods.isCommandDown())picked&=~members;
            else if(e.mods.isShiftDown())picked|=members;
            else picked=members;
            anchor=int(std::countr_zero(members));
            if(!e.mods.isShiftDown() && !e.mods.isCommandDown()){
                dragGroup=row->group;
                if(selectGroup)selectGroup(row->group);
            }else if(select)select(picked?(picked&(TrackMask{1}<<anchor))?anchor:int(std::countr_zero(picked)):-1);
            repaint();
            return;
        }
        if(e.mods.isPopupMenu()){if(context)context(index,e.getScreenPosition());return;}
        if(!e.mods.isLeftButtonDown())return;
        if(isResizeEdge(*row,e.y)){
            resizing=index;resizeOrigin=e.getScreenY();startingHeight=row->height;
            return;
        }
        if(e.mods.isShiftDown() || e.mods.isAltDown()){pickLane(index,e.mods);return;}
        if(e.x<22){if(toggleActive)toggleActive(index);return;}
        const auto offset=getWidth()-e.x;
        if(getWidth()>=112 && offset<=24){if(solo)solo(index);}
        else if(getWidth()>=112 && offset<=44){if(mute)mute(index);}
        else if(getWidth()>=112 && offset<=64){if(arm)arm(index);}
        else {
            pickLane(index,e.mods);
            if(!e.mods.isCommandDown())dragLane=index;
        }
    }
    void mouseDrag(const MouseEvent& e) override {
        if(panning){
            if(auto* v=findParentComponentOfClass<Viewport>())v->setViewPosition(0,panPosition+panFrom-e.getScreenY());
            return;
        }
        if(resizing>=0 && resizeLane && e.mouseWasDraggedSinceMouseDown()){
            resizeLane(resizing,jlimit(TrackLayout::compactHeight,176,startingHeight+e.getScreenY()-resizeOrigin));
            return;
        }
        if((dragLane<0 && dragGroup<=0) || !e.mouseWasDraggedSinceMouseDown())return;
        updateDrop(e.y);
        setMouseCursor(MouseCursor::DraggingHandCursor);
        repaint();
    }
    void mouseUp(const MouseEvent& e) override {
        if(dropPosition>=0 && reorder && e.mouseWasDraggedSinceMouseDown()){
            updateDrop(e.y);
            const int lane=dragLane,group=dragGroup;
            dragLane=-1;dragGroup=0;dropPosition=-1;
            reorder(lane,group,dropIndex,dropParent);
        }
        resizing=-1;panning=false;dropPosition=-1;dragLane=-1;dragGroup=0;
        mouseMove(e.getEventRelativeTo(this));repaint();
    }
    void mouseDoubleClick(const MouseEvent& e) override {
        const auto* row=layout.at(e.y);
        if(!row || row->lane<0 || !e.mods.isLeftButtonDown() || e.mods.isShiftDown() || e.mods.isCommandDown())
            return;
        const int rightEdge=getWidth()-(getWidth()>=112?64:3);
        if(isResizeEdge(*row,e.y)){resizing=-1;if(cardHeight)cardHeight(row->lane);}
        else if(openInspector && e.x>=22 && e.x<rightEdge)openInspector(row->lane);
    }
private:
    int anchor=0,resizing=-1,resizeOrigin=0,startingHeight=0;
    bool panning=false;
    int panFrom=0,panPosition=0;
    int dragLane=-1,dragGroup=0,dropIndex=0,dropParent=0,dropPosition=-1;
    void updateDrop(int y){
        const auto* row=layout.at(y);
        if(!row){
            dropIndex=y<0?0:project->count;dropParent=0;
            dropPosition=y<0?0:std::max(0,layout.height()-2);return;
        }
        const bool after=y>=row->top+row->height/2;
        dropPosition=after?row->top+row->height-1:row->top;
        if(row->lane>=0){dropIndex=row->lane+int(after);dropParent=row->group;return;}
        const auto* group=project->groupById(row->group);
        const auto members=project->groupMembers(row->group);
        const bool inside=y>row->top+5 && y<row->top+row->height-5;
        if(!group || !members){dropIndex=project->count;dropParent=0;return;}
        dropParent=inside?group->id:group->parent;
        dropIndex=inside || after?64-std::countl_zero(members):int(std::countr_zero(members));
        if(inside)dropPosition=row->top+row->height-2;
    }
    static bool isResizeEdge(const TrackRow& row,int y) {return row.lane>=0 && y>=row.top+row.height-4;}
    void paintGroup(Graphics& g,const TrackRow& row,Rectangle<int> rect) {
        const auto group=std::find_if(project->groups.begin(),project->groups.end(),
                                     [&](const auto& g){return g.id==row.group;});
        if(group==project->groups.end())return;
        const auto members=project->groupMembers(group->id);
        rect.removeFromLeft(std::min(3,row.depth)*6);
        g.setColour(group->id==selectedGroup || (members&picked)==members?ui::surface(0xff374941):ui::surface(0xff2a3132));
        g.fillRoundedRectangle(rect.toFloat().reduced(.5f),3.f);
        const auto arrow=rect.removeFromLeft(22).getCentre().toFloat();
        Path path;
        if(group->collapsed)path.addTriangle(arrow.x-2,arrow.y-4,arrow.x+3,arrow.y,arrow.x-2,arrow.y+4);
        else path.addTriangle(arrow.x-4,arrow.y-2,arrow.x+4,arrow.y-2,arrow.x,arrow.y+3);
        g.setColour(mint);g.fillPath(path);
        auto count=rect.removeFromRight(24);
        g.setFont(font(10));g.setColour(subtle);g.drawText(String(std::popcount(members)),count,Justification::centred);
        g.setFont(font(14,true));g.setColour(group->mute?dim:text);g.drawText(group->name,rect,Justification::centredLeft,true);
    }
};

class FxEditor final : public Component {
public:
    FxEditor(Effect effect, Mix& data, std::function<void()> change) {
        if (effect==equalizer) {
            makeHeader("BAND",20,47); makeHeader("FREQUENCY",83,136);
            makeHeader("GAIN",247,130); makeHeader("Q",403,125);
            for (int i=0;i<8;++i) {
                auto& band=data.eq[size_t(i)];
                const auto y=45+i*40;
                makeHeader(String(i+1).paddedLeft('0',2),22,42,y);
                makeControl(band.freq,20,20000,1," Hz",change,{76,y,155,33},1000);
                makeControl(band.gain,-18,18,.1," dB",change,{236,y,146,33});
                makeControl(band.q,.15,12,.01,"",change,{388,y,142,33},1);
            }
            setSize(552,385);
            return;
        }
        int y=18;
        auto add=[&](const String& title,float& v,double min,double max,double step,const String& suffix) {
            makeHeader(title,19,99,y);
            makeControl(v,min,max,step,suffix,change,{117,y,216,34});
            y+=43;
        };
        switch(effect) {
            case comp: add("Threshold",data.threshold,-55,0,.1," dB"); add("Ratio",data.ratio,1,20,.1,":1"); break;
            case echo: add("Time",data.time,10,1500,1," ms"); add("Feedback",data.feedback,0,88,1,"%");
                       add("Wet",data.delayWet,0,100,1,"%"); break;
            case verb: add("Room",data.room,0,95,1,"%"); add("Wet",data.reverbWet,0,100,1,"%"); break;
            case limit: add("Ceiling",data.ceiling,-12,0,.1," dB"); break;
            default: break;
        }
        setSize(352,y+11);
    }
    void paint(Graphics& g) override { g.fillAll(panel); }
private:
    OwnedArray<Label> labels;
    OwnedArray<Slider> values;
    void makeHeader(const String& name,int x,int w,int y=8) {
        auto& l=*labels.add(new Label);
        label(*this,l,name,11,subtle,true); l.setBounds(x,y,w,32);
    }
    void makeControl(float& param,double min,double max,double step,const String& units,
                     const std::function<void()>& change,Rectangle<int> bounds,double centre=0) {
        auto& s=*values.add(new Slider);
        slider(*this,s,min,max,step,units,[&param,change](float value){param=value; change();});
        if (centre>0) s.setSkewFactorFromMidPoint(centre);
        s.setValue(param,dontSendNotification); s.setBounds(bounds);
    }
};

class Workstation final : public Component, public FileDragAndDropTarget, public DragAndDropContainer, public DragAndDropTarget, private Timer, private KeyListener
#if JUCE_MAC
    , private MenuBarModel
#endif
{
public:
#if JUCE_MAC
    void installNativeMenus(){
        PopupMenu applicationMenu;
        applicationMenu.addItem("About Pocket Pattern",[self=Component::SafePointer<Workstation>(this)]{
            if(self)self->showAbout();
        });
        setMacMainMenu(this,&applicationMenu);
    }
#endif
    Workstation() {
        setLookAndFeel(&theme);
        setWantsKeyboardFocus(true);
        project=Project();
        transport();
        patternControls();
        inspectorControls();
        initStudio();
        prepareWorkflow();
        roll.keyboardWidthChanged=[this]{layoutRollTools();};
        roll.keyboardResizeFinished=[this]{savePreferences();};
        initPanels();

        loadPreferences();
        project=newDefaultProject();detectInterruptedPluginLoad();
        addAndMakeVisible(roll);
        initSampleDock();
        initSectionGrips();
        addAndMakeVisible(trackView); trackView.setViewedComponent(&trackList,false);
        trackView.setScrollBarsShown(true,false,true,false);trackView.setScrollBarThickness(10);
        trackView.setSingleStepSizes(16,16);
        addChildComponent(matrixView); matrixView.setViewedComponent(&matrix,false);
        addAndMakeVisible(inspectorView); inspectorView.setViewedComponent(&inspector,false);
        inspectorView.setScrollBarsShown(true,false);inspectorView.setScrollBarThickness(6);
        // These controls sit over the ruler and parameter lane, above the roll canvas.
        for(auto* control:std::array<Component*,12>{&showRollMenu,&notePreview,&parameterBox,&parameterSource,&parameterOptions,&lastTweak,&parameterValue,
             &envelopeSnap,&parameterSelect,&parameterPencil,&parameterErase,&takeBox})control->toFront(false);
        trackList.project=&project; matrix.project=&project;matrix.layout=&trackList.layout;
        matrix.addKeyListener(this);
        matrix.setWantsKeyboardFocus(true);
        matrix.snapEnabled=snapEnabled;
        trackList.setWantsKeyboardFocus(true);
        trackList.select=[this](int t){editDomain=1;selectTrack(t);};
        trackList.selectGroup=[this](int group){showGroupInspector(group);};
        trackList.reorder=[this](int lane,int group,int at,int parent){reorderTracks(lane,group,at,parent);};
        trackList.mute=[this](int t){toggleTrackFlag(t,&Track::mute);};
        trackList.solo=[this](int t){toggleTrackFlag(t,&Track::solo);};
        trackList.toggleActive=[this](int t){toggleTrackActive(t);};
        trackList.context=[this](int index,Point<int> position){trackMenu(index,position);};
        trackList.foldGroup=[this](int id){toggleGroup(id);};
        trackList.groupContext=[this](int id,Point<int> position){groupMenu(id,position);};
        trackList.resizeLane=[this](int lane,int height){resizeTrackRows(lane,height);};
        trackList.cardHeight=[this](int lane){toggleCardHeight(lane);};
        matrix.onCell=[this](int p,int t,bool enter,const ModifierKeys& mods) {
            selectPattern(p);trackList.pickLane(t,mods);
            if(enter && !mods.isShiftDown() && !mods.isCommandDown())showMatrix(false);
        };
        matrix.audition=[this](int p){matrix.pickedPatterns=uint64_t{1}<<p;patternAnchor=p;auditionPattern(p);};
        matrix.choosePattern=[this](int p,const ModifierKeys& mods){
            const auto bit=uint64_t{1}<<p;
            auto& picked=matrix.pickedPatterns;
            if((mods.isAltDown() || mods.isShiftDown()) && !picked)picked=uint64_t{1}<<pattern;
            if(mods.isAltDown()){
                if(mods.isShiftDown())picked|=bit;
                else{
                    picked&=~bit;
                    if(picked && p==pattern)selectPattern(int(std::countr_zero(picked)));
                    matrix.repaint();
                    return;
                }
            }else if(mods.isShiftDown()){
                const auto [first,last]=std::minmax(patternAnchor>=0?patternAnchor:pattern,p);
                for(int i=first;i<=last;++i)picked|=uint64_t{1}<<i;
            }else{picked=bit;patternAnchor=p;}
            selectPattern(p);matrix.repaint();
        };
        matrix.duplicateRange=[this](PatternMatrix::LaneRange range,int p,int lane,int at){
            if(recLane>=0 || range.pattern!=pattern)return;
            loopEdit(2,-1,range.lane,range.ticks);
            selectPattern(p);selectTrack(lane);loopEdit(4,at,lane);
        };
        matrix.reorderPattern=[this](int from,int to){movePattern(from,to);};
        matrix.resizePattern=[this](int p,int count){selectPattern(p);changeBars(count);};
        matrix.onClipMenu=[this](int p,int t,Point<int> point){
            PopupMenu menu;
            menu.addItem(1,"Change MIDI clip colour...",!project.channels[t].sampleLane);
            const auto range=matrix.range;
            const bool hasRange=range.pattern==p && range.lane==t && range.ticks.valid();
            menu.addSeparator();
            menu.addItem(2,"Loop selected range",hasRange);
            menu.addItem(3,"Copy range",hasRange);
            menu.addItem(4,"Paste range at playhead",rangeClipboardLane>=0 && canPastePatternLoop());
            menu.addItem(5,"Mute / unmute MIDI range",hasRange);
            menu.addItem(6,"Delete range",hasRange);
            menu.setLookAndFeel(&theme);
            menu.showMenuAsync(PopupMenu::Options().withTargetScreenArea({point.x,point.y,1,1}),
                [self=Component::SafePointer<Workstation>(this),p,t,point,range,revision=trackRevision](int id){
                    if(!self || !id || revision!=self->trackRevision)return;
                    if(id==1){self->patternColours(p,t,point);return;}
                    self->selectPattern(p);self->selectTrack(t);
                    if(id==2){
                        auto& pattern=self->patternData();
                        pattern.overviewLoop=range.ticks;pattern.overviewLoopEnabled=true;self->markDirty();self->applyLoop();
                    }else self->loopEdit(id==3?2:id==4?4:id==5?5:1,-1,t,range.ticks);
                });
        };
        matrix.addPattern=[this]{newPattern(false);};
        matrix.timelineMenu=[this](int id,int tick,std::optional<TimeMark> mark,Point<int> point,bool onLoop){
            if(recLane>=0)return;
            selectPattern(id);showTimelineMenu(-1,tick,std::move(mark),point,onLoop);
        };
        matrix.markerMoved=[this](int id,const TimeMark& mark,int tick){moveTimelineMarker(id,mark,tick);};
        matrix.foldGroup=[this](int id){toggleGroup(id);};
        matrix.compactTrack=[this](int lane){toggleCardHeight(lane);};
        trackList.openInspector=[this](int lane){showLaneInspector(lane);};
        matrix.inspectTrack=[this](int lane){showLaneInspector(lane);};
        roll.timelineMenu=[this](int tick,std::optional<TimeMark> mark,Point<int> point){
            showTimelineMenu(currentLane(),tick,std::move(mark),point,false);
        };
        roll.markerMoved=[this](const TimeMark& mark,int tick){moveTimelineMarker(pattern,mark,tick);};
        matrix.onPatternMenu=[this](int p,Point<int> point){selectPattern(p);patternsMenu(point);};
        roll.onCommit=[this](Notes before){commitNotes(std::move(before));};
        roll.onMidiCopied=[this]{trackClipboardNewest=false;loopClipboardActive=false;};
        roll.audition=[this](int key,int vel,bool on){if(on) previewTrack=currentLane(); engine.preview(previewTrack,key,vel,on);};
        roll.shortcut=[this](const KeyPress& k){return globalKey(k);};
        roll.regionShortcut=[this](const KeyPress& key){return loopKey(key);};
        roll.rulerFocused=[this]{loopFocus=true;};
        roll.toolShortcut=[this](const KeyPress& key){return userShortcut(key,true);};
        roll.onHint=[this](const String& s){setStatus(s);};
        addKeyListener(this);
        refresh();
        showMatrix(true);
        refreshDevice(engine.init());
       #if JUCE_MAC
        macKeyMonitor=installMacKeys(this,[](void* owner,int key,bool resume,bool shift,bool repeat){
            auto& self=*static_cast<Workstation*>(owner);
            if(!self.isShowing() || ModalComponentManager::getInstance()->getNumModalComponents()!=0)return false;
            if(key=='E'){if(!repeat)self.cycleSidebar();return true;}
            return self.nativeEditorSpace(resume,shift,repeat);
        });
       #elif JUCE_WINDOWS
        installWinKeys(this,[](void* owner,bool resume,bool shift,bool repeat){
            return static_cast<Workstation*>(owner)->nativeEditorSpace(resume,shift,repeat);
        });
       #endif
        engine.sync(project,pattern,song,true);
        label(*this,cpuStatus,"CPU 0%",11,subtle,true);
        startTimerHz(24);
        Timer::callAfterDelay(200,[safe=Component::SafePointer<Workstation>(this)]{
            if(safe){
                if(safe->displayZoom!=100)Desktop::getInstance().setGlobalScaleFactor(safe->displayZoom/100.f);
                if(!safe->dirty)safe->startupProject();
            }
        });
    }
    ~Workstation() override {
       #if JUCE_MAC
        if(getMacMainMenu()==this)setMacMainMenu(nullptr);
        removeMacKeys(macKeyMonitor);
       #elif JUCE_WINDOWS
        removeWinKeys(this);
       #endif

        stopTimer();
        clearSessionRecovery();
        if(recoveryGuardLocked)recoveryGuard.exit();
        ++*poolGeneration;++*decodeGeneration;poolWorkers.removeAllJobs(true,2000);
        sampleList.setModel(nullptr);
        pluginWindows.clear();
        pocketSynth.reset();
        setLookAndFeel(nullptr);
    }
    void paint(Graphics& g) override {
        g.fillAll(bg);
        g.setColour(ui::surface(0xff383838));g.fillRect(0,0,getWidth(),menuHeight);
        g.setColour(ui::surface(0xff2a2b2e));g.fillRect(0,menuHeight,getWidth(),47);
        g.setColour(line); g.drawHorizontalLine(headerHeight,0,(float)getWidth());
        if constexpr(menuHeight>0)paintLogo(g);
        g.setColour(panel);g.fillRoundedRectangle(left.toFloat(),5.f);
        g.setColour(sidebarPage!=0?panel:ui::surface(0xff141414));g.fillRect(right);
        g.setColour(line);g.drawRoundedRectangle(left.toFloat().reduced(.5f),5,1);

        g.setColour(ui::surface(0xff4b4c4f));g.fillRoundedRectangle(viewSwitch.toFloat(),12.f);
        if(!topCentre.isEmpty() && !bottomCentre.isEmpty()){
            g.setColour(line.withAlpha(.65f));g.drawRect(topCentre.withBottom(bottomCentre.getBottom()),1);
        }
        g.setColour(raised);g.fillRoundedRectangle(topCentre.toFloat(),5.f);
        g.setColour(line);g.drawRoundedRectangle(topCentre.toFloat().reduced(.5f),5,1);
        g.setColour(panel);g.fillRect(bottomCentre);
        if(sidebarPage==1 && !right.isEmpty()){
            g.setColour(ui::surface(0xff383838));g.fillRect(right.withHeight(24));
            g.setColour(raised);g.fillRect(right.withY(right.getBottom()-95).withHeight(31));
        }
        g.setColour(line);g.drawHorizontalLine(bottomCentre.getY(),float(bottomCentre.getX()),float(bottomCentre.getRight()));
    }
    void paintOverChildren(Graphics& g) override {
        const auto cpu=cpuStatus.getBounds().removeFromBottom(3);
        g.setColour(ui::line);g.fillRect(cpu);
        g.setColour(audioCpu>.85f?Colours::salmon:ui::mint);
        g.fillRect(cpu.withWidth(roundToInt(cpu.getWidth()*audioCpu)));
        if (!dragging) return;
        const auto dest=roll.isVisible()?roll.getBounds():matrixView.getBounds();
        if (dropTrack>=0 && dest.contains(dragAt)) {
            g.setColour(mint.withAlpha(.2f)); g.fillRoundedRectangle(dest.toFloat(),5);
            g.setColour(mint); g.drawRoundedRectangle(dest.toFloat().reduced(1),5,2);
            g.setFont(font(18,true)); g.drawText("Drop sample onto "+project.channels[size_t(dropTrack)].name,
                                                 dest,Justification::centred);
        }
    }
    void mouseDown(const MouseEvent& e) override {
        titleDragging=false;
        if (e.y>=menuHeight || !e.mods.isLeftButtonDown()) return;
        if (auto* window=findParentComponentOfClass<DocumentWindow>(); window && !window->isFullScreen())
            {titleDragger.startDraggingComponent(window,e);titleDragging=true;}
    }
    void mouseDrag(const MouseEvent& e) override {
        if (!titleDragging || !e.mods.isLeftButtonDown()) return;
        if (auto* window=findParentComponentOfClass<DocumentWindow>(); window && !window->isFullScreen())
            titleDragger.dragComponent(window,e,window->getConstrainer());
    }
    void mouseDoubleClick(const MouseEvent& e) override {
        if (e.y<menuHeight) if (auto* window=findParentComponentOfClass<DocumentWindow>())
            window->setFullScreen(!window->isFullScreen());
    }
    void resized() override {
        if(getWidth()<900 || getHeight()<500)return;
        auto all=getLocalBounds();
        all.removeFromTop(headerHeight);
       #if !JUCE_MAC
        int menuX=46;
       #endif
        for(auto* item:{&fileButton,&editMenu,&playbackMenu,&patternMenuButton,&trackMenuButton,&viewMenu,&optionsMenu,&helpMenu}){
           #if JUCE_MAC
            item->setVisible(false);
           #else
            item->getProperties().set("menuBar",true);
            const int width=GlyphArrangement::getStringWidthInt(lexend(14,Weight::medium),item->getButtonText())+22;
            item->setBounds(menuX,0,width,menuHeight);
            menuX+=width;
           #endif
        }
        auto tempo=Rectangle<int>(12,menuHeight+4,348,38);
        rowPlace(tempo,documentBox,148);
        tempo.removeFromLeft(7);rowPlace(tempo,bpmLabel,38);rowPlace(tempo,bpm,76);
        tempo.removeFromLeft(5);rowPlace(tempo,signature,68);
        keyLabel.setVisible(false);
        root.setVisible(false);scale.setVisible(false);
        const bool rollShown=!matrixShown;
        const bool canSteps=laneTrack().sound==Sound::drumRack;
        pianoViewButton.setVisible(rollShown);
        staffViewButton.setVisible(rollShown);
        stepViewButton.setVisible(rollShown && canSteps);
        stepRateBox.setVisible(rollShown && roll.displayMode==Roll::Display::steps);
        const int switchGap=getWidth()>=1040?14:8;
        const int utilityStep=getWidth()>=1040?38:34;
        const int utilityWidth=142+3*utilityStep+switchGap;
        auto utilities=Rectangle<int>(getWidth()-utilityWidth-12,menuHeight+4,utilityWidth,38);
        const int width=std::min(314,utilities.getX()-tempo.getX()-12);
        const int transportX=jlimit(tempo.getX()+2,std::max(tempo.getX()+2,utilities.getX()-width-6),getWidth()/2-width/2);
        auto transportRow=Rectangle<int>(transportX,menuHeight+6,width,33);
        for(auto* item:{&loopBtn,&playButton,&stopButton,&recordBtn})rowPlace(transportRow,*item,30);
        rowPlace(transportRow,barCounter,width-186);rowPlace(transportRow,followBtn,30);rowPlace(transportRow,metroBtn,36);
        rowPlace(utilities,undoButton,utilityStep);rowPlace(utilities,redoButton,utilityStep);rowPlace(utilities,keyboardBtn,utilityStep);
        utilities.removeFromLeft(switchGap);
        viewSwitch=utilities.reduced(1,4);
        auto switchArea=viewSwitch;
        patternButton.setBounds(switchArea.removeFromLeft(62));rollButton.setBounds(switchArea);
        for(auto* item:{&modeButton,&backBtn,&audioButton,&saveButton})item->setVisible(false);

        auto statusArea=all.removeFromBottom(44);
        cpuStatus.setBounds(statusArea.removeFromLeft(102).reduced(10,10));
        status.setBounds(statusArea.reduced(12,0));
        status.setJustificationType(Justification::centred);
        audioStatus.setVisible(false);
        documentBox.setTooltip("Switch project tab");
        samplePoolTab.setTooltip("Open the Sample Pool");
        all.removeFromTop(8);
        all.removeFromLeft(10);
        auto [leftWidth,rightWidth]=sectionWidths();
        left=all.removeFromLeft(leftWidth);
        trackGrip.setBounds(all.removeFromLeft(tracksVisible?6:0));
        right=all.removeFromRight(rightWidth);
        inspectorGrip.setBounds(all.removeFromRight(inspectorVisible?6:0));
        trackGrip.setVisible(tracksVisible);inspectorGrip.setVisible(inspectorVisible);
        for(auto* c:std::array<Component*,4>{&trackTitle,&masterButton,&trackView,&sendChannelsButton})c->setVisible(tracksVisible);
        trackTitle.setBounds(left.getX()+9,left.getY()+6,jmax(1,left.getWidth()-80),25);
        masterButton.setBounds(left.getRight()-68,left.getY()+7,60,25);
        trackTitle.setText("TRACKS "+String(project.count)+" / "+String(tracks),dontSendNotification);
        addTrackButton.setVisible(tracksVisible);
        addTrackButton.setEnabled(project.count<tracks);
        sendChannelsButton.setBounds(left.withY(left.getBottom()-30).withHeight(26).reduced(7,0));
        trackList.layout.rebuild(project);
        const int trackContentHeight=trackList.layout.height();
        auto trackArea=left.reduced(4,0).withTrimmedTop(36).withTrimmedBottom(34);
        const int addY=jmin(trackArea.getBottom()-31,trackArea.getY()+trackContentHeight+4);
        trackView.setBounds(trackArea.withBottom(jmax(trackArea.getY()+1,addY-2)));
        addTrackButton.setBounds(left.getCentreX()-15,addY,30,30);
        const int scrollWidth=trackContentHeight>trackView.getHeight()?trackView.getScrollBarThickness():0;
        trackList.setSize(std::max(1,trackView.getWidth()-scrollWidth-2),trackContentHeight);

        auto sidebar=right;
        auto tabs=sidebar.removeFromTop(31).reduced(3,2);
        inspectorTab.setBounds(tabs.removeFromLeft(tabs.getWidth()*38/100));
        samplePoolTab.setBounds(tabs.removeFromLeft(tabs.getWidth()*54/100));
        fxTab.setBounds(tabs);
        for(auto* button:{&inspectorTab,&samplePoolTab,&fxTab})button->setVisible(inspectorVisible);
        inspectorTab.setToggleState(sidebarPage==0,dontSendNotification);
        samplePoolTab.setToggleState(sidebarPage==1,dontSendNotification);
        fxTab.setToggleState(sidebarPage==2,dontSendNotification);
        inspectorView.setBounds(sidebar);
        inspectorView.setVisible(inspectorVisible && sidebarPage==0);
        sampleOverlay.setBounds(sidebar);sampleOverlay.setVisible(inspectorVisible && sidebarPage==1);
        fxPanel.setBounds(sidebar);fxPanel.setVisible(inspectorVisible && sidebarPage==2);
        placeSamplePool();
        placeInspector();

        auto centre=all;
        topCentre=centre.removeFromTop(43);
        centre.removeFromTop(2);
        auto tools=topCentre.reduced(6,5);
        const bool compact=centre.getWidth()<805;
        if(!matrixShown){
            for(auto* item:std::array<TextButton*,7>{&toolsBtn,&snapButton,&selectTool,&drawTool,&sliceTool,&previewTool,&fit})
                rowPlace(tools,*item,compact?26:34);
            rowPlaceRight(tools,quickExport,compact?61:82);
            rowPlaceRight(tools,quickImport,compact?28:35);

            for(auto* item:std::array<TextButton*,3>{&freezeBtn,&ghost,&addMarkerButton})
                rowPlaceRight(tools,*item,compact?27:32);
            const int buttonWidth=compact?26:32;
            auto viewControls=tools.removeFromRight(std::min(tools.getWidth(),canSteps?111:75));
            rowPlace(viewControls,pianoViewButton,36);
            rowPlace(viewControls,staffViewButton,39);
            if(canSteps)rowPlace(viewControls,stepViewButton,36);
            const int gapLeft=tools.getX();
            const int middle=jlimit(gapLeft,std::max(gapLeft,tools.getRight()-buttonWidth*2),
                                    topCentre.getCentreX()-buttonWidth);
            auto centreTools=Rectangle<int>(middle,tools.getY(),buttonWidth*2,tools.getHeight());
            rowPlace(centreTools,pitchTool,buttonWidth);
            rowPlace(centreTools,sampleDockButton,buttonWidth);
            if(roll.displayMode==Roll::Display::steps)
                rowPlace(tools,stepRateBox,std::min(62,std::max(0,middle-gapLeft)));
        }else{
            rowPlaceRight(tools,bars,98);
            rowPlaceRight(tools,matrixAddButton,104);
            rowPlaceRight(tools,matrixFitButton,35);
            rowPlaceRight(tools,matrixGrid,61);
        }
        matrixGrid.setVisible(matrixShown);
        editorTitle.setBounds(tools.reduced(5,0));
        editorTitle.setVisible(matrixShown);
        Component* rollControls[]{&sampleDockButton,&sliceTool,&toolsBtn,&snapButton,&selectTool,&drawTool,&previewTool,&fit,&pitchTool,
            &addMarkerButton,&ghost,&freezeBtn,&quickExport,&quickImport,&showRollMenu,
            &notePreview,&parameterOptions,&envelopeSnap,&parameterSelect,&parameterPencil,&parameterErase};
        for(auto* item:rollControls)item->setVisible(!matrixShown);
        if(roll.displayMode==Roll::Display::staff){
            notePreview.setVisible(false);
            previewTool.setVisible(false);
        }
        sampleDockButton.setVisible(!matrixShown);
        quickExport.setVisible(!matrixShown);
        for(auto* item:{&muteTool,&highlightBtn,static_cast<TextButton*>(&foldBtn)})item->setVisible(false);
        bars.setVisible(matrixShown);matrixAddButton.setVisible(matrixShown);matrixFitButton.setVisible(matrixShown);
        chainAdd.setVisible(false);
        bottomCentre=matrixShown?Rectangle<int>{}:centre.removeFromBottom(44);
        roll.setBounds(centre);
        roll.setVisible(!matrixShown);
        matrixView.setBounds(centre);
        matrix.updateSize(centre.getWidth()-matrixView.getScrollBarThickness(),centre.getHeight()-matrixView.getScrollBarThickness());

        layoutRollTools();
        takeBox.setVisible(!matrixShown);
        auto chainRow=bottomCentre.reduced(5,6);
        chainTitle.setText("IDEAS",dontSendNotification);
        if(!matrixShown){
            rowPlaceRight(chainRow,takeMove,95);
            const int boxWidth=jlimit(85,178,chainRow.getWidth()/5);
            rowPlace(chainRow,patternBox,boxWidth);
            chainRow.removeFromLeft(7);
            rowPlace(chainRow,rollTrackBox,boxWidth);
            chainRow.removeFromLeft(9);
            rowPlace(chainRow,chainTitle,51);
            for(auto* item:{&chainDelete,&chainRight,&chainLeft,&addPattern})rowPlaceRight(chainRow,*item,30);
            takeBox.setBounds(chainRow.reduced(2,1));
        }
        placePianoGenerator();
        chainTitle.setVisible(!matrixShown);patternBox.setVisible(!matrixShown);rollTrackBox.setVisible(!matrixShown);
        for(auto* item:{&addPattern,&chainLeft,&chainRight,&chainDelete,&takeMove})
            item->setVisible(!matrixShown);

    }
    bool isInterestedInDragSource(const SourceDetails& source) override {
        const auto kind=source.description.toString();
        return kind.startsWith("PocketPreset:") || kind.startsWith("PocketSample:") || kind.startsWith("PocketPlugin:");
    }
    void itemDragMove(const SourceDetails& source) override {
        const auto pos=source.localPosition;
        if(source.description.toString().startsWith("PocketPreset:"))return;
        if(source.description.toString().startsWith("PocketPlugin:")){
            const int target=pluginDropTarget(pos);
            if(target<0){clearDrop();return;}
            trackList.hovered=target;trackList.repaint();
            return;
        }
        updateDrop(pos.x,pos.y,true);
    }
    void itemDragExit(const SourceDetails&) override {clearDrop();}
    void itemDropped(const SourceDetails& source) override {
        const auto at=source.localPosition;
        const auto descriptor=source.description.toString();
        if(descriptor.startsWith("PocketPreset:")){
            clearDrop();
            loadPluginPreset(File(descriptor.fromFirstOccurrenceOf(":",false,false)),at);
            return;
        }
        if(descriptor.startsWith("PocketPlugin:")){
            const int target=pluginDropTarget(at);
            const auto* type=fxPanel.findPlugin(descriptor.fromFirstOccurrenceOf(":",false,false));
            clearDrop();
            if(type && target>=0)loadDescription(*type,target,{});
            return;
        }
        updateDrop(at.x,at.y,true);
        const int target=dropTrack;
        const bool reject=blockedSampleDrop;
        clearDrop();
        if(reject){setStatus("Drop the sample on an empty or sample track.");return;}
        std::shared_ptr<Sample> sample;
        const File file(descriptor.fromFirstOccurrenceOf("PocketSample:",false,false));
        sample=file==poolSelectedFile()?poolWaveform.material():std::shared_ptr<Sample>{};
        if(!sample)if(auto input=file.createInputStream())sample=decodeSample(*input,file.getFileName());
        if(matrixShown && matrixView.getBounds().contains(at)){
            const auto p=matrix.getLocalPoint(this,at);
            const int id=matrix.patternAtX(p.x);
            if(id<0 || p.y<PatternMatrix::header)return;
            selectPattern(id);placePoolSample(std::move(sample),target,matrix.tickAt(id,p.x));return;
        }
        if(trackView.getBounds().contains(at) || roll.getBounds().contains(at)){
            const int tick=matrixShown?-1:roll.dropTick(roll.getLocalPoint(this,at));
            placePoolSample(std::move(sample),target,tick>=0?tick:std::max(0,marker));
        }
    }
    File poolSelectedFile() const {
        const int row=sampleList.getSelectedRow();
        return sampleFiles.sampleAt(row);
    }
    bool isInterestedInFileDrag(const StringArray& files) override {
        for (const auto& path : files) if (File(path).hasFileExtension("wav;aif;aiff;flac;ogg;mp3;vst3;pocket;mid;midi")) return true;
        return false;
    }
    static bool isSampleFile(const String& path) {return File(path).hasFileExtension("wav;aif;aiff;flac;ogg;mp3");}
    void fileDragEnter(const StringArray& files,int x,int y) override {fileDragMove(files,x,y);}
    void fileDragMove(const StringArray& files,int x,int y) override {
        updateDrop(x,y,!files.isEmpty() && std::all_of(files.begin(),files.end(),isSampleFile));
    }
    void fileDragExit(const StringArray&) override { clearDrop(); }
    void filesDropped(const StringArray& files,int x,int y) override {
        fileDragMove(files,x,y);
        const int first=dropTrack;
        const bool reject=blockedSampleDrop;
        clearDrop();
        if(reject){setStatus("Drop the sample on an empty or sample track.");return;}
        if (files.isEmpty()) return;
        if (File(files[0]).hasFileExtension("pocket")) { openProject(File(files[0]),true); return; }
        int trigger=roll.isVisible() ? roll.dropTick(roll.getLocalPoint(this,Point<int>{x,y})) : -1;
        if (matrixShown && matrixView.getBounds().contains(x,y)) {
            const auto pos=matrix.getLocalPoint(this,Point<int>{x,y});
            if (pos.x>=matrix.labelWidth && pos.y>=PatternMatrix::header) {
                const int targetPattern=matrix.patternAtX(pos.x);
                if (targetPattern>=0 && targetPattern<(int)project.patterns.size()) { selectPattern(targetPattern); trigger=jlimit(0,patternData().length()-1,matrix.tickAt(targetPattern,pos.x)); }
            }
        }
        if(recLane>=0)finishRecording();
        int dest=first>=0?first:project.count;
        for(const auto& path:files){
            const File file(path);
            const bool audio=file.hasFileExtension("wav;aif;aiff;flac;ogg;mp3");
            const bool midi=file.hasFileExtension("mid;midi");
            const bool plugin=file.hasFileExtension("vst3");
            if(!audio && !midi && !plugin)continue;
            if(dest>=project.count){
                const int old=project.count;addTrack();if(project.count==old)break;dest=track;
            }
            if(midi)importMidi(file,dest,std::max(0,trigger));
            if(plugin)loadVst(file,dest);
            if(audio && rejectsSample(project.channels[dest])){
                setStatus("Choose an empty or sample track. This track has an instrument.");
            }else if(audio){
                auto stream=file.createInputStream();
                auto sample=stream?decodeSample(*stream,file.getFileName()):nullptr;
                if(sample)placePoolSample(std::move(sample),dest,trigger>=0?trigger:0);
                else setStatus("Could not read "+file.getFileName());
            }
            ++dest;
        }
    }
    void requestQuit() {
        if(exportTask)return;
        protect([this]{
            auto quit=[this]{
                for(const auto& document:documents)
                    if(document.recoveredLink.existsAsFile())forgetRecoveryLink(document.recoveredLink);
                if(recoveredFrom.existsAsFile())forgetRecoveryLink(recoveredFrom);
                clearSessionRecovery();JUCEApplication::getInstance()->quit();
            };
            if(std::any_of(documents.begin(),documents.end(),[](const auto& doc){return doc.dirty;}))
                confirm("Quit Pocket Pattern","Some background tabs have unsaved changes.","Discard and quit",
                        [this,quit]{confirmUnsavedAudio(true,false,quit);});
            else quit();
        });
    }
private:
   #if JUCE_MAC
    static constexpr int menuHeight=0;
    PopupMenu* nativeMenuDestination=nullptr;
    StringArray getMenuBarNames() override {
        return {"File","Edit","Playback","Pattern","Track","View","Options","Help"};
    }
    PopupMenu getMenuForIndex(int index,const String&) override {
        PopupMenu result;
        const ScopedValueSetter<PopupMenu*> capture(nativeMenuDestination,&result);
        switch(index){
            case 0: projectMenu(); break;
            case 1: editMenu.onClick(); break;
            case 2: playbackCommands(); break;
            case 3: patternsMenu(); break;
            case 4:
                if(track>=0)trackMenu(track,getScreenBounds().getCentre(),false);
                else result.addItem(1,"Select a track first",false);
                break;
            case 5: viewCommands(); break;
            case 6: options(); break;
            case 7: helpMenu.onClick(); break;
            default: break;
        }
        return result;
    }
    void menuItemSelected(int,int) override {}
   #else
    static constexpr int menuHeight=32;
   #endif
    static constexpr int headerHeight=menuHeight+47;
    Theme theme;
    ComponentDragger titleDragger;
    bool titleDragging=false;
    uint32 statusTimestamp=0;
    Engine engine;
    std::unique_ptr<ExportProgress> exportTask;
    VstScan scanner;
    unsigned trackRevision = 0;
    Project project;
    Roll roll;
    TrackList trackList;
    PatternMatrix matrix;
    Viewport trackView,matrixView,inspectorView;
    InspectorSurface inspector;
    std::map<std::pair<int,int>,std::unique_ptr<PluginEditorPanel>> pluginWindows;
    int previewTrack=0;
    std::unique_ptr<FileChooser> chooser;
    File projectPath;
    Random random;
    String deviceError;
    bool dirty=false, song=false, matrixShown=false, snapGhost=true, dragging=false;
    bool snapEnabled=true;
    Grid gridChoice=Grid::eighth;
    int patternAnchor=-1;
    int track=0,pattern=0,rollLane=0,chainSelection=0,dropTrack=0;
    int inspectorGroup=0,inspectorReturn=-1,sendChoice=0;
    int synthEditorLane=-1;
    std::unique_ptr<PocketSynthPanel> pocketSynth;
    Point<int> dragAt;
    struct Edit {
        int pattern,track;
        Notes before,after;
        bool bend=false;
        EnvelopeTarget envelopeTarget;
        AutomationCurve envelopeBefore,envelopeAfter;
        std::optional<Take> materialBefore,materialAfter;
        struct LoopLane {int index;Take content;std::shared_ptr<Sample> recording;};
        struct LoopState {LoopRegion region;bool enabled=false;std::vector<LoopLane> lanes;};
        std::optional<LoopState> loopBefore,loopAfter;
        bool loopInRoll=false;
        bool sampleEdit=false,recorded=false,gateBefore=false,gateAfter=false;
        std::shared_ptr<Sample> audioBefore,audioAfter;
    };
    std::deque<Edit> history, future;
    Rectangle<int> left,right,topCentre,bottomCentre,viewSwitch;
    Label cpuStatus;
    TextButton pianoViewButton,staffViewButton,stepViewButton,matrixGrid;
    ComboBox stepRateBox;
    float audioCpu=0.f;
    TextButton fileButton,saveButton,undoButton,redoButton,playButton,stopButton,modeButton,audioButton;
    TextButton masterButton,sendChannelsButton,patternButton,rollButton,addPattern,patternMenuButton;
    ToolButton ghost;
    TextButton matrixAddButton,matrixFitButton,bars;
    ToolButton fit;
    TextButton chainAdd,chainLeft,chainRight,chainDelete;
    TextButton patchButton,sampleButton,trackNameButton;
    ComboBox patternBox,rollTrackBox,chainBox,root,scale;
    SectionGrip trackGrip,inspectorGrip,parameterGrip{true};
    int parameterDragHeight=0;
    static constexpr int inspectorMinWidth=268;
    int preferredTrackWidth=0,preferredInspectorWidth=0;
    int gripStart=0;
    std::pair<int,int> sectionWidths() const {
        const int trackMin=tracksVisible?136:0;
        const int sideMin=inspectorVisible?inspectorMinWidth:0;
        const int budget=std::max(trackMin+sideMin,getWidth()-590);
        const int leftWidth=tracksVisible?jlimit(trackMin,std::min(480,budget-sideMin),
                preferredTrackWidth>0?preferredTrackWidth:jlimit(168,240,roundToInt(getWidth()*.14f))):0;
        const int rightWidth=inspectorVisible?jlimit(sideMin,std::min(560,budget-leftWidth),
                preferredInspectorWidth>0?preferredInspectorWidth:jlimit(242,385,roundToInt(getWidth()*.195f))):0;
        return {leftWidth,rightWidth};
    }
    void initSectionGrips() {
        addAndMakeVisible(trackGrip);addAndMakeVisible(inspectorGrip);
        addAndMakeVisible(parameterGrip);
        parameterGrip.begin=[this]{parameterDragHeight=roll.parameterHeight();};
        parameterGrip.drag=[this](int delta){
            roll.preferredParameterHeight=jlimit(90,jmax(90,jmin(410,roll.getHeight()-Roll::ruler-Roll::footer-95)),
                                                parameterDragHeight-delta);
            roll.resized();resized();roll.repaint();
        };
        parameterGrip.reset=[this]{roll.preferredParameterHeight=Roll::defaultParameterHeight;roll.resized();resized();roll.repaint();savePreferences();};
        parameterGrip.end=[this]{savePreferences();};
        trackGrip.begin=[this]{gripStart=sectionWidths().first;};
        inspectorGrip.begin=[this]{gripStart=sectionWidths().second;};
        trackGrip.drag=[this](int delta){preferredTrackWidth=std::max(136,gripStart+delta);resized();repaint();};
        inspectorGrip.drag=[this](int delta){
            preferredTrackWidth=sectionWidths().first;
            preferredInspectorWidth=std::max(inspectorMinWidth,gripStart-delta);resized();repaint();
        };
        trackGrip.reset=[this]{preferredTrackWidth=0;resized();repaint();savePreferences();};
        inspectorGrip.reset=[this]{preferredInspectorWidth=0;resized();repaint();savePreferences();};
        trackGrip.end=inspectorGrip.end=[this]{savePreferences();};
    }
    Slider gain,pan,width;
    TransportReadout bpm{1,true};
    TextButton addTrackButton;
    Label bpmLabel,trackTitle,projectLabel,status,audioStatus,editorTitle,chainTitle;
    Label inspectorTitle,trackBadge,sourceTitle,sourceName,panLabel,widthLabel;
    int currentLane() const { return track<0?rollLane:track; }
    Track& laneTrack() { return project.channels[size_t(currentLane())]; }
    Pattern& patternData() { return project.patterns[size_t(pattern)]; }
    int inspectorTarget() const {
        return inspectorGroup>0?-10-inspectorGroup:inspectorReturn>=0?-2-inspectorReturn:track;
    }
    Mix& mix(int t) {
        if(t>=0)return project.channels[size_t(t)].mix;
        if(t<=-11)if(auto* group=project.groupById(-10-t))return group->mix;
        if(t<=-2 && isPositiveAndBelow(-2-t,int(project.returns.size())))return project.returns[size_t(-2-t)].mix;
        return project.master;
    }
    void layoutRollTools() {
        auto showArea=roll.getBounds();
        auto keyHead=showArea.removeFromTop(Roll::ruler).removeFromLeft(roll.keyboardWidth());
        auto keyTools=keyHead.withSizeKeepingCentre(66,27);
        if(roll.displayMode==Roll::Display::staff){
            showRollMenu.setBounds(keyHead.withSizeKeepingCentre(33,27));
        }else{
            notePreview.setBounds(keyTools.removeFromLeft(33));
            showRollMenu.setBounds(keyTools);
        }
        auto parameterLane=roll.parameterBounds().translated(roll.getX(),roll.getY());
        parameterGrip.setBounds(parameterLane.getX(),parameterLane.getY()-3,parameterLane.getWidth()-Roll::sideGutter,7);
        parameterGrip.setVisible(!matrixShown);
        auto parameterTools=parameterLane.removeFromTop(Roll::parameterHeader).reduced(5,3);
        parameterTools.removeFromTop(1);
        auto parameterKeys=parameterTools.removeFromLeft(roll.keyboardWidth()-4);
        rowPlace(parameterKeys,parameterOptions,24);
        rowPlace(parameterTools,envelopeSnap,27);
        for(auto* tool:{&parameterSelect,&parameterPencil,&parameterErase})rowPlace(parameterTools,*tool,28);
        parameterTools.removeFromLeft(6);
        const bool showTakes=!matrixShown && roll.hasEnvelope() && !sampleDockWanted;
        if(showTakes)rowPlaceRight(parameterTools,parameterTakeSelector,88);
        parameterTakeSelector.setVisible(showTakes);
        const int parameterWidth=jlimit(65,145,(parameterTools.getWidth()-74)/2);
        if(parameterFxMode)rowPlace(parameterTools,parameterSource,parameterWidth);
        rowPlace(parameterTools,parameterBox,parameterFxMode?parameterWidth:145);
        rowPlace(parameterTools,lastTweak,28);
        parameterValue.setBounds(parameterTools.reduced(4,0));
        parameterSource.setVisible(!matrixShown && parameterFxMode);
        for(auto* control:std::array<Component*,3>{&parameterBox,&lastTweak,&parameterValue})control->setVisible(!matrixShown);
        sampleDock.setBounds(roll.parameterBounds().translated(roll.getX(),roll.getY()).withTrimmedTop(3).withTrimmedBottom(Roll::footer));
        sampleDock.setVisible(!matrixShown && (sampleDockWanted));
        if(sampleDock.isVisible()){
            for(Component* item:std::array<Component*,9>{&parameterSource,&parameterBox,&lastTweak,&parameterValue,
                &parameterOptions,&envelopeSnap,&parameterSelect,&parameterPencil,&parameterErase})item->setVisible(false);
        }
    }
    void paintLogo(Graphics& g) {
        static const Image brand=ImageCache::getFromMemory(brandPng,sizeof(brandPng));
        g.drawImageWithin(brand,13,5,22,22,RectanglePlacement::centred);
    }
    #include "StudioControls.inc"
    #include "HeaderControls.inc"
    #include "Workflow.inc"
    #include "Dialogs.inc"
    #include "SessionUI.inc"
    #include "SampleDock.inc"
    #include "SettingsPages.inc"
    #include "Inspector.inc"
    #include "PianoGenerator.inc"
    void transport() {
        button(*this,fileButton,"File",[this]{projectMenu();},"New, open, save as and demo");
        button(*this,saveButton,"Save",[this]{saveProject(false);},"Save project ("+KeyPress('S',ModifierKeys::commandModifier,0).getTextDescription()+")");
        button(*this,undoButton,"Undo",[this]{undo(false);},"Undo edit ("+KeyPress('Z',ModifierKeys::commandModifier,0).getTextDescription()+")");
        button(*this,redoButton,"Redo",[this]{undo(true);},"Redo edit ("+KeyPress('Z',ModifierKeys::commandModifier|ModifierKeys::shiftModifier,0).getTextDescription()+")");
        button(*this,playButton,"Play",[this]{togglePlay();},"Start or stop playback (Space)");
        button(*this,stopButton,"Stop",[this]{if(recLane>=0)finishRecording();engine.stop();if(stopReturnsToMarker)engine.seek(marker);else marker=0;},"Stop playback");
        button(*this,modeButton,"Pattern",[this]{
            if(!song && !allowSongRacks())return;
            song=!song; engine.sync(project,pattern,song,true); updateTransport();
        },"Switch between the current pattern and the pattern chain");
        button(*this,audioButton,"Audio",[this]{audioSettings();},"Select your audio output");
        label(*this,bpmLabel,"BPM",13,subtle,true);
        bpm.setTooltip("Drag to change BPM. Arrows adjust by one. Double-click to type.");
        bpm.dragValue=[this](int,int delta,bool){setBpm(patternData().tempo(project.bpm)+delta);};
        bpm.inputValue=[this](int,String value){if(value.containsAnyOf("0123456789"))setBpm(value.getDoubleValue());};
        addAndMakeVisible(bpm);
        label(*this,projectLabel,"",12,subtle);
        label(*this,status,"Draw notes or drop an audio sample.",12,subtle);
        label(*this,audioStatus,"Audio",12,subtle,true);
        audioStatus.setJustificationType(Justification::centredRight);
        label(*this,trackTitle,"TRACKS",13,subtle,true);
        button(*this,addTrackButton,"Add",[this]{addTrack();},"Add an empty track");
        addTrackButton.getProperties().set("moduleAdd",true);
        addTrackButton.getProperties().set("smallIcon",true);
        masterButton.getProperties().set("solid",true);
        masterButton.getProperties().set("masterLabel",true);
        masterButton.setColour(TextButton::buttonColourId,ui::surface(0xff414244));
        patternButton.getProperties().set("workspaceTab",true);
        rollButton.getProperties().set("workspaceTab",true);
        button(*this,masterButton,"Master",[this]{
            sidebarPage=0;inspectorVisible=true;
            if(inspectorTarget()==-1)selectTrack(rollLane);
            else selectTrack(-1);
            resized();
        },"Toggle the Master inspector");
        button(*this,sendChannelsButton,"Sends",[this]{returnChannelsMenu();},"Open or add a send return");
        sendChannelsButton.getProperties().set("solid",true);
    }
    void setRollDisplay(Roll::Display mode) {
        roll.stopAudition();
        roll.displayMode=mode;
        pianoViewButton.setToggleState(mode==Roll::Display::piano,dontSendNotification);
        staffViewButton.setToggleState(mode==Roll::Display::staff,dontSendNotification);
        stepViewButton.setToggleState(mode==Roll::Display::steps,dontSendNotification);
        resized();roll.repaint();
    }
    void patternControls() {
        button(*this,pianoViewButton,"Roll",[this]{setRollDisplay(Roll::Display::piano);},"Piano Roll (Alt+B)");
        button(*this,staffViewButton,"Staff",[this]{setRollDisplay(Roll::Display::staff);},"Staff (Alt+B)");
        button(*this,stepViewButton,"Step",[this]{setRollDisplay(Roll::Display::steps);},"Drum Step Sequencer (Alt+B)");
        for(auto* b:{&pianoViewButton,&staffViewButton,&stepViewButton}){
            b->getProperties().set("solid",true);
            b->getProperties().set("smallIcon",true);
        }
        pianoViewButton.setToggleState(true,dontSendNotification);
        menu(*this,stepRateBox,{"1/8","1/16","1/32"},[this](int id){
            if(id>0)roll.setStepGrid(std::array{Grid::eighth,Grid::sixteenth,Grid::thirtySecond}[size_t(id-1)]);
        },"Drum step rate");
        stepRateBox.setSelectedId(2,dontSendNotification);
        button(*this,matrixGrid,"Grid",[this]{snapMenu(&matrixGrid);},"Pattern grid");
        button(*this,patternButton,"Pattern",[this]{showMatrix(true);},"Open the pattern matrix");
        button(*this,rollButton,"Piano roll",[this]{showMatrix(false);},"Open the current piano roll");
        menu(*this,patternBox,{},[this](int id){if(id>0) selectPattern(id-1);},"Select a pattern");
        menu(*this,rollTrackBox,{},[this](int id){if(id>0)selectTrack(id-1);},"Select a track for this Piano Roll");
        button(*this,addPattern,"Add",[this]{newPattern(false);},"New blank pattern");
        button(*this,patternMenuButton,"...",[this]{patternsMenu();},"Rename, duplicate or delete the pattern");
        button(*this,bars,"2 bars",[this]{patternLengthMenu();},"Set pattern length in bars");
        bars.getProperties().set("solid",true);
        button(*this,matrixAddButton,"+ Pattern",[this]{newPattern(false);},"Create a pattern");
        button(*this,matrixFitButton,"Fit",[this]{matrix.resetZoom();resized();matrix.revealPattern(pattern);},"Restore the pattern overview zoom");
        button(*this,ghost,"Ghost",[this]{snapGhost=!snapGhost; ghost.setToggleState(snapGhost,dontSendNotification); roll.setGhost(snapGhost);},
               "Show notes from other tracks in this pattern");
        ghost.setToggleState(true,dontSendNotification);
        button(*this,fit,"Zoom",[this]{setRollTool(4);},"Drag to zoom. Ctrl reverses the selected zoom direction.");
        dropdown(fit,[this]{
            PopupMenu menu;
            addToolMenuIcon(menu,1,"Zoom","Zoom in",!roll.zoomOutTool);
            addToolMenuIcon(menu,2,"Zoom out","Zoom out",roll.zoomOutTool);
            popup(menu,fit,[this](int id){roll.zoomOutTool=id==2;setRollTool(4);});
        });
        label(*this,editorTitle,"",11,subtle,true);
        label(*this,chainTitle,"SONG CHAIN",11,subtle,true);
        menu(*this,chainBox,{},[this](int id){if(id>0) chainSelection=id-1;},"Ordered patterns played in Song mode");
        chainBox.setTextWhenNothingSelected("Chain is empty");
        button(*this,chainAdd,"+ Add",[this]{appendChain(pattern);},"Append the selected pattern to the song chain");
        button(*this,chainLeft,"Previous",[this]{moveChain(-1);},"Move chain slot earlier");
        button(*this,chainRight,"Next",[this]{moveChain(1);},"Move chain slot later");
        button(*this,chainDelete,"Remove",[this]{removeChain();},"Remove this slot from the song chain");
    }
    void updateTransport() {
        const bool playing=engine.playing();
        const String label=playing?"Pause":"Play";
        if (playButton.getButtonText()!=label) playButton.setButtonText(label);
        playButton.setToggleState(playing,dontSendNotification);
        recordBtn.setToggleState(recLane>=0,dontSendNotification);
        freezeBtn.setToggleState(track>=0 && patternData().frozenAudio[track]!=nullptr,dontSendNotification);
        modeButton.setButtonText(song?"Song":"Pattern");
        modeButton.setToggleState(song,dontSendNotification);
    }
    void timerCallback() override {
        const float load=jlimit(0.f,1.f,float(engine.devices.getCpuUsage()));
        const int percent=roundToInt(load*100.f);
        if(percent!=roundToInt(audioCpu*100.f)){
            audioCpu=load;cpuStatus.setText("CPU "+String(percent)+"%",dontSendNotification);
            repaint(cpuStatus.getBounds());
        }
        if(engine.browserRepeat.load())updatePoolRepeatTiming();
        if(recLane>=0 && engine.takeComplete())finishRecording();
        if(recLane==currentLane() && recLane>=0 && recPattern==pattern && !recIsAudio && roll.isShowing()){
            if(auto incoming=engine.liveMidi();incoming && *incoming!=roll.recordingPreview){
                roll.recordingPreview=std::move(*incoming);
                roll.repaint();
            }
        }else if(!roll.recordingPreview.empty()){
            roll.recordingPreview.clear();
            roll.repaint();
        }
        if(pianoGenerator && !generatorMatches(generatorDestination))closePianoGenerator();
        endComparison();
        serviceMidiLearn();
        serviceParameterTouch();
        if(showQuickAction && !scanner.busy() &&  !learningMidi && Time::getMillisecondCounter()-statusTimestamp>2500){
            auto* item=Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
            if(item && isParentOf(item))if(auto* target=dynamic_cast<TooltipClient*>(item)){
                auto hint=target->getTooltip();
                if(hint.isNotEmpty())status.setText(hint,dontSendNotification);
            }
        }
        updateTransport();
        updateTypingNotes();
        serviceRecovery();
        const float previewProgress=engine.editorPreview?-1.f:engine.browserProgress.load();
        if(sidebarPage==1 && poolWaveform.progress!=previewProgress){
            poolWaveform.progress=previewProgress;poolWaveform.repaint();
        }
        
        if(sampleDock.isShowing()){
            if(recLane==currentLane() && recIsAudio){
                const auto input=engine.liveTake();sampleDock.update(-1,&input);
            }else sampleDock.update(engine.editorPreview?engine.browserProgress.load():-1,nullptr);
        }
        const auto active=engine.pattern();
        const bool follow=followBtn.getToggleState() && engine.playing();
        if(!playbackComparison && follow && active>=0 && active!=pattern && active<(int)project.patterns.size() && recLane<0) {
            pattern=active;marker=0;roll.deselect();refreshChain();
            patternBox.setSelectedId(pattern+1,dontSendNotification);
            refreshLengthButton();
            refreshRoll(false);refreshTakes();applyLoop();
        }
        const int tick=engine.tick()>=0?engine.tick():marker;
        if(roll.isShowing())roll.playhead(active==pattern?tick:!engine.playing()?marker:-1,follow);
        updatePositionDisplay();
        if(matrixShown)matrix.updateHead(active>=0?active:pattern,tick,engine.playing(),follow);
        bool drawLevels=false;
        for (int i=0;i<tracks;++i) {
            auto& level=trackList.levels[size_t(i)]; const auto next=engine.meter(i);
            if (std::abs(level-next)>.0005f) drawLevels=true;
            level=next;
        }
        if(drawLevels)trackList.repaint();
        if(inspector.isShowing()){
            if(inspectorTarget()>=-1)inspectorMeter.update(engine.trackStereoMeter(track,0),engine.trackStereoMeter(track,1));
            else if(auto levels=engine.busMeter(inspectorGroup,inspectorReturn))
                inspectorMeter.update((*levels)[0],(*levels)[1]);
        }
    }
    void togglePlay() {
        if(recLane>=0){finishRecording();return;}
        engine.pauseSamplePreview(true);
        if (engine.playing()) engine.pause();
        else if (!engine.devices.getCurrentAudioDevice()) { setStatus("Choose an output in Settings > Audio."); }
        else {
            ensurePatternPlugins();
            std::vector<int> selection;
            if(matrixShown && std::popcount(matrix.pickedPatterns)>1 && !playbackComparison){
                for(int i=0;i<int(project.patterns.size());++i)
                    if((matrix.pickedPatterns&(uint64_t{1}<<i)) && !project.patterns[i].deactivated)selection.push_back(i);
            }
            if(selection.size()>1 && (!song || project.chain!=selection)){
                selectPattern(selection.front());
                auto old=std::exchange(project.chain,selection);
                if(!allowSongRacks()){project.chain=std::move(old);return;}
                song=true;marker=0;
                engine.sync(project,pattern,true,true);applyLoop();engine.seek(0);
            }else if(selection.size()<2 && song && matrixShown && !playbackComparison){
                song=false;marker=0;engine.sync(project,pattern,false,true);applyLoop();engine.seek(0);
            }
            if(generatorPlayback)syncGeneratorPlayback();
            engine.play();
        }
        updateTransport();
    }
    void setWorkspaceTheme(bool light){
        ui::setLightTheme(light);
        theme.applyPalette();
        if(auto* window=findParentComponentOfClass<DocumentWindow>())
            if(auto* palette=dynamic_cast<Theme*>(&window->getLookAndFeel()))palette->applyPalette();
        sampleList.setColour(ListBox::backgroundColourId,panel);
        refreshThemeColours(*this);
        masterButton.setColour(TextButton::buttonColourId,ui::surface(0xff414244));
        quickExport.setColour(TextButton::buttonColourId,ui::surface(0xff314039));
        sendLookAndFeelChange();
        if(settingsPanel)settingsPanel->sendLookAndFeelChange();
        repaint();
    }
    void refreshDevice(const String& error) {
        deviceError=error;
        const bool ok=error.isEmpty() && engine.devices.getCurrentAudioDevice()!=nullptr;
        if (auto* dev = engine.devices.getCurrentAudioDevice(); ok && dev) {
            audioStatus.setText(dev->getTypeName()+" / "+String(dev->getCurrentBufferSizeSamples()),dontSendNotification);
            audioStatus.setTooltip(dev->getName()+" / "+String(dev->getCurrentSampleRate(),0)+" Hz");
        } else audioStatus.setText("Audio offline",dontSendNotification);
        audioStatus.setColour(Label::textColourId,ok?mint:orange);
        if (error.isNotEmpty()){setStatus("Audio output unavailable / "+error);logDiagnostic("Audio output: "+error);}
    }
    void updateTitle() {
        refreshDocuments();
        projectLabel.setText((projectPath==File()?"Untitled":projectPath.getFileNameWithoutExtension())+(dirty?" *":""),
                             dontSendNotification);
    }
    void setStatus(const String& description) { statusTimestamp=Time::getMillisecondCounter();status.setText(description,dontSendNotification); }
    void markDirty() { if(!dirty){dirty=true; updateTitle();} }
    void changed(bool restart=false) {
        markDirty(); engine.sync(project,pattern,song,restart);applyLoop(); trackList.repaint(); matrix.repaint();
    }
    void mixChanged(int t) {
        if(t>=-1)engine.updateMix(t,mix(t));
        else engine.updateBusMix(t<=-11?-10-t:0,t<=-11?-1:-2-t,mix(t));
        markDirty();
        if(t<0)return;
        const auto target=roll.envelopeTarget().builtin;
        if(target==2 || target==3)setBuiltinEnvelope(target);
    }
    void refreshTempo() {
        const auto value=patternData().tempo(project.bpm);
        bpm.display({String(value,value==int(value)?0:2),{},{}});
    }
    void setBpm(double tempo) {
        if(recLane>=0){setStatus("Finish recording before changing tempo.");return;}
        if(!std::isfinite(tempo))return;
        const double next=jlimit(40.,240.,std::round(tempo*100.)/100.);
        if(patternData().tempo(project.bpm)!=next){patternData().bpm=next;changed();}
        refreshTempo();updatePositionDisplay();
    }
    void refresh() {
        refreshTempo();
        patternBox.clear(dontSendNotification);
        for (int i=0;i<(int)project.patterns.size();++i) patternBox.addItem(project.patterns[size_t(i)].name,i+1);
        patternBox.setSelectedId(pattern+1,dontSendNotification);
        rollTrackBox.clear(dontSendNotification);
        for(int i=0;i<project.count;++i)rollTrackBox.addItem(project.channels[size_t(i)].name,i+1);
        rollTrackBox.setSelectedId(currentLane()+1,dontSendNotification);
        refreshLengthButton();
        refreshChain(); refreshRoll(); refreshInspector();refreshTakes();
        updateTitle(); updateTransport(); updateUndo();
        resized(); repaint();
    }
    void refreshRoll(bool preserve = true) {
        refreshTempo();
        signature.setText(String(patternData().numerator)+"/"+String(patternData().denominator),dontSendNotification);
        root.setSelectedId(patternData().tonic+1,dontSendNotification);scale.setSelectedId(patternData().mode+1,dontSendNotification);
        if(pianoGenerator){
            if(generatorMatches(generatorDestination))pianoGenerator->refreshDraft();
            else closePianoGenerator();
        }
        rollTrackBox.setSelectedId(currentLane()+1,dontSendNotification);
        trackList.patternIndex=pattern;trackList.selected=track; trackList.repaint();
        matrix.selected=pattern; matrix.track=currentLane(); matrix.repaint();
        if(!keyFollowing && highlightRoot<0)roll.highlight=false;
        const bool drums=laneTrack().sound==Sound::drumRack;
        roll.setDrumPads(drums?&laneTrack().drumPads:nullptr);
        if(!drums && roll.displayMode==Roll::Display::steps)setRollDisplay(Roll::Display::piano);
        roll.view(&patternData(),currentLane(),highlightRoot<0?patternData().tonic:highlightRoot,highlightRoot<0?patternData().mode:highlightScale,preserve);
        validateFxEnvelope();
        editorTitle.setText(matrixShown?"PATTERNS":laneTrack().name+"  /  "+String(patternData().bars)+" BAR",
                            dontSendNotification);
        
    }
    void showLaneInspector(int lane){selectTrack(lane);inspectorVisible=true;sidebarPage=0;resized();repaint();}
    void selectTrack(int i) {
        if(i!=synthEditorLane){pocketSynth.reset();synthEditorLane=-1;}
        if(i!=drumRackLane)closeDrumRack();
        inspectorGroup=0;inspectorReturn=-1;trackList.selectedGroup=0;
        if(i!=track){releaseTypingNotes();acquiredKnobs.erase(2);lastMappedValue.erase(2);}
        if (i!=track) {
            roll.deselect();
            for(auto& [slot,window]:pluginWindows)window->trackSelected(slot.first==i);
        }
        track=i;
        if(i>=0 && !(trackList.picked&(TrackMask{1}<<i)))trackList.resetSelection(i);
        engine.monitorMidiTrack=i;
        if(i>=0) {
            rollLane=i;
            if(const auto* row=trackList.layout.forLane(i)){
                const int top=trackView.getViewPositionY(),height=trackView.getViewHeight();
                if(row->top<top)trackView.setViewPosition(0,row->top);
                else if(row->top+row->height>top+height)trackView.setViewPosition(0,row->top+row->height-height);
            }
        }
        refreshRoll(false); refreshInspector();refreshTakes();
        
        if(!matrixShown){
            roll.grabKeyboardFocus();
        }
    }
    void selectPattern(int i) {
        if(i<0 || i>=int(project.patterns.size()) || i==pattern)return;
        if(recLane>=0)finishRecording();
        engine.stop();song=false;marker=0;
        switchPatternRack(i);pattern=i;
        chainLeft.setEnabled(pattern>0);chainRight.setEnabled(pattern+1<int(project.patterns.size()));
        roll.deselect();
        engine.sync(project,pattern,false,true);
        patternBox.setSelectedId(pattern+1,dontSendNotification);
        refreshLengthButton();
        refreshRoll(false);refreshInspector();refreshTakes();applyLoop();updatePositionDisplay();
        if(!matrixShown){
            roll.grabKeyboardFocus();
        }
    }
    void auditionPattern(int target) {
        if(recLane>=0)finishRecording();
        const bool wasChain=song;
        if(wasChain){engine.stop();song=false;engine.sync(project,pattern,false,true);applyLoop();}
        selectPattern(target);
        seekTransport(0,true);
        if(!engine.playing())togglePlay();
        updateTransport();
    }
    void showMatrix(bool show) {
        if(show)closePianoGenerator();
        else ensurePatternPlugins();
        roll.stopAudition();
        loopFocus=false;matrixShown=show;matrixView.setVisible(show);roll.setVisible(!show);
        patternButton.setToggleState(show,dontSendNotification);rollButton.setToggleState(!show,dontSendNotification);
        applyLoop();
        refreshRoll();resized();
        if(show){matrix.grabKeyboardFocus();matrix.revealPattern(pattern);}
        else roll.grabKeyboardFocus();
    }
    void updateUndo() { undoButton.setEnabled(!history.empty()); redoButton.setEnabled(!future.empty()); }
    void commitNotes(Notes before) {
        closePianoGenerator();
        auto& after=patternData().lanes[size_t(currentLane())];
        if (before==after) return;
        history.push_back({pattern,currentLane(),std::move(before),after});
        if (history.size()>90) history.pop_front();
        future.clear();
        updateUndo();markDirty();engine.syncNotes(project,pattern,song);matrix.repaint();
    }
    void commitNoteMaterial(Take before,const Take& clip,int at,int duration) {
        closePianoGenerator();
        const int lane=currentLane();
        pasteTakeAutomation(patternData(),lane,laneTrack(),clip,at,duration);
        Edit edit{pattern,lane,{},{}};
        edit.materialBefore=std::move(before);
        edit.materialAfter=patternData().currentTake(lane);
        history.push_back(std::move(edit));
        if(history.size()>90)history.pop_front();
        future.clear();updateUndo();changed();refreshRoll(true);showParameterChoices();
    }
    void undo(bool redo) {
        auto& from=redo?future:history; auto& to=redo?history:future;
        if (from.empty() || recLane>=0) return;
        auto edit=std::move(from.back()); from.pop_back();
        selectPattern(edit.pattern);selectTrack(edit.track);showMatrix(edit.loopBefore.has_value() && !edit.loopInRoll);
        if(edit.sampleEdit){
            auto& destination=edit.recorded?patternData().recordings[edit.track]:laneTrack().sample;
            destination=redo?edit.audioAfter:edit.audioBefore;
            if(!edit.recorded)laneTrack().gate=redo?edit.gateAfter:edit.gateBefore;
            if(engine.editorPreview)engine.previewSample({});
            showTake=edit.recorded;sampleDockWanted=true;
            refreshSampleDock();refreshInspector();
        }else if(edit.loopBefore && edit.loopAfter){
            const auto& state=redo?*edit.loopAfter:*edit.loopBefore;
            viewLoopRegion()=state.region;viewLoopEnabled()=state.enabled;
            for(const auto& lane:state.lanes){
                restoreTakeContent(patternData(),lane.index,lane.content);
                patternData().recordings[size_t(lane.index)]=lane.recording;
            }
        }else if(edit.materialBefore && edit.materialAfter){
            restoreTakeContent(patternData(),edit.track,redo?*edit.materialAfter:*edit.materialBefore);
        }else if(edit.bend){
            if(sampleDockWanted)selectDock(false);
            patternData().setEnvelope(edit.track,edit.envelopeTarget,redo?edit.envelopeAfter:edit.envelopeBefore);
            if(edit.envelopeTarget.builtin<4)setBuiltinEnvelope(edit.envelopeTarget.builtin);
            else for(const auto& param:engine.automationParameters(edit.track))if(param.key==edit.envelopeTarget.fx){
                setFxEnvelope(param);break;
            }
        }else patternData().lanes[size_t(edit.track)]=redo?edit.after:edit.before;
        const String what=edit.sampleEdit?"Audio edit":edit.loopBefore?"Loop edit":edit.bend?"Envelope edit":"Note edit";
        roll.deselect();to.push_back(std::move(edit));updateUndo();changed();refreshRoll();refreshTakes();
        showParameterChoices();
        
        setStatus(what+(redo?" redone.":" undone."));
    }
    bool allowSongRacks() {
        if(project.chainRackCompatible())return true;
        setStatus("Sequential playback needs matching instruments and effects. Freeze the differing tracks first.");
        return false;
    }
    TrackMask pendingPatternPlugins=0;
    void ensurePatternPlugins(int lane=-1){
        const auto need=lane>=0?pendingPatternPlugins&(TrackMask{1}<<lane):pendingPatternPlugins;
        if(!need)return;
        pendingPatternPlugins&=~need;
        String warnings;
        for(int i=0;i<project.count;++i)if(need&(TrackMask{1}<<i))restoreTrackPlugins(i,warnings);
        if(warnings.isNotEmpty())setStatus(warnings.upToFirstOccurrenceOf("\n",false,false));
    }
    void switchPatternRack(int next){
        if(next==project.rackPattern)return;
        if(project.rackPattern<0){project.enablePatternRacks(pattern);if(next==pattern)return;}
        engine.snapshotPlugins(project);
        TrackMask changedRacks=0;
        for(int i=0;i<project.count;++i)
            if(!sameHostedPlugins(project.channels[i],project.rackAt(next,i)))changedRacks|=TrackMask{1}<<i;
        std::erase_if(pluginWindows,[changedRacks](const auto& entry){
            return (changedRacks&(TrackMask{1}<<entry.first.first))!=0;
        });
        pocketSynth.reset();synthEditorLane=-1;closeDrumRack();releaseTypingNotes();
        for(int i=0;i<project.count;++i)if(changedRacks&(TrackMask{1}<<i)){
            engine.removePlugin(i);engine.clearEffects(i);
            const auto& nextRack=project.rackAt(next,i);
            if(nextRack.sound==Sound::plug || !nextRack.externalEffects.empty())pendingPatternPlugins|=TrackMask{1}<<i;
            else pendingPatternPlugins&=~(TrackMask{1}<<i);
        }
        ++trackRevision;dockLane=-1;
        project.activatePatternRack(next);
        if(!matrixShown)ensurePatternPlugins();
    }
    void newPattern(bool clone) {
        if(recLane>=0)finishRecording();
        if (project.patterns.size()>=64) {setStatus("The project already has 64 patterns."); return;}
        engine.snapshotPlugins(project);
        project.enablePatternRacks(pattern);
        Pattern next=clone?patternData():Pattern{{},prefs.bars,{}};
        if(clone)for(int lane=0;lane<project.count;++lane)copyRack(next.racks[lane],project.channels[lane]);
        const auto used=[this](const String& name){
            return std::any_of(project.patterns.begin(),project.patterns.end(),[&](const Pattern& p){return p.name==name;});
        };
        if(clone){
            const String base=next.name+" copy";
            next.name=base;
            for(int i=2;used(next.name);++i)next.name=base+" "+String(i);
        }else{
            for(int i=1;next.name.isEmpty() || used(next.name);++i)next.name="Pattern "+String(i);
            next.tonic=patternData().tonic;next.mode=patternData().mode;
            next.numerator=patternData().numerator;next.denominator=patternData().denominator;next.bpm=patternData().tempo(project.bpm);
        }
        roll.view(nullptr,currentLane(),patternData().tonic,patternData().mode);
        engine.stop();song=false;marker=0;
        project.patterns.push_back(std::move(next));
        const int nextId=int(project.patterns.size())-1;
        switchPatternRack(nextId);pattern=nextId;
        changed(true);refresh();
        if(matrixShown)matrix.revealPattern(pattern);
        setStatus(clone?"Pattern duplicated.":"Pattern created. Click its name to play.");
    }
    void refreshLengthButton() {
        const int length=patternData().bars;
        bars.setButtonText(String(length)+(length==1?" bar":" bars")+"  ▾");
    }
    void patternLengthMenu() {
        PopupMenu menu;
        for(int length:{1,2,4,8,16,32,64,128})
            if(length<=maxPatternBars)menu.addItem(length,String(length)+(length==1?" bar":" bars"),true,length==patternData().bars);
        menu.addSeparator();
        menu.addItem(maxPatternBars+1,"Custom length...");
        menu.addSectionHeader("Up to "+String(maxPatternBars)+" bars");
        const int id=pattern;
        const auto revision=trackRevision;
        popup(menu,bars,[this,id,revision](int command){
            if(id!=pattern || revision!=trackRevision)return;
            if(command<=maxPatternBars){changeBars(command);return;}
            editPatternBars();
        });
    }
    void editPatternBars() {
        const int id=pattern;
        const auto revision=trackRevision;
        editText("Pattern length (1-"+String(maxPatternBars)+" bars)",String(patternData().bars),
            [this,id,revision](String input){
                if(id!=pattern || revision!=trackRevision)return;
                const int value=input.getIntValue();
                if(!input.containsOnly("0123456789") || value<1 || value>maxPatternBars){
                    setStatus("Enter 1 to "+String(maxPatternBars)+" bars.");return;
                }
                changeBars(value);
            },"Number of bars");
    }
    void changeBars(int count) {
        if(recLane>=0){setStatus("Finish recording before changing pattern length.");return;}
        if(count<1 || count>maxPatternBars || count==patternData().bars)return;
        const auto end=patternData().barTick(count);
        const auto needsCrop=[end](const Notes& notes){
            return std::any_of(notes.begin(),notes.end(),[end](const Note& n){return n.tick+n.length>end;});
        };
        const auto& data=patternData();
        const bool crops=std::any_of(data.lanes.begin(),data.lanes.end(),needsCrop) ||
            std::any_of(data.takes.begin(),data.takes.end(),[&](const auto& list){
                return std::any_of(list.alternatives.begin(),list.alternatives.end(),[&](const auto& take){return needsCrop(take.notes);});
            });
        const auto apply=[this,count,p=pattern,revision=trackRevision]{
            if(p!=pattern || revision!=trackRevision || recLane>=0)return;
            auto& data=patternData();
            const int end=data.barTick(count);
            const auto crop=[end](Notes& notes){
                std::erase_if(notes,[end](const auto& note){return note.tick>=end;});
                for(auto& note:notes)if(note.tick+note.length>end)note=sliceNote(note,note.tick,end);
            };
            for(auto& lane:data.lanes)crop(lane);
            for(auto& list:data.takes)for(auto& take:list.alternatives)crop(take.notes);
            data.bars=count;
            std::erase_if(data.timeSignatures,[count](const auto& entry){return entry.first>=count;});
            trimPatternMeta();history.clear();future.clear();
            changed(true);refresh();
        };
        if(crops)confirmDelete("Shorten pattern","Trim MIDI notes and automation after the new end?","Shorten",apply);
        else apply();
    }
    void movePattern(int from,int to){
        if(recLane>=0 || from==to || !isPositiveAndBelow(from,int(project.patterns.size())) ||
           !isPositiveAndBelow(to,int(project.patterns.size())))return;
        roll.view(nullptr,currentLane(),patternData().tonic,patternData().mode);
        engine.stop();song=false;marker=0;
        auto& list=project.patterns;
        if(from<to)std::rotate(list.begin()+from,list.begin()+from+1,list.begin()+to+1);
        else std::rotate(list.begin()+to,list.begin()+from,list.begin()+from+1);
        const auto remap=[=](int id){return id==from?to:from<to && id>from && id<=to?id-1:to<from && id>=to && id<from?id+1:id;};
        for(auto& id:project.chain)id=remap(id);
        pattern=remap(pattern);
        if(project.rackPattern>=0)project.rackPattern=remap(project.rackPattern);
        for(auto& edit:history)edit.pattern=remap(edit.pattern);
        for(auto& edit:future)edit.pattern=remap(edit.pattern);
        ++trackRevision;
        matrix.range={};matrix.pickedPatterns=uint64_t{1}<<pattern;patternAnchor=pattern;
        matrix.resetZoom();changed(true);refresh();matrix.revealPattern(to);
    }
    bool fitsPattern(const Pattern& candidate) const {
        const int end=candidate.length();
        const auto fits=[end](const Notes& notes){
            return std::none_of(notes.begin(),notes.end(),[end](const Note& n){return n.tick+n.length>end;});
        };
        if(!std::all_of(candidate.lanes.begin(),candidate.lanes.end(),fits))return false;
        for(const auto& lane:candidate.takes)for(const auto& take:lane.alternatives)if(!fits(take.notes))return false;
        return true;
    }
    int localPlayhead() const {
        const auto tick=currentTransportTick();
        const auto at=transportAddressAt(tick);
        return at.pattern==pattern?tick-at.start:0;
    }
    void patternsMenu(std::optional<Point<int>> at={}) {
        PopupMenu menu,meters;
        menu.addItem(1,"New");menu.addItem(2,"Duplicate");
        menu.addItem(3,"Delete",project.patterns.size()>1);
        menu.addItem(4,patternData().deactivated?"Activate":"Deactivate");
        menu.addItem(5,std::popcount(matrix.pickedPatterns)>1?"Rename selected patterns...":"Rename...");menu.addItem(6,"Change Colour...");menu.addItem(7,"Change BPM...");
        menu.addItem(11,"Pattern Length...");
        menu.addSeparator();
        menu.addItem(8,"Add Marker...");
        constexpr std::array signatures{Meter{2,4},Meter{3,4},Meter{4,4},Meter{5,4},Meter{6,8},Meter{7,8},Meter{12,8}};
        for(size_t i=0;i<signatures.size();++i){
            const auto m=signatures[i];
            meters.addItem(int(i)+20,String(m.numerator)+"/"+String(m.denominator));
        }
        const int playhead=localPlayhead(),bar=patternData().barAt(playhead);
        if(bar>0 && patternData().timeSignatures.contains(bar))meters.addItem(29,"Remove marker at this bar");
        menu.addSubMenu("Add Time Signature Marker",meters);
        menu.addItem(9,"Consolidate All Tracks...");
        const auto anchor=at.value_or(patternMenuButton.isVisible()?patternMenuButton.getScreenBounds().getCentre():getScreenBounds().getCentre());
        auto opts=at?PopupMenu::Options().withTargetScreenArea({anchor.x,anchor.y,1,1}):PopupMenu::Options().withTargetComponent(patternMenuButton);
        showCommandMenu(menu,opts,[self=Component::SafePointer<Workstation>(this),anchor,bar,playhead,signatures,p=pattern,revision=trackRevision](int id){
            if(!self || revision!=self->trackRevision || p!=self->pattern || id<=0)return;
            auto& data=self->patternData();
            if(id==1 || id==2){self->newPattern(id==2);return;}
            if(id==3){self->confirmDelete("Delete pattern","Delete "+data.name+"?","Delete",
                [self,p,revision]{if(self && self->trackRevision==revision && self->pattern==p)self->deletePattern(p);});return;}
            if(id==4){
                if(self->recLane>=0)self->finishRecording();
                self->engine.stop();data.deactivated=!data.deactivated;self->changed(true);self->refresh();return;
            }
            if(id==11){self->editPatternBars();return;}
            if(id==5 || id==7 || id==8){
                const String title=id==5?"Rename pattern":id==7?"Pattern BPM":"Pattern marker";
                const String prior=id==5?data.name:id==7?String(data.tempo(self->project.bpm),2):String("Marker");
                self->editText(title,prior,[self,id,playhead,p,revision](String text){
                    if(!self || self->trackRevision!=revision || self->pattern!=p)return;
                    if(id==5){
                        const auto selected=self->matrix.pickedPatterns;
                        if(std::popcount(selected)>1){
                            int suffix=1;
                            for(int i=0;i<int(self->project.patterns.size());++i)
                                if(selected&(uint64_t{1}<<i))self->project.patterns[i].name=text+" "+String(suffix++);
                        }else self->patternData().name=text;
                    }
                    if(id==7){
                        if(!text.containsOnly("0123456789.") || text.getDoubleValue()<=0){self->setStatus("Enter a BPM from 40 to 240.");return;}
                        self->setBpm(text.getDoubleValue());
                    }
                    if(id==8)self->patternData().markers[playhead]=text;
                    self->markDirty();self->refresh();
                });return;
            }
            if(id==6)self->patternColours(p,-1,anchor);
            if(id==9)self->consolidatePattern();
            if((id>=20 && id<20+int(signatures.size())) || id==29){
                if(self->recLane>=0){self->setStatus("Finish recording before changing the time signature.");return;}
                auto candidate=data;
                if(id==29)candidate.timeSignatures.erase(bar);
                else {
                    const auto meter=signatures[size_t(id-20)];
                    if(bar==0){candidate.numerator=meter.numerator;candidate.denominator=meter.denominator;}
                    else candidate.timeSignatures[bar]=meter;
                }
                if(!self->fitsPattern(candidate)){self->setStatus("Increase the pattern length before changing this signature.");return;}
                data=std::move(candidate);self->trimPatternMeta();self->changed(true);self->refresh();
            }
        });
    }
    void consolidatePattern() {
        const int p=pattern;
        const auto revision=trackRevision;
        const auto question=MessageBoxOptions().withIconType(MessageBoxIconType::QuestionIcon)
            .withTitle("Consolidate All Tracks")
            .withMessage("Render tracks in this pattern to audio? MIDI and takes are kept for unfreezing.")
            .withButton("Yes").withButton("No").withAssociatedComponent(this);
        AlertWindow::showAsync(question,[self=Component::SafePointer<Workstation>(this),p,revision](int answer){
                if(!self || answer!=1 || p!=self->pattern || revision!=self->trackRevision)return;
                self->runConsolidation();
            });
    }
    void runConsolidation() {
        if(recLane>=0)finishRecording();
        ensurePatternPlugins();
        auto copy=project;
        auto& idea=copy.patterns[size_t(pattern)];
        if(idea.deactivated){setStatus("Activate the pattern before consolidating it.");return;}
        TrackMask mask=0;
        for(int i=0;i<copy.count;++i){
            if(copy.channels[i].locked || idea.frozenAudio[i] || (idea.lanes[i].empty() && !idea.recordings[i]))continue;
            copy.channels[i].outputEnabled=true;copy.channels[i].mute=false;copy.channels[i].solo=false;copy.channels[i].deactivated=false;
            mask|=TrackMask{1}<<i;
        }
        if(!mask){setStatus("No editable material to consolidate.");return;}
        TemporaryFile staged(".stems");
        auto plan=makePlan(copy,pattern,false);
        String error;
        engine.stop();
        const auto folder=staged.getFile();
        const bool ok=engine.exportAudio(copy,plan,folder,true,error,mask);
        engine.sync(project,pattern,song,true);applyLoop();
        std::array<std::shared_ptr<Sample>,tracks> rendered;
        if(ok)for(int i=0;i<copy.count;++i)if(mask&(TrackMask{1}<<i)){
            const auto stem=String(i+1).paddedLeft('0',2)+" "+File::createLegalFileName(copy.channels[i].name)+".wav";
            if(auto input=folder.getChildFile(stem).createInputStream())rendered[i]=decodeSample(*input,stem);
            if(!rendered[i]){error="Consolidation audio is too large or could not be read.";break;}
        }
        folder.deleteRecursively();
        if(!ok || error.isNotEmpty()){setStatus(error);return;}
        for(int i=0;i<copy.count;++i)if(rendered[i])patternData().frozenAudio[i]=std::move(rendered[i]);
        changed(true);refresh();setStatus("Pattern consolidated to audio. Use Freeze to return to editable takes.");
    }
    void deletePattern(int p) {
        if(recLane>=0)finishRecording();
        if(project.patterns.size()<=1) return;
        roll.view(nullptr,currentLane(),patternData().tonic,patternData().mode);
        engine.stop();song=false;marker=0;matrix.resetZoom();
        if(project.rackPattern==p)switchPatternRack(p>0?p-1:1);
        project.patterns.erase(project.patterns.begin()+p);
        if(project.rackPattern>p)--project.rackPattern;
        matrix.range={};matrix.pickedPatterns=0;patternAnchor=-1;
        std::erase(project.chain,p);
        for(auto& i:project.chain) if(i>p) --i;
        pattern=project.rackPattern>=0?project.rackPattern:jlimit(0,(int)project.patterns.size()-1,p);
        history.clear(); future.clear(); changed(true); refresh();
    }
    void refreshChain() {
        chainSelection=jlimit(0,std::max(0,(int)project.chain.size()-1),chainSelection);
        chainBox.clear(dontSendNotification);
        for(int i=0;i<(int)project.chain.size();++i)
            chainBox.addItem(String(i+1).paddedLeft('0',2)+"  "+project.patterns[size_t(project.chain[size_t(i)])].name,i+1);
        if(!project.chain.empty()) chainBox.setSelectedId(chainSelection+1,dontSendNotification);
        chainLeft.setEnabled(pattern>0); chainRight.setEnabled(pattern+1<(int)project.patterns.size()); chainDelete.setEnabled(project.patterns.size()>1);
    }
    void appendChain(int p) {
        if (project.chain.size()>=128) { setStatus("The chain already has 128 slots."); return; }
        project.chain.push_back(p); chainSelection=(int)project.chain.size()-1;
        changed(song); refreshChain();resized();
    }
    void moveChain(int delta) {
        const auto dest=chainSelection+delta;
        if(dest<0 || dest>=(int)project.chain.size()) return;
        std::swap(project.chain[size_t(chainSelection)],project.chain[size_t(dest)]);
        chainSelection=dest; changed(song); refreshChain();
    }
    void removeChain() {
        if(project.chain.empty()) return;
        project.chain.erase(project.chain.begin()+chainSelection);
        changed(song); refreshChain();resized();
    }
    bool keyPressed(const KeyPress& k,Component*) override { return globalKey(k); }
    bool loopKey(const KeyPress& key) {
        if(!key.getModifiers().isCommandDown() || key.getModifiers().isShiftDown() || key.getModifiers().isAltDown())return false;
        const auto ch=CharacterFunctions::toLowerCase((juce_wchar)key.getKeyCode());
        if(ch!='c' && ch!='x' && ch!='v')return false;
        if(ch=='v' && clipboardLoop && loopClipboardActive){
            if(rangeClipboardLane>=0 && track<0)return false;
            loopEdit(4,-1,rangeClipboardLane>=0?track:-1);return true;
        }
        if(ch!='v' && (loopFocus || matrixShown) && viewLoopRegion().valid()){
            loopEdit(ch=='c'?2:3);return true;
        }
        if(ch!='v')loopClipboardActive=false;
        return false;
    }
    bool nativeEditorSpace(bool resume,bool shift,bool repeat){
        if(!isShowing() || ModalComponentManager::getInstance()->getNumModalComponents()!=0)return false;
        const bool open=std::any_of(pluginWindows.begin(),pluginWindows.end(),
            [](const auto& entry){return entry.second->isShowing();});
        if(!open)return false;
        if(!repeat)hostTransportSpace(resume,shift);
        return true;
    }
    void hostTransportSpace(bool resume=false,bool shift=false) {
        if(recLane>=0){finishRecording();return;}
        if(engine.playing()){if(!resume)engine.pause();}
        else {
            if(!resume && !shift)engine.seek(marker);
            togglePlay();
        }
        updateTransport();
    }
    bool globalKey(const KeyPress& key) {
        if(key.getKeyCode()==KeyPress::escapeKey && pianoGenerator){
            closePianoGenerator();
            if(roll.isShowing())roll.grabKeyboardFocus();
            return true;
        }
        if(sidebarShortcut(key)){cycleSidebar();return true;}
        if (dynamic_cast<TextEditor*>(Component::getCurrentlyFocusedComponent())) return false;
        const auto keyMods=key.getModifiers();
        if(keyMods.isCommandDown() && !keyMods.isShiftDown() && !keyMods.isAltDown() &&
           CharacterFunctions::toLowerCase((juce_wchar)key.getKeyCode())=='g'){
            newTrackGroup(trackList.picked);return true;
        }
        const auto viewCode=key.getKeyCode();
        if(keyMods.isAltDown() && !keyMods.isCommandDown() && !keyMods.isCtrlDown() && !keyMods.isShiftDown() &&
           (viewCode=='B' || viewCode=='b' || viewCode==0x222b || key.getTextCharacter()==0x222b)){
            if(matrixShown)showMatrix(false);
            const auto mode=roll.displayMode;
            const bool drums=laneTrack().sound==Sound::drumRack;
            setRollDisplay(mode==Roll::Display::staff?Roll::Display::piano:
                mode==Roll::Display::piano && drums?Roll::Display::steps:Roll::Display::staff);
            return true;
        }
        if(userShortcut(key,true))return true;
        if(matrixShown && key.getModifiers().isCommandDown()){
            const auto ch=CharacterFunctions::toLowerCase((juce_wchar)key.getKeyCode());
            const auto range=matrix.range;
            if(ch=='v' && loopClipboardActive && rangeClipboardLane>=0 && track>=0 &&
               (matrix.hasKeyboardFocus(true) || trackList.hasKeyboardFocus(true))){
                loopEdit(4,-1,track);return true;
            }
            if((ch=='c' || ch=='x') && matrix.hasKeyboardFocus(true) &&
               range.pattern==pattern && range.lane==track && range.ticks.valid()){
                loopEdit(ch=='c'?2:3,-1,track,range.ticks);return true;
            }
            if((ch=='c' || ch=='x') && trackList.hasKeyboardFocus(true)){
                loopClipboardActive=false;rangeClipboardLane=-1;
            }
        }
        if(!trackList.hasKeyboardFocus(true) && !(roll.hasKeyboardFocus(true) && roll.parameterHasFocus()) && loopKey(key))return true;
        if(editDomain==1 && trackList.hasKeyboardFocus(true) && key.getModifiers().isCommandDown()){
            const auto c=CharacterFunctions::toLowerCase((juce_wchar)key.getKeyCode());
            if(c=='v' && roll.noteClipboardReady() && !trackClipboardNewest){
                if(matrixShown)showMatrix(false);
                roll.paste();return true;
            }
            if(c=='x'||c=='c'||c=='v'||c=='d'){contextEdit(c=='x'?3:c=='c'?4:c=='v'?5:6);return true;}
        }

        const auto mods=key.getModifiers();
        const auto code=key.getKeyCode();
        const auto ch=CharacterFunctions::toLowerCase((juce_wchar)code);
        const bool ctrl=mods.isCommandDown(), shift=mods.isShiftDown();
        if(!ctrl && !mods.isAltDown() && !shift) {
            if(ch=='b'){masterButton.onClick();return true;}
            if(ch=='m' && !shortcuts.contains(6)) {keyboardBtn.onClick();return true;}
            if(handleTyping(key)) return true;
        }
        if(ctrl && !shift && !mods.isAltDown() && ch=='f'){
            if(sidebarPage==1 && sampleOverlay.isShowing()){poolSearch.grabKeyboardFocus();poolSearch.selectAll();return true;}
            openFxBrowser();fxPanel.focusSearch();return true;
        }
        if(userShortcut(key))return true;
        if (code==KeyPress::spaceKey && !mods.isAltDown()) {
            const bool resume=ctrl || mods.isCtrlDown();
            if(recLane<0 && sampleOverlay.isShowing() && sampleOverlay.hasKeyboardFocus(true)){
                if(!engine.toggleSamplePreview(resume,false) && poolWaveform.audio)previewPoolSelection();
                return true;
            }
            if(recLane<0 && sampleDock.isShowing() && sampleDock.hasKeyboardFocus(true) &&
               engine.toggleSamplePreview(resume,true))return true;
            hostTransportSpace(resume,shift);return true;
        }
        if (code==KeyPress::homeKey && !ctrl) {
            if (recLane>=0) finishRecording();
            seekTransport(0,true);
            return true;
        }
        if (code==KeyPress::F9Key && !shortcuts.contains(2)) {recordBtn.onClick();return true;}
        if (code==KeyPress::escapeKey && track>=0) {trackList.grabKeyboardFocus();return true;}
        if (code==KeyPress::tabKey && !mods.isAltDown()) {
            if (ctrl) {if(matrixShown)showMatrix(false);if(sampleDockWanted)selectDock(false);setParameterMode(!parameterFxMode);}
            else if(!shortcuts.contains(4))showMatrix(!matrixShown);else return false;
            return true;
        }
        if (!ctrl && !mods.isAltDown()) {
            if (ch=='o' && !shortcuts.contains(7)) {metroBtn.onClick();return true;}
            if (ch=='s' && track>=0) {trackList.solo(track);return true;}
            if (ch=='0' && track>=0 && (matrixShown || trackList.hasKeyboardFocus(true))) {trackList.mute(track);return true;}
            if (code==KeyPress::deleteKey && track>=0 && trackList.hasKeyboardFocus(true)) {removeTrack(track);return true;}
            return false;
        }
        if (!ctrl) return false;
        if(ch=='+' || ch=='=' || ch=='-'){
            const float ratio=ch=='-'?.8f:1.25f;
            if(matrixShown && mods.isAltDown())matrix.zoomHeight(ratio);
            else if(matrixShown)matrix.zoom(ratio);
            else if(mods.isAltDown())roll.zoomHeight(ratio);
            else roll.zoom(ratio);
            return true;
        }
        if (ch=='s') {if(shift)saveProjectCopy(false);else saveProject(false);return true;}
        if (ch=='z' || ch=='y') {undo(shift || ch=='y');return true;}
        if (ch=='o') {chooseOpen();return true;}
        if (ch=='n') {openSession(newDefaultProject(),{},false);return true;}
        if (ch=='q') {requestQuit();return true;}
        if (ch=='l' && !shortcuts.contains(1)) {enableLoop();return true;}
        if (ch=='m' && shift) {newPattern(false);return true;}
        if (ch=='t') {addTrack();return true;}
        if (ch=='r') {if(shift)exportSettings();else renameTrack(track);return true;}
        if (ch=='e' && shift) {exportSettings();return true;}
        if (ch>='1' && ch<='4') {changeGrid(ch-'0');return true;}
        if (ch==',' || code==',') {audioSettings();return true;}
        return false;
    }
    void changeGrid(int operation) {
        const auto& straight=straightGrids;
        const auto& triplets=tripletGrids;
        if(operation==4){setGridChoice(gridChoice,!snapEnabled);return;}
        Grid next=gridChoice==Grid::adaptive?Grid::sixteenth:gridChoice;
        if(operation==3){
            const auto oldTriplet=std::find(triplets.begin(),triplets.end(),next);
            if(oldTriplet!=triplets.end())next=straight[size_t(oldTriplet-triplets.begin())+3];
            else {
                const auto old=std::find(straight.begin(),straight.end(),next)-straight.begin();
                next=triplets[size_t(jlimit(0,int(triplets.size())-1,int(old)-3))];
            }
        } else {
            const auto step=[&](const auto& options) {
                const auto current=std::find(options.begin(),options.end(),next);
                if(current!=options.end())
                    next=options[size_t(jlimit(0,int(options.size())-1,int(current-options.begin())+(operation==1?1:-1)))];
            };
            if(std::find(triplets.begin(),triplets.end(),next)!=triplets.end())step(triplets);else step(straight);
        }
        setGridChoice(next,true);
    }
    void importMidi(const File& file,int target,int offset) {
        if(recLane>=0) finishRecording();
        auto data=readMidiNotes(file);
        if(data.error.isNotEmpty()){setStatus(data.error);return;}
        auto& idea=patternData();
        int end=0;
        for(auto& n:data.notes) {
            n.tick+=offset;
            end=std::max(end,n.tick+n.length);
        }
        if(end>idea.barTick(maxPatternBars)){setStatus("MIDI exceeds the 128 bar limit of this pattern.");return;}
        if(target<0 || target>=project.count) {
            target=-1;
            for(int i=0;i<project.count;++i)
                if(!project.channels[i].locked && idea.lanes[i].empty()) {target=i;break;}
            if(target<0) {const auto old=project.count;addTrack();if(project.count==old)return;target=track;}
        }
        if(project.channels[target].locked || idea.frozenAudio[target]){setStatus("Choose an unlocked and unfrozen MIDI track.");return;}
        selectTrack(target);
        auto& notes=idea.lanes[target];
        if(notes.size()+data.notes.size()>8000){setStatus("This track exceeds the maximum note count.");return;}
        auto before=notes;
        std::set<size_t> pasted;
        for(auto& note:data.notes){pasted.insert(notes.size());notes.push_back(std::move(note));}
        overwriteNotes(notes,pasted);
        std::erase_if(notes,[](const Note& n){return n.length<=0;});
        while(end>idea.length())++idea.bars;
        commitNotes(std::move(before));
        showMatrix(false);
        refresh();
        setStatus(file.getFileName()+" / MIDI imported.");
    }
    bool assignSample(const File& file,int t) {
        if(!isPositiveAndBelow(t,project.count) || project.channels[t].locked)return false;
        auto stream=file.createInputStream();
        auto loaded=stream?decodeSample(*stream,file.getFileName()):nullptr;
        if(!loaded) {setStatus("Could not read sample "+file.getFileName()); return false;}
        return assignSample(std::move(loaded),file.getFileName(),t);
    }
    bool assignSample(std::shared_ptr<Sample> loaded,const String& name,int t) {
        const auto file=File::createFileWithoutCheckingPath(name);
        if(!isPositiveAndBelow(t,project.count) || project.channels[t].locked || patternData().frozenAudio[t]){
            setStatus("Choose an unlocked and unfrozen track.");return false;
        }
        selectTrack(t);
        detachPlug(t);
        auto& lane=project.channels[size_t(t)];
        discardSamplerHistory(t);
        lane.sample=std::move(loaded);lane.sound=Sound::sample;lane.sampleLane=true;
        lane.plugin={};lane.state.reset();
        showTake=false;sampleDockWanted=true;refreshTakes();resized();
        if(lane.name=="Track "+String(t+1)){
            lane.name=file.getFileNameWithoutExtension().substring(0,80);
            rollTrackBox.changeItemText(t+1,lane.name);
            rollTrackBox.setText(lane.name,dontSendNotification);
        }
        changed();refreshInspector();
        setStatus(file.getFileName()+" loaded");
        return true;
    }
    static bool rejectsSample(const Track& target) {
        return target.sound!=Sound::sample && target.sound!=Sound::empty;
    }
    bool blockedSampleDrop=false;
    Component::SafePointer<Component> sampleDropCursorTarget;
    MouseCursor originalSampleDropCursor;
    void setSampleDropCursor(Component* target){
        if(target==sampleDropCursorTarget.getComponent())return;
        if(sampleDropCursorTarget)sampleDropCursorTarget->setMouseCursor(originalSampleDropCursor);
        sampleDropCursorTarget=target;
        if(target){
            originalSampleDropCursor=target->getMouseCursor();
            target->setMouseCursor(ui::prohibitedCursor());
        }
    }
    void updateDrop(int x,int y,bool sample=false) {
        dragAt={x,y};
        dropTrack=currentLane();
        int destinationPattern=pattern;
        if(trackView.getBounds().contains(x,y)) {
            const auto pos=trackList.getLocalPoint(this,Point<int>{x,y});
            dropTrack=trackList.layout.laneAt(pos.y);
        }else if(matrixShown && matrixView.getBounds().contains(x,y)){
            const auto pos=matrix.getLocalPoint(this,Point<int>{x,y});
            if(pos.y>=PatternMatrix::header)dropTrack=matrix.laneAt(pos.y);
            if(const int id=matrix.patternAtX(pos.x);id>=0)destinationPattern=id;
        }
        const bool blocked=sample && isPositiveAndBelow(dropTrack,project.count) &&
            rejectsSample(project.rackAt(destinationPattern,dropTrack));
        setSampleDropCursor(blocked?getComponentAt(x,y):nullptr);
        blockedSampleDrop=blocked;
        dragging=!blocked;
        trackList.hovered=blocked?-1:dropTrack;trackList.repaint();repaint();
    }
    int pluginDropTarget(Point<int> at) const {
        if(trackView.getBounds().contains(at)){
            return trackList.layout.laneAt(trackList.getLocalPoint(this,at).y);
        }
        if(matrixShown && matrixView.getBounds().contains(at)){
            const auto pos=matrix.getLocalPoint(this,at);
            return matrix.laneAt(pos.y);
        }
        if(right.contains(at) && at.y>=right.getY()+31)return track;
        if(!matrixShown && roll.getBounds().contains(at))return track;
        return -1;
    }
    void clearDrop() {
        setSampleDropCursor(nullptr);
        blockedSampleDrop=false;
        dragging=false;trackList.hovered=-1;trackList.repaint();repaint();
    }
    void selectSound(int id) {
        if(id<=0 || track<0 || trackIsLocked())return;
        const auto desired=(Sound)(id-1);
        
        auto& t=laneTrack();
        if(desired==t.sound) return;
        if(desired==Sound::sample && !t.sample) {
            refreshInspector(); chooseSample(track); return;
        }
        if(desired==Sound::plug && !engine.instance(track)) {
            refreshInspector();
            if(t.plugin.name.isNotEmpty() && loadDescription(t.plugin,track,t.state)) return;
            pluginMenu(track,patchButton); return;
        }
        if(t.sound==Sound::plug && desired!=Sound::plug) detachPlug(track);
        t.sound=desired;t.sampleLane=desired==Sound::sample;resetSampleDock();changed();refreshTakes();refreshInspector();
    }
    void detachPlug(int t) {
        ensurePatternPlugins(t);
        pluginWindows.erase({t,-1});
        if(engine.instance(t)) engine.snapshotPlugins(project);
        engine.removePlugin(t);
        validateFxEnvelope();
    }
    void chooseSample(int t) {
        choose("Load sample",File::getSpecialLocation(File::userMusicDirectory),"*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3",
                FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,
                [this,t](File f){assignSample(f,t);});
    }
    void pluginMenu(int t,Component&) {
        if(isPositiveAndBelow(t,project.count))openFxBrowser(FxPanel::instruments);
    }
    FileSearchPath pluginPaths(AudioPluginFormat& format) {
        auto paths=format.getDefaultLocationsToSearch();
        for(auto path:StringArray::fromLines(scanPathFile().loadFileAsString()))if(path.trim().isNotEmpty())paths.add(File(path));
        paths.removeRedundantPaths();
        return paths;
    }
    std::shared_ptr<KnownPluginList> readPluginIndex() {
        auto index=std::make_shared<KnownPluginList>();
        if(auto xml=parseXML(scanPathFile().getSiblingFile("vst3-list.xml")))index->recreateFromXml(*xml);
        return index;
    }
    void updatePluginIndex(KnownPluginList& index,const KnownPluginList& scanned) {
        const auto fresh=scanned.getTypes();
        for(const auto& previous:index.getTypes())
            if(std::any_of(fresh.begin(),fresh.end(),[&](const auto& type){return type.fileOrIdentifier==previous.fileOrIdentifier;}))
                index.removeType(previous);
        for(const auto& type:fresh)index.addType(type);
        TemporaryFile temp(scanPathFile().getSiblingFile("vst3-list.xml"));
        if(auto xml=index.createXml();xml && xml->writeTo(temp.getFile()))temp.overwriteTargetFileWithTemporary();
        indexedPlugins=index.getNumTypes();
        fxPanel.setPlugins(index.getTypes());
    }
    void scanPlugins() {
        if(scanner.busy()){setStatus("A VST scan is already running.");return;}
        auto index=readPluginIndex();
        StringArray pending,unchanged;
        for(auto* format:engine.formats.getFormats()) {
            if(!isVstHostFormat(*format))continue;
            for(const auto& file:format->searchPathsForPlugins(pluginPaths(*format),true,false)){
                if(blockedPlugins.contains(file))continue;
                if(index->isListingUpToDate(file,*format))unchanged.addIfNotAlreadyThere(file);
                else pending.addIfNotAlreadyThere(file);
            }
        }
        if(pending.isEmpty()){
            setStatus(unchanged.isEmpty()?"No VST plug-ins found in the scan folders."
                :String(unchanged.size())+" unchanged plug-ins skipped.");
            return;
        }
        pending.sortNatural();
        scanPathFile().getParentDirectory().createDirectory();
        scanner.start(std::move(pending),[this,index,skipped=unchanged.size()](KnownPluginList& list,const StringArray& failed){
            updatePluginIndex(*index,list);
            scanPathFile().getSiblingFile("vst3-scan-skipped.txt").replaceWithText(failed.joinIntoString("\n"));
            setStatus(String(list.getNumTypes())+" VST entries found, "+String(skipped)+" unchanged, "+String(failed.size())+" failed.");
        },[this](const String& status){setStatus(status);});
    }
    void selectPluginType(const File& file,const KnownPluginList& list,int t,int kind) {
        Array<PluginDescription> types;
        for(const auto& type:list.getTypes()){
            if(type.fileOrIdentifier!=file.getFullPathName())continue;
            if((type.isInstrument && kind!=2) || (isAudioEffect(type) && kind!=1))types.add(type);
        }
        if(types.isEmpty()){setStatus("No compatible plug-in in "+file.getFileName());return;}
        if(types.size()==1){loadDescription(types.getFirst(),t,{});return;}
        PopupMenu menu;
        for(int i=0;i<types.size();++i)menu.addItem(i+1,types[i].name+(types[i].isInstrument?"  /  Instrument":"  /  Audio effect"));
        popup(menu,sidebarPage==2?fxTab:patchButton,[this,t,revision=trackRevision,types](int i){
            if(trackRevision==revision)loadDescription(types[i-1],t,{});
        });
    }
    void loadVst(const File& f,int t,int kind=0) {
        if(!isPositiveAndBelow(t,project.count))return;
        AudioPluginFormat* found=nullptr;
        for(auto* format:engine.formats.getFormats())
            if(isVstHostFormat(*format) && format->fileMightContainThisPluginType(f.getFullPathName())){
                found=format;
                break;
            }
        if(!f.exists() || !found){setStatus("Select a plug-in file supported by this build.");return;}
        if(blockedPlugins.contains(f.getFullPathName())){setStatus("Plug-in blocked in Settings > VST.");return;}
        auto index=readPluginIndex();
        if(index->isListingUpToDate(f.getFullPathName(),*found)){selectPluginType(f,*index,t,kind);return;}
        if(scanner.busy()){setStatus("Wait for the VST scan or cancel it from Options.");return;}
        scanPathFile().getParentDirectory().createDirectory();
        const auto revision=trackRevision;
        setStatus("Checking "+f.getFileName());
        scanner.start({f.getFullPathName()},[this,index,t,revision,f,kind](KnownPluginList& list,const StringArray&){
            if(list.getNumTypes()>0)updatePluginIndex(*index,list);
            if(revision==trackRevision && t<project.count)selectPluginType(f,list,t,kind);
        },[this](const String& status){setStatus(status);});
    }
    bool loadDescription(PluginDescription desc,int t,const MemoryBlock& state) {
        if(isPositiveAndBelow(t,project.count))ensurePatternPlugins(t);
        if(!isPositiveAndBelow(t,project.count))return false;
        auto& target=project.channels[size_t(t)];
        if(target.locked || patternData().frozenAudio[size_t(t)]){
            setStatus("Unlock or unfreeze the track before adding a plug-in.");return false;
        }
        if(isAudioEffect(desc)){
            const int index=int(target.externalEffects.size());
            if(index>=maxExternalEffects){setStatus("This track already has 8 VST inserts.");return false;}
            ExternalEffect effect{std::move(desc),state,false,Uuid().toString()};
            String error;
            if(!loadPluginGuarded(t,effect.description,effect.state,error,index,effect.automationId)){
                setStatus(error.isEmpty()?"Effect could not be loaded.":error);return false;
            }
            target.externalEffects.push_back(std::move(effect));
            selectTrack(t);changed();refreshFxPanel();
            setStatus(target.externalEffects.back().description.name+" added to "+target.name);
            showPlugin(t,index);
            return true;
        }
        if(!desc.isInstrument){setStatus("Unsupported VST plug-in type.");return false;}
        pluginWindows.erase({t,-1});
        String error;
        const auto automationId=target.instrumentAutomationId.isNotEmpty() && target.plugin.isDuplicateOf(desc)
            ?target.instrumentAutomationId:Uuid().toString();
        if(!loadPluginGuarded(t,desc,state,error,-1,automationId)){setStatus(error.isEmpty()?"Instrument could not be loaded.":error);return false;}
        if(&state!=&target.state)target.state=state;
        if(target.instrumentAutomationId!=automationId)target.instrumentBypassed=false;
        target.instrumentAutomationId=automationId;
        target.plugin=std::move(desc);target.sound=Sound::plug;target.sampleLane=false;dockLane=-1;
        selectTrack(t);changed();refreshInspector();
        setStatus(target.plugin.name+" loaded.");
        showPlugin(t);
        return true;
    }
    void loadPluginPreset(const File& file,Point<int> position) {
        if(recLane>=0)return;
        auto* hit=getComponentAt(position);
        auto* panel=hit?dynamic_cast<PluginEditorPanel*>(hit):nullptr;
        if(hit && !panel)panel=hit->findParentComponentOfClass<PluginEditorPanel>();
        const auto editor=std::find_if(pluginWindows.begin(),pluginWindows.end(),[panel](const auto& entry){return entry.second.get()==panel;});
        if(editor==pluginWindows.end()){setStatus("Drop the preset onto its open plug-in editor.");return;}
        const auto [editorTrack,editorEffect]=editor->first;
        if(project.channels[editorTrack].locked || patternData().frozenAudio[editorTrack])return;
        const auto size=file.getSize();
        if(size<=0 || size>96*1024*1024){setStatus("Preset is missing or exceeds 96 MiB.");return;}
        MemoryBlock bytes;
        if(!file.loadFileAsData(bytes)){setStatus("Unable to read the preset.");return;}
        if(engine.loadPreset(editorTrack,editorEffect,file.getFileExtension(),bytes) ||
            panel->forwardPreset(file,panel->getLocalPoint(this,position))){
            engine.snapshotPlugins(project);
            markDirty();
            setStatus("Preset sent to plug-in: "+file.getFileName());
        }else setStatus("This preset does not match the plug-in or needs the plug-in's own preset browser.");
    }
    void closeUnpinnedPluginEditors(PluginEditorPanel* except=nullptr) {
        for(auto& [slot,window]:pluginWindows)
            if(window.get()!=except && !window->pinned())window->hideEditor();
    }
    void showPlugin(int t,int insert=-1) {
        if(isPositiveAndBelow(t,project.count))ensurePatternPlugins(t);
        if(!isPositiveAndBelow(t,project.count))return;
        const std::pair<int,int> slot{t,insert};
        if(const auto found=pluginWindows.find(slot);found!=pluginWindows.end()){
            closeUnpinnedPluginEditors(found->second.get());
            pocketSynth.reset();synthEditorLane=-1;
            found->second->showEditor();
            return;
        }
        auto* instance=insert<0?engine.instance(t):engine.effectInstance(t,insert);
        if(!instance){setStatus("Plug-in is currently unavailable.");return;}
        closeUnpinnedPluginEditors();
        pocketSynth.reset();synthEditorLane=-1;
        const auto& lane=project.channels[size_t(t)];
        const auto module=insert<0?lane.plugin.fileOrIdentifier:lane.externalEffects[size_t(insert)].description.fileOrIdentifier;
        const auto guard=prefsFile().getSiblingFile("vst-loading.txt");
        const bool guarded=prefs.blockFailed && module.isNotEmpty() && guard.replaceWithText(module);
        std::unique_ptr<AudioProcessorEditor> editor;
        try{editor.reset(instance->createEditorIfNeeded());}
        catch(...){setStatus("Could not open the plug-in editor. Using the generic controls.");}
        if(!editor)editor=std::make_unique<GenericAudioProcessorEditor>(*instance);
        const auto alias=insert>=0?project.channels[size_t(t)].externalEffects[size_t(insert)].name:String{};
        auto window=std::make_unique<PluginEditorPanel>(alias.isNotEmpty()?alias:instance->getName(),std::move(editor),prefs.pinEditors);
        const auto panel=Component::SafePointer<PluginEditorPanel>(window.get());
        panel->transportSpace=[this](bool resume,bool shift){hostTransportSpace(resume,shift);};
        panel->pinChanged=[this,panel]{
            if(panel && !panel->pinned())closeUnpinnedPluginEditors(panel.getComponent());
        };
        panel->togglePower=[this,panel,t,insert]{
            if(!panel)return;
            auto& lane=project.channels[size_t(t)];
            auto& bypassed=insert<0?lane.instrumentBypassed:lane.externalEffects[size_t(insert)].bypassed;
            bypassed=!bypassed;
            panel->setPowered(!bypassed);
            changed();refreshInspector();
        };
        panel->openSettings=[this,panel,t,insert](Component& anchor){
            if(!panel)return;
            PopupMenu menu;
            menu.addItem(1,"Find parameter...");
            menu.addItem(2,"Show last tweaked parameter");
            menu.addItem(3,"Centre editor");
            menu.addItem(4,panel->detached()?"Attach to workstation":"Detach editor");
            menu.setLookAndFeel(&theme);
            menu.showMenuAsync(PopupMenu::Options().withTargetComponent(anchor),
                [self=Component::SafePointer<Workstation>(this),panel,t,insert](int id){
                    if(!self || !panel)return;
                    if(id==1){
                        if(self->track!=t)self->selectTrack(t);
                        const auto& lane=self->project.channels[t];
                        self->chooseFxEnvelope(insert<0?lane.instrumentAutomationId:lane.externalEffects[size_t(insert)].automationId);
                    }
                    if(id==2)self->useLastTouchedFx();
                    if(id==3)panel->resetPosition();
                    if(id==4)panel->toggleDetached();
                });
        };
        pluginWindows.emplace(slot,std::move(window));
        addAndMakeVisible(*panel);
        panel->resetPosition();
        updatePluginPower();
        panel->toFront(false);
        if(guarded)guard.deleteFile();
    }
   #if JUCE_MAC
    void* macKeyMonitor=nullptr;
   #endif
    std::unique_ptr<DrumRackPanel> drumRackPanel;
    int drumRackLane=-1;
    void closeDrumRack(){drumRackPanel.reset();drumRackLane=-1;}
    void showDrumRack(int lane){
        if(!isPositiveAndBelow(lane,project.count) || project.channels[lane].sound!=Sound::drumRack)return;
        if(drumRackPanel && drumRackLane==lane){drumRackPanel->toFront(true);return;}
        closeDrumRack();closeUnpinnedPluginEditors();pocketSynth.reset();synthEditorLane=-1;
        drumRackLane=lane;
        auto window=std::make_unique<DrumRackPanel>();
        auto safe=Component::SafePointer<Workstation>(this);
        const auto valid=[safe,lane,p=pattern,revision=trackRevision]{
            return safe && safe->pattern==p && safe->trackRevision==revision && safe->drumRackLane==lane &&
                   safe->project.channels[lane].sound==Sound::drumRack;
        };
        const auto load=[safe,lane,valid](int key,const File& f){
            if(!valid() || safe->recLane>=0 || safe->trackIsLocked())return;
            auto input=f.createInputStream();
            auto asset=input?decodeSample(*input,f.getFileName()):nullptr;
            if(!asset){safe->setStatus("Unable to read "+f.getFileName());return;}
            safe->project.channels[lane].drumPads[key]=std::move(asset);
            safe->changed();safe->roll.drumPadsChanged();if(safe->drumRackPanel)safe->drumRackPanel->refresh();
        };
        window->dismiss=[safe]{MessageManager::callAsync([safe]{if(safe)safe->closeDrumRack();});};
        window->name=[safe,lane,valid](int key)->String{
            if(!valid())return {};
            const auto& pads=safe->project.channels[lane].drumPads;
            if(auto it=pads.find(key);it!=pads.end())return it->second->name;
            return {};
        };
        window->settings=[safe,lane,valid](int key)->std::optional<SampleEdit>{
            if(!valid())return {};
            const auto& pads=safe->project.channels[lane].drumPads;
            const auto it=pads.find(key);
            return it!=pads.end()?std::optional<SampleEdit>(it->second->edit):std::nullopt;
        };
        window->editable=[safe,valid]{return valid() && safe->recLane<0 && !safe->trackIsLocked();};
        window->change=[safe,lane,valid](int key,SampleEdit edit){
            if(!valid() || safe->recLane>=0 || safe->trackIsLocked())return;
            auto& pads=safe->project.channels[lane].drumPads;
            if(auto it=pads.find(key);it!=pads.end() && it->second->edit!=edit){
                it->second=it->second->edited(edit);safe->changed();
            }
        };
        window->listen=[safe,lane,valid](int key){if(valid())safe->engine.preview(lane,key,108,true);};
        window->load=load;
        window->browse=[safe,valid,load](int key){
            if(valid())safe->choose("Load drum sample",safe->workingDirectory(),"*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3",
                FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,[load,key](File f){load(key,f);});
        };
        window->clear=[safe,lane,valid](int key){
            if(!valid() || safe->recLane>=0 || safe->trackIsLocked())return;
            safe->project.channels[lane].drumPads.erase(key);safe->changed();safe->roll.drumPadsChanged();safe->drumRackPanel->refresh();
        };
        drumRackPanel=std::move(window);
        addAndMakeVisible(*drumRackPanel);drumRackPanel->refresh();
        drumRackPanel->setCentrePosition(getLocalBounds().getCentre());
        drumRackPanel->toFront(true);
    }
    void installDrumRack(int lane){
        if(!isPositiveAndBelow(lane,project.count) || recLane>=0 || trackIsLocked())return;
        auto& channel=project.channels[lane];
        if(channel.sound!=Sound::drumRack){
            if(channel.sound==Sound::plug)detachPlug(lane);
            channel.sound=Sound::drumRack;channel.sampleLane=false;channel.sample.reset();
            changed();refreshRoll();refreshInspector();refreshTakes();
        }
        showDrumRack(lane);
    }
    void showPocketSynth(int lane) {
        if(!isPositiveAndBelow(lane,project.count) || !isPocketSynth(project.channels[size_t(lane)].sound))return;
        if(pocketSynth && synthEditorLane==lane){pocketSynth->toFront(true);return;}
        closeUnpinnedPluginEditors();
        pocketSynth.reset();
        synthEditorLane=lane;
        const auto& channel=project.channels[size_t(lane)];
        pocketSynth=std::make_unique<PocketSynthPanel>(channel.name,channel.sound,channel.synth,channel.mix);
        const auto self=Component::SafePointer<Workstation>(this);
        const auto editor=Component::SafePointer<PocketSynthPanel>(pocketSynth.get());
        const auto revision=trackRevision;
        pocketSynth->dismiss=[self,editor]{
            MessageManager::callAsync([self,editor]{
                if(self && editor && self->pocketSynth.get()==editor.getComponent()){
                    self->pocketSynth.reset();self->synthEditorLane=-1;
                }
            });
        };
        pocketSynth->selectVoice=[this,lane,revision](Sound sound){
            if(trackRevision==revision && track==lane && !trackIsLocked())selectSound(int(sound)+1);
        };
        pocketSynth->changePatch=[this,lane,revision](SynthPatch patch){
            if(trackRevision!=revision || track!=lane || trackIsLocked())return;
            project.channels[size_t(lane)].synth=patch;
            engine.updatePatch(lane,patch);markDirty();
        };
        pocketSynth->toggleEffect=[this,lane,revision](int id){
            if(trackRevision==revision && track==lane && !trackIsLocked())toggleBuiltInEffect(lane,id);
        };
        pocketSynth->preview=[this,lane,revision](int key,bool on){
            if(trackRevision==revision)engine.preview(lane,key,96,on);
        };
        addAndMakeVisible(*pocketSynth);
        pocketSynth->setTopLeftPosition((getWidth()-PocketSynthPanel::width)/2,(getHeight()-PocketSynthPanel::height)/2);
    }
    void installPocketSynth(int lane) {
        if(!isPositiveAndBelow(lane,project.count))return;
        selectTrack(lane);
        if(trackIsLocked())return;
        if(!isPocketSynth(laneTrack().sound))selectSound(1);
        showPocketSynth(lane);
    }
    void updatePluginPower() {
        for(auto& [slot,window]:pluginWindows){
            const auto [t,insert]=slot;
            const auto& lane=project.channels[size_t(t)];
            if(insert<0)window->setPowered(!lane.instrumentBypassed);
            else if(isPositiveAndBelow(insert,int(lane.externalEffects.size())))
                window->setPowered(!lane.externalEffects[size_t(insert)].bypassed);
        }
    }
    void restoreTrackPlugins(int t,String& warnings) {
        auto& lane=project.channels[size_t(t)];
        String error;
        if(lane.sound==Sound::plug && lane.plugin.isInstrument){
            if(lane.instrumentAutomationId.isEmpty())lane.instrumentAutomationId=Uuid().toString();
            if(!loadPluginGuarded(t,lane.plugin,lane.state,error,-1,lane.instrumentAutomationId))
                warnings<<lane.name+": "+lane.plugin.name+" unavailable.\n";
        }
        for(int i=0;i<int(lane.externalEffects.size());++i){
            auto& effect=lane.externalEffects[size_t(i)];
            if(effect.automationId.isEmpty())effect.automationId=Uuid().toString();
            if(!loadPluginGuarded(t,effect.description,effect.state,error,i,effect.automationId,effect.bypassed))
                warnings<<lane.name+": "+effect.description.name+" unavailable.\n";
        }
    }
    void showDialog(const String& title,std::unique_ptr<Component> body) {
        DialogWindow::LaunchOptions options;
        body->setLookAndFeel(&theme);
        options.content.setOwned(body.release()); options.dialogTitle=title; options.dialogBackgroundColour=panel;
        options.componentToCentreAround=this; options.escapeKeyTriggersCloseButton=true;
        options.useNativeTitleBar=true; options.resizable=false;
        options.launchAsync();
    }
    void audioSettings() {openSettings(1);}
    void effectDialog(Effect effect) {
        const auto t=inspectorTarget();
        const auto name=mix(t).names[size_t(effect)];
        showDialog(name.isNotEmpty()?name:effectNames[size_t(effect)],
            std::make_unique<FxEditor>(effect,mix(t),[this,t]{mixChanged(t);}));
    }
    void choose(const String& title,File start,const String& filter,int flags,std::function<void(File)> done,bool native=true) {
        if(chooser) return;
        chooser=std::make_unique<FileChooser>(title,start,filter,native);
        chooser->launchAsync(flags,[self=Component::SafePointer<Workstation>(this),done=std::move(done)](const FileChooser& f) {
            const auto selected=f.getResult();
            MessageManager::callAsync([self,selected,done] {
                if(!self) return;
                self->chooser.reset();
                if(selected!=File()) done(selected);
            });
        });
    }
    void editText(const String& title,const String& prior,std::function<void(String)> done,String hint="Name") {
        auto* edit=new AlertWindow(title,"",MessageBoxIconType::NoIcon,this);
        edit->setLookAndFeel(&theme);
        edit->addTextEditor("value",prior,hint);
        auto* field=edit->getTextEditor("value");
        field->setInputRestrictions(80);
        field->setSelectAllWhenFocused(true);
        field->onReturnKey=[edit]{edit->exitModalState(1);};
        field->onEscapeKey=[edit]{edit->exitModalState(0);};
        edit->addButton("OK",1,KeyPress(KeyPress::returnKey));
        edit->addButton("Cancel",0,KeyPress(KeyPress::escapeKey));
        edit->enterModalState(true,ModalCallbackFunction::create(
            [p=Component::SafePointer<AlertWindow>(edit),done=std::move(done)](int result) {
                if(!p || result!=1) return;
                const auto val=p->getTextEditorContents("value").trim();
                if(val.isNotEmpty()) done(val);
            }),true);
        field->grabKeyboardFocus();
        field->selectAll();
    }
    void ask(const String& title,const String& message,const String& first,const String& second,
             std::function<void(int)> done) {
        auto* dialog=new AlertWindow(title,message,MessageBoxIconType::QuestionIcon,this);
        dialog->setLookAndFeel(&theme);
        dialog->addButton(first,1,KeyPress(KeyPress::returnKey));
        if(second.isNotEmpty()) dialog->addButton(second,2);
        dialog->addButton("Cancel",0,KeyPress(KeyPress::escapeKey));
        dialog->enterModalState(true,ModalCallbackFunction::create(std::move(done)),true);
    }
    void confirm(const String& title,const String& body,const String& affirmative,std::function<void()> done) {
        ask(title,body,affirmative,{},[done=std::move(done)](int pick){if(pick==1) done();});
    }
    void confirmDelete(const String& title,const String& body,const String& caption,std::function<void()> done) {
        if(prefs.confirmDeletion)confirm(title,body,caption,std::move(done));else done();
    }
    void confirmUnsavedAudio(bool background,bool active,std::function<void()> proceed) {
        const bool hasBackground=background && std::any_of(documents.begin(),documents.end(),[](const auto& doc){
            return doc.dirty && doc.newRecordings;
        });
        if(!(active && hasNewRecordings) && !hasBackground){proceed();return;}
        const auto folder=File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("Pocket Pattern Recordings");
        ask("Keep unsaved recordings?","Keep project copies with these takes in "+folder.getFullPathName()+"?",
            "Delete","Leave in place",[this,folder,background,active,proceed=std::move(proceed)](int choice){
                if(choice==0)return;
                if(choice==2){
                    if(folder.createDirectory().failed()){setStatus("Unable to create the recordings folder.");return;}
                    const auto keep=[&](const Project& source,const String& name){
                        return writeProject(source,folder.getNonexistentChildFile(name+" - Recording session",".pocket",false));
                    };
                    if(active && hasNewRecordings){
                        engine.snapshotPlugins(project);
                        if(!keep(project,baseName())){setStatus("Unable to save the recording session.");return;}
                    }
                    if(background)for(const auto& doc:documents)if(doc.dirty && doc.newRecordings){
                        const auto name=doc.path==File()?String("Untitled"):doc.path.getFileNameWithoutExtension();
                        if(!keep(doc.project,name)){setStatus("Unable to save a background recording session.");return;}
                    }
                }
                proceed();
            });
    }
    void protect(std::function<void()> proceed) {
        if(recLane>=0)finishRecording();
        if(!dirty) {proceed(); return;}
        ask("Save project?","Save your changes before continuing?","Save","Discard",
            [self=Component::SafePointer<Workstation>(this),proceed=std::move(proceed)](int result){
                if(!self) return;
                if(result==1) self->saveProject(false,proceed);
                if(result==2) self->confirmUnsavedAudio(false,true,proceed);
            });
    }
    void saveProjectCopy(bool asTemplate) {
        auto dir=asTemplate?scanPathFile().getSiblingFile("Templates"):workingDirectory();
        if(asTemplate && dir.createDirectory().failed()){setStatus("Could not create the template folder.");return;}
        choose(asTemplate?"Save as template":"Save as a copy",dir.getChildFile(baseName()+(asTemplate?".pocket":" copy.pocket")),"*.pocket",
            FileBrowserComponent::saveMode|FileBrowserComponent::canSelectFiles|FileBrowserComponent::warnAboutOverwriting,
            [this,asTemplate](File file){
                if(recLane>=0)finishRecording();
                engine.snapshotPlugins(project);
                const bool saved=writeProject(project,file.withFileExtension("pocket"));
                setStatus(saved?(asTemplate?"Template saved.":"Copy saved."):"Could not save the project copy.");
            });
    }
    void chooseMidiForRoll() {
        if(track<0 || trackIsLocked() || laneTrack().sampleLane){
            setStatus("Select an editable MIDI track.");return;
        }
        const int lane=currentLane(),id=pattern,at=roll.editCursor();
        const auto revision=trackRevision;
        choose("Import MIDI into Piano Roll",workingDirectory(),"*.mid;*.midi",
            FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,
            [this,lane,id,at,revision](File file){
                if(id==pattern && lane==currentLane() && revision==trackRevision)importMidi(file,lane,at);
            });
    }
    void importCommand(bool midi) {
        choose(midi?"Import MIDI":"Import audio",workingDirectory(),
            midi?"*.mid;*.midi":"*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3",
            FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,
            [this,midi](File file){
                if(midi){importMidi(file,currentLane(),0);return;}
                filesDropped({file.getFullPathName()},-1,-1);
            });
    }
    void projectMenu() {
        PopupMenu menu,templateList,copy,imports,close;
        menu.addItem(21,"New Project");
        const auto templates=scanPathFile().getSiblingFile("Templates").findChildFiles(File::findFiles,false,"*.pocket");
        for(int i=0;i<templates.size();++i)templateList.addItem(100+i,templates[i].getFileNameWithoutExtension());
        if(!templates.isEmpty())menu.addSubMenu("New from Template",templateList);
        menu.addItem(2,"Open...");
        menu.addSubMenu("Open Recent",recentProjectsMenu(),!recent.isEmpty());
        close.addItem(13,"This Tab");close.addItem(14,"All Tabs",!documents.empty());
        menu.addSubMenu("Close",close);
        menu.addSeparator();
        menu.addItem(3,"Save");
        copy.addItem(9,"Save as a Copy...");copy.addItem(10,"Save as Template...");
        menu.addSubMenu("Save As",copy);
        imports.addItem(6,"Import Audio...");imports.addItem(7,"Import MIDI...");
        menu.addSubMenu("Import",imports);
        menu.addItem(11,"Export...");
        menu.addItem(15,"Collect Project...");
       #if !JUCE_MAC
        menu.addSeparator();menu.addItem(8,"Quit");
       #endif
        popup(menu,fileButton,[this,templates](int id){
            if(id>=100 && id-100<templates.size()){
                String warnings;
                if(auto data=readProject(templates[id-100],warnings))openSession(std::move(*data),{},false,warnings);
                else setStatus("Could not open the template.");
            }else if(id==21)openSession(newDefaultProject(),{},false);
            else if(id==2)chooseOpen();
            else if(id==3)saveProject(false);
            else if(id==6 || id==7)importCommand(id==7);
            else if(id==8)requestQuit();
            else if(id==9 || id==10)saveProjectCopy(id==10);
            else if(id==11)exportSettings();
            else if(id==15)collectProject();
            else if(id==13 || id==14)closeTab(id==14);
        });
    }
    PopupMenu recentProjectsMenu() {
        PopupMenu menu;
        std::map<String,int> nameCounts;
        for(const auto& path:recent)++nameCounts[File(path).getFileName().toLowerCase()];
        const auto self=Component::SafePointer<Workstation>(this);
        for(const auto& path:recent){
            const File file(path);
            const auto name=file.getFileName();
            const auto label=nameCounts[name.toLowerCase()]>1?name+"  ·  "+file.getParentDirectory().getFullPathName():name;
            menu.addItem(label,[self,file]{if(self)self->openProject(file,true);});
        }
        if(!recent.isEmpty()){
            menu.addSeparator();
            menu.addItem("Clear Recent Projects",[self]{
                if(self){self->recent.clear();self->savePreferences();}
            });
        }
        return menu;
    }
    void rememberProject(const File& file) {
        if(!recent.isEmpty() && File(recent[0])==file)return;
        for(int i=recent.size()-1;i>=0;--i)if(File(recent[i])==file)recent.remove(i);
        recent.insert(0,file.getFullPathName());
        if(recent.size()>30)recent.removeRange(30,recent.size()-30);
        savePreferences();
    }
    void chooseOpen() {
        choose("Open Pocket Pattern project",workingDirectory(),"*.pocket",
            FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,
            [this](File path){openProject(path,true);});
    }
    File workingDirectory() const {
        return projectPath==File()?File::getSpecialLocation(File::userDocumentsDirectory):projectPath.getParentDirectory();
    }
    String baseName() const {
        return projectPath==File() ? "Pocket Pattern" : projectPath.getFileNameWithoutExtension();
    }
    void saveProject(bool as,std::function<void()> after={}) {
        if(recLane>=0)finishRecording();
        if (!as && projectPath!=File()) { finishSave(projectPath,std::move(after)); return; }
        choose("Save Pocket Pattern project",workingDirectory().getChildFile(baseName()+".pocket"),"*.pocket",
               FileBrowserComponent::saveMode|FileBrowserComponent::canSelectFiles|FileBrowserComponent::warnAboutOverwriting,
               [this,after=std::move(after)](File f){finishSave(f.withFileExtension("pocket"),after);});
    }
    void finishSave(const File& f,std::function<void()> after) {
        engine.snapshotPlugins(project);
        File previous;
        if(f.existsAsFile()){
            const auto folder=backupFolder(f);
            if(folder.createDirectory().wasOk()){
                previous=folder.getNonexistentChildFile(f.getFileNameWithoutExtension()+" - Saved "+
                    Time::getCurrentTime().formatted("%Y-%m-%d %H%M%S"),".pocket",false);
                if(!f.copyFileTo(previous))previous=File{};
            }
        }
        if(!writeProject(project,f)){
            if(previous.existsAsFile())previous.deleteFile();
            setStatus("Unable to save "+f.getFileName());return;
        }
        if(previous.existsAsFile())
            pruneBackups(previous.getParentDirectory(),f.getFileNameWithoutExtension()+" - Saved *.pocket",prefs.backups);
        discardDraft(currentRecoveryId);
        projectPath=f;dirty=false;hasNewRecordings=false;
        if(recoveredFrom.existsAsFile())forgetRecoveryLink(recoveredFrom);
        recoveredFrom=File{};
        rememberProject(f);
        updateTitle(); setStatus("Saved "+f.getFileName());
        if(after) after();
    }
    void openProject(const File& f,bool tab=false) {
        if(tab && f==projectPath){rememberProject(f);setStatus(f.getFileName()+" is already open.");return;}
        if(tab)for(int i=0;i<int(documents.size());++i)if(documents[size_t(i)].path==f){
            rememberProject(f);selectDocument(i);return;
        }
        if(!f.existsAsFile()){setStatus("Project file is missing: "+f.getFullPathName());return;}
        String warnings;
        auto loaded=readProject(f,warnings);
        if(!loaded) {setStatus("Could not open "+f.getFileName());return;}
        rememberProject(f);
        if(tab)openSession(std::move(*loaded),f,false,warnings);
        else installProject(std::move(*loaded),f,false,warnings);
    }
    void installProject(Project p,File target,bool demo,String warnings={}) {
        if(recLane>=0)finishRecording();engine.stop(); pluginWindows.clear();
        pocketSynth.reset();synthEditorLane=-1;closeDrumRack();
        inspectorGroup=0;inspectorReturn=-1;trackList.selectedGroup=0;
        roll.view(nullptr,currentLane(),patternData().tonic,patternData().mode);
        for(int i=0;i<tracks;++i){engine.removePlugin(i);engine.clearEffects(i);}
        releaseTypingNotes();
        ++trackRevision;dockLane=-1;poolQueued=false;engine.previewSample({});
        pendingPatternPlugins=0;
        project=std::move(p); projectPath=target;recoveredFrom=File{};sessionOpened=true;
        currentRecoveryId=Uuid().toString();hasNewRecordings=false;
        if(target==File{} && !demo){setGridChoice(Grid::eighth,true);roll.resetPencilLength();}
        matrix.resetZoom();matrix.pickedPatterns=0;patternAnchor=-1;matrix.range={};marker=0;
        track=rollLane=chainSelection=0;song=false;
        pattern=project.rackPattern>=0?project.rackPattern:0;
        project.enablePatternRacks(pattern);
        engine.monitorMidiTrack=track;engine.allNotesOff();
        history.clear(); future.clear(); dirty=false;trackList.resetSelection(0);
        for(int i=0;i<project.count;++i)restoreTrackPlugins(i,warnings);
        engine.sync(project,pattern,song,true);
        refresh();showMatrix(true);roll.fit();matrixView.setViewPosition(0,0);
        trackView.setViewPosition(0,0);
        if(warnings.isNotEmpty()) {
            setStatus(warnings.upToFirstOccurrenceOf("\n",false,false));
            auto opts=MessageBoxOptions().withTitle("Project loaded").withMessage(warnings.trim())
                .withButton("OK").withAssociatedComponent(this);
            AlertWindow::showAsync(opts,[](int){});
        } else setStatus(demo?"Demo ready. Press Space to play.":target==File()?"Blank project ready.":"Opened "+target.getFileName());
    }

};

class MainWindow final : public DocumentWindow {
public:
    MainWindow() : DocumentWindow("Pocket Pattern",bg,allButtons) {
       #if JUCE_MAC
        setUsingNativeTitleBar(true);
       #else
        setUsingNativeTitleBar(false);
       #endif
        setLookAndFeel(&windowTheme);
       #if !JUCE_MAC
        setTitleBarHeight(27);
       #endif
        setColour(DocumentWindow::textColourId,text);
        auto* content=new Workstation;
        setContentOwned(content,false);
        setResizable(true,false);
        setResizeLimits(1160,675,3600,2400);
        const auto* screen=Desktop::getInstance().getDisplays().getPrimaryDisplay();
        const auto area=screen ? screen->userArea : Rectangle<int>(0,0,1400,850);
        centreWithSize(jlimit(1160,1500,area.getWidth()-22),jlimit(675,855,area.getHeight()-45));
        setVisible(true);
       #if JUCE_MAC
        content->installNativeMenus();
       #elif JUCE_WINDOWS
        if (auto* peer=getPeer()) {
            const auto engines=peer->getAvailableRenderingEngines();
            for (int i=0;i<engines.size();++i)
                if (engines[i].containsIgnoreCase("Direct2D")) peer->setCurrentRenderingEngine(i);
        }
       #endif
    }
    ~MainWindow() override {setLookAndFeel(nullptr);}
    BorderSize<int> getContentComponentBorder() const override {return getBorderThickness();}
    void resized() override {
        DocumentWindow::resized();
        for(auto* button:{getMinimiseButton(),getMaximiseButton(),getCloseButton()})
            if(button) button->toFront(false);
    }
    void closeButtonPressed() override { requestQuit(); }
    void requestQuit() { if(auto* content=static_cast<Workstation*>(getContentComponent())) content->requestQuit(); }
private:
    Theme windowTheme;
};

class PocketPatternApp final : public JUCEApplication {
public:
    const String getApplicationName() override { return "Pocket Pattern"; }
    const String getApplicationVersion() override { return "0.9.22"; }
    void initialise(const String& args) override {
        StringArray tokens;
        tokens.addTokens(args,true);
        if (tokens.size() == 3 && tokens[0] == "--vst3-probe") {
            setApplicationReturnValue(probeVst3(File(tokens[1].unquoted()),File(tokens[2].unquoted())));
            quit();
            return;
        }
        #if POCKET_PATTERN_DIAGNOSTICS
        if(tokens.size()>=2 && tokens[0]=="--smoke-test") {
            setApplicationReturnValue(smokeTest(File(tokens[1].unquoted()),tokens.size()>2?File(tokens[2].unquoted()):File()));
            quit();
            return;
        }
        #endif
        LookAndFeel::setDefaultLookAndFeel(&appTheme);
        window=std::make_unique<MainWindow>();
    }
    void shutdown() override { window.reset(); LookAndFeel::setDefaultLookAndFeel(nullptr); }
    void systemRequestedQuit() override { if(window) window->requestQuit(); else quit(); }
private:
    Theme appTheme;
    std::unique_ptr<MainWindow> window;
};
}
START_JUCE_APPLICATION(pp::PocketPatternApp)
