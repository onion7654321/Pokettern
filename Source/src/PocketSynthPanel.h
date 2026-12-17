#pragma once
#include "Icons.h"

namespace pp {
class PocketSynthPanel final : public Component {
public:
    static constexpr int width=390,height=286;
    PocketSynthPanel(String name,Sound first,SynthPatch initial,const Mix& mix)
        : trackName(std::move(name)),voice(first) {
        setSize(width,height);
        addAndMakeVisible(close);
        close.getProperties().set("smallIcon",true);
        close.onClick=[this]{if(dismiss)dismiss();};
        close.setTooltip("Close Pocket Synth");
        addAndMakeVisible(preset);
        preset.addItemList({"Soft keys","Warm synth","Sub bass","Supersaw"},1);
        preset.setSelectedId(voice==Sound::supersaw?4:int(voice)+1,dontSendNotification);
        preset.onChange=[this]{
            if(preset.getSelectedId()<1)return;
            stopPreview();
            voice=preset.getSelectedId()==4?Sound::supersaw:Sound(preset.getSelectedId()-1);
            if(selectVoice)selectVoice(voice);
            repaint();
        };
        configureKnob(attack,1,500,initial.attack," ms",5);
        configureKnob(release,8,2500,initial.release," ms",67);
        configureKnob(tone,0,200,initial.tone,"%",100);
        attack.setTooltip("Attack time");
        release.setTooltip("Release time");
        tone.setTooltip("Overtone level");
        previewButton.getProperties().set("smallIcon",true);
        previewButton.setTooltip("Press and hold to audition the current voice");
        previewButton.onStateChange=[this]{
            const int current=previewButton.isDown()?60:-1;
            if(current==previewPitch)return;
            stopPreview();
            previewPitch=current;
            if(current>=0 && preview)preview(current,true);
        };
        addAndMakeVisible(previewButton);
        for(int i=0;i<fxCount;++i){
            static const StringArray names{"Comp","EQ 8","Delay","Reverb","Limiter"};
            auto& button=fx[size_t(i)];
            button.setButtonText(names[i]);
            button.setClickingTogglesState(true);
            button.setToggleState(mix.fx[size_t(i)],dontSendNotification);
            button.setTooltip("Toggle the track's "+names[i]+" insert");
            button.onClick=[this,i]{if(toggleEffect)toggleEffect(i);};
            addAndMakeVisible(button);
        }
        resized();
    }
    ~PocketSynthPanel() override {stopPreview();}
    std::function<void()> dismiss;
    std::function<void(Sound)> selectVoice;
    std::function<void(SynthPatch)> changePatch;
    std::function<void(int)> toggleEffect;
    std::function<void(int,bool)> preview;
    void setMix(const Mix& mix) {
        for(int i=0;i<fxCount;++i)fx[size_t(i)].setToggleState(mix.fx[size_t(i)],dontSendNotification);
    }
    void paint(Graphics& g) override {
        const auto area=getLocalBounds().toFloat().reduced(.5f);
        g.setColour(ui::panel);g.fillRoundedRectangle(area,8);
        g.setColour(ui::line);g.drawRoundedRectangle(area,8,1);
        g.drawHorizontalLine(43,1.f,float(getWidth()-1));
        g.setColour(ui::text);g.setFont(ui::font(15,true));
        g.drawText("Pocket Synth",14,7,210,18,Justification::centredLeft);
        g.setColour(ui::subtle);g.setFont(ui::font(10.5f));
        g.drawText(trackName,14,26,210,14,Justification::centredLeft,true);
        const auto screen=Rectangle<float>(14,88,float(getWidth()-28),48);
        g.setColour(ui::surface(0xff17231e));g.fillRoundedRectangle(screen,5);
        g.setColour(ui::mint.withAlpha(.20f));g.drawHorizontalLine(roundToInt(screen.getCentreY()),screen.getX()+7,screen.getRight()-7);
        Path wave;
        const float harmonics=float(tone.getValue()*.005);
        for(int i=0;i<=160;++i){
            const float t=i/160.f;
            const float phase=t*MathConstants<float>::twoPi*2;
            float value=std::sin(phase)+.18f*harmonics*std::sin(phase*2.f);
            if(voice==Sound::supersaw)value=std::sin(phase)-.5f*std::sin(phase*2)+.33f*std::sin(phase*3);
            const auto x=screen.getX()+8+t*(screen.getWidth()-16);
            const auto y=screen.getCentreY()-value*screen.getHeight()*.30f;
            if(i==0)wave.startNewSubPath(x,y);else wave.lineTo(x,y);
        }
        g.setColour(ui::mint);g.strokePath(wave,PathStrokeType(1.5f));
        g.setColour(ui::subtle);g.setFont(ui::font(11));
        for(int i=0;i<3;++i)g.drawText(std::array{"Attack","Release","Tone"}[size_t(i)],14+i*120,144,120,18,Justification::centred);
        g.drawText("Inserts",14,226,getWidth()-28,16,Justification::centredLeft);
    }
    void resized() override {
        close.setBounds(getWidth()-38,9,27,25);
        previewButton.setBounds(getWidth()-76,51,61,28);
        preset.setBounds(14,51,getWidth()-97,28);
        int index=0;
        for(auto* knob:{&attack,&release,&tone})knob->setBounds(42+index++*120,165,64,59);
        auto row=Rectangle<int>(12,247,getWidth()-24,28);
        for(auto& button:fx)button.setBounds(row.removeFromLeft((getWidth()-24)/fxCount).reduced(2,0));
    }
    void mouseDown(const MouseEvent& e) override {
        dragging=e.mods.isLeftButtonDown() && e.y<43;
        if(dragging){dragFrom=e.getScreenPosition();dragAt=getPosition();setMouseCursor(MouseCursor::DraggingHandCursor);}
    }
    void mouseDrag(const MouseEvent& e) override {
        if(!dragging || !getParentComponent())return;
        const auto pos=dragAt+e.getScreenPosition()-dragFrom;
        const auto area=getParentComponent()->getLocalBounds();
        setTopLeftPosition(jlimit(0,jmax(0,area.getWidth()-getWidth()),pos.x),
                           jlimit(0,jmax(0,area.getHeight()-getHeight()),pos.y));
    }
    void mouseUp(const MouseEvent&) override {dragging=false;setMouseCursor(MouseCursor::NormalCursor);}
private:
    String trackName;
    Sound voice;
    TextButton close{"Close"},previewButton{"Preview"};
    ComboBox preset;
    Slider attack,release,tone;
    std::array<TextButton,fxCount> fx;
    int previewPitch=-1;
    bool dragging=false;
    Point<int> dragFrom,dragAt;
    void stopPreview() {
        if(previewPitch>=0 && preview)preview(previewPitch,false);
        previewPitch=-1;
    }
    void configureKnob(Slider& knob,int low,int high,double value,const String& unit,int fallback) {
        knob.setRange(low,high,1);
        knob.setValue(value,dontSendNotification);
        knob.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
        knob.setTextBoxStyle(Slider::TextBoxBelow,false,61,17);
        knob.setTextValueSuffix(unit);
        knob.getProperties().set("mixKnob",true);
        knob.setDoubleClickReturnValue(true,fallback);
        knob.onValueChange=[this]{
            if(changePatch)changePatch({float(attack.getValue()),float(release.getValue()),float(tone.getValue())});
            repaint();
        };
        addAndMakeVisible(knob);
    }
};
}
