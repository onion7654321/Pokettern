ToolButton metroBtn;
TextButton playbackMenu,trackMenuButton,recordBtn,followBtn,keyboardBtn;
TransportReadout barCounter{3,false};
bool timePosition=false;
int positionDrag=0;
bool computerKeys=false,tracksVisible=true,inspectorVisible=true;
int keyboardOctave=4;
static constexpr const char* typingKeys="awsedftgyhujkolp;";
std::array<int,17> typingNotes{};
int typingTrack=-1;

void releaseTypingNotes() {
    if(typingTrack>=0)
        for (const int note : typingNotes) if(note>0) engine.computerNote(typingTrack,note-1,0,false);
    typingNotes.fill(0);
    typingTrack=-1;
}

bool handleTyping(const KeyPress& key) {
    if(!computerKeys || track<0 || project.channels[track].sampleLane) return false;
    const auto c=CharacterFunctions::toLowerCase((juce_wchar)key.getKeyCode());
    if(c=='z' || c=='x') {
        keyboardOctave=jlimit(1,7,keyboardOctave+(c=='z'?-1:1));
        setStatus("Computer MIDI keyboard / octave "+String(keyboardOctave));
        return true;
    }
    const auto index=String(typingKeys).indexOfChar(c);
    if(index<0) return false;
    if(typingTrack!=track) {releaseTypingNotes();typingTrack=track;}
    if(typingNotes[index]!=0) return true;
    const int note=jlimit(0,127,12*(keyboardOctave+1)+index);
    engine.computerNote(track,note,96,true);
    typingNotes[index]=note+1;
    return true;
}

void updateTypingNotes() {
    if(typingTrack<0) return;
    auto* focused=Component::getCurrentlyFocusedComponent();
    if(!computerKeys || !focused || (focused!=this && !isParentOf(focused)) ||
       dynamic_cast<TextEditor*>(focused) || ModalComponentManager::getInstance()->getNumModalComponents()!=0) {
        releaseTypingNotes();
        return;
    }
    for(size_t i=0;i<typingNotes.size();++i) {
        const int note=typingNotes[i];
        if (note>0 && !KeyPress::isKeyCurrentlyDown(CharacterFunctions::toUpperCase((juce_wchar)typingKeys[i]))) {
            engine.computerNote(typingTrack,note-1,0,false);
            typingNotes[i]=0;
        }
    }
}

void dropdown(ToolButton& control,std::function<void()> open) {
    control.getProperties().set("dropdown",true);
    control.menuAction=std::move(open);
}

int transportLength() const {
    if(!song || project.chain.empty())return project.patterns[size_t(pattern)].length();
    int length=0;
    for(int p:project.chain)length+=project.patterns[size_t(p)].length();
    return length;
}
int currentTransportTick() const {
    return jlimit(0,std::max(0,transportLength()-1),engine.tick()>=0?engine.timelineTick():marker);
}
void seekTransport(int tick,bool force=false) {
    if(recLane>=0 || (!force && engine.playing() && !seekWhilePlaying))return;
    marker=jlimit(0,std::max(0,transportLength()-1),tick);
    engine.seek(marker);
    const auto address=transportAddressAt(marker);
    if(address.pattern==pattern)roll.playhead(marker-address.start);
    if(matrixShown)matrix.updateHead(address.pattern,marker-address.start,engine.playing(),false);
    updatePositionDisplay();
}
struct TransportAddress {
    int pattern, start, firstBar;
    Meter meter;
};
TransportAddress transportAddressAt(int tick) const {
    if(!song || project.chain.empty())return {pattern,0,0,project.patterns[size_t(pattern)].meter()};
    int start=0,bar=0;
    for(auto id:project.chain) {
        const auto& p=project.patterns[size_t(id)];
        if(tick<start+p.length())return {id,start,bar,p.meter()};
        start+=p.length();bar+=p.bars;
    }
    return {pattern,0,0,project.patterns[size_t(pattern)].meter()};
}
int transportTickFor(int bar,int beat,int tick) const {
    const auto resolve=[&](const Pattern& p,int index) {
        const auto meter=p.meterForBar(index);
        return p.barTick(index)+jlimit(0,meter.numerator-1,beat)*meter.beat()+jlimit(0,meter.beat()-1,tick);
    };
    bar=std::max(0,bar);
    if(!song || project.chain.empty()) {
        const auto& p=project.patterns[size_t(pattern)];
        return resolve(p,jlimit(0,p.bars-1,bar));
    }
    int position=0;
    for(auto id:project.chain) {
        const auto& p=project.patterns[size_t(id)];
        if(bar<p.bars)return position+resolve(p,bar);
        position+=p.length();bar-=p.bars;
    }
    return position-1;
}
double positionSeconds(int tick) const {
    if(!song || project.chain.empty())return tick*60./(project.patterns[size_t(pattern)].tempo(project.bpm)*ppq);
    double seconds=0;
    for(auto id:project.chain){
        const auto& item=project.patterns[size_t(id)];
        const auto duration=std::min(tick,item.length());
        seconds+=duration*60./(item.tempo(project.bpm)*ppq);
        tick-=duration;if(tick<=0)break;
    }
    return seconds;
}
int positionAtSeconds(double seconds) const {
    if(!song || project.chain.empty())return roundToInt(seconds*project.patterns[size_t(pattern)].tempo(project.bpm)*ppq/60.);
    int tick=0;
    for(auto id:project.chain){
        const auto& item=project.patterns[size_t(id)];
        const auto rate=item.tempo(project.bpm)*ppq/60.;
        const auto duration=item.length()/rate;
        if(seconds<duration)return tick+roundToInt(seconds*rate);
        seconds-=duration;tick+=item.length();
    }
    return tick;
}
void updatePositionDisplay() {
    const int tick=currentTransportTick();
    if(timePosition){
        const int seconds=int(positionSeconds(tick));
        barCounter.display({String(seconds/3600).paddedLeft('0',2),String(seconds/60%60).paddedLeft('0',2),
                            String(seconds%60).paddedLeft('0',2)});
        return;
    }
    const auto address=transportAddressAt(tick);
    const auto& p=project.patterns[size_t(address.pattern)];
    const int bar=p.barAt(tick-address.start),local=tick-address.start-p.barTick(bar),beat=p.meterForBar(bar).beat();
    barCounter.display({String(address.firstBar+1+bar).paddedLeft('0',2),
                        String(1+local/beat).paddedLeft('0',2),
                        String(local%beat).paddedLeft('0',2)});
}
void changePositionField(int field,int value,bool relative) {
    const int current=relative?positionDrag:currentTransportTick();
    const auto address=transportAddressAt(current);
    const auto& patternAt=project.patterns[size_t(address.pattern)];
    const int barInPattern=patternAt.barAt(current-address.start);
    const int local=current-address.start-patternAt.barTick(barInPattern);
    const int beat=patternAt.meterForBar(barInPattern).beat();
    int destination=current;
    if(timePosition) {
        const double currentSeconds=positionSeconds(current);
        const int s=int(currentSeconds);
        const int hours=s/3600,minutes=s/60%60,seconds=s%60;
        if(relative) {
            destination=positionAtSeconds(currentSeconds+value*std::array{3600,60,1}[size_t(field)]);
        } else {
            const int next=field==0?jlimit(0,24,value)*3600+minutes*60+seconds
                :field==1?hours*3600+jlimit(0,59,value)*60+seconds:hours*3600+minutes*60+jlimit(0,59,value);
            destination=positionAtSeconds(next);
        }
    } else {
        const int bar=address.firstBar+barInPattern,subBeat=local/beat,subTick=local%beat;
        if(relative && field!=0) destination=current+value*(field==1?beat:1);
        else destination=transportTickFor(field==0?(relative?bar+value:jlimit(0,128*maxPatternBars-1,value-1)):bar,
                    field==1?jlimit(0,15,value-1):subBeat,field==2?value:subTick);
    }
    seekTransport(destination);
    if(relative)positionDrag=currentTransportTick();
}

void metronomeSettings() {
    PopupMenu menu,sounds,counts,rhythms;
    const StringArray voices{"Digital click","Wood","Percussive"};
    const StringArray bars{"Off","1 bar","2 bars","4 bars"};
    const std::array countChoices{0,1,2,4};
    const auto meter=patternData().meter();
    const int choice=engine.clickRhythm.load();
    for(int i=0;i<voices.size();++i)sounds.addItem(10+i,voices[i],true,engine.clickSound.load()==i);
    for(int i=0;i<bars.size();++i)counts.addItem(20+i,bars[i],true,engine.countInBars.load()==countChoices[size_t(i)]);
    for(int i=0;i<int(clickChoices.size());++i)
        rhythms.addItem(30+i,clickChoices[size_t(i)].label,availableClickDivision(i,meter),
                        availableClickDivision(choice,meter)?choice==i:i==0);
    menu.addSubMenu("Sound",sounds);
    menu.addSubMenu("Count-in",counts);
    menu.addSubMenu("Rhythm",rhythms);
    menu.addSeparator();
    menu.addItem(1,"Enable only while recording",true,engine.clickRecordingOnly.load());
    popup(menu,metroBtn,[this,countChoices](int id){
        if(id==1)engine.clickRecordingOnly=!engine.clickRecordingOnly.load();
        else if(id>=30)engine.clickRhythm=id-30;
        else if(id>=20)engine.countInBars=countChoices[size_t(id-20)];
        else if(id>=10)engine.clickSound=id-10;
        savePreferences();
    });
}

void playbackCommands() {
    PopupMenu m;
    m.addItem(1,"Play / Pause");m.addItem(2,"Stop");m.addItem(3,"Return to first bar");
    m.addItem(4,"Loop",true,engine.loopEnabled.load());m.addItem(5,"Follow playhead",true,followBtn.getToggleState());
    m.addItem(6,"Record selected track",track>=0);m.addSeparator();
    m.addItem(7,"Metronome",true,engine.clickEnabled.load());m.addItem(8,"Metronome settings...");
    m.addItem(9,"Play saved pattern chain",!project.chain.empty(),song);m.addItem(10,"Playhead behaviour...");m.addItem(11,"Record options...",track>=0);
    popup(m,playbackMenu,[this](int id){
        if (id==1) togglePlay();
        if (id==2) stopButton.onClick();
        if (id==3) {if(recLane>=0)finishRecording();seekTransport(0,true);}
        if (id==4) loopBtn.onClick();
        if (id==5) followBtn.onClick();
        if (id==6) recordBtn.onClick();
        if (id==7) metroBtn.onClick();
        if (id==8) metronomeSettings();
        if (id==9) {
            if(recLane>=0)finishRecording();
            engine.stop();song=!song;marker=0;
            engine.sync(project,pattern,song,true);applyLoop();updatePositionDisplay();
            if(song)togglePlay();
        }
        if(id==10)playbackBehaviour();
        if(id==11)recordOptions(track);
    });
}

void viewCommands() {
    PopupMenu m;
    m.addItem(1,"Piano roll",true,!matrixShown);m.addItem(2,"Patterns",true,matrixShown);
    m.addItem(3,"Track panel",true,tracksVisible);m.addItem(4,"Adjustment panel",true,inspectorVisible);
    m.addItem(5,matrixShown?"Reset pattern zoom":"Fit piano roll");m.addItem(6,"Routing nodes",track>=0);
    m.addItem(7,"VST3 editor",track>=0 && engine.instance(track));
    m.addItem(8,"Comparison view...");m.addItem(9,"Zoom in");m.addItem(10,"Zoom out");
    m.addItem(11,"Show markers",true,roll.showMarkers);m.addItem(12,"Show grid",true,roll.showGrid);
    popup(m,viewMenu,[this](int id){
        if(id<=2)showMatrix(id==2);
        if(id==3 || id==4){auto& visible=id==3?tracksVisible:inspectorVisible;visible=!visible;resized();repaint();}
        if(id==5){if(matrixShown)matrixFitButton.triggerClick();else{roll.fit();roll.fitHeight();}}
        if(id==6)showRoute();
        if(id==7)showPlugin(track);
        if(id==8)comparison();
        if(id==9||id==10){
            float ratio=id==9?1.25f:.8f;
            if(matrixShown)matrix.zoom(ratio);
            else roll.zoom(ratio);
        }
        if(id==11){roll.showMarkers=!roll.showMarkers;matrix.showMarkers=roll.showMarkers;matrix.repaint();roll.repaint();}
        if(id==12){roll.showGrid=!roll.showGrid;roll.repaint();}
    });
}

void initHeader() {
    button(*this,patternMenuButton,"Pattern",[this]{patternsMenu();});
    button(*this,playbackMenu,"Playback",[this]{playbackCommands();});
    button(*this,trackMenuButton,"Track",[this]{
        if(track>=0) trackMenu(track,trackMenuButton.getScreenBounds().getBottomLeft());
        else setStatus("Select a track first.");
    });
    button(*this,recordBtn,"Record",[this]{
        if(recLane>=0) finishRecording();
        else if(track>=0 && project.channels[track].recordLane) trackList.record(track);
        else if(const auto first=std::find_if(project.channels.begin(),project.channels.begin()+project.count,
                    [](const Track& t){return t.recordLane && !t.locked && !t.deactivated;});first!=project.channels.begin()+project.count)
            trackList.record(int(first-project.channels.begin()));
        else setStatus("Arm a track with its R button, then press Record.");
    },"Record selected track (F9)");
    button(*this,followBtn,"Follow",[this]{followBtn.setToggleState(!followBtn.getToggleState(),dontSendNotification);},
        "Scroll the piano roll to follow the playhead");
    button(*this,keyboardBtn,"Computer MIDI",[this]{
        computerKeys=!computerKeys;keyboardBtn.setToggleState(computerKeys,dontSendNotification);
        if(!computerKeys) releaseTypingNotes();
        setStatus(computerKeys ? "Computer MIDI keyboard / A W S E D F ... / Z and X change octave" : "Computer MIDI keyboard is off");
        if(roll.isVisible()) roll.grabKeyboardFocus();else grabKeyboardFocus();
    },"Computer MIDI keyboard (M)");
    barCounter.setTooltip("Drag or double-click a position field. Right-click to switch between bars and time.");
    barCounter.dragValue=[this](int field,int delta,bool first){
        if(first)positionDrag=currentTransportTick();
        changePositionField(field,delta,true);
    };
    barCounter.inputValue=[this](int field,String value){changePositionField(field,value.getIntValue(),false);};
    barCounter.options=[this]{
        PopupMenu menu;
        menu.addItem(1,"Bars / Beats / Ticks",true,!timePosition);
        menu.addItem(2,"Hours / Minutes / Seconds",true,timePosition);
        popup(menu,barCounter,[this](int id){timePosition=id==2;updatePositionDisplay();});
    };
    addAndMakeVisible(barCounter);
    dropdown(metroBtn,[this]{metronomeSettings();});
}
