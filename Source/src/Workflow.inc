ComboBox takeBox;
ToolButton showRollMenu;
TextButton takeMove,addMarkerButton,freezeBtn,quickExport,quickImport,notePreview;
ToolButton snapButton;
bool keyFollowing=true;
int recordQuantize=0,recordOffset=0;
bool recordOverdub=true,showQuickAction=true,peakLabels=true;
TextButton settingsButton;

LoopRegion& viewLoopRegion() {return matrixShown?patternData().overviewLoop:patternData().loop;}
bool& viewLoopEnabled() {return matrixShown?patternData().overviewLoopEnabled:patternData().rollLoopEnabled;}
std::optional<int> patternTransportStart() const {
    if(!song || project.chain.empty())return 0;
    const auto current=transportAddressAt(currentTransportTick());
    if(current.pattern==pattern)return current.start;
    int start=0;
    for(int id:project.chain){
        if(id==pattern)return start;
        start+=project.patterns[size_t(id)].length();
    }
    return {};
}
void applyLoop() {
    auto region=fitLoop(viewLoopRegion(),patternData().length());
    const bool enabled=viewLoopEnabled() && region.valid();
    const auto start=patternTransportStart();
    if(start && region.valid()){region.start+=*start;region.end+=*start;}
    engine.loopEnabled=!song && enabled && start.has_value();
    engine.setLoopRegion(start?region:LoopRegion{});
    loopBtn.setToggleState(enabled,dontSendNotification);
    loopBtn.setTooltip(matrixShown?"Loop Pattern":"Loop Piano Roll");
    matrix.showLoop=patternData().overviewLoopEnabled;
    matrix.repaint();roll.repaint();
}
void enableLoop() {
    auto& pattern=patternData();
    auto& region=viewLoopRegion();
    auto& enabled=viewLoopEnabled();
    enabled=!(enabled && region.valid());
    if(enabled && !region.valid()){
        const int at=localPlayhead();
        const int bar=pattern.barAt(at);
        const int start=pattern.barTick(bar);
        region={start,std::min(pattern.length(),start+pattern.meterForBar(bar).measure())};
    }
    loopFocus=enabled;
    markDirty();applyLoop();
}
void trimPatternMeta() {
    auto& p=patternData();
    const int end=p.length();
    p.loop=fitLoop(p.loop,end);p.overviewLoop=fitLoop(p.overviewLoop,end);
    if(!p.overviewLoop.valid())p.overviewLoopEnabled=false;
    if(!p.loop.valid())p.rollLoopEnabled=false;
    marker=jlimit(0,std::max(0,end-1),marker);
    const auto trim=[end](auto& items){items.erase(items.lower_bound(end),items.end());};
    trim(p.markers);trim(p.scaleChanges);
    for(auto& timeline:p.editorTimelines){trim(timeline.markers);trim(timeline.meters);trim(timeline.scales);}
    const auto trimAutomation=[&](TakeAutomation& automation){
        for(auto& shapes:automation.shapes)trim(shapes);
        for(auto& [key,curve]:automation.fx){trim(curve.points);trim(curve.shapes);}
        for(auto& idea:automation.ideas){trim(idea.curve.points);trim(idea.curve.shapes);}
        for(auto& [target,bank]:automation.parameterTakes)
            for(auto& curve:bank.takes){trim(curve.points);trim(curve.shapes);}
        std::erase_if(automation.fx,[](const auto& item){return item.second.points.empty();});
    };
    for(int lane=0;lane<project.count;++lane){
        trim(p.bends[lane]);trim(p.pans[lane]);trim(p.gains[lane]);trimAutomation(p.automation[lane]);
        for(auto& idea:p.takes[lane].alternatives){
            trim(idea.bends);trim(idea.pan);trim(idea.gain);trimAutomation(idea.automation);
        }
    }
}
bool isMidiTakeTrack() {
    return track>=0 && !project.channels[track].sampleLane;
}

bool trackIsLocked() {
    return track>=0 && (project.channels[track].locked || patternData().frozenAudio[track]!=nullptr);
}

void refreshTakes() {
    const bool enabled=isMidiTakeTrack();
    takeBox.clear(dontSendNotification);
    if(enabled) {
        auto& list=patternData().takes[track];
        int next=0;
        for(int i=0;i<=(int)list.alternatives.size();++i)
            takeBox.addItem(i==list.selected?list.name:list.alternatives[next++].name,i+1);
        takeBox.setSelectedId(list.selected+1,dontSendNotification);
    }else takeBox.setTextWhenNothingSelected("No MIDI ideas");
    const bool edit=enabled && !trackIsLocked() && recLane<0;
    takeBox.setEnabled(edit);
    takeMove.setEnabled(edit && (project.patterns.size()>1 || project.count>1));
    for(auto* b:{&addPattern,&chainLeft,&chainRight})b->setEnabled(edit);
    chainDelete.setEnabled(edit && !patternData().takes[track].alternatives.empty());
    roll.frozen=patternData().frozenAudio[size_t(currentLane())]!=nullptr;
    roll.readOnly=laneTrack().locked || roll.frozen || recLane>=0;
    refreshSampleDock();
    refreshGhostParameter();
}

void refreshGhostParameter() {
    roll.ghostTake.clear();roll.ghostEnvelope={};
    const auto target=roll.envelopeTarget();
    const auto& banks=patternData().automation[size_t(currentLane())].parameterTakes;
    if(roll.ghostParameter)if(const auto bank=banks.find(target);bank!=banks.end()){
        const auto& variants=bank->second.takes;
        const auto other=std::find_if(variants.begin(),variants.end(),[](const auto& curve){return !curve.points.empty();});
        if(other!=variants.end())roll.ghostEnvelope=*other;
    }
    if(roll.ghostParameter && roll.ghostEnvelope.points.empty() && isMidiTakeTrack()){
        const auto& alternatives=patternData().takes[track].alternatives;
        for(const auto& other:alternatives){
            if(target.builtin==0 || target.builtin==5){
                if(other.notes.empty())continue;
                roll.ghostTake=other.notes;
            }else if(target.builtin==4){
                const auto at=other.automation.fx.find(target.fx);
                if(at==other.automation.fx.end() || at->second.points.empty())continue;
                roll.ghostEnvelope=at->second;
            }else if(target.builtin>0 && target.builtin<=3){
                const auto& points=target.builtin==1?other.bends:target.builtin==2?other.pan:other.gain;
                if(points.empty())continue;
                roll.ghostEnvelope={points,other.automation.shapes[size_t(target.builtin-1)],
                                         !other.automation.disabled[size_t(target.builtin-1)]};
            }
            break;
        }
    }
    refreshParameterTakeSelector();
    roll.repaint(roll.parameterBounds());
}

void updateTake() {
    history.clear();future.clear();updateUndo();roll.deselect();
    changed(true);refresh();roll.repaint();
}
void selectTake(int index) {
    if(recLane<0 && isMidiTakeTrack() && !trackIsLocked() && patternData().switchTake(track,index))updateTake();
}
void createTake(bool copy) {
    if(!isMidiTakeTrack() || trackIsLocked() || recLane>=0)return;
    const int p=pattern,t=track;
    const auto revision=trackRevision;
    const auto& pool=patternData().takes[t];
    if(pool.alternatives.size()>=31){setStatus("This track already has 32 ideas in this pattern.");return;}
    const String prior=copy?pool.name+" copy":"Idea "+String(pool.alternatives.size()+2);
    editText(copy?"Duplicate MIDI idea":"Name the new MIDI idea",prior,[this,p,t,revision,copy](String name){
        if(revision!=trackRevision || p!=pattern || t!=track || trackIsLocked() || recLane>=0)return;
        if(!patternData().addTake(t,copy)){setStatus("This track already has 32 ideas in this pattern.");return;}
        patternData().takes[t].name=std::move(name);
        updateTake();
    });
}
void moveMidiDialog() {
    if(!isMidiTakeTrack() || trackIsLocked() || (project.patterns.size()<2 && project.count<2))return;
    StringArray names;
    for(auto& p:project.patterns)names.add(p.name);
    const int sourcePattern=pattern,sourceTrack=track;
    const auto revision=trackRevision;
    const auto selection=roll.selectedNotes();
    showDialog("Move MIDI",std::make_unique<MoveMidiPanel>(names,pattern,track,!selection.empty(),
        [this,sourcePattern,sourceTrack,revision,selection](int p,int t,bool selected,bool clone){
            if(pattern!=sourcePattern || track!=sourceTrack || revision!=trackRevision)return false;
            return moveMidiToPattern(p,t,selected?selection:std::set<size_t>{},clone);
        },[this](int p){
            StringArray result;
            for(int t=0;t<project.count;++t) {
                const auto& lane=project.channels[size_t(t)];
                result.add((p==pattern && t==track) || lane.locked || project.patterns[size_t(p)].frozenAudio[size_t(t)]
                    ?String{}:lane.name);
            }
            return result;
        }));
}
bool moveMidiToPattern(int destination,int target,const std::set<size_t>& selected,bool clone) {
    if(recLane>=0 || !isMidiTakeTrack() || trackIsLocked() || (destination==pattern && target==track)
       || !isPositiveAndBelow(destination,int(project.patterns.size())) || !isPositiveAndBelow(target,project.count))return false;
    auto& source=patternData();
    auto& next=project.patterns[size_t(destination)];
    const auto& channel=project.channels[size_t(target)];
    if(channel.locked || next.frozenAudio[size_t(target)])return false;
    auto take=source.currentTake(track);
    if(!selected.empty()){
        auto notes=std::move(take.notes);
        take.notes.clear();take.bends.clear();take.pan.clear();take.gain.clear();take.automation={};
        for(auto index:selected)if(index<notes.size())take.notes.push_back(notes[index]);
    }
    const auto supportsTarget=[&](const FxParameterKey& key){return hasAutomationPlugin(project.rackAt(destination,target),key.plugin);};
    std::erase_if(take.automation.fx,[&](const auto& item){return !supportsTarget(item.first);});
    if(take.notes.empty() && take.bends.empty() && take.pan.empty() && take.gain.empty() && take.automation.fx.empty()){
        setStatus("There is no MIDI to move.");return false;
    }
    const auto end=next.length();
    const auto outside=[end](const auto& values){return !values.empty() && values.rbegin()->first>=end;};
    if(std::any_of(take.notes.begin(),take.notes.end(),[end](const Note& note){return note.tick+note.length>end;})
        || outside(take.bends) || outside(take.pan) || outside(take.gain)
        || std::any_of(take.automation.fx.begin(),take.automation.fx.end(),[&](const auto& item){return outside(item.second.points);})){
        setStatus("Destination pattern is too short. Increase its bars first.");return false;
    }
    auto targetTake=next.currentTake(target);
    const bool targetHasData=!targetTake.notes.empty() || !targetTake.bends.empty() || !targetTake.pan.empty()
        || !targetTake.gain.empty() || !targetTake.automation.fx.empty();
    if(targetHasData && !next.addTake(target,false)){
        setStatus("Destination has reached its take limit.");return false;
    }
    if(!clone && selected.empty()){
        source.lanes[track].clear();source.bends[track].clear();source.pans[track].clear();source.gains[track].clear();
        source.automation[track].shapes={};
        std::erase_if(source.automation[track].fx,[&](const auto& item){return supportsTarget(item.first);});
    }else if(!clone){
        auto& notes=source.lanes[track];
        for(auto it=selected.rbegin();it!=selected.rend();++it)if(*it<notes.size())notes.erase(notes.begin()+*it);
    }
    next.lanes[target]=std::move(take.notes);next.bends[target]=std::move(take.bends);
    next.pans[target]=std::move(take.pan);next.gains[target]=std::move(take.gain);
    next.automation[target]=std::move(take.automation);
    selectPattern(destination);selectTrack(target);updateTake();
    setStatus(String(clone?"MIDI copied to ":"MIDI moved to ")+next.name+" / "+channel.name);
    return true;
}

void recordOptions(int t) {
    if(t<0)return;
    auto& lane=project.channels[t];
    PopupMenu menu;
    menu.addItem(1,"MIDI input",true,!lane.recordAudio);
    menu.addItem(2,"Audio input",true,lane.recordAudio);
    menu.addItem(3,"Record now",lane.recordLane && !lane.locked);
    menu.addItem(4,"Arm for recording",!lane.locked,lane.recordLane);
    menu.addItem(5,"Audio input / output settings...");
    menu.addItem(6,"MIDI device settings...");
    menu.addItem(7,"Track output routing...");
    popup(menu,recordBtn,[this,t](int i){
        if(i==3)trackList.record(t);
        else if(i==4)trackList.arm(t);
        else if(i==5)audioSettings();
        else if(i==6)openSettings(2);
        else if(i==7)trackRouting(t);
        else if(recLane<0){selectTrack(t);selectInspectorInput(i);}
    });
}

void takeCommands(PopupMenu& parent) {
    PopupMenu m;
    m.addItem(210,"New MIDI idea...");m.addItem(211,"Duplicate idea...");m.addItem(212,"Rename idea...");
    m.addItem(213,"Delete idea");m.addItem(214,"Next idea");m.addItem(215,"Previous idea");
    parent.addSubMenu("Idea Pool",m,isMidiTakeTrack() && !trackIsLocked());
}

void runTakeCommand(int id) {
    if(!isMidiTakeTrack() || trackIsLocked())return;
    auto& list=patternData().takes[track];
    if(id==10 || id==11)createTake(id==11);
    if(id==12){
        const int p=pattern,l=track,sel=list.selected;
        editText("Rename idea...",list.name,[this,p,l,sel](String name){
            if(p==pattern && l==track && patternData().takes[l].selected==sel){
                patternData().takes[l].name=name;markDirty();refreshTakes();
            }
        });
    }
    if(id==13 && !list.alternatives.empty()){
        const int p=pattern,l=track,idea=list.selected;
        const auto revision=trackRevision;
        confirm("Delete idea","Delete "+list.name+" from this track and pattern?","Delete",[this,p,l,idea,revision]{
            if(revision==trackRevision && p==pattern && l==track && isMidiTakeTrack() && !trackIsLocked()
                && patternData().takes[l].selected==idea && patternData().eraseTake(l))updateTake();
        });
    }
    if(id==14)selectTake(std::min((int)list.alternatives.size(),list.selected+1));
    if(id==15)selectTake(std::max(0,list.selected-1));
}

void trackMemo(int t) {
    auto* editor=new AlertWindow("Track note",project.channels[t].name,MessageBoxIconType::NoIcon,this);
    editor->setLookAndFeel(&theme);
    editor->addTextEditor("memo",project.channels[t].memo);
    auto* field=editor->getTextEditor("memo");
    field->setMultiLine(true);field->setReturnKeyStartsNewLine(true);field->setInputRestrictions(12000);
    field->setSize(430,165);
    editor->addButton("Save",1);editor->addButton("Cancel",0,KeyPress(KeyPress::escapeKey));
    const auto version=trackRevision;
    editor->enterModalState(true,ModalCallbackFunction::create([this,version,t,safe=Component::SafePointer<AlertWindow>(editor)](int id){
        if(id==1 && safe && version==trackRevision){project.channels[t].memo=safe->getTextEditorContents("memo");markDirty();}
    }),true);
}

void trackRouting(int t) {
    if(!isPositiveAndBelow(t,project.count))return;
    selectTrack(t);sidebarPage=0;inspectorVisible=true;
    resized();refreshInspector();
    const int below=inspectorOutput.getBottom()-inspectorView.getViewHeight();
    if(below>inspectorView.getViewPositionY())inspectorView.setViewPosition(0,below+6);
    savePreferences();
}

std::shared_ptr<Sample> renderTrackToSample(int lane) {
    ensurePatternPlugins(lane);
    TemporaryFile temporary(".wav");
    auto state=project;
    for(int i=0;i<state.count;++i){state.channels[i].solo=false;state.channels[i].mute=i!=lane;}
    state.channels[lane].outputEnabled=true;
    state.master=Mix{};state.master.gain=0;
    auto plan=makePlan(state,pattern,false,false);
    String error;
    engine.stop();
    if(!engine.exportAudio(state,plan,temporary.getFile(),false,error)){
        engine.sync(project,pattern,song,true);applyLoop();setStatus(error);return {};
    }
    engine.sync(project,pattern,song,true);applyLoop();
    auto stream=temporary.getFile().createInputStream();
    auto sample=stream?decodeSample(*stream,project.channels[lane].name+" - "+patternData().name+".wav"):nullptr;
    if(!sample)setStatus("The rendered pattern exceeds the sample size limit.");
    return sample;
}

void freezeTrack(bool convert=false) {
    if(track<0 || recLane>=0 || laneTrack().locked || laneTrack().deactivated)return;
    const int lane=track;
    auto& current=patternData();
    if(!convert && current.frozenAudio[lane]){
        current.frozenAudio[lane].reset();changed(true);refresh();setStatus("Track unfrozen for "+current.name);return;
    }
    if(current.lanes[lane].empty() && !current.recordings[lane]){
        setStatus("This track has nothing to render in the current pattern.");return;
    }
    const auto rendered=renderTrackToSample(lane);
    if(!rendered)return;
    if(convert){
        const auto before=project.count;
        addTrack();
        if(project.count==before)return;
        project.channels[track].name=project.channels[lane].name+" (render)";
        project.channels[track].mix.gain=0;
        project.channels[track].sound=Sound::sample;
        project.channels[track].sampleLane=true;
        current.recordings[track]=rendered;resetSampleDock();
    }else current.frozenAudio[lane]=rendered;
    changed(true);refresh();
    setStatus(convert?"Rendered to a new Sample track.":"Track frozen for "+current.name);
}

void collectProject() {
    choose("Collect project and samples",workingDirectory().getChildFile(baseName()+".zip"),"*.zip",
        FileBrowserComponent::saveMode|FileBrowserComponent::canSelectFiles|FileBrowserComponent::warnAboutOverwriting,
        [this](File target){
            if(recLane>=0)finishRecording();
            engine.snapshotPlugins(project);
            TemporaryFile packed(".pocket");
            if(!writeProject(project,packed.getFile())){setStatus("Unable to collect the project.");return;}
            ZipFile::Builder archive;
            archive.addFile(packed.getFile(),4,"Project.pocket");
            int index=1;
            std::set<const Sample*> added;
            auto add=[&](const std::shared_ptr<Sample>& sample){
                if(!sample || !added.insert(sample.get()).second)return;
                const bool wave=sample->source.getSize()>=12 && std::memcmp(sample->source.getData(),"RIFF",4)==0;
                auto name=File::createLegalFileName(sample->name);
                if(wave)name=name.upToLastOccurrenceOf(".",false,false)+".wav";
                archive.addEntry(new MemoryInputStream(sample->source,false),0,
                    "Samples/"+String(index++).paddedLeft('0',3)+"-"+name,Time::getCurrentTime());
            };
            for(int i=0;i<project.count;++i){
                add(project.channels[i].sample);
                for(const auto& [key,sample]:project.channels[i].drumPads)add(sample);
            }
            for(const auto& idea:project.patterns)for(const auto& [lane,rack]:idea.racks){
                add(rack.sample);
                for(const auto& [key,sample]:rack.drumPads)add(sample);
            }
            for(const auto& idea:project.patterns)for(int i=0;i<project.count;++i){add(idea.recordings[i]);add(idea.frozenAudio[i]);for(const auto& take:idea.audioTakes[i])add(take);}
            TemporaryFile result(target.withFileExtension("zip"));
            bool success=false;
            {FileOutputStream stream(result.getFile());success=stream.openedOk() && archive.writeToStream(stream,nullptr);}
            setStatus(success && result.overwriteTargetFileWithTemporary()?"Collected project and "+String(added.size())+" samples.":"Unable to write the ZIP.");
        });
}

class StickyMenuChoice final : public PopupMenu::CustomComponent {
public:
    StickyMenuChoice(String title,std::function<bool()> checked,std::function<void()> choose,
                     std::function<bool()> available={})
        :PopupMenu::CustomComponent(false),name(std::move(title)),active(std::move(checked)),
         select(std::move(choose)),enabled(std::move(available)) {
        setTitle(name);
    }
    void getIdealSize(int& width,int& height) override {
        width=GlyphArrangement::getStringWidthInt(ui::font(13),name)+48;height=26;
    }
    void paint(Graphics& g) override {
        const bool available=!enabled || enabled();
        if(available && isItemHighlighted()){g.setColour(ui::accent.withAlpha(.23f));g.fillAll();}
        auto area=getLocalBounds().reduced(6,0);
        auto tick=area.removeFromLeft(19).withSizeKeepingCentre(13,13).toFloat();
        if(active()){
            g.setColour(ui::text);
            Path check;
            check.startNewSubPath(tick.getX()+2,tick.getCentreY());
            check.lineTo(tick.getX()+5,tick.getBottom()-3);
            check.lineTo(tick.getRight()-1,tick.getY()+2);
            g.strokePath(check,PathStrokeType(1.5f));
        }
        g.setColour(available?ui::text:ui::subtle);g.setFont(ui::font(13));
        g.drawText(name,area,Justification::centredLeft,true);
    }
    void mouseDown(const MouseEvent& event) override {
        press=event.mods.isPopupMenu()?Press::sticky:event.mods.isLeftButtonDown()?Press::regular:Press::none;
    }
    void mouseUp(const MouseEvent& event) override {
        const auto click=std::exchange(press,Press::none);
        if(click==Press::none || (enabled && !enabled()) || !getLocalBounds().contains(event.getPosition())
           || event.getDistanceFromDragStart()>12)return;
        if(click==Press::regular){triggerMenuItem();return;}
        MessageManager::callAsync([row=SafePointer<StickyMenuChoice>(this),choose=select]{
            choose();
            if(row)if(auto* item=row->getParentComponent())if(auto* menu=item->getParentComponent())menu->repaint();
        });
    }
private:
    String name;
    std::function<bool()> active;
    std::function<void()> select;
    std::function<bool()> enabled;
    enum class Press { none, regular, sticky };
    Press press=Press::none;
};
void openGhostMenu() {
    PopupMenu menu;
    const int lane=currentLane();
    const auto self=Component::SafePointer<Workstation>(this);
    const auto valid=[self,lane,revision=trackRevision,idea=pattern]{
        return self && self->trackRevision==revision && self->pattern==idea && self->currentLane()==lane;
    };
    const auto toggle=[self,lane,valid](int id){
        if(!valid())return;
        if(id==1)self->snapGhost=!self->snapGhost;
        else if(isPositiveAndBelow(id-10,self->project.count)){
            self->roll.ghostMask[size_t(lane)]^=TrackMask{1}<<(id-10);
            self->snapGhost=true;
        }
        self->roll.setGhost(self->snapGhost);
        self->ghost.setToggleState(self->snapGhost,dontSendNotification);
    };
    const auto add=[&](String label,int id,std::function<bool()> active){
        menu.addCustomItem(id,std::make_unique<StickyMenuChoice>(label,std::move(active),[toggle,id]{toggle(id);}),nullptr,label);
    };
    add("Show ghost notes",1,[self]{return self && self->snapGhost;});
    menu.addSectionHeader("Sources for "+laneTrack().name);
    for(int i=0;i<project.count;++i)if(i!=lane)
        add(project.channels[i].name,10+i,[self,lane,i]{
            return self && (self->roll.ghostMask[size_t(lane)]&(TrackMask{1}<<i))!=0;
        });
    popup(menu,ghost,toggle);
}
void applyScaleChoice(int id) {
    if(id==3)roll.highlight=false;
    else {
        if(highlightRoot<0){highlightRoot=patternData().tonic;highlightScale=patternData().mode;}
        if(id>=80)highlightScale=id-80;else highlightRoot=id-40;
        roll.highlight=true;
    }
    const auto display=highlightRoot<0?MusicalScale{patternData().tonic,patternData().mode}
                                       :MusicalScale{highlightRoot,highlightScale};
    roll.setDisplayScale(display,roll.highlight);
}
void openRollShowMenu() {
    if(roll.displayMode==Roll::Display::staff){
        PopupMenu menu,themes;
        menu.addItem(1,"Show chord and note names",true,roll.staffNames);
        themes.addItem(2,"Dark",true,!roll.staffLight);
        themes.addItem(3,"Light",true,roll.staffLight);
        menu.addSubMenu("Staff theme",themes);
        menu.addItem(4,"Notation colour…");
        popup(menu,showRollMenu,[this](int id){
            if(id==1)roll.staffNames=!roll.staffNames;
            else if(id==2 || id==3)roll.staffLight=id==3;
            else if(id==4){noteColours(true);return;}
            savePreferences();roll.repaint();
        });
        return;
    }
    PopupMenu m,highlights,keys,modes;
    m.addItem(1,"Full key names",true,roll.showNames);m.addItem(2,"Grid",true,roll.showGrid);
    const auto add=[self=Component::SafePointer<Workstation>(this)](PopupMenu& menu,int id,const String& label){
        menu.addCustomItem(id,std::make_unique<StickyMenuChoice>(label,[self,id]{
            if(!self)return false;
            if(id==3)return !self->roll.highlight;
            const auto key=self->highlightRoot<0?self->patternData().tonic:self->highlightRoot;
            const auto scale=self->highlightRoot<0?self->patternData().mode:self->highlightScale;
            return self->roll.highlight && (id>=80?scale==id-80:key==id-40);
        },[self,id]{if(self)self->applyScaleChoice(id);}),nullptr,label);
    };
    for(int r=0;r<12;++r)add(keys,40+r,pitchNames()[r]);
    const auto names=scaleNames();
    for(int mode=0;mode<names.size();++mode)add(modes,80+mode,names[mode]);
    highlights.addSubMenu("Key",keys);highlights.addSubMenu("Scale",modes);add(highlights,3,"Off");
    m.addSubMenu("Highlight scale",highlights);m.addItem(4,"Fold notes",true,roll.folded);
    m.addItem(5,"Ghost parameter from other take",true,roll.ghostParameter);
    m.addItem(20,"Note colour...");
    popup(m,showRollMenu,[this](int id){
        if(id==1)roll.showNames=!roll.showNames;
        if(id==2)roll.showGrid=!roll.showGrid;
        if(id==4)foldBtn.onClick();
        if(id==5)roll.ghostParameter=!roll.ghostParameter;
        if(id==3 || id>=40){applyScaleChoice(id);return;}
        if(id==20)noteColours();
        refreshTakes();roll.repaint();
    });
}
void prepareWorkflow() {
    matrix.seek=[this](int p,int tick){
        if(recLane>=0 || (engine.playing() && !seekWhilePlaying))return;
        const bool resume=engine.playing() && (song || p!=pattern);
        if(song){engine.stop();song=false;engine.sync(project,pattern,false,true);applyLoop();}
        selectPattern(p);
        seekTransport(tick);
        if(resume){ensurePatternPlugins();engine.play();}
    };
    matrix.loopEdited=[this](LoopRegion loop){
        if(recLane>=0)return;
        patternData().overviewLoop=loop;patternData().overviewLoopEnabled=true;markDirty();applyLoop();
    };
    roll.loopEdited=[this](LoopRegion loop){
        if(recLane>=0)return;
        patternData().loop=loop;patternData().rollLoopEnabled=true;markDirty();applyLoop();
    };
    roll.selectMenu=[this](int tick,Point<int> at){selectNotesMenu(tick,at);};
    roll.editStarted=[this]{editDomain=0;loopFocus=false;closePianoGenerator();};
    menu(*this,takeBox,{},[this](int i){if(i>0)selectTake(i-1);},"Ideas for this track in this pattern");
    button(*this,takeMove,"Move MIDI...",[this]{moveMidiDialog();},"Choose a destination pattern and MIDI track");
    button(*this,showRollMenu,"Show options",[this]{openRollShowMenu();},"Piano Roll or Staff display options");
    showRollMenu.menuAction=[this]{openRollShowMenu();};
    button(*this,notePreview,"Keyboard preview",[this]{
        roll.notePreviewEnabled=!roll.notePreviewEnabled;
        if(!roll.notePreviewEnabled)roll.stopAudition();
        notePreview.setToggleState(roll.notePreviewEnabled,dontSendNotification);
        roll.repaint();savePreferences();
    },"Preview notes while editing and clicking the piano keys");
    notePreview.getProperties().set("smallIcon",true);
    notePreview.setToggleState(roll.notePreviewEnabled,dontSendNotification);
    button(*this,snapButton,"Snap",[this]{setGridChoice(gridChoice,!snapEnabled);},"Toggle snap. Use the arrow for fixed and triplet grids.");
    dropdown(snapButton,[this]{snapMenu();});
    setGridChoice(gridChoice,true);
    button(*this,addMarkerButton,"Add",[this]{localTimelineMenu();},"Insert a marker, time signature or scale at the edit cursor for this track");
    button(*this,freezeBtn,"Freeze",[this]{freezeTrack();},"Freeze or unfreeze the selected track in this pattern");
    button(*this,quickExport,"Q. Export",[this]{exportSettings(true);},"Export the selected track in the current pattern");
    button(*this,quickImport,"Import MIDI",[this]{chooseMidiForRoll();},"Import a MIDI file at the Piano Roll edit cursor");
    quickExport.getProperties().set("solid",true);
    quickExport.setColour(TextButton::buttonColourId,ui::surface(0xff314039));
    addPattern.onClick=[this]{createTake(false);};
    chainLeft.onClick=[this]{runTakeCommand(15);};
    chainRight.onClick=[this]{runTakeCommand(14);};
    chainDelete.onClick=[this]{runTakeCommand(13);};
    addPattern.setTooltip("Create and name an empty MIDI idea");chainLeft.setTooltip("Previous idea");
    chainRight.setTooltip("Next idea");chainDelete.setTooltip("Delete idea");
}

void localTimelineMenu() {
    showTimelineMenu(currentLane(),roll.snappedMarker(roll.editCursor()),{},addMarkerButton.getScreenBounds().getBottomLeft(),false);
}
static int nearestMarkerBar(const Pattern& data,int tick){
    const int bar=data.barAt(tick);
    return bar+1<data.bars && tick-data.barTick(bar)>data.barTick(bar+1)-tick?bar+1:bar;
}
int timelineDestination(const Pattern& data,int lane,TimeMarkKind kind,int tick) const {
    if(lane<0 && kind==TimeMarkKind::meter)return nearestMarkerBar(data,tick);
    return jlimit(0,data.length()-1,tick);
}
void timelineUpdate(bool meterChanged) {
    trimPatternMeta();
    if(meterChanged)changed();
    else markDirty();
    refresh();applyLoop();
}
void moveTimelineMarker(int id,const TimeMark& flag,int tick){
    if(recLane>=0 || !isPositiveAndBelow(id,int(project.patterns.size())))return;
    if(flag.lane>=0 && (project.channels[size_t(flag.lane)].locked || project.patterns[size_t(id)].frozenAudio[size_t(flag.lane)]))return;
    if(id!=pattern)selectPattern(id);
    auto& data=patternData();
    const int from=timelineDestination(data,flag.lane,flag.kind,flag.tick);
    const int to=timelineDestination(data,flag.lane,flag.kind,tick);
    if(from==to)return;
    const auto move=[&](auto& marks){
        if(!marks.contains(from) || marks.contains(to))return false;
        auto entry=marks.extract(from);entry.key()=to;marks.insert(std::move(entry));
        return true;
    };
    const bool meter=flag.kind==TimeMarkKind::meter && flag.lane<0;
    bool done=false;
    if(meter){
        if(to==0){setStatus("Use the header to change the starting time signature.");return;}
        auto candidate=data;
        done=move(candidate.timeSignatures);
        if(done && !fitsPattern(candidate)){setStatus("Increase the pattern length before moving this signature.");return;}
        if(done)data=std::move(candidate);
    }else if(flag.lane<0){
        done=flag.kind==TimeMarkKind::name?move(data.markers):move(data.scaleChanges);
    }else{
        auto& local=data.editorTimelines[size_t(flag.lane)];
        if(flag.kind==TimeMarkKind::name)done=move(local.markers);
        if(flag.kind==TimeMarkKind::meter)done=move(local.meters);
        if(flag.kind==TimeMarkKind::scale)done=move(local.scales);
    }
    if(done)timelineUpdate(meter);
    else setStatus("A marker of this type already occupies that position.");
}
void showTimelineMenu(int lane,int tick,std::optional<TimeMark> hit,Point<int> point,bool onLoop) {
    if(hit){lane=hit->lane;tick=hit->tick;}
    tick=jlimit(0,patternData().length()-1,tick);
    static constexpr std::array signatures{
        Meter{2,2},Meter{2,4},Meter{3,4},Meter{4,4},Meter{5,4},Meter{7,4},Meter{3,8},Meter{5,8},Meter{6,8},Meter{7,8},Meter{9,8},Meter{12,8}
    };
    const int projectPattern=pattern;
    const auto revision=trackRevision;
    const auto valid=[this,projectPattern,lane,revision]{
        return pattern==projectPattern && trackRevision==revision && recLane<0 &&
            (lane<0 || (lane==currentLane() && !project.channels[size_t(lane)].locked && !patternData().frozenAudio[size_t(lane)]));
    };
    PopupMenu menu,meters,scales;
    const auto buildMeters=[&]{
        for(size_t i=0;i<signatures.size();++i)
            meters.addItem(10+int(i),String(signatures[i].numerator)+"/"+String(signatures[i].denominator));
        meters.addItem(24,"Custom...");
    };
    const auto buildScales=[&]{
        for(int root=0;root<12;++root){
            PopupMenu modes;
            for(int mode=0;mode<scaleNames().size();++mode)modes.addItem(40+root*scaleNames().size()+mode,scaleNames()[mode]);
            scales.addSubMenu(pitchNames()[root],modes);
        }
    };
    if(!hit || hit->kind==TimeMarkKind::name)menu.addItem(1,hit?"Rename marker...":"Add marker...",valid());
    if(!hit || hit->kind==TimeMarkKind::meter){buildMeters();menu.addSubMenu(hit?"Change time signature":"Add time signature change",meters,valid());}
    if(!hit || hit->kind==TimeMarkKind::scale){buildScales();menu.addSubMenu(hit?"Change scale":"Add scale change",scales,valid());}
    if(hit)menu.addItem(2,"Delete marker",valid());
    if(lane<0 && matrixShown){
        menu.addSeparator();
        menu.addItem(300,"Copy loop region",patternData().overviewLoop.valid());
        menu.addItem(301,"Paste loop region here",clipboardLoop.has_value() && recLane<0);
        if(onLoop){
            menu.addItem(302,"Cut loop region",recLane<0);
            menu.addItem(303,"Delete loop region",recLane<0);
        }
    }
    menu.setLookAndFeel(&theme);
    menu.showMenuAsync(PopupMenu::Options().withTargetScreenArea({point.x,point.y,1,1}).withParentComponent(this),
        [self=Component::SafePointer<Workstation>(this),valid,hit,lane,tick](int id){
            if(!self || id==0 || !valid())return;
            if(id>=300){self->loopEdit(id==300?2:id==301?4:id==302?3:1,tick);return;}
            auto& data=self->patternData();
            auto* local=lane>=0?&data.editorTimelines[size_t(lane)]:nullptr;
            if(id==1){
                auto& names=local?local->markers:data.markers;
                const auto found=names.find(tick);
                self->editText("Marker name",found==names.end()?String("Marker"):found->second,[self,valid,lane,tick](String name){
                    if(!self || !valid())return;
                    auto& p=self->patternData();
                    (lane>=0?p.editorTimelines[size_t(lane)].markers:p.markers)[tick]=std::move(name);
                    self->timelineUpdate(false);
                });
                return;
            }
            const auto applyMeter=[self,valid,lane,tick](std::optional<Meter> meter){
                if(!self || !valid())return;
                auto& p=self->patternData();
                if(lane>=0){
                    auto& items=p.editorTimelines[size_t(lane)].meters;
                    if(meter)items[tick]=*meter;
                    else items.erase(tick);
                }else{
                    auto next=p;
                    const int bar=nearestMarkerBar(p,tick);
                    if(!meter)next.timeSignatures.erase(bar);
                    else if(bar==0){next.numerator=meter->numerator;next.denominator=meter->denominator;}
                    else next.timeSignatures[bar]=*meter;
                    if(!self->fitsPattern(next)){self->setStatus("Increase the pattern length before changing this signature.");return;}
                    p=std::move(next);
                }
                self->timelineUpdate(lane<0);
            };
            if(id==2 && hit){
                if(hit->kind==TimeMarkKind::name)(local?local->markers:data.markers).erase(tick);
                if(hit->kind==TimeMarkKind::scale)(local?local->scales:data.scaleChanges).erase(tick);
                if(hit->kind==TimeMarkKind::meter){applyMeter({});return;}
                self->timelineUpdate(false);return;
            }
            if(id==24){
                const auto current=lane>=0?data.meterAt(lane,tick).second:data.meterForBar(data.barAt(tick));
                self->editText("Time signature",String(current.numerator)+"/"+String(current.denominator),[self,applyMeter](String value){
                    const auto parts=StringArray::fromTokens(value,"/","");
                    if(parts.size()==2 && parts[0].trim().containsOnly("0123456789") && parts[1].trim().containsOnly("0123456789")){
                        const int n=parts[0].getIntValue(),d=parts[1].getIntValue();
                        if(n>=1 && n<=16 && (d==2 || d==4 || d==8 || d==16)){applyMeter(Meter{n,d});return;}
                    }
                    if(self)self->setStatus("Enter a time signature such as 5/4 or 7/8.");
                });
                return;
            }
            if(id>=10 && id<10+int(signatures.size())){applyMeter(signatures[size_t(id-10)]);return;}
            if(id>=40 && id<40+12*scaleNames().size()){
                (local?local->scales:data.scaleChanges)[tick]={(id-40)/scaleNames().size(),(id-40)%scaleNames().size()};
                self->roll.highlight=true;self->timelineUpdate(false);
            }
        });
}
