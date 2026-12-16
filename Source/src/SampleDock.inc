SampleDock sampleDock;
AudioTakeLane audioTakeLane;
Viewport audioTakeView;
std::shared_ptr<Sample> draggedAudio;
int audioDragLane=-1,audioDragPattern=-1;
bool audioOnlyEditor() {
    const int lane=currentLane();
    return (recIsAudio && recLane==lane) ||
        (sampleDockWanted && showTake && (patternData().recordings[lane]!=nullptr || !patternData().audioTakes[lane].empty()));
}
void chooseAudioRange(int take,int start,int end) {
    const int lane=currentLane();
    auto& data=patternData();
    if(track<0 || recLane>=0 || trackIsLocked() || !isPositiveAndBelow(take,int(data.audioTakes[lane].size())))return;
    const auto& candidate=data.audioTakes[lane][size_t(take)];
    if(start==0 && end==data.length()){
        commitAudio(candidate,true,false);
        return;
    }
    const double secondsPerTick=60./(data.tempo(project.bpm)*ppq);
    const auto from=start*secondsPerTick,to=end*secondsPerTick;
    const auto selection=excerptFrom(candidate,from,to);
    const auto next=editRecordedRange(data.recordings[lane],from,to,selection,data.length()*secondsPerTick);
    if(!next){setStatus("The comp exceeds the audio size limit.");return;}
    commitAudio(*next,true,false);
}

TextButton sampleDockButton,sliceTool;
bool sampleDockWanted=false,showTake=false,recIsAudio=false;
int recStartTick=0;
int dockLane=-1,dockPattern=-1;

void discardSamplerHistory(int lane) {
    std::erase_if(history,[lane](const Edit& edit){return edit.track==lane && edit.sampleEdit && !edit.recorded;});
    future.clear();updateUndo();
}
void resetSampleDock() {
    dockLane=currentLane();dockPattern=pattern;
    const auto& channel=laneTrack();
    showTake=bool(patternData().recordings[currentLane()]) || !patternData().audioTakes[currentLane()].empty() ||
        (recLane==currentLane() && recIsAudio);
    sampleDockWanted=showTake || channel.sampleLane || channel.recordAudio;
    if(engine.editorPreview)engine.previewSample({});
}
void refreshSampleDock() {
    const int lane=currentLane();
    if(dockLane!=lane || dockPattern!=pattern)resetSampleDock();
    const bool live=recLane==lane && recIsAudio;
    const auto take=patternData().recordings[lane];
    const bool hasRecorded=bool(take) || !patternData().audioTakes[lane].empty();
    if(!live && (!hasRecorded || !laneTrack().sample || !laneTrack().sampleLane))showTake=hasRecorded;
    if(audioOnlyEditor()){
        audioTakeLane.bind(patternData(),lane,project.bpm,live,track>=0 && !trackIsLocked());
        audioTakeLane.setSize(std::max(1,audioTakeView.getWidth()-audioTakeView.getScrollBarThickness()),
                              jmax(audioTakeView.getHeight(),audioTakeLane.preferredHeight()));
    }
    sampleDock.bind(laneTrack().sampleLane?laneTrack().sample:nullptr,take,live || showTake,
                    track>=0 && !trackIsLocked() && recLane<0,live,laneTrack().gate);
    sampleDockButton.setToggleState(sampleDockWanted,dontSendNotification);
    if(sampleDock.isVisible()!=(!matrixShown && sampleDockWanted) ||
       audioTakeView.isVisible()!=(!matrixShown && audioOnlyEditor()))resized();
}
void selectDock(bool active) {
    sampleDockWanted=active;
    if(!active && engine.editorPreview)engine.previewSample({});
    sampleDockButton.setToggleState(active,dontSendNotification);
    roll.clearEnvelopeSelection();
    refreshSampleDock();resized();roll.repaint();
}
void commitAudio(std::shared_ptr<Sample> audio,bool take,bool gated) {
    const int lane=currentLane();
    auto& target=take?patternData().recordings[lane]:laneTrack().sample;
    if(target==audio)return;
    Edit edit{pattern,lane,{},{}};
    edit.sampleEdit=true;edit.recorded=take;
    edit.audioBefore=target;edit.audioAfter=audio;
    edit.gateBefore=laneTrack().gate;edit.gateAfter=take?laneTrack().gate:gated;
    laneTrack().gate=edit.gateAfter;
    target=std::move(audio);
    history.push_back(std::move(edit));if(history.size()>90)history.pop_front();
    future.clear();updateUndo();
    if(engine.editorPreview)engine.previewSample({});
    changed();refreshSampleDock();refreshInspector();
}
void initSampleDock() {
    addChildComponent(sampleDock);
    addChildComponent(audioTakeView);
    audioTakeView.setViewedComponent(&audioTakeLane,false);
    audioTakeView.setScrollBarsShown(true,false);
    audioTakeLane.addKeyListener(this);
    audioTakeLane.choose=[this](int take,int start,int end){chooseAudioRange(take,start,end);};
    audioTakeLane.seek=[this](int tick){if(recLane<0)seekTransport(jlimit(0,patternData().length()-1,tick));loopFocus=true;};
    audioTakeLane.preview=[this](int take){
        const int lane=currentLane();
        const auto& sources=patternData().audioTakes[lane];
        if(!isPositiveAndBelow(take,int(sources.size())))return;
        const auto source=sources[size_t(take)];
        PopupMenu menu;
        menu.addItem(1,"Preview");
        menu.addItem(2,"Use whole take",!trackIsLocked());
        menu.addItem(3,"Rename take...",!trackIsLocked());
        menu.addItem(4,"Delete take...",!trackIsLocked());
        popup(menu,audioTakeLane,[this,source,lane,take,p=pattern,revision=trackRevision](int choice){
            const auto current=[this,source,lane,take,p,revision]{
                if(revision!=trackRevision || p!=pattern || lane!=track || recLane>=0 || trackIsLocked())return false;
                const auto& takes=patternData().audioTakes[lane];
                return isPositiveAndBelow(take,int(takes.size())) && takes[size_t(take)]==source;
            };
            if(!current())return;
            if(choice==1)engine.previewSample(source,0,0,-1,true);
            if(choice==2)chooseAudioRange(take,0,patternData().length());
            if(choice==3)editText("Rename recording take",source->name,[this,source,lane,take,current](String name){
                if(!current() || name.trim().isEmpty())return;
                auto renamed=source->edited(source->edit);
                renamed->name=name.trim().substring(0,80);
                patternData().audioTakes[lane][size_t(take)]=std::move(renamed);
                markDirty();refreshSampleDock();
            });
            if(choice==4)confirm("Delete take","Remove this source take from the lane? The current Comp is kept.",
                "Delete",[this,lane,take,current]{
                    if(!current())return;
                    auto& takes=patternData().audioTakes[lane];
                    takes.erase(takes.begin()+take);
                    markDirty();refreshSampleDock();
                });
        });
    };
    audioTakeLane.dragAudio=[this](const MouseEvent&){
        if(isDragAndDropActive() || recLane>=0)return;
        audioDragLane=currentLane();audioDragPattern=pattern;
        draggedAudio=patternData().recordings[audioDragLane];
        if(draggedAudio)startDragging("PocketRecordedTake",&audioTakeLane);
    };
    button(*this,sampleDockButton,"Wave editor",[this]{selectDock(!sampleDockWanted);},
           "Switch between Sample Editor and Parameter");
    sampleDock.switchSource=[this](bool take){
        showTake=take;
        if(engine.editorPreview)engine.previewSample({});
        refreshSampleDock();resized();
    };
    sampleDock.changed=[this](std::shared_ptr<Sample> original,SampleEdit edit,bool take,bool gate){
        if(track<0 || recLane>=0 || trackIsLocked() || original!=(take?patternData().recordings[track]:laneTrack().sample))return;
        auto before=original->edit;before.clamp(original->audio.getNumSamples());
        if(before==edit && (take || gate==laneTrack().gate)){refreshSampleDock();return;}
        commitAudio(original->edited(edit),take,gate);
    };
    sampleDock.listen=[this](int frame){
        const auto item=showTake?patternData().recordings[currentLane()]:laneTrack().sample;
        if(!item || recLane>=0)return;
        if(!engine.devices.getCurrentAudioDevice()){setStatus("Choose an output in Settings > Audio.");return;}
        const SamplePlayback reader(*item);
        int cursor=frame<0?0:jlimit(0,reader.length-1,frame-reader.start);
        if(reader.reverse && frame>=0)cursor=reader.length-1-cursor;
        poolQueued=false;engine.previewSample(item,0,0,cursor,true);
    };
    sampleDock.stopPreview=[this]{if(recLane>=0)finishRecording();else engine.previewSample({});};
    sampleDock.recordAudio=[this]{
        if(recLane>=0){finishRecording();return;}
        if(track>=0)startRecording(track,true);
    };
}
void startRecording(int t,bool audio) {
    if(recLane>=0 || !isPositiveAndBelow(t,project.count))return;
    if(project.channels[t].locked || patternData().frozenAudio[t]){setStatus("Unlock or unfreeze this track to record.");return;}
    if(project.channels[t].deactivated || patternData().deactivated){setStatus("Activate this track and pattern before recording.");return;}
   #if JUCE_MAC
    if(audio && !RuntimePermissions::isGranted(RuntimePermissions::recordAudio)){
        RuntimePermissions::request(RuntimePermissions::recordAudio,[self=Component::SafePointer<Workstation>(this),t,p=pattern,revision=trackRevision](bool granted){
            if(!self || self->pattern!=p || self->trackRevision!=revision)return;
            if(granted)self->startRecording(t,true);
            else self->setStatus("Allow microphone access in System Settings to record audio.");
        });
        return;
    }
   #endif
    auto begin=[this,t,audio,p=pattern,revision=trackRevision]{
        if(p!=pattern || revision!=trackRevision || recLane>=0 || !isPositiveAndBelow(t,project.count))return;
        const int first=jlimit(0,patternData().length()-1,localPlayhead());
        closePianoGenerator();selectTrack(t);song=false;
        poolQueued=false;engine.previewSample({});engine.stop();
        engine.sync(project,pattern,false,true);
        const auto error=engine.startTake(t,audio,computerKeys,first);
        if(error.isNotEmpty()){setStatus(error);return;}
        recStartTick=first;recIsAudio=audio;recPattern=pattern;recLane=trackList.recording=t;
        roll.recordingPreview.clear();
        if(!audio && audioOnlyEditor()){
            showTake=false;sampleDockWanted=laneTrack().sampleLane;
        }
        if(audio){showTake=true;sampleDockWanted=true;}
        if(matrixShown)showMatrix(false);
        refreshTakes();refreshInspector();trackList.repaint();updateTransport();
        setStatus("Recording "+project.channels[t].name+" / press Stop to keep take");
    };
    if(audio && patternData().audioTakes[t].size()>=Pattern::maxAudioTakes){
        setStatus("This pattern has 16 takes on this track. Duplicate the pattern to continue recording.");
        return;
    }
    begin();
}
