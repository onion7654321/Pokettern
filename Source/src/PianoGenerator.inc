std::unique_ptr<PianoGeneratorPanel> pianoGenerator;
struct PianoGeneratorDestination {
    unsigned revision=0;
    int pattern=-1,lane=-1,idea=-1;
    bool operator==(const PianoGeneratorDestination&) const=default;
};
PianoGeneratorDestination generatorDestination;
std::optional<Notes> generatorPlayback;

void syncGeneratorPlayback() {
    if(generatorPlayback && generatorMatches(generatorDestination)){
        auto audition=project;
        audition.patterns[size_t(pattern)].lanes[size_t(track)]=*generatorPlayback;
        engine.sync(audition,pattern,song,false);
    }else engine.sync(project,pattern,song,false);
}
void setGeneratorPlayback(const Notes* draft) {
    if(!draft && !generatorPlayback)return;
    if(draft && generatorPlayback && *draft==*generatorPlayback)return;
    if(draft)generatorPlayback=*draft;else generatorPlayback.reset();
    syncGeneratorPlayback();
}

PianoGeneratorDestination currentGeneratorDestination() {
    return {trackRevision,pattern,track,track>=0?patternData().takes[size_t(track)].selected:-1};
}
bool generatorAvailable() {
    return track>=0 && recLane<0 && !trackIsLocked();
}
bool generatorMatches(PianoGeneratorDestination destination) {
    return generatorAvailable() && !matrixShown && destination==currentGeneratorDestination();
}
void placePianoGenerator() {
    if(!pianoGenerator)return;
    const int height=jmin(pianoGenerator->preferredHeight(),jmax(120,getHeight()-70));
    const int width=PianoGeneratorPanel::panelWidth;
    const auto at=pianoGenerator->wasMoved()?pianoGenerator->getPosition():Point<int>{(getWidth()-width)/2,(getHeight()-height)/2};
    pianoGenerator->setBounds(jlimit(0,jmax(0,getWidth()-width),at.x),
        jlimit(0,jmax(0,getHeight()-height),at.y),width,height);
}
void closePianoGenerator() {
    if(!pianoGenerator)return;
    roll.showGeneratorPreview(nullptr);
    setGeneratorPlayback(nullptr);
    pianoGenerator.reset();
}
void openPianoGenerator(PianoTool tool) {
    if(!generatorAvailable()){
        setStatus("Select an editable track to use Generator.");
        return;
    }
    closePianoGenerator();
    if(matrixShown)showMatrix(false);
    const auto destination=currentGeneratorDestination();
    generatorDestination=destination;
    const auto selected=roll.selectedNotes();
    const auto& pattern=patternData();
    const auto original=pattern.lanes[size_t(track)];
    const int playhead=engine.pattern()==destination.pattern && engine.tick()>=0?engine.tick():marker;
    pianoGenerator=std::make_unique<PianoGeneratorPanel>(
        tool,laneTrack().name,pattern.tonic,pattern.mode,!selected.empty(),
        [this,destination,tool,selected,playhead](const PianoToolOptions& options){
            if(!generatorMatches(destination))return PianoToolDraft{};
            auto& current=patternData();
            return makePianoToolDraft(tool,options,{current,selected,destination.lane,playhead,current.tempo(project.bpm)});
        });
    const auto self=Component::SafePointer<Workstation>(this);
    const auto panel=Component::SafePointer<PianoGeneratorPanel>(pianoGenerator.get());
    pianoGenerator->onPreview=[this](const Notes* notes){roll.showGeneratorPreview(notes);setGeneratorPlayback(notes);};
    pianoGenerator->onListen=[this]{
        if(!generatorPlayback){setStatus("Adjust the tool to generate a preview.");return;}
        if(engine.playing()){engine.pause();updateTransport();return;}
        if(!song){
            int start=patternData().length()-1;
            for(const auto& note:*generatorPlayback)if(!note.muted)start=std::min(start,note.tick);
            engine.seek(start);
        }
        togglePlay();
    };
    pianoGenerator->onClose=[self,panel]{
        MessageManager::callAsync([self,panel]{
            if(!self || !panel || self->pianoGenerator.get()!=panel.getComponent())return;
            self->closePianoGenerator();
            if(self->roll.isShowing())self->roll.grabKeyboardFocus();
        });
    };
    pianoGenerator->onApply=[self,panel,destination,original](Notes draft){
        MessageManager::callAsync([self,panel,destination,original,draft=std::move(draft)]() mutable{
            if(!self || !panel || self->pianoGenerator.get()!=panel.getComponent() || !self->generatorMatches(destination))return;
            auto& target=self->patternData().lanes[size_t(destination.lane)];
            if(target!=original){
                self->closePianoGenerator();
                self->setStatus("The idea changed. Reopen Generator to preview it again.");
                return;
            }
            self->closePianoGenerator();
            auto before=std::move(target);
            target=std::move(draft);
            self->roll.deselect();
            self->commitNotes(std::move(before));
            self->refreshRoll(false);
            self->roll.fitHeight();
            self->roll.grabKeyboardFocus();
            self->setStatus("Generator applied to "+self->laneTrack().name+".");
        });
    };
    addAndMakeVisible(*pianoGenerator);
    placePianoGenerator();
    pianoGenerator->refreshDraft();
    pianoGenerator->grabKeyboardFocus();
}
