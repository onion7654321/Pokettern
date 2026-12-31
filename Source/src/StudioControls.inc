TextButton editMenu,viewMenu,optionsMenu,helpMenu,loopBtn,backBtn,toolsBtn,highlightBtn,foldBtn,addModule;
ToolButton drawTool,selectTool,previewTool;
TextButton muteTool,pitchTool;
ComboBox signature;
Label keyLabel;
int highlightRoot=-1,highlightScale=0,recLane=-1,recPattern=0,marker=0;
File scanPathFile() const {return File::getSpecialLocation(File::userApplicationDataDirectory).getChildFile("PocketPattern").getChildFile("vst-path.txt");}
#if JUCE_MAC
static PopupMenu nativeCommands(const PopupMenu& menu,const std::function<void(int)>& action){
    PopupMenu result;
    for(PopupMenu::MenuItemIterator item(menu);item.next();){
        auto entry=item.getItem();
        if(entry.subMenu)entry.subMenu=std::make_unique<PopupMenu>(nativeCommands(*entry.subMenu,action));
        else if(entry.itemID>0 && !entry.action)
            entry.action=[action,id=entry.itemID]{action(id);};
        result.addItem(std::move(entry));
    }
    return result;
}
#endif
void showCommandMenu(PopupMenu menu,PopupMenu::Options options,std::function<void(int)> action){
    const auto invoke=[self=Component::SafePointer<Workstation>(this),action=std::move(action)](int id){
        if(self && id)action(id);
    };
   #if JUCE_MAC
    if(nativeMenuDestination){
        *nativeMenuDestination=nativeCommands(menu,invoke);
        return;
    }
   #endif
    menu.setLookAndFeel(&theme);
    menu.showMenuAsync(options,invoke);
}
void popup(PopupMenu menu,Component& component,std::function<void(int)> action){
    auto options=PopupMenu::Options();
    if(component.isShowing())options=options.withTargetComponent(component);
    else{
        const auto at=getScreenBounds().getConstrainedPoint(Desktop::getMousePosition());
        options=options.withTargetScreenArea({at.x,at.y,1,1});
    }
    showCommandMenu(std::move(menu),options,std::move(action));
}
void showAbout(){
    const auto version=JUCEApplication::getInstance()->getApplicationVersion();
    AlertWindow::showMessageBoxAsync(MessageBoxIconType::InfoIcon,"Pocket Pattern","Version "+version,"OK",this);
}
void addTrack() {
    if(project.count>=tracks){setStatus("The project already has "+String(tracks)+" tracks.");return;}
    const int index=project.count++;
    auto& channel=project.channels[index];
    channel=Track{};
    channel.sound=Sound::empty;
    int number=index+1;
    do {channel.name="Track "+String(number++);}
    while(std::any_of(project.channels.begin(),project.channels.begin()+index,
                      [&](const Track& existing){return existing.name==channel.name;}));
    trackList.resetSelection(index);
    resized();
    selectTrack(index);
    changed();
    refresh();
}

void renameTrack(int index) {
    if (index<0 || index>=project.count) return;
    const auto revision=trackRevision;
    editText("Rename track",project.channels[index].name,[this,index,revision](String name){
        if (revision!=trackRevision) return;
        project.channels[index].name=std::move(name);
        markDirty();
        refresh();
    });
}

void removeTrack(int index,bool removeSelection=true) {
    if (project.count<=1 || index<0 || index>=project.count) return;
    const auto revision=trackRevision;
    auto batch=removeSelection?trackMask(index):(TrackMask{1}<<index);
    for(int lane=0;lane<project.count;++lane)
        if(project.channels[lane].locked)batch &= ~(TrackMask{1}<<lane);
    if(!batch){setStatus("The selected tracks are locked.");return;}
    const int count=std::min(project.count-1,std::popcount(batch));
    confirmDelete("Delete tracks","Remove "+String(count)+" selected track(s) from all patterns?","Delete",
        [this,index,revision,batch]{
            if(revision!=trackRevision || project.count<=1)return;
            closePianoGenerator();pocketSynth.reset();synthEditorLane=-1;closeDrumRack();
            if (recLane>=0) finishRecording();
            releaseTypingNotes();
            engine.stop();
            ensurePatternPlugins();pluginWindows.clear();
            ++trackRevision;
            history.clear(); future.clear();
            roll.view(nullptr,currentLane(),patternData().tonic,patternData().mode);
            int removed=0;
            for(int index=project.count-1;index>=0 && project.count>1;--index){
                if(!(batch&(TrackMask{1}<<index)) || project.channels[index].locked)continue;
                engine.removeTrack(index,project.count);
            const auto moveLane=[index,this](auto& values){
                std::move(values.begin()+index+1,values.begin()+project.count,values.begin()+index);
                values[project.count-1]={};
            };
            moveLane(project.channels);
            for(auto& idea:project.patterns){
                auto racks=std::move(idea.racks);idea.racks.clear();
                for(auto& [lane,rack]:racks)if(lane!=index)idea.racks.emplace(lane>index?lane-1:lane,std::move(rack));
            }
            for(auto& idea:project.patterns){moveLane(idea.lanes);moveLane(idea.clipTints);moveLane(idea.bends);moveLane(idea.pans);moveLane(idea.gains);moveLane(idea.automation);moveLane(idea.takes);moveLane(idea.recordings);moveLane(idea.audioTakes);moveLane(idea.frozenAudio);moveLane(idea.editorTimelines);}
            moveLane(roll.ghostMask);
            const TrackMask lower=(TrackMask{1}<<index)-1u;
            for(auto& mask:roll.ghostMask) mask=(mask&lower)|((mask>>1)&~lower);
            roll.ghostMask[project.count-1]=~TrackMask{};
                --project.count;
                ++removed;
            }
            dockLane=-1;
            pruneGroups();trackList.resetSelection(std::min(index,project.count-1));
            selectTrack(std::min(index,project.count-1));
            changed(true);
            refresh();
            setStatus(String(removed)+" track(s) removed.");
        });
}

PopupMenu effectsMenu(int target) {
    PopupMenu effects;
    for (int i=0;i<fxCount;++i) effects.addItem(10+i,effectNames[i],true,mix(target).fx[i]);
    return effects;
}

void moduleAction(int target,int id) {
    if(id>=10 && id<10+fxCount)toggleBuiltInEffect(target,id-10);
}

TrackMask trackMask(int lane) const {
    const TrackMask bit=TrackMask{1}<<lane;
    return trackList.picked&bit?trackList.picked:bit;
}
void toggleTrackFlag(int reference,bool Track::*flag) {
    if(!isPositiveAndBelow(reference,project.count))return;
    const auto mask=trackMask(reference);
    if(flag==&Track::locked && recLane>=0 && (mask&(TrackMask{1}<<recLane)))return;
    const bool value=!(project.channels[size_t(reference)].*flag);
    for(int i=0;i<project.count;++i)if(mask&(TrackMask{1}<<i))project.channels[size_t(i)].*flag=value;
    changed();refreshInspector();
}
void pruneGroups() {
    std::erase_if(project.groups,[this](const auto& group){
        return project.groupMembers(group.id)==0;
    });
    if(inspectorGroup && !project.groupById(inspectorGroup))inspectorGroup=0;
}
void reorderTracks(int lane,int group,int at,int parent) {
    if(recLane>=0)return;
    if(group>0 && project.insideGroup(parent,group))return;
    if(parent!=0 && !project.groupById(parent))return;
    auto* movingGroup=project.groupById(group);
    if(!movingGroup && !isPositiveAndBelow(lane,project.count))return;
    const auto moving=movingGroup?project.groupMembers(group):TrackMask{1}<<lane;
    if(!moving)return;
    std::vector<int> before,held,after;
    for(int i=0;i<project.count;++i){
        if(moving&(TrackMask{1}<<i))held.push_back(i);
        else (i<at?before:after).push_back(i);
    }
    before.insert(before.end(),held.begin(),held.end());
    before.insert(before.end(),after.begin(),after.end());
    std::array<int,tracks> newIndex{};
    for(int i=0;i<project.count;++i)newIndex[size_t(before[size_t(i)])]=i;
    bool same=true;
    for(int i=0;i<project.count;++i)same&=newIndex[size_t(i)]==i;
    const int oldParent=movingGroup?movingGroup->parent:project.channels[size_t(lane)].group;
    if(same && parent==oldParent)return;
    if(movingGroup)movingGroup->parent=parent;
    else project.channels[size_t(lane)].group=parent;
    if(!same){
        releaseTypingNotes();
        roll.stopAudition();closePianoGenerator();
        engine.stop();
        ensurePatternPlugins();pluginWindows.clear();
        ++trackRevision;
        std::vector<int> running(size_t(project.count));
        std::iota(running.begin(),running.end(),0);
        for(int i=0;i<project.count;++i){
            const auto found=std::find(running.begin()+i,running.end(),before[size_t(i)]);
            const int from=int(found-running.begin());
            if(from==i)continue;
            engine.moveTrack(from,i);
            std::rotate(running.begin()+i,found,found+1);
        }
        const auto reorder=[&](auto& rows){
            auto ordered=std::move(rows);
            for(int i=0;i<project.count;++i)rows[size_t(i)]=std::move(ordered[size_t(before[size_t(i)])]);
            for(int i=project.count;i<tracks;++i)rows[size_t(i)]=std::move(ordered[size_t(i)]);
        };
        reorder(project.channels);
        for(auto& data:project.patterns){
            reorder(data.lanes);reorder(data.bends);reorder(data.pans);reorder(data.gains);
            reorder(data.takes);reorder(data.automation);reorder(data.recordings);reorder(data.audioTakes);reorder(data.frozenAudio);
            reorder(data.editorTimelines);reorder(data.clipTints);
            auto racks=std::move(data.racks);data.racks.clear();
            for(auto& [lane,rack]:racks)data.racks.emplace(newIndex[size_t(lane)],std::move(rack));
        }
        reorder(roll.ghostMask);
        const auto remap=[&](TrackMask mask){
            TrackMask result=0;
            for(int i=0;i<project.count;++i)if(mask&(TrackMask{1}<<i))result|=TrackMask{1}<<newIndex[size_t(i)];
            return result;
        };
        for(auto& mask:roll.ghostMask)mask=remap(mask)|(~TrackMask{}<<project.count);
        for(auto* journal:{&history,&future})for(auto& edit:*journal){
            edit.track=newIndex[size_t(edit.track)];
            for(auto* state:{&edit.loopBefore,&edit.loopAfter})if(*state)
                for(auto& lane:(*state)->lanes)lane.index=newIndex[size_t(lane.index)];
        }
        dockLane=-1;rollLane=newIndex[size_t(rollLane)];
        if(track>=0)track=newIndex[size_t(track)];
        trackList.resetSelection(track);engine.monitorMidiTrack=track;
        roll.deselect();
    }
    pruneGroups();
    changed(!same);refresh();applyLoop();
    if(group>0 && project.groupById(group))showGroupInspector(group);
    else if(isPositiveAndBelow(lane,project.count))selectTrack(newIndex[size_t(lane)]);
}
void refreshTrackGeometry() {
    markDirty();resized();trackList.repaint();matrix.repaint();
}
void resizeTrackRows(int lane,int height) {
    if(!isPositiveAndBelow(lane,project.count))return;
    const TrackMask mask=trackMask(lane);
    for(int i=0;i<project.count;++i)if(mask&(TrackMask{1}<<i)){
        auto& channel=project.channels[size_t(i)];
        channel.compact=height<36;
        if(!channel.compact)channel.rowHeight=jlimit(36,176,height);
    }
    refreshTrackGeometry();
}
void toggleCompact(int reference) {
    if(!isPositiveAndBelow(reference,project.count))return;
    const bool compact=!project.channels[size_t(reference)].compact;
    const TrackMask mask=trackMask(reference);
    for(int i=0;i<project.count;++i)if(mask&(TrackMask{1}<<i))project.channels[size_t(i)].compact=compact;
    refreshTrackGeometry();
}
void toggleCardHeight(int lane) {
    if(!isPositiveAndBelow(lane,project.count))return;
    auto& channel=project.channels[size_t(lane)];
    const bool compact=!channel.compact && channel.rowHeight==TrackLayout::normalHeight;
    channel.rowHeight=TrackLayout::normalHeight;
    channel.compact=compact;
    refreshTrackGeometry();
}
void newTrackGroup(TrackMask mask) {
    if(std::popcount(mask)<2 || project.groups.size()>=tracks)return;
    const auto revision=trackRevision;
    editText("Group tracks","Group "+String(int(project.groups.size())+1),[this,mask,revision](String name){
        if(revision!=trackRevision)return;
        int id=1;
        while(std::any_of(project.groups.begin(),project.groups.end(),[id](const auto& g){return g.id==id;}))++id;
        int parent=-1;
        for(int i=0;i<project.count;++i)if(mask&(TrackMask{1}<<i)){
            const int group=project.channels[size_t(i)].group;
            if(parent<0)parent=group;
            else if(parent!=group)parent=0;
        }
        const auto whole=[&](int group){
            const auto members=project.groupMembers(group);
            return members!=0 && (members&mask)==members;
        };
        if(parent>0 && whole(parent))parent=project.groupById(parent)->parent;
        std::vector<int> wrapped;
        for(const auto& group:project.groups)if(group.id!=parent && whole(group.id) && (group.parent==parent || !whole(group.parent)))
            wrapped.push_back(group.id);
        project.groups.push_back({id,name,false,parent});
        for(int group:wrapped)if(!project.insideGroup(parent,group))project.groupById(group)->parent=id;
        for(int i=0;i<project.count;++i)if(mask&(TrackMask{1}<<i)){
            auto& channel=project.channels[size_t(i)];
            if(!project.insideGroup(channel.group,id))channel.group=id;
        }
        pruneGroups();changed();refresh();showGroupInspector(id);
    });
}
void ungroupTracks(TrackMask mask) {
    for(int i=0;i<project.count;++i)if(mask&(TrackMask{1}<<i)){
        auto& channel=project.channels[size_t(i)];
        if(const auto* group=project.groupById(channel.group))channel.group=group->parent;
    }
    pruneGroups();changed();refresh();
}
void toggleGroup(int id) {
    const auto found=std::find_if(project.groups.begin(),project.groups.end(),[id](const auto& g){return g.id==id;});
    if(found==project.groups.end())return;
    found->collapsed=!found->collapsed;refreshTrackGeometry();
}
void groupMenu(int id,Point<int> point) {
    const auto group=std::find_if(project.groups.begin(),project.groups.end(),[id](const auto& g){return g.id==id;});
    if(group==project.groups.end())return;
    PopupMenu menu;
    menu.addItem(1,group->collapsed?"Expand group":"Collapse group");
    menu.addItem(2,"Rename group...");
    menu.addItem(3,"Ungroup tracks");
    menu.addItem(4,group->mute?"Unmute group":"Mute group");
    menu.addItem(5,group->solo?"Unsolo group":"Solo group");
    menu.setLookAndFeel(&theme);
    menu.showMenuAsync(PopupMenu::Options().withTargetScreenArea({point.x,point.y,1,1}).withParentComponent(this),
        [safe=Component::SafePointer<Workstation>(this),id,revision=trackRevision,name=group->name](int choice){
            if(!safe || revision!=safe->trackRevision || choice==0)return;
            if(choice==1){safe->toggleGroup(id);return;}
            if(choice==2){safe->editText("Rename group",name,[safe,id,revision](String label){
                if(!safe || revision!=safe->trackRevision)return;
                for(auto& g:safe->project.groups)if(g.id==id){g.name=label;safe->refreshTrackGeometry();return;}
            });return;}
            auto* bus=safe->project.groupById(id);
            if(!bus)return;
            if(choice==4)bus->mute=!bus->mute;
            if(choice==5)bus->solo=!bus->solo;
            if(choice==3){
                const int parent=bus->parent;
                for(auto& lane:safe->project.channels)if(lane.group==id)lane.group=parent;
                for(auto& g:safe->project.groups)if(g.parent==id)g.parent=parent;
                safe->pruneGroups();
            }
            safe->changed();safe->refresh();
        });
}

void trackMenu(int target,Point<int> point,bool selectTarget=true) {
    if(selectTarget){
        selectTrack(target);
        if(!(trackList.picked&(TrackMask{1}<<target)))trackList.resetSelection(target);
        trackList.repaint();
    }
    const auto revision=trackRevision;
    const auto& channel=project.channels[target];
    const bool sample=channel.sampleLane;
    PopupMenu menu,instruments,state,layout,routing,media;
    const auto batch=trackMask(target);
    bool locked=false,grouped=false;
    for(int i=0;i<project.count;++i)if(batch&(TrackMask{1}<<i)){
        locked|=project.channels[i].locked;
        grouped|=project.channels[i].group>0;
    }
    menu.addItem(80,"Rename");
    menu.addItem(84,"Track colour...");
    if(!sample)menu.addItem(97,"MIDI clip colour...");
    menu.addItem(113,"Duplicate track",!channel.locked && !patternData().frozenAudio[target] && project.count<tracks);
    menu.addItem(81,"Delete",project.count>std::popcount(batch) && !locked);
    menu.addSeparator();
    state.addItem(106,"Mute",true,channel.mute);
    state.addItem(89,"Solo",true,channel.solo);
    state.addItem(85,channel.deactivated?"Activate":"Deactivate");
    state.addItem(90,"Lock",true,channel.locked);
    if(!sample){
        state.addItem(95,patternData().frozenAudio[target]?"Unfreeze":"Freeze",!channel.locked && !channel.deactivated);
        state.addItem(96,"Render to Sample track",!channel.locked);
    }
    menu.addSubMenu("Track state",state);
    layout.addItem(107,"Group selected tracks...",std::popcount(batch)>1);
    layout.addItem(108,"Remove from group",grouped);
    layout.addItem(109,channel.compact?"Expand track height":"Compact track height");
    layout.addItem(86,"Take note...");
    layout.addItem(87,"Track info");
    menu.addSubMenu("Layout and info",layout);
    routing.addItem(88,"Track input / output...");
    routing.addItem(91,"Record options...");
    menu.addSubMenu("Routing and recording",routing);
    if(!sample){
        instruments.addItem(82,"Load VST3...");
        instruments.addItem(100,"Pocket Synth");
        menu.addSubMenu("Add instrument",instruments);
    }
    auto effects=effectsMenu(target);
    effects.addItem(98,"Browse VST effects...");
    menu.addSubMenu("Add effect",effects);
    media.addItem(83,"Load sample...");
    media.addItem(92,"Sample editor / Record audio");
    if(sample){
        media.addItem(115,"Open copy in external editor...",channel.sample!=nullptr);
        media.addItem(93,"Normalize sample",channel.sample!=nullptr);
        media.addItem(111,"Gate playback",channel.sample && !channel.sample->edit.loop && !channel.locked && !patternData().frozenAudio[target],channel.gate);
    }else takeCommands(media);
    media.addItem(94,"Show automation");
    menu.addSubMenu("Clips and automation",media);
    showCommandMenu(menu,PopupMenu::Options().withTargetScreenArea(Rectangle<int>(point.x,point.y,1,1))
                           .withParentComponent(this),
        [self=Component::SafePointer<Workstation>(this),target,revision,point,batch](int id){
            if (!self || !id || self->trackRevision!=revision) return;
            if (id==80) self->renameTrack(target);
            else if (id==81) self->removeTrack(target);
            else if (id==82) self->pluginMenu(target,self->patchButton);
            else if (id==83) self->chooseSample(target);
            else if (id==84) self->trackColours(target,point);
            else if (id==85) self->toggleTrackActive(target);
            else if (id==86) self->trackMemo(target);
            else if (id==87) self->trackInfo(target);
            else if (id==88) self->trackRouting(target);
            else if (id==113){self->selectTrack(target);self->editDomain=1;self->contextEdit(6);self->refresh();}
            else if (id==89) self->trackList.solo(target);
            else if (id==90) {self->toggleTrackFlag(target,&Track::locked);self->refreshTakes();}
            else if (id==106) self->trackList.mute(target);
            else if (id==107) self->newTrackGroup(batch);
            else if (id==108) self->ungroupTracks(batch);
            else if (id==109) self->toggleCompact(target);
            else if (id==91) self->recordOptions(target);
            else if (id==92) self->openSampleEditor(target);
            else if(id==115)self->editSampleExternally(target);
            else if (id==93) self->normaliseSample(target);
            else if(id==111){
                auto& item=self->project.channels[size_t(target)];
                if(item.sample)self->commitAudio(item.sample->edited(item.sample->edit),false,!item.gate);
            }
            else if(id==94)self->showTrackEnvelope();
            else if (id==95 || id==96) self->freezeTrack(id==96);
            else if (id==98) self->openFxBrowser(FxPanel::effects);
            else if (id==97) self->patternColours(self->pattern,target,point);
            else if(id>=210 && id<=215) self->runTakeCommand(id-200);
            else if(id==100)self->installPocketSynth(target);
            else self->moduleAction(target,id);
        });
}
void toggleTrackActive(int target) {
    if(!isPositiveAndBelow(target,project.count))return;
    const auto mask=trackMask(target);
    const bool disabled=!project.channels[size_t(target)].deactivated;
    if(recLane>=0 && (mask&(TrackMask{1}<<recLane)))finishRecording();
    if(typingTrack>=0 && (mask&(TrackMask{1}<<typingTrack)))releaseTypingNotes();
    if(mask&(TrackMask{1}<<currentLane()))roll.stopAudition();
    for(int i=0;i<project.count;++i)if(mask&(TrackMask{1}<<i))project.channels[size_t(i)].deactivated=disabled;
    changed();
    setStatus(String(std::popcount(mask))+(disabled?" track(s) disabled.":" track(s) active."));
}
void setRollTool(int id) {
    roll.stopAudition();
    roll.tool=id;
    sliceTool.setToggleState(id==5,dontSendNotification);
    drawTool.setButtonText(id==Roll::noteEraserTool?"Erase":roll.paintNotes?"Paint notes":"Draw");
    previewTool.setButtonText(id==2?"Mute":"Preview");
    fit.setButtonText(roll.zoomOutTool?"Zoom out":"Zoom");
    int i=0;
    for(auto* control:std::array<TextButton*,5>{&drawTool,&selectTool,&muteTool,&previewTool,&fit})
        control->setToggleState(i++==id,dontSendNotification);
    if(id==Roll::noteEraserTool)drawTool.setToggleState(true,dontSendNotification);
    previewTool.setToggleState(id==2 || id==3,dontSendNotification);
    pitchTool.setToggleState(id==Roll::notePitchTool,dontSendNotification);
    roll.repaint();roll.grabKeyboardFocus();
}
void initStudio(){
    initHeader();
    trackList.arm=[this](int t){
        if(!isPositiveAndBelow(t,project.count) || recLane>=0)return;
        auto& lane=project.channels[t];
        if(!lane.recordLane && (lane.locked || lane.deactivated || patternData().frozenAudio[t])){
            setStatus("Enable, unlock or unfreeze this track to arm it.");return;
        }
        selectTrack(t);
        const bool arm=!lane.recordLane;
        for(int i=0;i<project.count;++i)project.channels[i].recordLane=false;
        lane.recordLane=arm;
        markDirty();refresh();
        setStatus(lane.recordLane?(lane.recordAudio?"Armed for audio recording.":"Armed for MIDI recording."):"Track disarmed.");
    };
    trackList.record=[this](int t){
        if(recLane>=0){finishRecording();return;}
        if(isPositiveAndBelow(t,project.count) && project.channels[t].recordLane)
            startRecording(t,project.channels[t].recordAudio);
    };
    roll.seek=[this](int tick){seekFromRoll(tick,false);};
    roll.pastePosition=[this]{return localPlayhead();};
    roll.pasteFinished=[this](int tick){seekFromRoll(tick,true);};
    roll.snapPluginPoint=[this](const EnvelopeTarget& target,int origin,int value,int step){
        return snapPluginEnvelopePoint(target,origin,value,step);
    };
    roll.automationChanged=[this](const EnvelopeTarget& target,AutomationCurve curve){commitAutomation(target,std::move(curve));};
    roll.formatEnvelopePoint=[this](const EnvelopeTarget& target,int value){return formatParameterPoint(target,value);};
    roll.inputEnvelopePoint=[this](const EnvelopeTarget& target,int value,std::function<void(int)> done){
        requestParameterPoint(target,value,std::move(done));
    };
    roll.pasteNoteParameters=[this](Take before,const Take& copied,int at,int length){
        commitNoteMaterial(std::move(before),copied,at,length);
    };
    button(*this,editMenu,"Edit",[this]{
        PopupMenu m,loop;
        m.addItem(1,"Undo",!history.empty());m.addItem(2,"Redo",!future.empty());m.addSeparator();
        m.addItem(3,"Cut");m.addItem(4,"Copy");m.addItem(5,"Paste");m.addItem(6,"Duplicate");
        m.addItem(16,"Copy notes with parameters",!matrixShown && !roll.selectedNotes().empty());
        m.addItem(7,"Delete");m.addSeparator();
        loop.addItem(13,"Cut",viewLoopRegion().valid());loop.addItem(12,"Copy",viewLoopRegion().valid());
        loop.addItem(14,"Paste",clipboardLoop.has_value());loop.addItem(11,"Delete",viewLoopRegion().valid());
        m.addSubMenu("Loop Region",loop);
        popup(m,editMenu,[this](int id){
            if(id<=2)undo(id==2);
            else if(id<=7)contextEdit(id);
            else if(id==16)roll.copy(true);
            else if(id<=14)loopEdit(id-10);
        });
    });
    button(*this,viewMenu,"View",[this]{viewCommands();});
    button(*this,optionsMenu,"Options",[this]{options();});
    button(*this,helpMenu,"Help",[this]{
        PopupMenu m;
        m.addItem(3,"Open Demo");
       #if !JUCE_MAC
        m.addItem(4,"About Pocket Pattern");
       #endif
        popup(m,helpMenu,[this](int id){
            if(id==3)openSession(demoProject(),{},true);
            if(id==4)showAbout();
        });
    });
    patternMenuButton.setButtonText("Pattern");fileButton.setButtonText("File");
    label(*this,keyLabel,"Key",12,subtle,true);
    menu(*this,root,pitchNames(),[this](int id){if(id>0){patternData().tonic=id-1;markDirty();refreshRoll();}},"Tonic");
    menu(*this,scale,scaleNames(),[this](int id){if(id>0){patternData().mode=id-1;markDirty();refreshRoll();}},"Scale");
    menu(*this,signature,{"4/4","3/4","6/8","5/4","7/8","2/4","12/8"},[this](int id){if(id<1)return;
        if(recLane>=0){refreshRoll();setStatus("Finish recording before changing the time signature.");return;}
        auto parts=StringArray::fromTokens(signature.getText(),"/","");auto& pat=patternData();int n=parts[0].getIntValue(),d=parts[1].getIntValue();
        auto candidate=pat;candidate.numerator=n;candidate.denominator=d;const int end=candidate.length();
        const auto beyond=[end](const Notes& notes){return std::any_of(notes.begin(),notes.end(),[end](const Note& note){return note.tick+note.length>end;});};
        const bool notesOutside=std::any_of(pat.lanes.begin(),pat.lanes.end(),beyond);
        const bool takesOutside=std::any_of(pat.takes.begin(),pat.takes.end(),[&](const auto& lane){
            return std::any_of(lane.alternatives.begin(),lane.alternatives.end(),[&](const Take& take){return beyond(take.notes);});
        });
        if(notesOutside || takesOutside){setStatus("Shorten the phrase or increase bars before changing meter.");refresh();return;}
        pat.numerator=n;pat.denominator=d;trimPatternMeta();changed(true);refresh();},"Time signature");
    for(auto* control:{&root,&scale,&signature})control->getProperties().set("transportValue",true);
    button(*this,loopBtn,"Loop",[this]{enableLoop();},"Loop the pattern region / Ctrl-drag on the Pattern time ruler");
    button(*this,backBtn,"Back",[this]{if(recLane>=0)finishRecording();engine.seek(marker);roll.playhead(marker);},"Return to ruler marker");
    button(*this,metroBtn,"Click",[this]{engine.clickEnabled=!engine.clickEnabled.load();metroBtn.setToggleState(engine.clickEnabled,dontSendNotification);},"Metronome (O)");
    button(*this,toolsBtn,"Wrench",[this]{editActions(toolsBtn);},"Note edit commands");
    toolsBtn.getProperties().set("dropdown",true);
    button(*this,sliceTool,"Slice",[this]{setRollTool(5);},"Slice MIDI notes. Click or drag across notes. Alt bypasses snap.");
    button(*this,pitchTool,"Pitch bend",[this]{setRollTool(roll.tool==Roll::notePitchTool?0:Roll::notePitchTool);},
           "Note Pitch (MPE). Edit the curve directly on a note. Right-click a point to remove it.");
    pitchTool.setTitle("Note Pitch (MPE)");
    int toolId=0;
    for(auto* item:std::array<TextButton*,4>{&drawTool,&selectTool,&muteTool,&previewTool}){
        const int id=toolId++;
        const String name=StringArray{"Draw","Select","Mute","Preview"}[id];
        const String hint=StringArray{"Draw notes. Alt-drag a new note to set its length.",
            "Select notes. Ctrl-drag duplicates. Double right-click snaps a note to the grid.",
            "Mute a selected note","Preview a chord. Use the arrow to switch to Mute."}[id];
        button(*this,*item,name,[this,id]{setRollTool(id==3 && roll.tool==2?2:id==0 && roll.tool==Roll::noteEraserTool?Roll::noteEraserTool:id);},hint);
    }
    drawTool.setToggleState(true,dontSendNotification);
    dropdown(drawTool,[this]{
        PopupMenu menu;
        addToolMenuIcon(menu,1,"Draw","Pencil",roll.tool!=Roll::noteEraserTool && !roll.paintNotes);
        addToolMenuIcon(menu,2,"Paint notes","Paint continuously",roll.paintNotes);
        addToolMenuIcon(menu,3,"Erase","Eraser",roll.tool==Roll::noteEraserTool);
        popup(menu,drawTool,[this](int id){roll.paintNotes=id==2;setRollTool(id==3?Roll::noteEraserTool:0);});
    });
    dropdown(previewTool,[this]{
        PopupMenu menu;
        addToolMenuIcon(menu,1,"Preview","Preview chord",roll.tool!=2);
        addToolMenuIcon(menu,2,"Mute","Mute notes",roll.tool==2);
        popup(menu,previewTool,[this](int id){setRollTool(id==1?3:2);});
    });
    ghost.setTooltip("Ghost notes");
    ghost.menuAction=[this]{PopupMenu m;m.addItem(1,"Show ghost notes",true,snapGhost);m.addSectionHeader("Sources for "+laneTrack().name);
        for(int i=0;i<project.count;++i)if(i!=currentLane())m.addItem(10+i,project.channels[i].name,true,roll.ghostMask[currentLane()]&(TrackMask{1}<<i));
        popup(m,ghost,[this](int id){if(id==1)snapGhost=!snapGhost;else{roll.ghostMask[currentLane()]^=TrackMask{1}<<(id-10);snapGhost=true;}roll.setGhost(snapGhost);ghost.setToggleState(snapGhost,dontSendNotification);});};
    button(*this,highlightBtn,"Scale highlight",[this]{PopupMenu m;m.addItem(1,"Off");m.addItem(2,"Follow pattern key");for(int r=0;r<12;++r){PopupMenu sub;for(int j=0;j<6;++j)sub.addItem(10+r*6+j,scaleNames()[j]);m.addSubMenu(pitchNames()[r],sub);}
        popup(m,highlightBtn,[this](int id){roll.highlight=id!=1;highlightRoot=id<=2?-1:(id-10)/6;highlightScale=id<=2?0:(id-10)%6;refreshRoll();});},"Scale highlight");
    button(*this,foldBtn,"Fold",[this]{roll.setFolded(!roll.folded);foldBtn.setToggleState(roll.folded,dontSendNotification);roll.repaint();},"Fold piano keys");
    chainTitle.setText("TAKES",dontSendNotification);chainBox.setVisible(false);chainAdd.setVisible(false);addPattern.setButtonText("Add");chainDelete.setButtonText("Remove");
    chainLeft.setTooltip("Previous idea");chainRight.setTooltip("Next idea");chainDelete.setTooltip("Delete this idea");
    chainLeft.onClick=[this]{selectPattern(std::max(0,pattern-1));};
    chainRight.onClick=[this]{selectPattern(std::min((int)project.patterns.size()-1,pattern+1));};
    chainDelete.onClick=[this]{if(project.patterns.size()>1)confirmDelete("Delete idea",patternData().name,"Delete",[this]{deletePattern(pattern);});};
}
void finishRecording(){
    if(recLane<0)return;int t=recLane,p=recPattern;recLane=trackList.recording=-1;
    Notes take;std::shared_ptr<Sample> audio;engine.finishTake(take,audio);auto& pat=project.patterns[p];auto& ns=pat.lanes[t];auto old=ns;
    const bool microphone=recIsAudio;recIsAudio=false;
    if(audio) {
        if(track!=t)selectTrack(t);
        hasNewRecordings=true;
        showTake=true;sampleDockWanted=true;
        commitAudio(audio,true,false);
    }
    else if(!take.empty()) {
        if(!recordOverdub)ns.clear();
        const auto length=pat.length();
        const int offset=roundToInt(recordOffset*pat.tempo(project.bpm)*ppq/60000.);
        for(auto n:take){
            n.tick=jlimit(recStartTick,length-1,n.tick-offset);
            if(recordQuantize>0)
                n.tick=jlimit(recStartTick,length-1,roundToInt(n.tick/double(recordQuantize))*recordQuantize);
            n.length=std::min(n.length,length-n.tick);
            addRollNote(ns,n);
        }
    }
    if(old!=ns){history.push_back({p,t,old,ns});future.clear();roll.deselect();}
    if(!audio && !take.empty())changed();
    else if(!audio)engine.sync(project,pattern,false,true);
    refresh();updateTransport();
    if(microphone){
        if(!audio)setStatus("No audio captured. Check the input and count-in. The previous take was kept.");
        else if(audio->audio.getMagnitude(0,audio->audio.getNumSamples())<.00001f)setStatus("Silent take. Check input channel and microphone level.");
        else setStatus("Take added. Drag across the take lanes to build the comp.");
    }else setStatus(take.empty()?"No MIDI notes captured":"MIDI take saved");
}
void editActions(Component& anchor) {
    PopupMenu menu;
    const bool editable=!roll.readOnly && recLane<0;
    menu.addItem(1,"Quantize...",editable);
    menu.addItem(2,"Join by pitch",editable);
    menu.addItem(3,"Constrain note edits to scale",editable,roll.lockScale);
    menu.addItem(4,"Detect and highlight scale",!patternData().lanes[size_t(currentLane())].empty());
    menu.addSeparator();
    for(auto tool:{PianoTool::chop,PianoTool::strum,PianoTool::randomVelocity})
        menu.addItem(10+int(tool),pianoToolNames[int(tool)]+"...",editable && generatorAvailable());
    popup(menu,anchor,[this](int id){
        if(id==2){roll.editNotes(NoteCommand::join);return;}
        if(id==3){roll.lockScale=!roll.lockScale;roll.repaint();return;}
        if(id==4){
            const auto detected=roll.detectScale();
            if(!detected){setStatus("Add notes to detect a scale.");return;}
            highlightRoot=detected->tonic;
            highlightScale=detected->mode;
            roll.highlight=true;
            refreshRoll(true);
            setStatus("Scale highlight: "+pitchNames()[detected->tonic]+" "+scaleNames()[detected->mode]);
            return;
        }
        if(id>=10){openPianoGenerator(PianoTool(id-10));return;}
        const int p=pattern,t=currentLane();
        const auto revision=trackRevision;
        showDialog("Quantize",std::make_unique<NoteToolPanel>(NoteCommand::quantize,[this,p,t,revision](NoteEditOptions options){
            if(p==pattern && t==currentLane() && revision==trackRevision)roll.editNotes(NoteCommand::quantize,options);
        }));
    });
}
void modules(){
    const int target=inspectorTarget();
    PopupMenu menu;
    menu.addSubMenu("Add effect",effectsMenu(target));
    menu.addItem(9,"Browse VST effects...",target>=0);
    popup(menu,addModule,[this,target](int id){
        if(id==9){openFxBrowser(FxPanel::effects);return;}
        moduleAction(target,id);
    });
}
PopupMenu genreMenu(){PopupMenu m;for(int i=0;i<genres().size();++i)m.addItem(40+i,genres()[i],true,project.genre==i);return m;}
void options() {
    PopupMenu menu,record,plugins;
    menu.addItem(1,"Settings...");
    menu.addItem(7,"Keyboard Shortcuts...");
    menu.addItem(8,"MIDI Mapping...");
    menu.addItem(5,"Master Meter...");
    record.addItem(10,"MIDI Overdub",true,recordOverdub);
    record.addItem(13,"Quantize While Recording...");
    menu.addSubMenu("Recording",record);
    plugins.addItem(11,scanner.busy()?"Cancel Scan":"Scan VST3...");
    plugins.addItem(2,"Close Plug-in Editors");
    plugins.addItem(3,"Reduced Latency",true,engine.reduceLatency.load());
    menu.addSubMenu("Plug-ins",plugins);
    popup(menu,optionsMenu,[this](int id){
        if(id==1)openSettings();
        if(id==2)refreshInterface();
        if(id==3)engine.reduceLatency=!engine.reduceLatency.load();
        if(id==5)meterSettings();
        if(id==7)shortcutSettings();
        if(id==8)midiLearnMenu();
        if(id==10)recordOverdub=!recordOverdub;
        if(id==13)gridForRecord();
        if(id==11){
            if(scanner.busy()){scanner.cancel();setStatus("VST3 scan cancelled.");}
            else scanPlugins();
        }
        savePreferences();
    });
}
