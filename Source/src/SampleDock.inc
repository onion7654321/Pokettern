SampleDock sampleDock;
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
    showTake=bool(patternData().recordings[currentLane()]) ||
        (recLane==currentLane() && recIsAudio);
    sampleDockWanted=showTake || channel.sampleLane || channel.recordAudio;
    if(engine.editorPreview)engine.previewSample({});
}
void refreshSampleDock() {
    const int lane=currentLane();
    if(dockLane!=lane || dockPattern!=pattern)resetSampleDock();
    const bool live=recLane==lane && recIsAudio;
    const auto take=patternData().recordings[lane];
    const bool hasRecorded=bool(take);
    if(!live && (!hasRecorded || !laneTrack().sample || !laneTrack().sampleLane))showTake=hasRecorded;
    sampleDock.bind(laneTrack().sampleLane?laneTrack().sample:nullptr,take,live || showTake,
                    track>=0 && !trackIsLocked() && recLane<0,live,laneTrack().gate);
    sampleDockButton.setToggleState(sampleDockWanted,dontSendNotification);
    if(sampleDock.isVisible()!=(!matrixShown && sampleDockWanted))resized();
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
        if(!audio && showTake){
            showTake=false;sampleDockWanted=laneTrack().sampleLane;
        }
        if(audio){showTake=true;sampleDockWanted=true;}
        if(matrixShown)showMatrix(false);
        refreshTakes();refreshInspector();trackList.repaint();updateTransport();
        setStatus("Recording "+project.channels[t].name+" / press Stop to keep take");
    };
    begin();
}
