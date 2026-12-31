File sampleEditor,workspaceSamples,ffmpegTool;
Array<File> sampleRoots;
int displayZoom=100,meterFloor=-60;
bool highContrast=false;

int comparePattern=-1,compareTrack=-1,compareTake=-1;
std::optional<Take> compareOriginal;

void trackColours(int target,Point<int> cursor) {
    const auto revision=trackRevision;
    auto panel=std::make_unique<ColourPalette>(project.channels[size_t(target)].tint,true,
        [self=Component::SafePointer<Workstation>(this),target,revision,mask=trackMask(target)](uint32 selected){
            if(!self || revision!=self->trackRevision || !isPositiveAndBelow(target,self->project.count))return;
            for(int i=0;i<self->project.count;++i)if(mask&(TrackMask{1}<<i))self->project.channels[size_t(i)].tint=selected;
            self->markDirty();self->refreshInspector();self->trackList.repaint();self->matrix.repaint();
        });
    const auto anchor=getLocalPoint(nullptr,cursor);
    CallOutBox::launchAsynchronously(std::move(panel),{anchor.x,anchor.y,1,1},this);
}
void patternColours(int target,int lane,Point<int> cursor) {
    if(!isPositiveAndBelow(target,int(project.patterns.size())))return;
    auto& item=project.patterns[size_t(target)];
    const auto tint=lane<0?item.tint:item.clipTints[size_t(lane)];
    const auto revision=trackRevision;
    const auto count=project.patterns.size();
    auto panel=std::make_unique<ColourPalette>(tint,true,
        [self=Component::SafePointer<Workstation>(this),target,lane,revision,count](uint32 selected){
            if(!self || revision!=self->trackRevision || count!=self->project.patterns.size())return;
            auto& item=self->project.patterns[size_t(target)];
            (lane<0?item.tint:item.clipTints[size_t(lane)])=selected;
            self->markDirty();self->matrix.repaint();
        });
    const auto anchor=getLocalPoint(nullptr,cursor);
    CallOutBox::launchAsynchronously(std::move(panel),{anchor.x,anchor.y,1,1},this);
}
void noteColours(bool staff=false) {
    auto panel=std::make_unique<ColourPalette>((staff?roll.staffTint:roll.noteTint).getARGB(),false,
         [self=Component::SafePointer<Workstation>(this),staff](uint32 colour){
             if(self){
                 (staff?self->roll.staffTint:self->roll.noteTint)=Colour(colour);
                 self->roll.repaint();self->savePreferences();
             }
         });
    CallOutBox::launchAsynchronously(std::move(panel),showRollMenu.getBounds(),this);
}
void trackInfo(int target) {
    const auto& t=project.channels[target];
    const auto& idea=patternData();
    String detail=t.recordLane?(t.recordAudio?"Record / Audio":"Record / MIDI"):t.sampleLane?"Sample":"MIDI";
    detail+="\nPattern  "+idea.name+"\nNotes  "+String(idea.lanes[target].size());
    detail+="\nOutput  "+String(t.outputEnabled?"Master":"Disabled");
    if(t.plugin.name.isNotEmpty())detail+="\nInstrument  "+t.plugin.name;
    if(t.sample)detail+="\nSample  "+t.sample->name;
    AlertWindow::showMessageBoxAsync(MessageBoxIconType::InfoIcon,t.name,detail,"OK",this);
}

void selectExecutable(const String& title,File& path) {
    choose(title,path,"*",FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,
           [this,&path](File f){path=f;setStatus(f.getFileName()+" selected.");savePreferences();});
}

void selectSampleFolder() {
    PopupMenu menu;
    menu.addItem(1,"Add folder...");
    if(!sampleRoots.isEmpty()){
        PopupMenu remove;
        for(int i=0;i<sampleRoots.size();++i)remove.addItem(10+i,sampleRoots[i].getFullPathName());
        menu.addSubMenu("Remove folder",remove);
    }
    popup(menu,poolFolderName,[this](int choice){
        if(choice==1){
            choose("Add Sample Pool folder",workspaceSamples,"*",FileBrowserComponent::openMode|FileBrowserComponent::canSelectDirectories,
                [this](File path){
                    workspaceSamples=path;
                    sampleRoots.addIfNotAlreadyThere(path);
                    sampleFiles.openRoot(path);
                    savePreferences();refreshSamplePool();
                });
        }else if(choice>=10 && isPositiveAndBelow(choice-10,sampleRoots.size())){
            sampleRoots.remove(choice-10);
            workspaceSamples=sampleRoots.isEmpty()?File{}:sampleRoots.getLast();
            savePreferences();refreshSamplePool();
        }
    });
}

void normaliseSample(int t) {
    if(t<0 || t>=project.count || !project.channels[t].sample || project.channels[t].locked)return;
    auto raw=project.channels[t].sample;
    const float peak=raw->audio.getMagnitude(0,raw->audio.getNumSamples());
    if(peak<.0001f){setStatus("No audible signal to normalize.");return;}
    AudioBuffer<float> data(raw->audio);
    data.applyGain(.98f/peak);
    WavAudioFormat wave;MemoryBlock bytes;
    std::unique_ptr<AudioFormatWriter> writer(wave.createWriterFor(new MemoryOutputStream(bytes,false),raw->rate,
                                                          (unsigned)data.getNumChannels(),24,{},0));
    if(!writer || !writer->writeFromAudioSampleBuffer(data,0,data.getNumSamples()))return;
    writer.reset();
    MemoryInputStream input(bytes,false);
    if(auto normal=decodeSample(input,raw->name)){
        normal->edit=raw->edit;selectTrack(t);commitAudio(normal,false,laneTrack().gate);setStatus("Sample normalized to -0.18 dBFS.");
    }
}

void editSampleExternally(int t) {
    if(!sampleEditor.existsAsFile()){setStatus("Choose a sample editor in Settings > File.");return;}
    if(!project.channels[t].sample)return;
    auto& sample=*project.channels[t].sample;
    auto extension=File::createFileWithoutCheckingPath(sample.name).getFileExtension();
    if(sample.source.getSize()>12 && std::memcmp(sample.source.getData(),"RIFF",4)==0)extension=".wav";
    auto dir=scanPathFile().getSiblingFile("SampleEdits");
    if(dir.createDirectory().failed())return;
    const auto file=dir.getNonexistentChildFile("Edit-"+String(t+1),extension);
    if(file.replaceWithData(sample.source.getData(),sample.source.getSize()) &&
       sampleEditor.startAsProcess(file.getFullPathName().quoted()))
        setStatus("Opened an editable copy. Drop the edited file back into the Sample track to use it.");
    else setStatus("Unable to open the configured sample editor.");
}

void openSampleEditor(int t) {
    if(!isPositiveAndBelow(t,project.count))return;
    selectTrack(t);showMatrix(false);selectDock(true);
}
File prefsFile() const {return scanPathFile().getSiblingFile("workflow.xml");}
void savePreferences() {
    XmlElement xml("Settings");
    xml.setAttribute("midi",engine.midiPort);xml.setAttribute("mic",engine.micPort);
    xml.setAttribute("explicitMidiDevices",engine.explicitMidiDevices);
    for(const auto& id:fxPanel.favouriteIds())xml.createNewChildElement("vstFavourite")->setAttribute("id",id);
    for(auto id:engine.enabledMidi)xml.createNewChildElement("midiInput")->setAttribute("id",id);
    xml.setAttribute("midiFilter",engine.midiChannelFilter.load());xml.setAttribute("velocityCurve",engine.velocityCurve.load());
    xml.setAttribute("forwardPerformance",engine.forwardPerformance.load());xml.setAttribute("playSelectedLive",engine.playSelectedLive.load());
    xml.setAttribute("compensateRecording",engine.compensateRecording.load());
    xml.setAttribute("sampleSubfolders",includeSubfolders);
    xml.setAttribute("previewVolume",engine.browserLevel.load());
    xml.setAttribute("sampleSort",int(sampleFiles.sort));
    xml.setAttribute("sampleAscending",sampleFiles.ascending);
    xml.setAttribute("sampleExtensions",sampleFiles.showExtension);
    xml.setAttribute("sampleSortColumn",sampleFiles.showColumn);
    xml.setAttribute("inputChannel",engine.inputChannel.load());xml.setAttribute("audioOffset",engine.audioOffsetMs.load());
    xml.setAttribute("inputMonitoring",engine.inputMonitoring.load());
    xml.setAttribute("computerKeys",computerKeys);xml.setAttribute("displayZoom",displayZoom);
    xml.setAttribute("staffLight",roll.staffLight);
    xml.setAttribute("staffNames",roll.staffNames);
    xml.setAttribute("staffTint",String::toHexString(int64(roll.staffTint.getARGB())));
    xml.setAttribute("parameterHeight",roll.preferredParameterHeight);
    xml.setAttribute("drumLabelWidth",roll.drumLabelWidth);
    xml.setAttribute("trackWidth",preferredTrackWidth);xml.setAttribute("inspectorWidth",preferredInspectorWidth);
    xml.setAttribute("noteColour",String::toHexString(int64(roll.noteTint.getARGB())));
    writeWorkspacePrefs(xml);
    xml.setAttribute("countIn",engine.countInBars.load());xml.setAttribute("clickSound",engine.clickSound.load());
    xml.setAttribute("clickRhythm",engine.clickRhythm.load());xml.setAttribute("clickRhythmVersion",2);xml.setAttribute("quantize",recordQuantize);
    xml.setAttribute("recordOffset",recordOffset);xml.setAttribute("overdub",recordOverdub);
    xml.setAttribute("reduceLatency",engine.reduceLatency.load());xml.setAttribute("keyFollowing",keyFollowing);
    xml.setAttribute("showQuickAction",showQuickAction);
    xml.setAttribute("peakLabels",peakLabels);xml.setAttribute("meterFloor",meterFloor);
    xml.setAttribute("editor",sampleEditor.getFullPathName());xml.setAttribute("sampleFolder",workspaceSamples.getFullPathName());
    for(const auto& folder:sampleRoots)xml.createNewChildElement("sampleRoot")->setAttribute("path",folder.getFullPathName());
    xml.setAttribute("ffmpeg",ffmpegTool.getFullPathName());
    xml.setAttribute("inspectorEffectsOpen",effectsOpen);
    xml.setAttribute("parameterSnapTime",roll.snapParameterTime);
    xml.setAttribute("contrast",highContrast);xml.setAttribute("notePreview",roll.notePreviewEnabled);
    xml.setAttribute("recent",recent.joinIntoString("\n"));
    xml.setAttribute("recordOnlyClick",engine.clickRecordingOnly.load());
    xml.setAttribute("stopReturns",stopReturnsToMarker);xml.setAttribute("seekDuringPlayback",seekWhilePlaying);
    for(const auto& [command,key]:shortcuts){
        auto* node=xml.createNewChildElement("shortcut");node->setAttribute("command",command);node->setAttribute("key",key.getTextDescription());
    }
    for(auto [command,cc]:midiAssignments){
        auto* node=xml.createNewChildElement("midiControl");node->setAttribute("command",command);node->setAttribute("cc",cc);
    }
    prefsFile().getParentDirectory().createDirectory();xml.writeTo(prefsFile());
}
void loadPreferences() {
    auto xml=parseXML(prefsFile());if(!xml)return;
    StringArray favourites;
    for(const auto* item:xml->getChildWithTagNameIterator("vstFavourite"))
        if(auto id=item->getStringAttribute("id");id.isNotEmpty())favourites.addIfNotAlreadyThere(id);
    fxPanel.setFavourites(std::move(favourites));
    engine.midiPort=xml->getStringAttribute("midi");engine.micPort=xml->getStringAttribute("mic");
    engine.explicitMidiDevices=xml->getBoolAttribute("explicitMidiDevices");
    for(auto* item:xml->getChildWithTagNameIterator("midiInput"))
        engine.enabledMidi.addIfNotAlreadyThere(item->getStringAttribute("id"));
    engine.midiChannelFilter=jlimit(0,16,xml->getIntAttribute("midiFilter"));
    engine.velocityCurve=jlimit(0,3,xml->getIntAttribute("velocityCurve",1));
    engine.forwardPerformance=xml->getBoolAttribute("forwardPerformance",true);
    engine.playSelectedLive=xml->getBoolAttribute("playSelectedLive",true);
    engine.compensateRecording=xml->getBoolAttribute("compensateRecording",true);
    includeSubfolders=xml->getBoolAttribute("sampleSubfolders",true);
    engine.browserLevel=jlimit(0.f,1.f,float(xml->getDoubleAttribute("previewVolume",.6)));
    sampleVolume.setValue(Decibels::gainToDecibels(engine.browserLevel.load(),-60.f),dontSendNotification);
    sampleFiles.sort=SampleTree::Sort(jlimit(0,6,xml->getIntAttribute("sampleSort")));
    sampleFiles.ascending=xml->getBoolAttribute("sampleAscending",true);
    sampleFiles.showExtension=xml->getBoolAttribute("sampleExtensions",true);
    sampleFiles.showColumn=xml->getBoolAttribute("sampleSortColumn");
    updatePoolLevel();
    engine.inputChannel=jlimit(0,1023,xml->getIntAttribute("inputChannel"));
    engine.audioOffsetMs=jlimit(-500,500,xml->getIntAttribute("audioOffset"));
    engine.inputMonitoring=xml->getBoolAttribute("inputMonitoring");
    computerKeys=xml->getBoolAttribute("computerKeys");
    keyboardBtn.setToggleState(computerKeys,dontSendNotification);
    displayZoom=jlimit(80,150,xml->getIntAttribute("displayZoom",100));
    roll.staffLight=xml->getBoolAttribute("staffLight");
    roll.staffNames=xml->getBoolAttribute("staffNames",true);
    roll.staffTint=Colour(uint32(xml->getStringAttribute("staffTint").getHexValue64()));
    roll.preferredParameterHeight=jlimit(90,410,xml->getIntAttribute("parameterHeight",Roll::defaultParameterHeight));
    roll.drumLabelWidth=jlimit(Roll::minDrumLabelWidth,Roll::maxDrumLabelWidth,
                               xml->getIntAttribute("drumLabelWidth",Roll::defaultDrumLabelWidth));
    preferredTrackWidth=jlimit(0,480,xml->getIntAttribute("trackWidth"));
    preferredInspectorWidth=jlimit(0,560,xml->getIntAttribute("inspectorWidth"));
    if(auto colour=xml->getStringAttribute("noteColour").getHexValue64())roll.noteTint=Colour(uint32(colour));
    readWorkspacePrefs(*xml);
    engine.countInBars=jlimit(0,4,xml->getIntAttribute("countIn"));
    engine.clickSound=jlimit(0,2,xml->getIntAttribute("clickSound"));
    const int rhythm=xml->getIntAttribute("clickRhythm",1);
    engine.clickRhythm=xml->getIntAttribute("clickRhythmVersion")>=2
        ?jlimit(0,int(clickChoices.size())-1,rhythm):std::array{1,0,8,7}[size_t(jlimit(0,3,rhythm))];
    recordQuantize=jlimit(0,ppq,xml->getIntAttribute("quantize"));
    if(recordQuantize!=48 && recordQuantize!=24 && recordQuantize!=12 && recordQuantize!=32)recordQuantize=0;
    recordOffset=jlimit(-500,500,xml->getIntAttribute("recordOffset"));recordOverdub=xml->getBoolAttribute("overdub",true);
    engine.reduceLatency=xml->getBoolAttribute("reduceLatency");keyFollowing=xml->getBoolAttribute("keyFollowing",true);
    showQuickAction=xml->getBoolAttribute("showQuickAction",true);
    peakLabels=xml->getBoolAttribute("peakLabels",true);meterFloor=jlimit(-84,-12,xml->getIntAttribute("meterFloor",-60));
    const auto path=[&](const char* field){auto s=xml->getStringAttribute(field);return s.isNotEmpty()?File(s):File();};
    sampleEditor=path("editor");workspaceSamples=path("sampleFolder");ffmpegTool=path("ffmpeg");
    sampleRoots.clear();
    for(auto* item:xml->getChildWithTagNameIterator("sampleRoot")){
        const auto folder=item->getStringAttribute("path");
        if(File::isAbsolutePath(folder))sampleRoots.addIfNotAlreadyThere(File(folder));
    }
    if(sampleRoots.isEmpty() && workspaceSamples!=File())sampleRoots.add(workspaceSamples);
    if(!sampleRoots.isEmpty())sampleFiles.openRoot(sampleRoots.getFirst());
    effectsOpen=xml->getBoolAttribute("inspectorEffectsOpen",true);
    roll.snapParameterTime=xml->getBoolAttribute("parameterSnapTime",true);
    updateParameterSnap();
    highContrast=xml->getBoolAttribute("contrast");roll.highContrast=highContrast;
    roll.notePreviewEnabled=xml->getBoolAttribute("notePreview",true);
    notePreview.setToggleState(roll.notePreviewEnabled,dontSendNotification);
    recent=StringArray::fromLines(xml->getStringAttribute("recent"));recent.removeEmptyStrings();
    engine.clickRecordingOnly=xml->getBoolAttribute("recordOnlyClick");
    stopReturnsToMarker=xml->getBoolAttribute("stopReturns",true);seekWhilePlaying=xml->getBoolAttribute("seekDuringPlayback",true);
    for(auto* node:xml->getChildWithTagNameIterator("shortcut")){
        auto key=KeyPress::createFromDescription(node->getStringAttribute("key"));
        const auto command=node->getIntAttribute("command");
        if(command>0 && command<=commandTitles().size() && commandTitles()[command-1].isNotEmpty() && key.isValid() && command!=26)shortcuts[command]=key;
    }
    for(auto* node:xml->getChildWithTagNameIterator("midiControl")){
        const auto command=node->getIntAttribute("command");
        if(command>0 && command<=4)midiAssignments[command]=node->getIntAttribute("cc");
    }
}
void gridForRecord() {
    PopupMenu menu;
    for(auto [id,value,name]:std::array<std::tuple<int,int,const char*>,5>{{{1,0,"Off"},{2,48,"1/8"},{3,24,"1/16"},{4,12,"1/32"},{5,32,"Triplet"}}})
        menu.addItem(id,name,true,recordQuantize==value);
    popup(menu,editMenu,[this](int id){recordQuantize=std::array{0,48,24,12,32}[id-1];savePreferences();});
}
void editRecordOffset() {
    editText("Recording MIDI offset (+ ms advances)",String(recordOffset),[this](String input){
        recordOffset=jlimit(-500,500,input.getIntValue());savePreferences();
    });
}
void selectMidiInput() {showMidiDeviceMenu(optionsMenu);}
void chooseVSTFolder() {
    choose("VST3 search folder",{},"*",FileBrowserComponent::openMode|FileBrowserComponent::canSelectDirectories,[this](File dir){
        auto path=scanPathFile();path.getParentDirectory().createDirectory();
        auto list=StringArray::fromLines(path.loadFileAsString());list.removeEmptyStrings();
        list.addIfNotAlreadyThere(dir.getFullPathName());path.replaceWithText(list.joinIntoString("\n"));
        setStatus("Saved VST3 folder.");
    });
}
void refreshInterface(){
    pluginWindows.clear();refresh();repaint();setStatus("Closed plugin editors and refreshed the interface.");
}

void exportSettings(bool quick=false) {
    std::vector<ExportTimeline> timelines;
    const auto add=[&](String name,std::vector<int> patterns,bool useLoop,bool preferred=false){
        ExportTimeline timeline;
        timeline.preferred=preferred;
        timeline.name=name;timeline.patterns=std::move(patterns);
        StringArray names;
        for(const auto id:timeline.patterns){
            const auto& p=project.patterns[size_t(id)];
            names.add(p.name);
            for(int bar=0;bar<p.bars;++bar)timeline.bars.emplace_back(timeline.length+p.barTick(bar),p.meterForBar(bar));
            int end=0;
            const int firstLane=quick?currentLane():0,lastLane=quick?firstLane+1:project.count;
            for(int lane=firstLane;lane<lastLane;++lane){
                for(const auto& note:p.lanes[size_t(lane)])if(!note.muted)end=std::max(end,note.tick+note.length);
                if(p.recordings[size_t(lane)] || p.frozenAudio[size_t(lane)])end=p.length();
            }
            if(end>0)timeline.end=timeline.length+std::min(p.length(),end);
            timeline.length+=p.length();
        }
        timeline.patternNames=names.joinIntoString("  ·  ");
        if(timeline.end<=0)timeline.end=timeline.length;
        if(useLoop && viewLoopEnabled()){
            const auto loop=fitLoop(viewLoopRegion(),timeline.length);
            if(loop.valid()){timeline.start=loop.start;timeline.end=loop.end;}
        }
        timelines.push_back(std::move(timeline));
    };
    add(patternData().name,{pattern},true);
    if(!quick && project.patterns.size()>1){
        std::vector<int> selected,all;
        for(int id=0;id<int(project.patterns.size());++id)if(!project.patterns[id].deactivated){
            all.push_back(id);
            if(matrix.pickedPatterns&(uint64_t{1}<<id))selected.push_back(id);
        }
        if(selected.size()>1)add("Selected patterns ("+String(int(selected.size()))+")",selected,false,true);
        for(const int id:selected)if(id!=pattern)add(project.patterns[size_t(id)].name,{id},false);
        if(all.size()>1 && all!=selected)add("All active patterns",std::move(all),false);
    }
    std::vector<std::vector<int>> sources;
    for(const auto& timeline:timelines)sources.push_back(timeline.patterns);
    showDialog("Export settings",std::make_unique<ExportSettingsPanel>(quick,std::move(timelines),
        [this,quick,sources=std::move(sources),revision=trackRevision](ExportSettingsData data){
        if(revision!=trackRevision)return;
        const auto selected=sources[size_t(data.source)];
        if(data.format==4 && !ffmpegTool.existsAsFile()){setStatus("Choose FFmpeg in Settings > File to encode MP3.");return;}
        if(quick && track<0){setStatus("Choose a track first.");return;}
        const String ext=StringArray{"wav","ogg","mid","mp3"}[data.format-1];
        const bool batchMidi=data.format==3 && (data.scope==3 || (!quick && data.scope==2));
        if(data.scope==2 && track<0){setStatus("Choose a track first.");return;}
        if(batchMidi || data.scope==3){
            choose(batchMidi?"Choose folder for MIDI tracks":"Export individual tracks",workingDirectory(),"*",
                FileBrowserComponent::openMode|FileBrowserComponent::canSelectDirectories,
                [this,data,quick,batchMidi,selected,revision](File folder){
                    if(revision==trackRevision)customExport(data,quick,batchMidi?folder:folder.getNonexistentChildFile("PocketPattern-Stems",""),selected);
                });
        }else choose("Export "+ext.toUpperCase(),workingDirectory().getChildFile(baseName()+"."+ext),"*."+ext,
            FileBrowserComponent::saveMode|FileBrowserComponent::canSelectFiles|FileBrowserComponent::warnAboutOverwriting,
            [this,data,quick,ext,selected,revision](File file){
                if(revision==trackRevision)customExport(data,quick,file.withFileExtension(ext),selected);
            });
    }));
}

static bool transcodeExport(const File& source,const File& target,ExportSettingsData spec,int64 start,int64 samples,
                            const File& encoder,const std::function<void(double)>& progress) {
    AudioFormatManager manager;manager.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> reader(manager.createReaderFor(source));
    if(!reader || start>=reader->lengthInSamples || samples<1)return false;
    samples=std::min(samples,reader->lengthInSamples-start);
    const int channels=spec.mono?1:2;
    double ratio=reader->sampleRate/spec.rate;
    AudioBuffer<float> input(2,16384),out(channels,4096);
    const int64 end=std::llround(samples/ratio);
    const auto read=[&](int64 pos,int n){
        input.clear();return reader->read(&input,0,n,pos,true,true);
    };
    float gain=1;
    if(spec.normalize){
        float peak=0.f;
        for(int64 frames=0;frames<samples;frames+=input.getNumSamples()){
            const int n=(int)std::min<int64>(input.getNumSamples(),samples-frames);
            if(!read(start+frames,n))return false;
            progress(.25*double(frames+n)/samples);
            if(spec.mono){for(int i=0;i<n;++i)peak=std::max(peak,std::abs((input.getSample(0,i)+input.getSample(1,i))*.5f));}
            else peak=std::max(peak,input.getMagnitude(0,n));
        }
        if(peak>.00001f)gain=.98f/peak;
    }
    auto writeWave=[&](const File& path,bool ogg){
        TemporaryFile staged(path);
        WavAudioFormat wav;OggVorbisAudioFormat vorbis;
        auto& codec=ogg?static_cast<AudioFormat&>(vorbis):static_cast<AudioFormat&>(wav);
        auto stream=staged.getFile().createOutputStream();
        if(!stream)return false;
        std::unique_ptr<AudioFormatWriter> writer(codec.createWriterFor(stream.get(),spec.rate,(unsigned)channels,24,{},ogg?6:0));
        if(!writer)return false;
        stream.release();
        for(int64 pos=0;pos<end;){
            const int frames=(int)std::min<int64>(out.getNumSamples(),end-pos);
            const int64 floor=(int64)(pos*ratio);
            const int inputFrames=(int)std::min<int64>(samples-floor,(int)std::ceil((frames+1)*ratio)+2);
            if(inputFrames<=0 || !read(start+floor,inputFrames))return false;
            for(int c=0;c<channels;++c) for(int i=0;i<frames;++i){
                const double at=(pos+i)*ratio-floor;
                const int a=jlimit(0,inputFrames-1,(int)at),b=std::min(a+1,inputFrames-1);
                const float mix=float(jlimit(0.,1.,at-a));
                const auto sample=[&](int ch){return (input.getSample(ch,a)*(1-mix)+input.getSample(ch,b)*mix);};
                const float value=spec.mono?(sample(0)+sample(1))*.5f:sample(c);
                out.setSample(c,i,value*gain);
            }
            if(!writer->writeFromAudioSampleBuffer(out,0,frames))return false;
            pos+=frames;
            progress(.25+.69*double(pos)/end);
        }
        writer.reset();return staged.overwriteTargetFileWithTemporary();
    };
    if(spec.format!=4)return writeWave(target,spec.format==2);
    TemporaryFile wav(".wav");
    if(!writeWave(wav.getFile(),false))return false;
    TemporaryFile result(target,TemporaryFile::useHiddenFile);
    ChildProcess convert;
    if(!convert.start({encoder.getFullPathName(),"-y","-v","error","-i",wav.getFile().getFullPathName(),"-c:a","libmp3lame","-q:a","2","-f","mp3",result.getFile().getFullPathName()},0))return false;
    if(!convert.waitForProcessToFinish(120000)){convert.kill();return false;}
    return convert.getExitCode()==0 && result.overwriteTargetFileWithTemporary();
}

void beginExport(ExportProgress::Task task) {
    if(exportTask)return;
    exportTask=std::make_unique<ExportProgress>(*this,std::move(task),[self=Component::SafePointer<Workstation>(this)](String result){
        MessageManager::callAsync([self,result=std::move(result)]{
            if(self){
                self->exportTask.reset();
                self->setStatus(result);
            }
        });
    });
    exportTask->launchThread();
}
void customExport(ExportSettingsData spec,bool quick,const File& target,const std::vector<int>& sources) {
    if(sources.empty())return;
    if(exportTask)return;
    if(recLane>=0)finishRecording();
    const bool midi=spec.format==3;
    const bool batchMidi=midi && (spec.scope==3 || (!quick && spec.scope==2));
    if(!midi)engine.snapshotPlugins(project);
    auto copy=project;
    copy.chain=sources;
    const bool sequence=sources.size()>1;
    const int exportPattern=sources.front();
    copy.activatePatternRack(exportPattern);
    if(sequence && !midi && !copy.chainRackCompatible()){
        setStatus("For audio export, freeze tracks with different instruments or effects across the selected patterns.");return;
    }
    TrackMask mask=(TrackMask{1}<<copy.count)-1;
    if(spec.scope==2) {
        if(track<0){setStatus("Choose a track first.");return;}
        mask=batchMidi?trackMask(track):(TrackMask{1}<<track);
        if(!midi)for(int i=0;i<copy.count;++i){copy.channels[i].mute=i!=track;copy.channels[i].solo=false;}
    }
    if(!spec.effects) {
        for(auto& t:copy.channels){
            t.mix.fx.fill(false);
            for(auto& insert:t.externalEffects)insert.bypassed=true;
        }
        copy.master.fx.fill(false);
        for(auto& p:copy.patterns)for(auto& f:p.frozenAudio)f.reset();
    }
    auto plan=makePlan(copy,exportPattern,sequence,!midi);
    const int from=jlimit(0,plan.length,spec.startTick);
    const int to=jlimit(0,plan.length,spec.endTick);
    if(from>=to){setStatus("Select a non-empty export range.");return;}
    if(spec.format==3){
        Plan slice; slice.length=to-from;
        for(auto span:plan.spans)if(span.start+span.length>from && span.start<to){
            const int end=std::min(to,span.start+span.length),start=std::max(from,span.start);
            span.start=start-from;span.length=end-start;slice.spans.push_back(span);
        }
        std::array<HeldMidi,tracks> playing{};
        slice.mpe=plan.mpe;
        for(const auto& e:plan.events){
            if(e.tick>=from)break;
            if(!(mask&(TrackMask{1}<<e.track)))continue;
            playing[e.track].apply(e);
            if(e.controller>=0){auto setup=e;setup.tick=0;slice.events.push_back(setup);}
        }
        for(int t=0;t<copy.count;++t)for(int channel=1;channel<=(slice.mpe[t]?16:1);++channel){
            const auto index=size_t(channel-1);
            const int value=playing[t].bend[index];
            if(value!=8192)slice.events.push_back({0,t,0,0,false,value,channel});
            for(int key=0;key<128;++key)
                if(const auto velocity=playing[t].velocity[index][size_t(key)];velocity>0)
                    slice.events.push_back({0,t,key,velocity,true,-1,channel});
        }
        for(auto e:plan.events)if(e.tick>=from && e.tick<to && (mask&(TrackMask{1}<<e.track))){
            playing[e.track].apply(e);
            e.tick-=from;slice.events.push_back(e);
        }
        for(int t=0;t<copy.count;++t)for(int channel=1;channel<=(slice.mpe[t]?16:1);++channel)
            for(int key=0;key<128;++key)
                if(playing[t].velocity[size_t(channel-1)][size_t(key)]>0)
                    slice.events.push_back({slice.length,t,key,0,false,-1,channel});
        const auto meter=plan.meters.upper_bound(from);
        if(meter!=plan.meters.begin())slice.meters[0]=std::prev(meter)->second;
        for(auto [tick,m]:plan.meters)if(tick>from && tick<to)slice.meters[tick-from]=m;
        slice.updateTimes();
        beginExport([copy=std::move(copy),slice=std::move(slice),target,batchMidi,mask](ExportProgress& task){
            task.setStatusMessage("Writing MIDI...");
            if(!batchMidi)return writeMidi(copy,slice,target)?String("MIDI exported."):String("MIDI export failed.");
            const int total=std::popcount(mask);
            int done=0;
            const int written=writeMidiTracks(copy,slice,target,mask,[&](int){
                ++done;
                task.setProgress(double(done)/total);
                task.setStatusMessage("MIDI tracks processed: "+String(done)+" / "+String(total));
            });
            if(written!=total)return String(written)+" / "+String(total)+" MIDI files written. Check the destination folder.";
            return String(written)+" MIDI "+(written==1?"track exported.":"tracks exported.");
        });
        return;
    }
    auto renderer=std::make_shared<Engine>();
    renderer->sync(copy,exportPattern,sequence,true);
    String issue;
    for(int lane=0;lane<copy.count;++lane){
        const bool needsLiveRack=std::any_of(plan.spans.begin(),plan.spans.end(),[&](const Span& span){
            const auto& source=copy.patterns[size_t(span.pattern)];
            return !source.deactivated && !source.frozenAudio[size_t(lane)] &&
                (!source.lanes[size_t(lane)].empty() || source.recordings[size_t(lane)]!=nullptr);
        });
        if(!needsLiveRack)continue;
        const auto& channel=copy.channels[size_t(lane)];
        if(channel.sound==Sound::plug && channel.plugin.name.isNotEmpty() && !channel.instrumentBypassed &&
           !renderer->loadPlugin(lane,channel.plugin,channel.state,issue,channel.instrumentAutomationId)){
            setStatus("Export could not initialize "+channel.plugin.name+". "+issue);
            return;
        }
        for(int index=0;index<int(channel.externalEffects.size());++index){
            const auto& effect=channel.externalEffects[size_t(index)];
            if(!effect.bypassed &&
               !renderer->loadEffect(lane,index,effect,issue)){
                setStatus("Export could not initialize "+effect.description.name+". "+issue);
                return;
            }
        }
    }
    engine.pause();
    beginExport([renderer=std::move(renderer),copy=std::move(copy),plan,spec,target,mask,from,to,encoder=ffmpegTool](ExportProgress& task){
        task.setStatusMessage("Rendering audio...");
        TemporaryFile staged(spec.scope==3?".stems":".wav");
        String error;
        if(!renderer->exportAudio(copy,plan,staged.getFile(),spec.scope==3,error,mask,
                                  [&](double ratio){task.setProgress(ratio*.78);})){
            if(spec.scope==3)staged.getFile().deleteRecursively();
            return error;
        }
        const int64 first=std::llround(plan.secondsAt(from)*48000.);
        const int64 count=std::llround(plan.secondsAt(to)*48000.)-first;
        bool done=true;
        task.setStatusMessage("Writing export files...");
        if(spec.scope==3){
            auto files=staged.getFile().findChildFiles(File::findFiles,false,"*.wav");
            done=!files.isEmpty() && target.createDirectory().wasOk();
            const String ext=StringArray{"wav","ogg","mid","mp3"}[spec.format-1];
            for(int i=0;done && i<files.size();++i){
                const auto& file=files[i];
                done=transcodeExport(file,target.getChildFile(file.getFileNameWithoutExtension()+"."+ext),spec,first,count,
                                     encoder,[&](double ratio){task.setProgress(.78+.22*(i+ratio)/files.size());});
            }
            staged.getFile().deleteRecursively();
        }else done=transcodeExport(staged.getFile(),target,spec,first,count,encoder,
                                   [&](double ratio){task.setProgress(.78+.22*ratio);});
        return done?"Exported "+target.getFileName():spec.format==4
            ?String("MP3 encoding failed. Check Settings > File and verify FFmpeg includes libmp3lame.")
            :String("Unable to encode the requested export.");
    });
}
