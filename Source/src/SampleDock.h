#pragma once
#include "TransportReadout.h"
#include "Engine.h"
#include "Icons.h"

namespace pp {
// The sample belongs to the instrument. A take belongs to this pattern only.
class SampleDock final : public Component, public SettableTooltipClient {
    std::shared_ptr<Sample> sample;
    SampleEdit edit;
    TakeDisplay capture;
    TextButton source,play,stop,record,reverse,loop,mode,reset,zero;
    TransportReadout rootNote{1,false};
    TextButton fadeView{"Fade"};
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
    ResettableSlider gain,tune;
    Rectangle<int> wave,caption,rangeLabel;
    std::array<Rectangle<int>,2> labels;
    bool editingFades=false;
    float curveAtPress=0;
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
        for(Component* c:std::array<Component*,7>{&gain,&tune,&fadeView,&reverse,&loop,&reset,&zero})
            c->setEnabled(!busy && editable && sample!=nullptr);
        mode.setEnabled(!busy && editable && sample && !isTake);
        rootNote.setEnabled(!busy && editable && sample && !isTake);
        rootNote.display({noteName(edit.rootNote),{}, {}});
        fadeView.setToggleState(editingFades,dontSendNotification);
        mode.setButtonText(isTake?"Clip":edit.loop?"Sustain":gate?"Gate":"One-shot");
        reverse.setToggleState(edit.reverse,dontSendNotification);
        loop.setToggleState(edit.loop,dontSendNotification);
        gain.setValue(edit.gain,dontSendNotification);
        tune.setValue(edit.tune,dontSendNotification);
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
        add(fadeView,"Fade","Edit fade handles and loop crossfade on the waveform");
        fadeView.getProperties().set("solid",true);
        fadeView.onClick=[this]{
            editingFades=!editingFades;
            if(editingFades && editable && !busy && sample && edit.fadeMode==SampleFade::custom &&
               edit.fade==0 && edit.fadeInMs<0 && edit.fadeOutMs<0 && edit.crossfadeMs==0){
                edit.fadeInMs=edit.fadeOutMs=10.f;
                edit.fadeInCurve=edit.fadeOutCurve=.34f;
                commit();
            }
            sync();
        };
        addAndMakeVisible(rootNote);
        rootNote.setTitle("Sample root note");
        rootNote.setTooltip("Drag to transpose the root note. Double-click to enter a note or its MIDI number.");
        rootNote.allowText("ABCDEFGabcdefg#b0123456789-♯♭");
        rootNote.dragValue=[this](int,int delta,bool){
            edit.rootNote=jlimit(0,127,edit.rootNote+delta);
            rootNote.display({noteName(edit.rootNote),{}, {}});
        };
        rootNote.dragFinished=[this]{commit();};
        rootNote.inputValue=[this](int,const String& entry){
            auto input=entry.trim().replaceCharacter(L'♯','#').replaceCharacter(L'♭','b');
            if(input.isNotEmpty() && input.containsOnly("0123456789")){
                edit.rootNote=jlimit(0,127,input.getIntValue());commit();return;
            }
            constexpr std::array<int,7> pitches{9,11,0,2,4,5,7};
            if(input.length()<2)return;
            const auto letter=int(CharacterFunctions::toUpperCase(input[0]))-'A';
            if(!isPositiveAndBelow(letter,int(pitches.size())))return;
            const int alteration=input[1]=='#'?1:input[1]=='b'?-1:0;
            const auto octave=input.substring(alteration==0?1:2);
            if(octave.isEmpty() || octave=="-" || !octave.containsOnly("-0123456789"))return;
            edit.rootNote=jlimit(0,127,(octave.getIntValue()+1)*12+pitches[size_t(letter)]+alteration);
            commit();
        };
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
        fadeView.setBounds(lower.removeFromLeft(std::min(57,lower.getWidth())).reduced(1));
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
        for(int i=0;i<2;++i)g.drawText(std::array{"Gain","Pitch"}[size_t(i)],labels[size_t(i)],Justification::centredLeft);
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
        if(editingFades && !busy && sample)paintFades(g);
        float pos=busy?float(capture.position)/std::max(1,capture.limit):progress;
        if(pos>=0){g.setColour(text);g.fillRect(wave.getX()+roundToInt(pos*(w-1)),wave.getY(),1,wave.getHeight());}
    }
    int fadeHandleAt(Point<int> point) const {
        if(!sample || !editingFades)return 0;
        const auto handles=fadeHandles();
        for(int i=0;i<int(handles.size());++i){
            if(i==4 && !edit.loop)continue;
            if(handles[size_t(i)].getDistanceFrom(point.toFloat())<=8.f)return i+4;
        }
        return 0;
    }
    std::array<Point<float>,5> fadeHandles() const {
        const SamplePlayback playback(*sample,edit);
        const float start=float(xAt(edit.reverse?edit.end:edit.start));
        const float end=float(xAt(edit.reverse?edit.start:edit.end));
        const auto x=[&](float frames){return start+(end-start)*frames/std::max(1,edit.end-edit.start);};
        const float top=float(wave.getY()+7),bottom=float(wave.getBottom()-8),height=std::max(1.f,bottom-top);
        return {{{x(playback.fadeIn),top},{x(playback.length-playback.fadeOut),top},
                 {x(playback.fadeIn*.5f),bottom-height*SamplePlayback::fadeCurve(.5f,edit.fadeInCurve)},
                 {x(playback.length-playback.fadeOut*.5f),bottom-height*SamplePlayback::fadeCurve(.5f,edit.fadeOutCurve)},
                 {x(playback.length-playback.crossfade),bottom}}};
    }
    void paintFades(Graphics& g) const {
        const SamplePlayback playback(*sample,edit);
        const auto points=fadeHandles();
        const float start=float(xAt(edit.reverse?edit.end:edit.start));
        const float end=float(xAt(edit.reverse?edit.start:edit.end));
        const float top=float(wave.getY()+7),bottom=float(wave.getBottom()-8),height=std::max(1.f,bottom-top);
        const auto curve=[&](float from,float to,float bend,Colour colour){
            Path line;
            line.startNewSubPath(from,bottom);
            for(int i=1;i<=24;++i){
                const float t=i/24.f;
                line.lineTo(from+(to-from)*t,bottom-height*SamplePlayback::fadeCurve(t,bend));
            }
            g.setColour(colour);
            g.strokePath(line,PathStrokeType(2.f));
        };
        const auto fade=Colour(0xfff5a451);
        curve(start,points[0].x,edit.fadeInCurve,fade);
        curve(end,points[1].x,edit.fadeOutCurve,fade);
        const auto cross=Colour(0xffffb966);
        if(edit.loop && playback.crossfade>0){
            const float x=points[4].x;
            curve(x,end,edit.fadeOutCurve,cross);
            curve(end,x,-edit.fadeOutCurve,cross.withAlpha(.65f));
        }
        for(int i=0;i<int(points.size());++i){
            if(i==4 && !edit.loop)continue;
            const auto at=points[size_t(i)];
            g.setColour(i==4?cross:Colour(0xffffd4a8));
            if(i<2 || i==4)g.fillRoundedRectangle(at.x-4,at.y-4,8,8,2);
            else g.fillEllipse(at.x-3,at.y-3,6,6);
        }
    }
    void mouseMove(const MouseEvent& e)override{
        const bool handle=sample && wave.contains(e.getPosition()) && std::min(std::abs(e.x-xAt(edit.start)),std::abs(e.x-xAt(edit.end)))<8;
        const int fade=editable?fadeHandleAt(e.getPosition()):0;
        setMouseCursor(fade==6 || fade==7?MouseCursor::UpDownResizeCursor:
            fade || (editable && handle)?MouseCursor::LeftRightResizeCursor:MouseCursor::NormalCursor);
    }
    void mouseDown(const MouseEvent& e)override{
        if(busy || !sample || !wave.contains(e.getPosition()))return;
        anchor=frameAt(e.x);
        if(e.mods.isPopupMenu()){listen(anchor);return;}
        if(!editable)return;
        if(const int fade=fadeHandleAt(e.getPosition());fade){
            drag=fade;
            curveAtPress=drag==6?edit.fadeInCurve:edit.fadeOutCurve;
            return;
        }
        if(e.getNumberOfClicks()>1){edit.start=0;edit.end=frames();commit();return;}
        const int left=std::abs(e.x-xAt(edit.start)),right=std::abs(e.x-xAt(edit.end));
        drag=std::min(left,right)<8?(left<right?1:2):3;
    }
    void mouseDrag(const MouseEvent& e)override{
        if(!drag || !sample || busy || !editable || !e.mouseWasDraggedSinceMouseDown())return;
        if(drag>=4){
            const float travel=std::abs(frameAt(e.x)-((drag==4)!=edit.reverse?edit.start:edit.end));
            const auto ms=std::min(travel,float(edit.end-edit.start)*.5f)*1000.f/float(sample->rate);
            if(drag==4)edit.fadeInMs=ms;
            else if(drag==5)edit.fadeOutMs=ms;
            else if(drag==8)edit.crossfadeMs=ms;
            else {
                auto& curve=drag==6?edit.fadeInCurve:edit.fadeOutCurve;
                curve=jlimit(-1.f,1.f,curveAtPress-4.f*e.getDistanceFromDragStartY()/std::max(12,wave.getHeight()-15));
            }
            repaint(wave);return;
        }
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
