#pragma once
#include "Engine.h"
#include "Icons.h"

namespace pp {
// The sample belongs to the instrument. A take belongs to this pattern only.
class SampleDock final : public Component, public SettableTooltipClient {
    std::shared_ptr<Sample> sample;
    SampleEdit edit;
    TakeDisplay capture;
    TextButton source,play,stop,record,reverse,loop,mode,reset,zero;
    ComboBox rootNote,fadePreset;
    struct ResettableSlider final : Slider {
        void mouseDown(const MouseEvent& event) override {
            if(!event.mods.isPopupMenu()){Slider::mouseDown(event);return;}
            PopupMenu menu;
            menu.addItem(1,"Reset to default");
            menu.showMenuAsync(PopupMenu::Options().withTargetComponent(this),
                [self=Component::SafePointer<ResettableSlider>(this)](int id){
                    if(self && id==1)self->setValue(0,sendNotificationSync);
                });
        }
    };
    ResettableSlider gain,tune,fade;
    Rectangle<int> wave,caption,rangeLabel;
    std::array<Rectangle<int>,3> labels;
    bool isTake=false,busy=false,editable=false,gate=false,hasTake=false,hasInstrument=false;
    int anchor=0,drag=0;
    float progress=-1;
    int frames() const {return sample?sample->audio.getNumSamples():0;}
    int xAt(int frame)const{return wave.getX()+roundToInt(frame*double(wave.getWidth())/std::max(1,frames()));}
    int frameAt(int x)const{return jlimit(0,frames(),roundToInt((x-wave.getX())*double(frames())/std::max(1,wave.getWidth())));}
    int crossing(int pos)const {
        if(!zero.getToggleState() || pos<=0 || pos>=frames())return pos;
        const auto* v=sample->audio.getReadPointer(0);
        for(int d=0;d<=std::min(512,int(sample->rate*.005));++d)
            for(int i:{pos-d,pos+d})if(i>0 && i<frames() && (v[i]==0 || (v[i]<0)!=(v[i-1]<0)))return i;
        return pos;
    }
    void commit(){
        if(!sample || !editable || busy)return;
        edit.clamp(frames());drag=0;
        if(changed)changed(sample,edit,isTake,gate);
    }
    void sync(){
        source.setButtonText(isTake?"Take":"Sample");
        source.setEnabled(!busy && hasTake && hasInstrument);
        play.setEnabled(!busy && sample!=nullptr);
        record.setEnabled(editable || busy);
        record.setToggleState(busy,dontSendNotification);
        stop.setEnabled(busy || sample!=nullptr);
        record.setButtonText(busy?"Keep take":"Record");
        for(Component* c:std::array<Component*,8>{&gain,&tune,&fade,&fadePreset,&reverse,&loop,&reset,&zero})
            c->setEnabled(!busy && editable && sample!=nullptr);
        mode.setEnabled(!busy && editable && sample && !isTake);
        rootNote.setEnabled(!busy && editable && sample && !isTake);
        rootNote.setSelectedId(edit.rootNote+1,dontSendNotification);
        mode.setButtonText(isTake?"Clip":edit.loop?"Sustain":gate?"Gate":"One-shot");
        reverse.setToggleState(edit.reverse,dontSendNotification);
        loop.setToggleState(edit.loop,dontSendNotification);
        gain.setValue(edit.gain,dontSendNotification);
        tune.setValue(edit.tune,dontSendNotification);
        fade.setValue(edit.fade,dontSendNotification);
        fadePreset.setSelectedId(int(edit.fadeMode)+1,dontSendNotification);
        const bool custom=edit.fadeMode==SampleFade::custom;
        if(fade.isVisible()!=custom){fade.setVisible(custom);resized();}
        repaint();
    }
public:
    std::function<void(std::shared_ptr<Sample>,SampleEdit,bool,bool)> changed;
    std::function<void(bool)> switchSource;
    std::function<void(int)> listen;
    std::function<void()> stopPreview,recordAudio;
    SampleDock(){
        setOpaque(true);
        auto add=[this](TextButton& b,String caption,String hint){
            addAndMakeVisible(b);b.setButtonText(caption);b.setName(caption);b.setTooltip(hint);
            b.setWantsKeyboardFocus(false);b.getProperties().set("smallIcon",true);
        };
        add(source,"Sample","Switch between the track instrument and the recording in this pattern");
        add(play,"Play","Preview the edited audio");
        add(stop,"Stop","Stop preview or finish recording");
        add(record,"Record","Record microphone / line input from the playhead. Click again to finish.");
        add(reverse,"Reverse audio","Reverse the selected audio");
        add(loop,"Loop","Loop the selection while a note is held, or repeat the take in this pattern");
        add(mode,"One-shot","Switch One-shot / Gate");
        add(reset,"Reset","Restore full range and reset sample playback settings");
        add(zero,"0x","Snap the start and end to nearby zero crossings");
        record.getProperties().set("glyphTint",int64(0xfffe827c));
        for(auto* btn:{&mode,&source,&reset,&zero})btn->getProperties().set("solid",true);
        play.onClick=[this]{listen(-1);};stop.onClick=[this]{stopPreview();};
        record.onClick=[this]{recordAudio();};
        source.onClick=[this]{switchSource(!isTake);};
        reverse.onClick=[this]{edit.reverse=!edit.reverse;commit();};
        loop.onClick=[this]{edit.loop=!edit.loop;commit();};
        zero.setClickingTogglesState(true);
        mode.onClick=[this]{gate=!gate;edit.loop=false;commit();};
        reset.onClick=[this]{edit={};gate=false;commit();};
        auto control=[this](Slider& value,double lo,double hi,String suffix,float SampleEdit::*member){
            addAndMakeVisible(value);value.setSliderStyle(Slider::LinearBar);
            value.setRange(lo,hi,.1);value.setTextValueSuffix(suffix);
            value.setTextBoxStyle(Slider::TextBoxLeft,false,75,22);
            value.setDoubleClickReturnValue(true,0);
            value.setColour(Slider::trackColourId,Colour(0xff3e594d));
            value.setColour(Slider::textBoxOutlineColourId,ui::surface(0xff424548));
            value.setColour(Slider::textBoxTextColourId,ui::text);
            value.setChangeNotificationOnlyOnRelease(true);
            value.onValueChange=[this,&value,member]{edit.*member=float(value.getValue());commit();};
        };
        control(gain,-60,12," dB",&SampleEdit::gain);
        control(tune,-24,24," st",&SampleEdit::tune);
        control(fade,0,500," ms",&SampleEdit::fade);
        addAndMakeVisible(fadePreset);
        fadePreset.addItemList({"Custom","Off","No bleeding","Transient","Smooth"},1);
        fadePreset.onChange=[this]{
            if(fadePreset.getSelectedId()<1)return;
            edit.fadeMode=SampleFade(fadePreset.getSelectedId()-1);
            fade.setVisible(edit.fadeMode==SampleFade::custom);
            resized();commit();
        };
        addAndMakeVisible(rootNote);
        for(int note=0;note<128;++note)rootNote.addItem(noteName(note),note+1);
        rootNote.setTooltip("Sample root note: this MIDI note plays at the original pitch");
        rootNote.onChange=[this]{if(rootNote.getSelectedId()>0){edit.rootNote=rootNote.getSelectedId()-1;commit();}};
        setTooltip("Drag a range or either flag. Double-click for the full range. Right-click to audition here.");
    }
    void bind(std::shared_ptr<Sample> instrument,std::shared_ptr<Sample> take,bool selectTake,bool canEdit,bool recording,bool gated){
        hasTake=bool(take);hasInstrument=bool(instrument);isTake=selectTake;
        const auto next=isTake?take:instrument;
        if(next!=sample || recording!=busy){capture={};progress=-1;drag=0;}
        sample=next;editable=canEdit;busy=recording;gate=gated;
        if(!drag){edit=sample?sample->edit:SampleEdit{};edit.clamp(frames());}
        sync();
    }
    void update(float cursor,const TakeDisplay* live) {
        if(live){capture=*live;repaint();}
        else if(progress!=cursor){progress=cursor;repaint(wave);}
    }
    void resized() override {
        auto area=getLocalBounds().reduced(7,4);
        auto nav=area.removeFromTop(27);
        auto put=[&](Component& c,int width){c.setBounds(nav.removeFromLeft(width).reduced(1,1));};
        put(source,65);nav.removeFromLeft(4);
        for(auto* btn:{&play,&stop,&record})put(*btn,27);
        caption=nav.removeFromLeft(std::max(5,nav.getWidth()-228)).reduced(7,0);
        put(mode,76);put(reverse,29);put(loop,29);put(zero,35);put(reset,57);
        auto lower=area.removeFromBottom(30).reduced(1,3);
        int i=0;
        for(auto* slider:{&gain,&tune}){
            labels[size_t(i++)]=lower.removeFromLeft(34);
            slider->setBounds(lower.removeFromLeft(getWidth()<690?72:89).reduced(1,1));
            lower.removeFromLeft(4);
        }
        labels[2]=lower.removeFromLeft(34);
        fadePreset.setBounds(lower.removeFromLeft(std::min(104,lower.getWidth())).reduced(1));
        if(fade.isVisible())fade.setBounds(lower.removeFromLeft(std::min(75,lower.getWidth())).reduced(1));
        rootNote.setBounds(lower.removeFromLeft(std::min(65,lower.getWidth())).reduced(1));
        rangeLabel=lower;
        wave=area.reduced(2,3);
    }
    void paint(Graphics& g) override {
        using namespace ui;
        g.fillAll(ui::surface(0xff25272a));g.setColour(line);g.fillRect(0,0,getWidth(),1);
        g.setFont(font(13,true));g.setColour(busy?Colours::salmon:text);
        const String title=busy?(capture.lead>0?"Count-in":"Recording"):sample?sample->name:String{};
        g.drawText(title,caption,Justification::centredLeft,true);
        g.setFont(font(12));g.setColour(subtle);
        for(int i=0;i<3;++i)g.drawText(std::array{"Gain","Pitch","Fade"}[size_t(i)],labels[size_t(i)],Justification::centredLeft);
        if(busy && capture.rate>0){
            g.setColour(Colours::salmon);
            g.drawText(String((capture.position-capture.start)/capture.rate,2)+" s   "+Decibels::toString(Decibels::gainToDecibels(capture.level),1),
                       rangeLabel,Justification::centredRight,true);
        }else if(sample){
            g.drawText(String(edit.start/sample->rate,3)+"  –  "+String(edit.end/sample->rate,3)+" s",rangeLabel,Justification::centredRight,true);
        }
        g.setColour(ui::surface(0xff181a1d));g.fillRoundedRectangle(wave.toFloat(),3);
        if(!busy && !sample){
            g.setColour(subtle);g.setFont(font(13));
            g.drawText("Drop audio here or press Record to capture an input",wave,Justification::centred);return;
        }
        const int w=wave.getWidth(),mid=wave.getCentreY();
        if(w<2)return;
        const int a=busy?0:xAt(edit.start)-wave.getX(),b=busy?w:xAt(edit.end)-wave.getX();
        g.setColour(busy?ui::surface(0xff382527):ui::surface(0xff253a35));
        g.fillRect(wave.getX()+a,wave.getY(),b-a,wave.getHeight());
        g.setColour(ui::surface(0xff414649));g.drawHorizontalLine(mid,float(wave.getX()),float(wave.getRight()));
        auto draw=[&](const auto& peaks){
            const int total=int(peaks.size());
            for(int x=0;x<w;++x){
                const int i=x*total/w,j=std::max(i+1,(x+1)*total/w);
                float peak=*std::max_element(peaks.begin()+i,peaks.begin()+j);
                const bool active=x>=a && x<b;
                if(!busy && active)peak*=Decibels::decibelsToGain(edit.gain);
                const auto h=std::min(1.f,peak)*std::max(0,wave.getHeight()-6)*.5f;
                g.setColour(busy?Colours::salmon:active?Colour(0xff96dec0):ui::surface(0xff586064));
                g.drawVerticalLine(wave.getX()+x,mid-h,mid+h);
            }
        };
        if(busy)draw(capture.peaks);else draw(sample->waveform);
        if(!busy){
            g.setColour(mint);
            for(auto side:{0,1}){
                int x=wave.getX()+(side?b-1:a);
                g.fillRect(x,wave.getY(),1,wave.getHeight());
                g.fillRect(x-(side?7:0),wave.getY(),8,8);
            }
        }
        float pos=busy?float(capture.position)/std::max(1,capture.limit):progress;
        if(pos>=0){g.setColour(text);g.fillRect(wave.getX()+roundToInt(pos*(w-1)),wave.getY(),1,wave.getHeight());}
    }
    void mouseMove(const MouseEvent& e)override{
        const bool handle=sample && wave.contains(e.getPosition()) && std::min(std::abs(e.x-xAt(edit.start)),std::abs(e.x-xAt(edit.end)))<8;
        setMouseCursor(editable && handle?MouseCursor::LeftRightResizeCursor:MouseCursor::NormalCursor);
    }
    void mouseDown(const MouseEvent& e)override{
        if(busy || !sample || !wave.contains(e.getPosition()))return;
        anchor=frameAt(e.x);
        if(e.mods.isPopupMenu()){listen(anchor);return;}
        if(!editable)return;
        if(e.getNumberOfClicks()>1){edit.start=0;edit.end=frames();commit();return;}
        const int left=std::abs(e.x-xAt(edit.start)),right=std::abs(e.x-xAt(edit.end));
        drag=std::min(left,right)<8?(left<right?1:2):3;
    }
    void mouseDrag(const MouseEvent& e)override{
        if(!drag || !sample || busy || !editable || !e.mouseWasDraggedSinceMouseDown())return;
        const int at=crossing(frameAt(e.x));
        if(drag==1)edit.start=std::min(at,edit.end-1);
        else if(drag==2)edit.end=std::max(at,edit.start+1);
        else{const int initial=crossing(anchor);if(initial==at)return;edit.start=std::min(initial,at);edit.end=std::max(initial,at);}
        repaint();
    }
    void mouseUp(const MouseEvent& e)override{
        if(drag && e.mouseWasDraggedSinceMouseDown())commit();
        drag=0;
    }
};
}
