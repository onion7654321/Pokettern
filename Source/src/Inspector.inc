TextButton inspectorCopy;
InspectorSection inspectorEffects{"Effects"};
InspectorMeter inspectorMeter;
std::array<InspectorInsertRow,fxCount+maxExternalEffects> inspectorInsertRows;
TextButton inspectorMute,inspectorSolo,inspectorMonitor,inspectorArm;
ComboBox inspectorInput,inspectorOutput,inspectorSend;
Label routeInLabel,routeOutLabel,sendLabel;
Slider sendAmount;
Array<MidiDeviceInfo> routingPorts;
bool effectsOpen=true;

void showGroupInspector(int id) {
    if(!project.groupById(id))return;
    selectTrack(-1);
    inspectorGroup=id;trackList.selectedGroup=id;sidebarPage=0;inspectorVisible=true;
    refreshInspector();resized();trackList.repaint();
}
void showReturnInspector(int index) {
    if(!isPositiveAndBelow(index,int(project.returns.size())))return;
    selectTrack(-1);
    inspectorReturn=index;sidebarPage=0;inspectorVisible=true;
    refreshInspector();resized();
}
void returnChannelsMenu() {
    PopupMenu menu;
    for(int i=0;i<int(project.returns.size());++i)
        menu.addItem(i+1,project.returns[size_t(i)].name,true,inspectorReturn==i);
    menu.addSeparator();
    menu.addItem(20,"Add send return",project.returns.size()<maxSends);
    popup(menu,sendChannelsButton,[this](int id){
        if(id==20 && project.returns.size()<maxSends){
            project.returns.push_back(makeReturn(int(project.returns.size())));
            changed();showReturnInspector(int(project.returns.size())-1);
        }else if(id<20)showReturnInspector(id-1);
    });
}
void renameInspectorChannel() {
    if(track>=0){renameTrack(track);return;}
    const int target=inspectorTarget();
    const auto revision=trackRevision;
    if(target==-1)return;
    editText("Rename channel",inspectorTitle.getText(),[this,target,revision](String title){
        if(revision!=trackRevision || inspectorTarget()!=target)return;
        if(auto* group=project.groupById(inspectorGroup))group->name=std::move(title);
        else if(isPositiveAndBelow(inspectorReturn,int(project.returns.size())))project.returns[size_t(inspectorReturn)].name=std::move(title);
        markDirty();refreshInspector();trackList.repaint();matrix.repaint();
    });
}
void refreshTrackSends() {
    if(track<0)return;
    sendChoice=jlimit(0,int(project.returns.size())-1,sendChoice);
    inspectorSend.clear(dontSendNotification);
    for(int i=0;i<int(project.returns.size());++i)inspectorSend.addItem(project.returns[size_t(i)].name,i+1);
    inspectorSend.setSelectedId(sendChoice+1,dontSendNotification);
    sendAmount.setValue(laneTrack().sends[size_t(sendChoice)]*100.,dontSendNotification);
    sendAmount.setEnabled(laneTrack().outputEnabled);
}

std::optional<Track> inspectorTrackClipboard;
void inspectorCopyMenu() {
    if(track<0)return;
    const int lane=track;
    PopupMenu menu;
    menu.addItem(1,"Copy track settings");
    menu.addItem(2,"Paste track settings",inspectorTrackClipboard.has_value() && !trackIsLocked() && recLane<0);
    popup(menu,inspectorCopy,[this,lane,p=pattern,revision=trackRevision](int id){
        if(lane!=track || p!=pattern || revision!=trackRevision)return;
        if(id==1){
            engine.snapshotPlugins(project);inspectorTrackClipboard=laneTrack();
            setStatus("Track instrument, effects and settings copied.");return;
        }
        if(!inspectorTrackClipboard || trackIsLocked() || recLane>=0)return;
        const auto& copy=*inspectorTrackClipboard;
        engine.stop();closeDrumRack();pocketSynth.reset();synthEditorLane=-1;
        std::erase_if(pluginWindows,[lane](const auto& item){return item.first.first==lane;});
        pendingPatternPlugins&=~(TrackMask{1}<<lane);
        engine.removePlugin(lane);engine.clearEffects(lane);
        auto& next=laneTrack();
        copyRack(next,copy);
        next.outputEnabled=copy.outputEnabled;next.midiInputId=copy.midiInputId;
        next.midiMonitor=copy.midiMonitor;next.audioMonitor=copy.audioMonitor;next.recordAudio=copy.recordAudio;
        next.mute=copy.mute;next.solo=copy.solo;next.recordLane=false;
        String warnings;restoreTrackPlugins(lane,warnings);
        dockLane=-1;changed(true);refresh();
        setStatus(warnings.isEmpty()?"Track settings pasted.":warnings.upToFirstOccurrenceOf("\n",false,false));
    });
}
void inspectorControls() {
    button(inspector,inspectorCopy,"Copy",[this]{inspectorCopyMenu();},"Copy or paste track settings");
    inspectorCopy.getProperties().set("smallIcon",true);
    label(inspector,inspectorTitle,"",17,text);
    label(inspector,trackBadge,"",10,subtle);
    button(inspector,trackNameButton,"Rename",[this]{renameInspectorChannel();},"Rename this channel");
    label(inspector,sourceName,"",13,text);
    label(inspector,sourceTitle,"Instrument",11,subtle);
    for(auto* label:{&inspectorTitle,&sourceName,&sourceTitle})label->getProperties().set("fixedTypeface",true);
    button(inspector,sampleButton,"Open plug-in",[this]{
        if(track<0)return;
        if(laneTrack().sampleLane || (laneTrack().sound==Sound::empty && (laneTrack().recordAudio || patternData().recordings[track])))openSampleEditor(track);
        else if(isPocketSynth(laneTrack().sound))showPocketSynth(track);
        else if(laneTrack().sound==Sound::drumRack)showDrumRack(track);
        else showPlugin(track);
    },"Open the instrument or sample editor");
    button(inspector,patchButton,"Load VST3",[this]{instrumentSlotMenu();},"Add, replace or remove the track instrument");
    patchButton.getProperties().set("glyphTint",int64(accent.getARGB()));
    for(auto* control:{&sampleButton,&patchButton}){
        control->getProperties().set("smallIcon",true);
        control->getProperties().set("inspectorButton",true);
    }

    label(inspector,panLabel,"Pan",11,subtle);
    label(inspector,widthLabel,"Stereo",11,subtle);
    slider(inspector,gain,-60,12,.1," dB",[this](float value){const int t=inspectorTarget();mix(t).gain=value;mixChanged(t);});
    gain.getProperties().set("inspectorGain",true);
    gain.setSliderStyle(Slider::LinearVertical);
    gain.setTextBoxStyle(Slider::TextBoxAbove,false,65,20);
    gain.setSkewFactorFromMidPoint(-10.);
    gain.setDoubleClickReturnValue(true,0.);
    gain.setTooltip("Track output gain / Double-click to return to 0 dB");
    slider(inspector,pan,-100,100,1,"",[this](float value){const int t=inspectorTarget();mix(t).pan=value;mixChanged(t);});
    slider(inspector,width,0,200,1,"%",[this](float value){const int t=inspectorTarget();mix(t).width=value;mixChanged(t);});
    pan.textFromValueFunction=[](double value){return value==0?String("0"):String((int)std::abs(value))+(value<0?" L":" R");};
    for(auto* knob:{&pan,&width}){
        knob->setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
        knob->setTextBoxStyle(Slider::TextBoxBelow,false,64,20);
        knob->getProperties().set("mixKnob",true);
    }
    pan.setDoubleClickReturnValue(true,0);width.setDoubleClickReturnValue(true,100);
    inspector.addAndMakeVisible(inspectorMeter);

    button(inspector,inspectorMute,"M",[this]{
        if(track>=0){trackList.mute(track);return;}
        if(auto* group=project.groupById(inspectorGroup))group->mute=!group->mute;
        else if(isPositiveAndBelow(inspectorReturn,int(project.returns.size())))project.returns[size_t(inspectorReturn)].mute=!project.returns[size_t(inspectorReturn)].mute;
        else return;
        changed();refreshInspector();
    },"Mute this channel");
    button(inspector,inspectorSolo,"S",[this]{
        if(track>=0){trackList.solo(track);return;}
        if(auto* group=project.groupById(inspectorGroup)){group->solo=!group->solo;changed();refreshInspector();}
    },"Solo this channel");
    button(inspector,inspectorMonitor,"Keyboard preview",[this]{toggleInspectorMonitor();},"Monitor track input");
    button(inspector,inspectorArm,"Arm track",[this]{if(track>=0)trackList.arm(track);},"Arm for recording");
    for(auto* control:{&inspectorMute,&inspectorSolo,&inspectorMonitor,&inspectorArm})
        control->getProperties().set("inspectorButton",true);
    for(auto* control:{&inspectorMonitor,&inspectorArm})control->getProperties().set("smallIcon",true);
    label(inspector,sendLabel,"Send mix",11,subtle);
    menu(inspector,inspectorSend,{},[this](int id){if(id>0){sendChoice=id-1;refreshTrackSends();}},"Choose the send return");
    slider(inspector,sendAmount,0,100,1,"%",[this](float value){
        if(track<0 || !isPositiveAndBelow(sendChoice,int(project.returns.size())))return;
        laneTrack().sends[size_t(sendChoice)]=value*.01f;
        engine.updateSend(track,sendChoice,value*.01f);markDirty();
    });
    sendAmount.setTextBoxStyle(Slider::TextBoxRight,false,39,20);
    sendAmount.setTooltip("Post-fader amount sent to the selected return. The dry track stays audible.");
    sendAmount.setDoubleClickReturnValue(true,0);

    inspector.addAndMakeVisible(inspectorEffects);
    inspectorEffects.onClick=[this]{effectsOpen=inspectorEffects.getToggleState();placeInspector();savePreferences();};
    button(inspector,addModule,"Add",[this]{modules();},"Add an effect");
    for(auto& row:inspectorInsertRows)inspector.addChildComponent(row);

    label(inspector,routeInLabel,"In",10,subtle);
    label(inspector,routeOutLabel,"Out",10,subtle);
    menu(inspector,inspectorInput,{},[this](int id){selectInspectorInput(id);},"Track input source");
    menu(inspector,inspectorOutput,{"Master","No output"},[this](int id){
        if(track<0 || id<=0)return;
        laneTrack().outputEnabled=id==1;
        changed();refreshInspector();
    },"Track output destination");
}

void instrumentSlotMenu() {
    if(track<0)return;
    const int target=track;
    const auto revision=trackRevision;
    const bool editable=!trackIsLocked() && recLane!=track;
    PopupMenu menu;
    const bool empty=laneTrack().sound==Sound::empty;
    menu.addItem(1,empty?"Add instrument...":"Replace...",editable);
    if(!empty)menu.addItem(2,"Remove",editable);
    popup(menu,patchButton,[this,target,revision](int choice){
        if(track!=target || trackRevision!=revision || trackIsLocked() || recLane==target)return;
        if(choice==1){replaceInstrument();return;}
        auto& channel=laneTrack();
        if(channel.sound==Sound::plug)detachPlug(target);
        channel.sound=Sound::empty;channel.sampleLane=false;channel.sample.reset();
        channel.plugin={};channel.state.reset();channel.instrumentAutomationId={};channel.instrumentBypassed=false;
        resetSampleDock();discardSamplerHistory(target);changed();refreshInspector();refreshTakes();
    });
}

void replaceInstrument() {
    if(track<0 || trackIsLocked())return;
    const int target=track;
    const auto revision=trackRevision;
    PopupMenu menu;
    menu.addItem(10,"Pocket Synth",true,isPocketSynth(laneTrack().sound));
    menu.addItem(11,"Drum Rack",true,laneTrack().sound==Sound::drumRack);
    menu.addSeparator();
    menu.addItem(1,"Browse VST instruments");
    menu.addItem(2,"Open VST file...");
    menu.addItem(3,"Load sample...");
    popup(menu,patchButton,[this,target,revision](int id){
        if(track!=target || revision!=trackRevision || trackIsLocked() || recLane==target)return;
        if(id==1)openFxBrowser(FxPanel::instruments);
        else if(id==2)chooseVst(target,1);
        else if(id==3)chooseSample(target);
        else if(id==10)installPocketSynth(target);
        else if(id==11)installDrumRack(target);
    });
}

void toggleInspectorMonitor() {
    if(track<0 || (recLane>=0 && recLane!=track))return;
    auto& channel=laneTrack();
    if(recLane==track && recIsAudio){
        const bool monitoring=engine.inputMonitoring || (channel.recordAudio && channel.audioMonitor);
        if(channel.recordAudio && channel.audioMonitor){channel.audioMonitor=false;changed();}
        engine.inputMonitoring=!monitoring;savePreferences();refreshInspector();return;
    }
    if(channel.recordAudio){
        if(!channel.audioMonitor && recLane<0){
            const auto issue=engine.ensureAudioInput();
            if(issue.isNotEmpty()){setStatus(issue);return;}
        }
        channel.audioMonitor=!channel.audioMonitor;
    }else{
        channel.midiMonitor=!channel.midiMonitor;
        engine.allNotesOff();
    }
    changed();refreshInspector();
}

void selectInspectorInput(int id) {
    if(track<0 || id<=0)return;
    if(recLane>=0){refreshInspector();return;}
    if(id==3){refreshInspector();openSettings(2);return;}
    if(id==4){refreshInspector();audioSettings();return;}
    auto& channel=laneTrack();
    const int port=id-10;
    if(id>=10 && !isPositiveAndBelow(port,routingPorts.size()))return;
    const bool audio=id==2;
    if(audio && channel.audioMonitor){
        const auto issue=engine.ensureAudioInput();
        if(issue.isNotEmpty()){setStatus(issue);refreshInspector();return;}
    }
    channel.recordAudio=audio;
    if(!audio)channel.midiInputId=id==1?String{}:routingPorts[port].identifier;
    engine.allNotesOff();resetSampleDock();changed();refreshInspector();refreshTakes();
}

void refreshInspectorRouting() {
    inspectorInput.clear(dontSendNotification);
    inspectorInput.addItem("All MIDI devices",1);
    inspectorInput.addItem("Audio input / Ch "+String(engine.inputChannel.load()+1),2);
    routingPorts.clear();
    auto& channel=laneTrack();
    int selected=channel.recordAudio?2:1;
    for(const auto& port:MidiInput::getAvailableDevices()){
        if(!engine.openMidi.contains(port.identifier) && port.identifier!=channel.midiInputId)continue;
        const int index=routingPorts.size()+10;
        routingPorts.add(port);
        const bool enabled=engine.openMidi.contains(port.identifier);
        inspectorInput.addItem(port.name+(enabled?"":" (disabled)"),index);
        if(!channel.recordAudio && port.identifier==channel.midiInputId)selected=index;
    }
    if(!channel.recordAudio && channel.midiInputId.isNotEmpty() && selected==1){
        selected=10000;
        inspectorInput.addItem("MIDI device unavailable",selected);
        inspectorInput.setItemEnabled(selected,false);
    }
    inspectorInput.addSeparator();
    inspectorInput.addItem("MIDI device settings...",3);
    inspectorInput.addItem("Audio device settings...",4);
    inspectorInput.setSelectedId(selected,dontSendNotification);
    inspectorOutput.changeItemText(1,project.groupById(channel.group)?"Group / "+project.groupById(channel.group)->name:"Master");
    inspectorOutput.setSelectedId(channel.outputEnabled?1:2,dontSendNotification);
    inspectorInput.setEnabled(recLane<0);

}

void toggleBuiltInEffect(int lane,int index){
    auto& current=mix(lane);
    current.presentFx[size_t(index)]=true;
    current.fx[size_t(index)]=!current.fx[size_t(index)];
    if(lane>=0)changed();
    mixChanged(lane);refreshInspector();
}

void builtInInsertMenu(int lane,int index,Point<int> at) {
    PopupMenu menu;
    menu.addItem(1,"Open controls");
    menu.addItem(2,"Bypass",true,!mix(lane).fx[size_t(index)]);
    menu.addItem(3,"Remove");
    menu.addItem(4,"Rename...");
    menu.setLookAndFeel(&theme);
    menu.showMenuAsync(PopupMenu::Options().withTargetScreenArea({at.x,at.y,1,1}),
        [safe=Component::SafePointer<Workstation>(this),lane,index,revision=trackRevision](int id){
            if(!safe || id==0 || revision!=safe->trackRevision || lane!=safe->inspectorTarget())return;
            if(id==1){safe->effectDialog(Effect(index));return;}
            if(id==2){safe->toggleBuiltInEffect(lane,index);return;}
            if(id==4){
                const auto name=safe->mix(lane).names[size_t(index)];
                safe->editText("Rename effect",name.isNotEmpty()?name:effectNames[size_t(index)],
                    [safe,lane,index,revision](String text){
                        if(!safe || revision!=safe->trackRevision || lane!=safe->inspectorTarget() || !safe->mix(lane).hasEffect(index))return;
                        safe->mix(lane).names[size_t(index)]=std::move(text);
                        safe->markDirty();safe->refreshInspector();
                    });
                return;
            }
            auto& current=safe->mix(lane);
            current.fx[size_t(index)]=current.presentFx[size_t(index)]=false;
            if(lane>=0){std::erase(safe->project.channels[size_t(lane)].insertOrder,index);safe->changed();}
            safe->mixChanged(lane);safe->refreshInspector();
        });
}

std::vector<int> inspectorEffectOrder(int lane) {
    if(lane>=0)return orderedInserts(project.channels[size_t(lane)]);
    std::vector<int> order;
    for(int id:mix(lane).order)if(mix(lane).hasEffect(id))order.push_back(id);
    return order;
}
void reorderInspectorInsert(int lane,int index,int to) {
    auto order=inspectorEffectOrder(lane);
    if(!isPositiveAndBelow(index,int(order.size())) || !isPositiveAndBelow(to,int(order.size())) || index==to)return;
    const int id=order[size_t(index)];
    order.erase(order.begin()+index);
    order.insert(order.begin()+to,id);
    if(lane>=0){
        if(project.channels[size_t(lane)].locked || patternData().frozenAudio[size_t(lane)])return;
        project.channels[size_t(lane)].insertOrder=std::move(order);
        changed();
    }else{
        auto next=order.begin();
        auto& settings=mix(lane);
        for(int& slot:settings.order)if(settings.hasEffect(slot))slot=*next++;
        mixChanged(lane);
    }
    refreshInspector();
}
void dragInspectorInsert(int lane,int from,int count,Point<int> screen,bool finish) {
    if(lane!=inspectorTarget() || (lane>=0 && trackIsLocked()))return;
    const auto at=inspector.getLocalPoint(nullptr,screen);
    int boundary=0;
    for(;boundary<count;++boundary)if(at.y<inspectorInsertRows[size_t(boundary)].getBounds().getCentreY())break;
    for(int i=0;i<count;++i){
        auto& row=inspectorInsertRows[size_t(i)];
        const bool before=!finish && i==boundary,after=!finish && boundary==count && i==count-1;
        if(row.insertBefore!=before || row.insertAfter!=after){
            row.insertBefore=before;row.insertAfter=after;row.repaint();
        }
    }
    if(finish && inspector.getLocalBounds().expanded(8,4).contains(at))
        reorderInspectorInsert(lane,from,boundary-(boundary>from?1:0));
}
int placeInspectorInserts(Rectangle<int> area,bool expanded) {
    const int lane=inspectorTarget();
    const auto order=inspectorEffectOrder(lane);
    const int count=int(order.size());
    for(int i=0;i<count;++i){
        const int id=order[size_t(i)];
        auto& row=inspectorInsertRows[size_t(i)];
        if(id>=fxCount && lane>=0){
            const auto& channel=project.channels[size_t(lane)];
            const int index=id-fxCount;
            const auto& fx=channel.externalEffects[size_t(index)];
            row.display(i+1,fx.name.isNotEmpty()?fx.name:fx.description.name,!fx.bypassed);
            row.open=[this,lane,index]{showPlugin(lane,index);};
            row.toggle=[this,lane,index]{
                auto& channel=project.channels[size_t(lane)];
                if(channel.locked || patternData().frozenAudio[size_t(lane)] || !isPositiveAndBelow(index,int(channel.externalEffects.size())))return;
                channel.externalEffects[size_t(index)].bypassed=!channel.externalEffects[size_t(index)].bypassed;
                changed();refreshInspector();
            };
            row.menu=[this,lane,index](Point<int> at){externalEffectMenu(lane,index,at);};
        }else{
            const auto& name=mix(lane).names[size_t(id)];
            row.display(i+1,name.isNotEmpty()?name:effectNames[size_t(id)],mix(lane).fx[size_t(id)]);
            row.open=[this,id]{effectDialog(Effect(id));};
            row.toggle=[this,lane,id]{toggleBuiltInEffect(lane,id);};
            row.menu=[this,lane,id](Point<int> at){builtInInsertMenu(lane,id,at);};
        }
        row.insertBefore=row.insertAfter=false;
        row.reorder=[this,lane,i,count](Point<int> at,bool finish){dragInspectorInsert(lane,i,count,at,finish);};
    }
    for(size_t i=0;i<inspectorInsertRows.size();++i){
        auto& row=inspectorInsertRows[i];
        const bool visible=expanded && int(i)<count;
        row.setVisible(visible);
        if(visible)row.setBounds(area.removeFromTop(34).withTrimmedBottom(5));
    }
    inspectorEffects.summary=String(count)+(count==1?" insert":" inserts");
    inspectorEffects.repaint();
    return area.getY();
}

void placeInspector() {
    const int w=std::max(160,inspectorView.getWidth()-inspectorView.getScrollBarThickness());
    const bool active=track>=0;
    auto columns=Rectangle<int>(13,8,w-26,0);
    const auto row=[&](int y,int height){return Rectangle<int>(columns.getX(),y,columns.getWidth(),height);};
    trackBadge.setBounds(row(7,22));
    auto title=row(31,25);
    inspectorCopy.setBounds(title.removeFromRight(26));
    inspectorCopy.setVisible(active);
    const int nameSize=std::min(title.getWidth()-26,
        GlyphArrangement::getStringWidthInt(inspectorTitle.getFont(),inspectorTitle.getText())+7);
    inspectorTitle.setBounds(title.removeFromLeft(nameSize));
    trackNameButton.setBounds(title.removeFromLeft(24));

    inspector.sourceCard=active?row(66,50):Rectangle<int>{};
    auto source=inspector.sourceCard.reduced(9,6);
    auto slotButtons=source.removeFromRight(66);
    sampleButton.setBounds(slotButtons.removeFromLeft(31).withSizeKeepingCentre(30,30));
    slotButtons.removeFromLeft(4);
    patchButton.setBounds(slotButtons.withSizeKeepingCentre(30,30));
    source.removeFromRight(6);
    sourceName.setBounds(source.removeFromTop(21));sourceTitle.setBounds(source);
    trackNameButton.setVisible(inspectorTarget()!=-1);
    for(auto* item:std::array<Component*,4>{&sampleButton,&patchButton,&sourceName,&sourceTitle})
        item->setVisible(active);

    const bool master=inspectorTarget()==-1;
    const bool groupSelected=inspectorGroup>0;
    auto mixArea=row(active?120:70,master?306:234);
    auto leftColumn=mixArea.removeFromLeft(mixArea.getWidth()*(master?43:57)/100);
    auto knobs=leftColumn.removeFromTop(88);
    auto layoutKnob=[&](Slider& slider,Label& label,Rectangle<int> area){
        label.setBounds(area.removeFromTop(18));
        slider.setTextBoxStyle(Slider::TextBoxBelow,false,jmin(64,area.getWidth()-5),20);
        slider.setBounds(area.reduced(2,0));
    };
    auto panCell=knobs.removeFromLeft(knobs.getWidth()/2);
    layoutKnob(pan,panLabel,panCell);
    layoutKnob(width,widthLabel,knobs);
    if(master){
        inspectorMeter.setBounds(mixArea.reduced(4,7));
        gain.setBounds(leftColumn.withTrimmedTop(13).withTrimmedBottom(9));
    }
    leftColumn.removeFromTop(12);
    auto toggles=leftColumn.removeFromTop(25);
    const int groupWidth=jmin(toggles.getWidth(),112);
    auto group=toggles.withSizeKeepingCentre(groupWidth,toggles.getHeight());
    constexpr int gap=3;
    const int buttonWidth=(groupWidth-gap*3)/4;
    for(auto* control:{&inspectorMute,&inspectorSolo,&inspectorMonitor,&inspectorArm}){
        control->setBounds(group.removeFromLeft(buttonWidth));
        group.removeFromLeft(gap);
        control->setVisible(active || (control==&inspectorMute && !master) || (control==&inspectorSolo && groupSelected));
    }
    leftColumn.removeFromTop(11);
    sendLabel.setBounds(leftColumn.removeFromTop(19).reduced(3,0));
    inspectorSend.setBounds(leftColumn.removeFromTop(26).withTrimmedRight(5));
    sendAmount.setBounds(leftColumn.removeFromTop(29).withTrimmedRight(5));
    for(auto* control:std::array<Component*,3>{&sendLabel,&inspectorSend,&sendAmount})control->setVisible(active);
    panLabel.setJustificationType(Justification::centred);widthLabel.setJustificationType(Justification::centred);
    if(!master){
        auto meters=mixArea.removeFromRight(22).withTrimmedTop(30).withTrimmedBottom(8);
        inspectorMeter.setBounds(meters);mixArea.removeFromRight(4);gain.setBounds(mixArea);
    }

    int next=mixArea.getBottom()+14;
    for(auto* c:std::array<Component*,4>{&inspectorInput,&inspectorOutput,&routeInLabel,&routeOutLabel})
        c->setVisible(active);
    if(active){
        auto input=row(next,28),output=row(next+33,28);
        routeInLabel.setBounds(input.removeFromLeft(26));routeOutLabel.setBounds(output.removeFromLeft(26));
        inspectorInput.setBounds(input);inspectorOutput.setBounds(output);
        next+=77;
    }
    auto effectHeader=row(next,32);
    addModule.setBounds(effectHeader.removeFromRight(27).reduced(1,1));
    inspectorEffects.setBounds(effectHeader.withTrimmedRight(4));
    inspectorEffects.setToggleState(effectsOpen,dontSendNotification);
    next=placeInspectorInserts(row(next+39,(fxCount+maxExternalEffects)*34),effectsOpen);
    inspector.setSize(w,std::max(inspectorView.getHeight(),next+7));
    inspector.repaint();
}

void refreshInspector() {
    const bool master=inspectorTarget()==-1;
    const auto* group=project.groupById(inspectorGroup);
    const auto* bus=isPositiveAndBelow(inspectorReturn,int(project.returns.size()))?&project.returns[size_t(inspectorReturn)]:nullptr;
    const auto& activeMix=mix(inspectorTarget());
    trackBadge.setText(master?"MASTER OUTPUT / dBFS":group?"GROUP BUS":bus?"SEND RETURN":"TRACK "+String(track+1).paddedLeft('0',2),dontSendNotification);
    trackBadge.setColour(Label::textColourId,track<0?mint:laneTrack().tint?Colour(laneTrack().tint):subtle);
    inspectorTitle.setText(master?"Master":group?group->name:bus?bus->name:laneTrack().name,dontSendNotification);
    masterButton.setToggleState(master,dontSendNotification);
    sendChannelsButton.setButtonText("Sends  "+String(project.returns.size())+" / "+String(maxSends)+"  ▾");
    sendChannelsButton.setToggleState(bus!=nullptr,dontSendNotification);
    inspectorMeter.display(master,meterFloor,peakLabels);
    gain.setValue(activeMix.gain,dontSendNotification);
    pan.setValue(activeMix.pan,dontSendNotification);
    width.setValue(activeMix.width,dontSendNotification);
    inspector.sourceColour=Colour(0xff292a2d);
    if(group || bus){
        inspectorMute.setToggleState(group?group->mute:bus->mute,dontSendNotification);
        inspectorSolo.setToggleState(group && group->solo,dontSendNotification);
    }
    if(track>=0){
        const auto& channel=laneTrack();
        const bool native=isPocketSynth(channel.sound);
        const bool live=native || (channel.sound==Sound::plug && engine.instance(track));
        if(live && !channel.instrumentBypassed && !channel.deactivated)inspector.sourceColour=Colour(0xff1f4926);
        const auto label=channel.sound==Sound::empty && patternData().recordings[track]?patternData().recordings[track]->name:channel.sampleLane?(channel.sample?channel.sample->name:String("No sample"))
            :channel.sound==Sound::plug?(channel.plugin.name.isNotEmpty()?channel.plugin.name:String("VST3 instrument"))
            :native?String("Pocket Synth"):soundNames()[int(channel.sound)];
        sourceName.setText(label,dontSendNotification);
        sourceTitle.setText(channel.sound==Sound::empty && patternData().recordings[track]?"Pattern audio":channel.sampleLane?(channel.sample && channel.sample->edit.loop?"Sample / Sustain":channel.gate?"Sample / Gate":"Sample / One-shot")
            :native?soundNames()[int(channel.sound)]:channel.sound==Sound::plug && !live?"Instrument / Unavailable":"Instrument",dontSendNotification);
        sampleButton.setEnabled(channel.sound==Sound::plug || channel.sound==Sound::drumRack || channel.sampleLane || live || patternData().recordings[track] || channel.recordAudio);
        patchButton.setEnabled(!trackIsLocked() && recLane!=track);
        patchButton.setButtonText(channel.sound==Sound::empty?"Add":"Load VST3");
        patchButton.setTooltip(channel.sound==Sound::empty?"Add instrument":"Replace or remove this instrument or sample");
        if(channel.sound==Sound::plug && channel.instrumentBypassed)sourceTitle.setText("Instrument off",dontSendNotification);
        const bool editable=!trackIsLocked() && recLane<0;
        inspectorMonitor.setEnabled(recLane<0 || recLane==track);
        const bool recordingAudio=recLane==track && recIsAudio;
        inspectorMonitor.setToggleState(recordingAudio?(engine.inputMonitoring.load() || (channel.recordAudio && channel.audioMonitor)):
                                        channel.recordAudio?channel.audioMonitor:channel.midiMonitor,dontSendNotification);
        inspectorMonitor.setTooltip((recordingAudio || channel.recordAudio)?"Monitor audio input":"Monitor MIDI input");
        inspectorArm.setEnabled(editable);
        inspectorArm.setToggleState(channel.recordLane || recLane==track,dontSendNotification);
        inspectorArm.setTooltip(channel.recordLane?"Disarm track":"Arm track for recording");
        inspectorMute.setToggleState(channel.mute,dontSendNotification);
        inspectorSolo.setToggleState(channel.solo,dontSendNotification);
        refreshInspectorRouting();
        refreshTrackSends();
    }
    if(pocketSynth && synthEditorLane==track && track>=0)pocketSynth->setMix(laneTrack().mix);
    root.setVisible(false);scale.setVisible(false);
    placeInspector();refreshFxPanel();rebuildParameterCatalog();updatePluginPower();
}
