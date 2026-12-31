ComboBox parameterTakeSelector;
TextButton inspectorTab,samplePoolTab,fxTab,parameterOptions,parameterSelect,parameterPencil,parameterErase,lastTweak;
TextButton envelopeSnap;
struct ParameterComboBox final : ComboBox {
    std::function<void()> showOptions;
    void mouseDown(const MouseEvent& e) override {
        if(e.mods.isPopupMenu() && showOptions){showOptions();return;}
        ComboBox::mouseDown(e);
    }
};
ComboBox parameterSource;
ParameterComboBox parameterBox;
Label parameterValue;
bool parameterFxMode=false,showActiveEnvelopes=false;
int midiParameter=0;
FxParameterKey lastSelectedParameter;
uint32_t lastParameterRevision=0;
std::optional<PluginParameterInfo> automationParameter;
std::vector<PluginParameterInfo> envelopeParameters;
StringArray parameterPlugins,parameterLoadedIds;
int parameterCatalogLane=-1;
unsigned parameterCatalogRevision=0;
ThreadPool poolWorkers{2};
std::shared_ptr<std::atomic<unsigned>> poolGeneration=std::make_shared<std::atomic<unsigned>>(0);
std::shared_ptr<std::atomic<unsigned>> decodeGeneration=std::make_shared<std::atomic<unsigned>>(0);
TextEditor poolSearch;
Array<File> poolIndex;
bool includeSubfolders=true,poolQueued=false,poolScanning=false,poolIndexed=false;
TextButton poolRescan;
ListBox sampleList;
int sidebarPage=0;
FxPanel fxPanel;
SampleTree sampleFiles;
TextButton poolLoop,poolRepeat,sampleListen,sampleStop,sampleUse,sampleFolder,poolFolderName,poolSort,poolSortOrder;
Label poolLevel;
Slider sampleVolume;
Component sampleOverlay;
class PoolWaveform final : public Component {
public:
    std::shared_ptr<Sample> audio;
    std::function<void()> rangeChanged;
    std::function<void(int)> seek;
    int first=0,last=0,anchor=0;
    float progress=-1.f;
    bool seeking=false;
    bool hasRange() const {return last>first;}
    void clearRange() {first=last=0;repaint();}
    int position(int x) const {
        return jlimit(0,audio->audio.getNumSamples(),roundToInt((x-5)*double(audio->audio.getNumSamples())/std::max(1,getWidth()-10)));
    }
    void mouseDown(const MouseEvent& event) override {
        grabKeyboardFocus();
        if(!audio)return;
        seeking=event.mods.isPopupMenu();
        if(seeking){if(seek)seek(position(event.x));return;}
        if(event.getNumberOfClicks()>1){clearRange();if(rangeChanged)rangeChanged();return;}
        anchor=position(event.x);
    }
    void mouseDrag(const MouseEvent& event) override {
        if(!audio || !event.mods.isLeftButtonDown() || !event.mouseWasDraggedSinceMouseDown())return;
        const auto next=position(event.x);first=std::min(anchor,next);last=std::max(anchor,next);repaint();
    }
    void mouseUp(const MouseEvent& event) override {if(!seeking && event.mouseWasDraggedSinceMouseDown() && rangeChanged)rangeChanged();seeking=false;}
    std::shared_ptr<Sample> material() const {
        if(!audio || !hasRange())return audio;
        WavAudioFormat wave;
        MemoryBlock bytes;
        std::unique_ptr<AudioFormatWriter> out(wave.createWriterFor(new MemoryOutputStream(bytes,false),audio->rate,
                    unsigned(audio->audio.getNumChannels()),24,{},0));
        if(!out || !out->writeFromAudioSampleBuffer(audio->audio,first,last-first))return {};
        out.reset();
        MemoryInputStream input(bytes,false);
        return decodeSample(input,File::createFileWithoutCheckingPath(audio->name).getFileNameWithoutExtension()+" (selection).wav");
    }
    void paint(Graphics& g)override{
        g.fillAll(ui::surface(0xff27282a));
        if(!audio) {
            g.setFont(font(11));g.setColour(ui::subtle);
            g.drawText("Select a sample to preview",getLocalBounds(),Justification::centred);
        }
        if(!audio)return;
        const auto wave=getLocalBounds().reduced(5).withTrimmedBottom(17);
        const float mid=float(wave.getCentreY());
        const int frames=audio->audio.getNumSamples();
        if(frames<=0)return;
        const auto xAt=[&](int frame){return wave.getX()+wave.getWidth()*float(frame)/frames;};
        if(hasRange()) {
            g.setColour(Colour(0xff9ade7c).withAlpha(.24f));
            g.fillRect(xAt(first),float(wave.getY()),xAt(last)-xAt(first),float(wave.getHeight()));
        }
        g.setColour(ui::line);g.drawHorizontalLine(roundToInt(mid),1,float(getWidth()));
        g.setColour(ui::lightTheme?ui::mint:Colour(0xff8fcb78));
        for(int pixel=0;pixel<wave.getWidth();++pixel){
            const int count=int(audio->waveform.size());
            const int a=pixel*count/wave.getWidth(),b=std::max(a+1,(pixel+1)*count/wave.getWidth());
            const float height=std::min(1.f,*std::max_element(audio->waveform.begin()+a,audio->waveform.begin()+b))*wave.getHeight()*.48f;
            g.drawVerticalLine(wave.getX()+pixel,mid-height,mid+height);
        }
        if(progress>=0){
            const auto x=roundToInt(xAt(roundToInt(frames*progress)));
            g.setColour(ui::text);g.drawVerticalLine(x,float(wave.getY()),float(wave.getBottom()));
        }
        g.setColour(ui::subtle);g.setFont(ui::font(12));
        auto tags=sampleTags(audio->name);
        String description=hasRange()?String(first/audio->rate,2)+" - "+String(last/audio->rate,2)+" s":String(audio->rate,0)+" Hz";
        if(tags.bpm>0)description+="  /  "+String(tags.bpm,0)+" BPM";
        if(tags.tonic>=0)description+="  /  "+pitchNames()[tags.tonic]+(tags.minor?"m":"");
        g.drawText(description,6,getHeight()-20,getWidth()-12,17,Justification::centredRight);
    }
};
PoolWaveform poolWaveform;
std::map<int,KeyPress> shortcuts;
int editDomain=0;
std::optional<Take> clipboardTake;
std::optional<Track> clipboardTrack;
bool trackClipboardNewest=false;
LaneTimeline clipboardTimeline;
std::shared_ptr<Sample> clipboardRecording;
std::vector<std::shared_ptr<Sample>> clipboardAudioTakes;
LaneTakes clipboardIdeas;
uint32 clipboardTint=0;
std::optional<LoopRegion> clipboardLoop;
std::array<Take,tracks> loopMaterial;
std::array<AudioExcerpt,tracks> loopAudio;
TrackMask loopTracks=0;
bool loopFocus=false,loopClipboardActive=false;
bool stopReturnsToMarker=true,seekWhilePlaying=true;

struct Document {
    Project project;
    File path;
    bool dirty=false;
    int lane=0,idea=0;
    String recoveryId;
    bool newRecordings=false;
    File recoveredLink;
};
std::vector<Document> documents;
ComboBox documentBox;
StringArray recent;
bool changingDocuments=false,sessionOpened=false;

bool sidebarShortcut(const KeyPress& key) const {
    const auto mods=key.getModifiers();
    const auto code=key.getKeyCode();
    const auto ch=key.getTextCharacter();
    if(!mods.isAltDown() || mods.isCommandDown() || mods.isCtrlDown() || mods.isShiftDown())return false;
    return code=='E' || code=='e' || code==0xb4 || ch==0xb4 || ch==0x301;
}
void cycleSidebar(){
    if(!inspectorVisible){inspectorVisible=true;resized();}
    const std::array<TextButton*,3> tabs{&inspectorTab,&samplePoolTab,&fxTab};
    tabs[size_t((sidebarPage+1)%3)]->onClick();
}
void initPanels() {
    button(*this,inspectorTab,"Track Inspector",[this]{sidebarPage=0;resized();repaint();});
    button(*this,samplePoolTab,"Sample Pool",[this]{
        if(sidebarPage!=1){sidebarPage=1;if(!poolScanning && !poolIndexed)refreshSamplePool();resized();repaint();}
        if(sampleList.isShowing())sampleList.grabKeyboardFocus();
    });
    button(*this,fxTab,"FX Browser",[this]{openFxBrowser();},"Browse and manage VST3 instruments and effects");
    for(auto* tab:{&inspectorTab,&samplePoolTab,&fxTab})tab->getProperties().set("solid",true);
    addChildComponent(fxPanel);
    fxPanel.scan=[this]{scanPlugins();};
    fxPanel.load=[this](const PluginDescription& type){if(track>=0)loadDescription(type,track,{});};
    fxPanel.favouritesChanged=[this]{savePreferences();};
    addChildComponent(sampleOverlay);
    label(sampleOverlay,poolLevel,"-4.4 dB",12,subtle);
    poolLevel.setJustificationType(Justification::centredRight);
    button(sampleOverlay,poolSortOrder,"Name", [this]{
        sampleFiles.ascending=!sampleFiles.ascending;savePreferences();filterPool();
    },"Reverse sort order");
    poolSortOrder.getProperties().set("folderRow",true);
    button(sampleOverlay,poolSort,"More", [this]{
        PopupMenu menu;
        const StringArray names{"Name","Date modified","Date last used","Size","Type","Rank","Place"};
        for(int i=0;i<names.size();++i)menu.addItem(i+1,names[i],true,int(sampleFiles.sort)==i);
        menu.addSeparator();
        menu.addItem(8,"Show sort column",true,sampleFiles.showColumn);
        menu.addItem(9,"Show file extensions",true,sampleFiles.showExtension);
        popup(menu,poolSort,[this](int id){
            if(id<=7){
                sampleFiles.sort=SampleTree::Sort(id-1);
                sampleFiles.ascending=id==1 || id==5 || id==7;
                sampleFiles.showColumn=id!=1;
            }else if(id==8)sampleFiles.showColumn=!sampleFiles.showColumn;
            else if(id==8)sampleFiles.showExtension=!sampleFiles.showExtension;
            savePreferences();filterPool();
        });
    },"Sample sorting");
    poolSort.getProperties().set("smallIcon",true);
    button(sampleOverlay,poolFolderName,"Choose sample folder...",[this]{selectSampleFolder();},"Choose the Sample Pool folder");
    poolFolderName.getProperties().set("folderRow",true);
    sampleOverlay.addAndMakeVisible(sampleList);sampleOverlay.addAndMakeVisible(poolWaveform);
    sampleList.setModel(&sampleFiles);sampleList.setRowHeight(25);sampleList.setRowSelectedOnMouseDown(false);sampleList.addKeyListener(this);
    sampleFiles.rebuild=[this]{filterPool();};
    poolWaveform.setWantsKeyboardFocus(true);
    poolWaveform.addKeyListener(this);
    sampleOverlay.addAndMakeVisible(poolSearch);
    poolSearch.setFont(font(13));poolSearch.setTextToShowWhenEmpty("Search files or folders",subtle);
    poolSearch.onTextChange=[this]{filterPool();};
    poolSearch.onEscapeKey=[this]{poolSearch.clear();sampleList.grabKeyboardFocus();};
    button(sampleOverlay,poolRescan,"Refresh samples",[this]{refreshSamplePool();},"Rescan this sample folder");
    poolRescan.getProperties().set("smallIcon",true);
    poolWaveform.seek=[this](int frame){
        const auto& w=poolWaveform;
        if(!w.audio)return;
        if(!engine.devices.getCurrentAudioDevice()){setStatus("Choose an output in Settings > Audio.");return;}
        poolQueued=false;
        const bool within=w.hasRange() && frame>=w.first && frame<w.last;
        updatePoolRepeatTiming();
        engine.previewSample(w.audio,within?w.first:0,within?w.last:0,frame);
        setStatus("Preview at "+String(frame/w.audio->rate,3)+" s");
    };
    sampleList.setColour(ListBox::backgroundColourId,panel);
    sampleFiles.selected=[this](int i){
        const auto ticket=++*decodeGeneration;
        poolQueued=false;
        if(!engine.editorPreview)engine.previewSample({});
        poolWaveform.audio.reset();poolWaveform.clearRange();
        sampleFiles.durationRow=-1;sampleFiles.seconds=0;
        const auto file=sampleFiles.sampleAt(i);
        if(file==File() || isPluginPreset(file))return;
        auto self=Component::SafePointer<Workstation>(this);
        poolWorkers.addJob(std::function<void()>([file,self,ticket,gen=decodeGeneration,i]{
            if(gen->load()!=ticket)return;
            auto input=file.createInputStream();
            auto audio=input?decodeSample(*input,file.getFileName()):nullptr;
            if(gen->load()!=ticket)return;
            MessageManager::callAsync([self,gen,ticket,file,audio,i]{
                if(!self || gen->load()!=ticket || self->poolSelectedFile()!=file)return;
                if(!audio){self->setStatus("Cannot decode "+file.getFileName()+" (96 MiB / 22M frames maximum).");return;}
                self->poolWaveform.audio=audio;
                self->sampleFiles.durationRow=i;
                self->sampleFiles.seconds=audio->audio.getNumSamples()/audio->rate;
                self->sampleList.repaint();self->poolWaveform.repaint();
                if(self->poolQueued && self->sampleOverlay.isShowing())self->previewPoolSelection();
            });
        }));
    };
    sampleFiles.activate=[this](int row){
        const auto file=sampleFiles.sampleAt(row);
        if(file==File())return;
        if(isPluginPreset(file)){setStatus("Drag this preset onto its plug-in editor.");return;}
        sampleFiles.use(file);
        if(row!=sampleList.getSelectedRow())sampleList.selectRow(row);
        if(poolWaveform.audio)previewPoolSelection();else poolQueued=true;
    };
    button(sampleOverlay,sampleListen,"Play",[this]{sampleList.grabKeyboardFocus();previewPoolSelection();},"Preview sample or waveform selection");
    button(sampleOverlay,sampleStop,"Stop",[this]{sampleList.grabKeyboardFocus();poolQueued=false;engine.pauseSamplePreview(true);},"Pause sample preview. Ctrl+Space resumes.");
    button(sampleOverlay,poolLoop,"Loop",[this]{sampleList.grabKeyboardFocus();setSamplePreviewMode(1);},"Loop the sample selection.");
    button(sampleOverlay,poolRepeat,"Repeat",[this]{sampleList.grabKeyboardFocus();setSamplePreviewMode(2);},"Play the whole sample, then retrigger on a bar boundary.");
    slider(sampleOverlay,sampleVolume,-60,0,.1," dB",[this](float db){
        engine.browserLevel=Decibels::decibelsToGain(db,-60.f);updatePoolLevel();
    });
    sampleVolume.setTextBoxStyle(Slider::NoTextBox,false,0,0);
    sampleVolume.setValue(Decibels::gainToDecibels(engine.browserLevel.load(),-60.f),dontSendNotification);
    sampleVolume.onDragEnd=[this]{savePreferences();};
    updatePoolLevel();
    button(sampleOverlay,sampleFolder,"Load sample",[this]{selectSampleFolder();},"Choose sample folder");
    button(sampleOverlay,sampleUse,"Use sample",[this]{
        if(auto sample=poolWaveform.material())placePoolSample(std::move(sample),currentLane(),std::max(0,marker));
        else setStatus("Select a sample first.");
    },"Insert the sample or selection into a Sample track");
    poolWaveform.rangeChanged=[this]{
        if(!engine.editorPreview && engine.browserProgress.load()>=0.f)previewPoolSelection();
    };
    for(auto* control:{&sampleListen,&sampleStop,&poolLoop,&poolRepeat,&sampleFolder,&sampleUse})
        control->getProperties().set("smallIcon",true);
    menu(*this,documentBox,{},[this](int id){if(id>=2)selectDocument(id-2);},"Switch open project tab");
    documentBox.setVisible(false);
    button(*this,parameterOptions,"E",[this]{setParameterMode(!parameterFxMode);},"Switch between MIDI expression and plug-in envelopes");
    button(*this,lastTweak,"Last tweak",[this]{useLastTouchedFx();},"Show the last parameter adjusted in a plug-in");
    lastTweak.getProperties().set("smallIcon",true);
    label(*this,parameterValue,"",12,subtle);
    parameterOptions.getProperties().set("envelopeBadge",true);
    menu(*this,parameterTakeSelector,{},[this](int id){chooseParameterTake(id);},"Automation take for the selected parameter");
    button(*this,envelopeSnap,"Snap time",[this]{
        roll.snapParameterTime=!roll.snapParameterTime;updateParameterSnap();savePreferences();
    },"Snap Parameter points to time grid. Alt bypasses snap.");
    using Tool=Roll::ParameterTool;
    button(*this,parameterSelect,"Select",[this]{selectParameterTool(Tool::select);},
           "Select and move points. Alt-drag a segment to bend it. Right-click for point and curve edits.");
    button(*this,parameterPencil,"Draw",[this]{selectParameterTool(Tool::pencil);},
           "Click to place one point. Alt-drag to draw. Right-click a point for Hold and curve options.");
    button(*this,parameterErase,"Erase",[this]{selectParameterTool(Tool::erase);},
           "Drag over points to erase them");
    for(auto* tool:{static_cast<TextButton*>(&envelopeSnap),&parameterSelect,&parameterPencil,&parameterErase})
        tool->getProperties().set("smallIcon",true);
    parameterPencil.getProperties().set("glyphSize",12);
    parameterErase.getProperties().set("glyphSize",12);
    parameterPencil.setToggleState(true,dontSendNotification);
    menu(*this,parameterSource,{},[this](int id){chooseParameterSource(id);},"Envelope source");
    menu(*this,parameterBox,{},[this](int id){
        if(id==0)return;
        if(!parameterFxMode){
            const std::array midiTargets{0,5,1};
            if(isPositiveAndBelow(id-1,int(midiTargets.size())))setBuiltinEnvelope(midiTargets[size_t(id-1)]);
            return;
        }
        if(parameterSource.getSelectedId()==2){setBuiltinEnvelope(id+1);return;}
        if(isPositiveAndBelow(id-1,int(envelopeParameters.size()))){
            const auto& stored=envelopeParameters[size_t(id-1)];
            const auto live=engine.automationParameters(currentLane());
            const auto found=std::find_if(live.begin(),live.end(),[&](const auto& p){return p.key==stored.key;});
            if(found!=live.end())setFxEnvelope(*found);
        }
    },"Parameter to edit");
    parameterBox.showOptions=[this]{parameterMenu();};
    rebuildParameterCatalog();
    updateParameterSnap();
}

void openFxBrowser(int filter=0) {
    if(sidebarPage!=2){
        sidebarPage=2;
        KnownPluginList index;
        if(auto xml=parseXML(scanPathFile().getSiblingFile("vst3-list.xml")))index.recreateFromXml(*xml);
        fxPanel.setPlugins(index.getTypes());
    }
    if(filter>0)fxPanel.setFilter(filter);
    refreshFxPanel();
    inspectorVisible=true;resized();repaint();
}
void refreshFxPanel() {
    fxPanel.setCanLoad(track>=0);
}
void externalEffectMenu(int lane,int index,Point<int> at) {
    if(!isPositiveAndBelow(lane,project.count))return;
    const auto& list=project.channels[size_t(lane)].externalEffects;
    if(!isPositiveAndBelow(index,int(list.size())))return;
    const bool editable=!project.channels[size_t(lane)].locked && !patternData().frozenAudio[size_t(lane)];
    const auto order=inspectorEffectOrder(lane);
    const int position=int(std::find(order.begin(),order.end(),fxCount+index)-order.begin());
    PopupMenu menu;
    menu.addItem(1,"Open editor",engine.effectInstance(lane,index)!=nullptr);
    menu.addItem(2,"Bypass",editable,list[size_t(index)].bypassed);
    menu.addItem(3,"Move up",editable && position>0);
    menu.addItem(4,"Move down",editable && position+1<int(order.size()));
    menu.addItem(5,"Remove",editable);
    menu.addItem(6,"Rename...",editable);
    menu.setLookAndFeel(&theme);
    menu.showMenuAsync(PopupMenu::Options().withTargetScreenArea({at.x,at.y,1,1}),
        [self=Component::SafePointer<Workstation>(this),revision=trackRevision,lane,index,instanceId=list[size_t(index)].automationId](int id){
            if(!self || revision!=self->trackRevision || id==0)return;
            auto& channel=self->project.channels[size_t(lane)];
            auto& chain=channel.externalEffects;
            if(!isPositiveAndBelow(index,int(chain.size())) || chain[size_t(index)].automationId!=instanceId)return;
            if(id==1){self->showPlugin(lane,index);return;}
            if(channel.locked || self->patternData().frozenAudio[size_t(lane)])return;
            if(id==6){
                const auto& fx=chain[size_t(index)];
                self->editText("Rename effect",fx.name.isNotEmpty()?fx.name:fx.description.name,
                    [self,lane,index,instanceId,revision](String title){
                        if(!self || revision!=self->trackRevision)return;
                        auto& list=self->project.channels[size_t(lane)].externalEffects;
                        if(!isPositiveAndBelow(index,int(list.size())) || list[size_t(index)].automationId!=instanceId)return;
                        list[size_t(index)].name=std::move(title);self->markDirty();self->refreshInspector();
                    });
                return;
            }
            if(id==2)chain[size_t(index)].bypassed=!chain[size_t(index)].bypassed;
            else if(id==5){
                std::erase_if(self->pluginWindows,[lane](const auto& entry){return entry.first.first==lane && entry.first.second>=0;});
                self->engine.removeEffect(lane,index);
                chain.erase(chain.begin()+index);
                std::erase(channel.insertOrder,fxCount+index);
                for(auto& slot:channel.insertOrder)if(slot>fxCount+index)--slot;
            }else{
                const auto order=self->inspectorEffectOrder(lane);
                const int from=int(std::find(order.begin(),order.end(),fxCount+index)-order.begin());
                self->reorderInspectorInsert(lane,from,from+(id==3?-1:1));
                return;
            }
            self->validateFxEnvelope();
            self->changed();self->refreshInspector();
        });
}

void updatePoolLevel() {
    const auto db=Decibels::gainToDecibels(engine.browserLevel.load(),-60.f);
    poolLevel.setText(db<=-60.f?String("-inf dB"):String(db,1)+" dB",dontSendNotification);
}
void placeSamplePool() {
    auto pool=sampleOverlay.getLocalBounds();
    auto search=pool.removeFromTop(32).reduced(5,3);
    poolSearch.setBounds(search);
    auto folder=pool.removeFromTop(27).reduced(4,1);
    poolRescan.setBounds(folder.removeFromRight(27));
    poolFolderName.setBounds(folder);
    auto header=pool.removeFromTop(25).reduced(4,0);
    poolSort.setBounds(header.removeFromRight(28));
    poolSortOrder.setBounds(header);
    auto wave=pool.removeFromBottom(jlimit(62,145,pool.getHeight()/3));
    auto transport=pool.removeFromBottom(31).reduced(4,2);
    for(auto* control:{&sampleStop,&sampleListen,&poolLoop,&poolRepeat})rowPlace(transport,*control,25);
    rowPlaceRight(transport,sampleUse,25);
    poolLevel.setBounds(transport.removeFromRight(jlimit(45,62,transport.getWidth()/2)));
    sampleVolume.setBounds(transport.reduced(4,3));
    sampleFolder.setVisible(false);
    poolWaveform.setBounds(wave);
    sampleList.setBounds(pool);
}
void filterPool() {
    sampleList.deselectAllRows();
    if(sampleFiles.selected)sampleFiles.selected(-1);
    sampleFiles.refresh(poolIndex,poolSearch.getText().trim());
    poolSortOrder.setButtonText(poolScanning?"Scanning...":sampleFiles.title()+(sampleFiles.ascending?"  +":"  -"));
    sampleList.updateContent();
    sampleList.repaint();
}
void refreshSamplePool() {
    const auto ticket=++*poolGeneration;
    poolScanning=!sampleRoots.isEmpty();poolIndexed=false;poolQueued=false;poolIndex.clear();
    sampleFiles.roots=sampleRoots;sampleFiles.metadata.clear();
    filterPool();
    poolFolderName.setButtonText(sampleRoots.isEmpty()?"Add sample folder...":String(sampleRoots.size())+" sample folder(s)...");
    if(sampleRoots.isEmpty())return;
    poolSortOrder.setButtonText("Scanning...");
    auto self=Component::SafePointer<Workstation>(this);
    poolWorkers.addJob(std::function<void()>([self,ticket,gen=poolGeneration,roots=sampleRoots,deep=includeSubfolders]{
        const auto cancelled=[&]{return gen->load()!=ticket;};
        Array<File> results;
        SampleTree::Metadata metadata;
        std::set<File> unique;
        for(const auto& root:roots){
            if(cancelled())return;
            if(!root.isDirectory())continue;
            const auto files=indexAudioFiles(root,deep,cancelled);
            for(const auto& file:files)if(unique.insert(file).second)results.add(file);
            auto items=SampleTree::collectMetadata(files,root,cancelled);
            metadata.merge(items);
        }
        if(cancelled())return;
        MessageManager::callAsync([self,ticket,gen,files=std::move(results),metadata=std::move(metadata)]() mutable {
            if(!self || gen->load()!=ticket)return;
            self->sampleFiles.metadata=std::move(metadata);
            self->poolScanning=false;self->poolIndexed=true;self->poolIndex=std::move(files);self->filterPool();
            if(self->poolIndex.isEmpty())self->setStatus("No supported audio files in the sample folder.");
        });
    }));
}
void updatePoolRepeatTiming() {
    const auto tick=currentTransportTick();
    const auto location=transportAddressAt(tick);
    const auto& active=project.patterns[size_t(location.pattern)];
    const auto meter=active.meterForBar(active.barAt(tick-location.start));
    engine.browserBarSeconds=60.*meter.measure()/(ppq*active.tempo(project.bpm));
}
void setSamplePreviewMode(int mode) {
    const bool loop=mode==1 && !engine.browserLoop;
    const bool repeat=mode==2 && !engine.browserRepeat;
    engine.browserLoop=loop;engine.browserRepeat=repeat;
    poolLoop.setToggleState(loop,dontSendNotification);
    poolRepeat.setToggleState(repeat,dontSendNotification);
    if(repeat){
        updatePoolRepeatTiming();
        if(poolWaveform.audio && !engine.editorPreview && engine.browserProgress.load()>=0.f)previewPoolSelection();
    }
}
void previewPoolSelection() {
    if(!poolWaveform.audio){setStatus("Select a readable sample first.");return;}
    if(!engine.devices.getCurrentAudioDevice()){setStatus("Choose an audio output in Settings > Audio.");return;}
    updatePoolRepeatTiming();
    poolQueued=false;engine.previewSample(poolWaveform.audio,poolWaveform.first,poolWaveform.last);
    setStatus("Preview "+poolWaveform.audio->name);
}
void placePoolSample(std::shared_ptr<Sample> sample,int dest,int) {
    if(!sample || recLane>=0)return;
    if(isPositiveAndBelow(dest,project.count) && rejectsSample(project.channels[dest])){
        setStatus("Use an empty track or a sample track to keep your instrument intact.");return;
    }
    poolQueued=false;
    if(!engine.editorPreview)engine.previewSample({});
    if(!isPositiveAndBelow(dest,project.count)){
        const int count=project.count;addTrack();if(project.count==count)return;dest=track;
    }
    if(project.channels[size_t(dest)].locked || patternData().frozenAudio[size_t(dest)]){
        setStatus("Choose an unlocked and unfrozen track.");return;
    }
    const auto name=sample->name;
    if(!assignSample(std::move(sample),name,dest))return;
    setStatus(name+" placed on "+project.channels[size_t(dest)].name);
}

void playbackBehaviour() {
    PopupMenu m;
    m.addItem(1,"Stop returns to the start marker",true,stopReturnsToMarker);
    m.addItem(2,"Allow seeking during playback",true,seekWhilePlaying);
    m.addItem(3,"Follow the playhead",true,followBtn.getToggleState());
    m.addItem(4,"Play metronome while recording only",true,engine.clickRecordingOnly.load());
    popup(m,playbackMenu,[this](int id){
        if(id==1)stopReturnsToMarker=!stopReturnsToMarker;
        if(id==2)seekWhilePlaying=!seekWhilePlaying;
        if(id==3)followBtn.onClick();
        if(id==4)engine.clickRecordingOnly=!engine.clickRecordingOnly.load();
        savePreferences();
    });
}

void meterSettings(){
    PopupMenu m;
    m.addItem(1,"Show peak values",true,peakLabels);
    m.addItem(2,"Range -48 dB",true,meterFloor==-48);
    m.addItem(3,"Range -60 dB",true,meterFloor==-60);
    m.addItem(4,"Range -80 dB",true,meterFloor==-80);
    popup(m,optionsMenu,[this](int id){
        if(id==1)peakLabels=!peakLabels;else meterFloor=std::array{-48,-60,-80}[id-2];
        savePreferences();repaint();
    });
}

void updateParameterSnap() {
    envelopeSnap.setToggleState(roll.snapParameterTime,dontSendNotification);
}
void selectParameterTool(Roll::ParameterTool tool,bool takeFocus=true) {
    roll.setParameterTool(tool,takeFocus);
    parameterSelect.setToggleState(tool==Roll::ParameterTool::select,dontSendNotification);
    parameterPencil.setToggleState(tool==Roll::ParameterTool::pencil,dontSendNotification);
    parameterErase.setToggleState(tool==Roll::ParameterTool::erase,dontSendNotification);
    roll.grabKeyboardFocus();
}
bool activeEnvelope(const EnvelopeTarget& target) {
    const auto curve=patternData().viewEnvelope(currentLane(),target);
    return curve.enabled && !curve.points.empty();
}
void parameterMenuDots(ComboBox& box,const std::function<bool(int)>& active) {
    PopupMenu::MenuItemIterator items(*box.getRootMenu());
    while(items.next()){
        auto& item=items.getItem();
        if(item.itemID<=0)continue;
        if(!active(item.itemID)){item.image.reset();continue;}
        auto dot=std::make_unique<DrawablePath>();
        Path shape;shape.addEllipse(0,0,7,7);
        dot->setPath(shape);dot->setFill(FillType(Colour(0xff83e995)));
        item.image=std::move(dot);
    }
}
void showParameterChoices() {
    refreshParameterTakeSelector();
    if(!matrixShown)layoutRollTools();
    const auto& target=roll.envelopeTarget();
    parameterOptions.setToggleState(parameterFxMode,dontSendNotification);
    parameterSource.setSelectedId(target.builtin==4?parameterPlugins.indexOf(target.fx.plugin)+3:2,dontSendNotification);
    parameterBox.clear(dontSendNotification);
    parameterBox.setTextWhenNothingSelected(showActiveEnvelopes && parameterFxMode?"No active envelopes":"Select parameter");
    if(!parameterFxMode){
        parameterBox.addItemList({"Velocity","Release velocity","Track Pitch Bend"},1);
        parameterBox.setSelectedId(target.builtin==5?2:target.builtin==1?3:1,dontSendNotification);
    }else if(target.builtin==2 || target.builtin==3){
        if(!showActiveEnvelopes || activeEnvelope({2,{}}))parameterBox.addItem("Pan",1);
        if(!showActiveEnvelopes || activeEnvelope({3,{}}))parameterBox.addItem("Track gain",2);
        if(parameterBox.indexOfItemId(target.builtin-1)>=0)
            parameterBox.setSelectedId(target.builtin-1,dontSendNotification);
    }else if(target.builtin==4){
        int selected=0;
        for(size_t i=0;i<envelopeParameters.size();++i){
            const auto& info=envelopeParameters[i];
            if(info.key.plugin!=target.fx.plugin || (showActiveEnvelopes && !activeEnvelope({4,info.key})))continue;
            parameterBox.addItem(info.name,int(i)+1);
            if(info.key==target.fx)selected=int(i)+1;
        }
        if(selected>0)parameterBox.setSelectedId(selected,dontSendNotification);
        else if(automationParameter)parameterBox.setText(automationParameter->name,dontSendNotification);
    }else {
        parameterSource.setSelectedId(0,dontSendNotification);
        parameterBox.setTextWhenNothingSelected("No parameter");
    }
    parameterSource.setTooltip(parameterSource.getText());
    parameterBox.setTooltip(parameterBox.getText()+" / Right-click for envelope options");
    parameterMenuDots(parameterBox,[&](int id){
        if(!parameterFxMode)return id==3 && activeEnvelope({1,{}});
        if(target.builtin==2 || target.builtin==3)return activeEnvelope({id+1,{}});
        return isPositiveAndBelow(id-1,int(envelopeParameters.size())) && activeEnvelope({4,envelopeParameters[size_t(id-1)].key});
    });
    parameterMenuDots(parameterSource,[&](int id){
        if(id==2)return activeEnvelope({2,{}}) || activeEnvelope({3,{}});
        if(!isPositiveAndBelow(id-3,parameterPlugins.size()))return false;
        const auto& curves=patternData().automation[size_t(currentLane())].fx;
        return std::any_of(curves.begin(),curves.end(),[&](const auto& e){
            return e.first.plugin==parameterPlugins[id-3] && e.second.enabled && !e.second.points.empty();
        });
    });
}
String formatParameterPoint(const EnvelopeTarget& target,int value) {
    if(target.builtin==1)return String(value-8192);
    if(target.builtin==2)return String((value-8192)*100./8192.,1)+" pan";
    if(target.builtin==3)return String((value-8192)*24./8192.,1)+" dB";
    if(target.builtin==4 && automationParameter){
        auto info=*automationParameter;info.value=value;
        return engine.formatParameter(currentLane(),info,false).value;
    }
    return String(value);
}
std::optional<int> snapPluginEnvelopePoint(const EnvelopeTarget& target,int origin,int value,int step) {
    if(!automationParameter || automationParameter->key!=target.fx)return {};
    const auto read=[&](int amount){
        auto info=*automationParameter;
        info.value=amount;
        return engine.formatParameter(currentLane(),info,false).value.trim();
    };
    const auto numeric=[](const String& display)->std::optional<double>{
        const auto number=display.initialSectionContainingOnly("+-0123456789.");
        if(!number.containsAnyOf("0123456789"))return {};
        return number.getDoubleValue();
    };
    const auto from=numeric(read(origin));
    const auto display=read(value);
    const auto to=numeric(display);
    if(!from || !to)return {};
    const auto base=std::round(*from);
    const auto rounded=base+step*std::round((*to-base)/step);
    if(!std::isfinite(rounded))return {};
    const auto suffix=display.substring(display.initialSectionContainingOnly("+-0123456789.").length());
    const auto result=engine.parameterValueForText(currentLane(),*automationParameter,String(rounded,0)+suffix);
    if(!result)return {};
    const auto confirmed=numeric(read(*result));
    return confirmed && std::abs(*confirmed-rounded)<.51?result:std::nullopt;
}
void requestParameterPoint(const EnvelopeTarget& target,int value,std::function<void(int)> insert) {
    const auto revision=trackRevision;
    const int pat=pattern,lane=currentLane();
    editText("Insert value point",formatParameterPoint(target,value),[this,target,revision,pat,lane,insert=std::move(insert)](String text){
        if(trackRevision!=revision || pattern!=pat || currentLane()!=lane || roll.envelopeTarget()!=target || roll.readOnly)return;
        if(target.builtin==4 && automationParameter){
            if(auto amount=engine.parameterValueForText(lane,*automationParameter,text))insert(*amount);
            else setStatus("Enter a value supported by the plug-in or a percentage.");
            return;
        }
        text=text.trim();
        const auto number=(text.endsWithChar('%')?text.dropLastCharacters(1).trim():text.upToFirstOccurrenceOf(" ",false,false));
        if(number.isEmpty() || !number.containsOnly("0123456789+-.") || number.substring(1).containsAnyOf("+-") ||
           number.indexOfChar('.')!=number.lastIndexOfChar('.') || !number.containsAnyOf("0123456789")){
            setStatus("Enter a number or a percentage.");return;
        }
        const double amount=number.getDoubleValue();
        if(text.endsWithChar('%')){
            const double fraction=jlimit(0.,100.,amount)/100.;
            if(target.builtin==0 || target.builtin==5)insert(roundToInt(fraction*127.));
            else insert(roundToInt(fraction*envelopeValueMax));
        }else if(target.builtin==0 || target.builtin==5)insert(roundToInt(jlimit(0.,127.,amount)));
        else if(target.builtin==1)insert(roundToInt(jlimit(-8192.,8191.,amount))+8192);
        else if(target.builtin==2)insert(jlimit(0,envelopeValueMax,8192+roundToInt(jlimit(-100.,100.,amount)*8192./100.)));
        else if(target.builtin==3)insert(jlimit(0,envelopeValueMax,8192+roundToInt(jlimit(-24.,24.,amount)*8192./24.)));
    },"Value or percentage");
}
void rebuildParameterCatalog() {
    const int lane=currentLane();
    const auto& channel=project.channels[size_t(lane)];
    StringArray loaded;
    if(channel.sound==Sound::plug && engine.instance(lane))loaded.add(channel.instrumentAutomationId);
    for(int i=0;i<int(channel.externalEffects.size());++i)
        if(engine.effectInstance(lane,i))loaded.add(channel.externalEffects[size_t(i)].automationId);
    if(lane==parameterCatalogLane && parameterCatalogRevision==trackRevision && loaded==parameterLoadedIds)return;
    parameterCatalogLane=lane;parameterCatalogRevision=trackRevision;parameterLoadedIds=std::move(loaded);
    envelopeParameters=engine.automationParameters(lane);
    parameterSource.clear(dontSendNotification);parameterPlugins.clear();
    parameterSource.addItem("Track mix",2);
    parameterSource.setTextWhenNothingSelected("Select plug-in");
    StringArray names;
    for(const auto& info:envelopeParameters){
        if(parameterPlugins.contains(info.key.plugin))continue;
        String title=info.pluginName.isNotEmpty()?info.pluginName:String("Plug-in");
        if(names.contains(title)){
            const auto base=title;
            int counter=2;
            do{title=base+" ("+String(counter++)+")";}while(names.contains(title));
        }
        names.add(title);
        parameterPlugins.add(info.key.plugin);
        parameterSource.addItem(title,parameterPlugins.size()+2);
    }
    parameterSource.addSeparator();
    parameterSource.addItem("Find parameter...",101);
    showParameterChoices();
}
void chooseParameterSource(int id) {
    if(id==2){setBuiltinEnvelope(2);return;}
    if(id==101){showParameterChoices();chooseFxEnvelope();return;}
    if(!isPositiveAndBelow(id-3,parameterPlugins.size()))return;
    const auto plugin=parameterPlugins[id-3];
    const auto available=engine.automationParameters(currentLane());
    const auto found=std::find_if(available.begin(),available.end(),[&](const auto& p){
        return p.key.plugin==plugin && (!showActiveEnvelopes || activeEnvelope({4,p.key}));
    });
    if(found!=available.end())setFxEnvelope(*found);
    else {
        roll.showEnvelope({-1,{}});
        automationParameter.reset();
        showParameterChoices();
        parameterSource.setSelectedId(id,dontSendNotification);
        parameterValue.setText({},dontSendNotification);
    }
}
void setBuiltinEnvelope(int target) {
    const bool wasFx=parameterFxMode;
    parameterFxMode=target==2 || target==3 || target<0;
    if(!parameterFxMode)midiParameter=target;
    automationParameter.reset();
    int baseline=8192;
    if(target==2)baseline=roundToInt((laneTrack().mix.pan+100.f)*envelopeValueMax/200.f);
    if(target==3)baseline=jlimit(0,envelopeValueMax,roundToInt((laneTrack().mix.gain+24.f)*envelopeValueMax/48.f));
    roll.showEnvelope({target,{}},baseline);
    parameterValue.setText({},dontSendNotification);
    if(wasFx!=parameterFxMode)resized();
    showParameterChoices();
    refreshTakes();
}
void setFxEnvelope(PluginParameterInfo parameter) {
    const auto target=EnvelopeTarget{4,parameter.key};
    const bool newTarget=roll.envelopeTarget()!=target;
    const auto display=engine.formatParameter(currentLane(),parameter,newTarget);
    if(newTarget)roll.showEnvelope(target,parameter.value,parameter.steps,display.ticks);
    else roll.updateEnvelopeBaseline(parameter.value);
    parameterValue.setText(display.value.replaceCharacter(0x2212,'-'),dontSendNotification);
    const bool wasFx=parameterFxMode;
    parameterFxMode=true;
    lastSelectedParameter=parameter.key;
    automationParameter=std::move(parameter);
    if(!wasFx)resized();
    if(newTarget || !wasFx){
        rebuildParameterCatalog();
        showParameterChoices();
        refreshTakes();
    }
}
void setParameterMode(bool enabled) {
    if(!enabled){setBuiltinEnvelope(midiParameter);return;}
    rebuildParameterCatalog();
    if(auto touched=engine.lastAutomationTouch();touched && touched->track==currentLane()){
        setFxEnvelope(touched->parameter);
        return;
    }
    const auto available=engine.automationParameters(currentLane());
    const auto previous=std::find_if(available.begin(),available.end(),[&](const auto& p){return p.key==lastSelectedParameter;});
    if(previous!=available.end()){setFxEnvelope(*previous);return;}
    const auto preferred=std::find_if(available.begin(),available.end(),[&](const auto& p){
        return !showActiveEnvelopes || activeEnvelope({4,p.key});
    });
    if(preferred!=available.end())setFxEnvelope(*preferred);
    else setBuiltinEnvelope(-1);
}
void showTrackEnvelope() {
    showMatrix(false);selectDock(false);
    if(engine.automationParameters(currentLane()).empty())setBuiltinEnvelope(1);
    else chooseFxEnvelope();
}
void validateFxEnvelope() {
    const auto previous=parameterLoadedIds;
    const int previousLane=parameterCatalogLane;
    rebuildParameterCatalog();
    if(!automationParameter){
        const auto target=roll.envelopeTarget().builtin;
        if(target==2 || target==3){
            const auto& mix=laneTrack().mix;
            roll.updateEnvelopeBaseline(jlimit(0,envelopeValueMax,roundToInt(target==2?
                (mix.pan+100.f)*envelopeValueMax/200.f:(mix.gain+24.f)*envelopeValueMax/48.f)));
        }
        showParameterChoices();
        if(parameterFxMode && roll.envelopeTarget().builtin<0 && (previousLane!=currentLane() || previous!=parameterLoadedIds))
            setParameterMode(true);
        else if(parameterFxMode && showActiveEnvelopes)showParameterChoices();
        return;
    }
    const auto& id=automationParameter->key.plugin;
    if(parameterPlugins.contains(id)){
        if(showActiveEnvelopes)showParameterChoices();
        return;
    }
    setParameterMode(true);
}
void useLastTouchedFx() {
    const auto touched=engine.lastAutomationTouch();
    if(!touched || !isPositiveAndBelow(touched->track,project.count)){
        setStatus("Adjust an automatable parameter in a plug-in editor first.");
        return;
    }
    if(matrixShown)showMatrix(false);
    if(track!=touched->track)selectTrack(touched->track);
    if(sampleDockWanted)selectDock(false);
    setFxEnvelope(touched->parameter);
    setStatus(touched->parameter.pluginName+" / "+touched->parameter.name);
}
void serviceParameterTouch() {
    const auto latest=engine.automationRevision();
    if(lastParameterRevision==latest)return;
    lastParameterRevision=latest;
    if(!parameterFxMode || matrixShown || sampleDockWanted)return;
    if(const auto touched=engine.lastAutomationTouch();touched && touched->track==currentLane())
        setFxEnvelope(touched->parameter);
}
void chooseFxEnvelope(const String& plugin={}) {
    const int lane=currentLane();
    auto found=engine.automationParameters(lane);
    if(plugin.isNotEmpty())std::erase_if(found,[&](const auto& info){return info.key.plugin!=plugin;});
    if(found.empty()){setStatus("Load a plug-in with automatable parameters on this track.");return;}
    const auto revision=trackRevision;
    std::set<FxParameterKey> used;
    for(const auto& [key,curve]:patternData().automation[lane].fx)if(!curve.points.empty())used.insert(key);
    showDialog("Plug-in envelopes - "+laneTrack().name,std::make_unique<AutomationPicker>(std::move(found),std::move(used),
        [safe=Component::SafePointer<Workstation>(this),revision,lane](const PluginParameterInfo& chosen){
            if(!safe || revision!=safe->trackRevision || lane!=safe->currentLane())return;
            if(safe->matrixShown)safe->showMatrix(false);
            safe->setFxEnvelope(chosen);
        }));
}
void storeParameterIdea(const EnvelopeTarget& target,int lane,int pat,AutomationCurve curve) {
    const auto revision=trackRevision;
    const int take=patternData().takes[lane].selected;
    editText("Name parameter idea",{},[this,target,lane,pat,take,revision,curve=std::move(curve)](String name) mutable{
        if(revision!=trackRevision || pat!=pattern || lane!=currentLane() || roll.readOnly ||
           take!=patternData().takes[lane].selected || roll.envelopeTarget()!=target)return;
        auto& ideas=patternData().automation[lane].ideas;
        if(ideas.size()>=maxParameterIdeas || name.trim().isEmpty())return;
        name=name.trim();
        if(std::any_of(ideas.begin(),ideas.end(),[&](const auto& idea){return idea.target==target && idea.name.equalsIgnoreCase(name);})){
            setStatus("That parameter idea name already exists.");return;
        }
        ideas.push_back({target,std::move(name),std::move(curve)});
        markDirty();
        setStatus("Parameter idea saved.");
    });
}
void refreshParameterTakeSelector() {
    const auto target=roll.envelopeTarget();
    const auto& banks=patternData().automation[size_t(currentLane())].parameterTakes;
    const auto bank=banks.find(target);
    const int count=bank==banks.end()?1:int(bank->second.takes.size());
    const int selected=bank==banks.end()?0:bank->second.selected;
    const auto label=[&](int i){return bank==banks.end()?String("Take 1"):bank->second.nameAt(i);};
    bool rebuild=parameterTakeSelector.getNumItems()!=count+4;
    for(int i=0;!rebuild && i<count;++i)rebuild=parameterTakeSelector.getItemText(i)!=label(i);
    if(rebuild){
        parameterTakeSelector.clear(dontSendNotification);
        for(int i=0;i<count;++i)parameterTakeSelector.addItem(label(i),i+1);
        parameterTakeSelector.addSeparator();
        parameterTakeSelector.addItem("Add take…",100);
        parameterTakeSelector.addItem("Duplicate take…",101);
        parameterTakeSelector.addItem("Rename take…",102);
        parameterTakeSelector.addItem("Delete take…",103);
    }
    for(int id:{100,101})parameterTakeSelector.setItemEnabled(id,count<int(maxParameterIdeas));
    parameterTakeSelector.setItemEnabled(103,count>1);
    parameterTakeSelector.setSelectedId(selected+1,dontSendNotification);
    parameterTakeSelector.setEnabled(roll.hasEnvelope() && !roll.readOnly);
}

void applyParameterTakeChange(int lane) {
    const auto touchesLane=[&](const Edit& edit){
        if(edit.pattern!=pattern)return false;
        if(edit.track==lane)return true;
        return edit.loopBefore && std::any_of(edit.loopBefore->lanes.begin(),edit.loopBefore->lanes.end(),
            [lane](const auto& entry){return entry.index==lane;});
    };
    std::erase_if(history,touchesLane);std::erase_if(future,touchesLane);
    updateUndo();roll.clearEnvelopeSelection();changed();showParameterChoices();
    refreshGhostParameter();
}

void chooseParameterTake(int id) {
    if(id<=0)return;
    const auto target=roll.envelopeTarget();
    if(!roll.hasEnvelope() || roll.readOnly){refreshParameterTakeSelector();return;}
    const int lane=currentLane();
    if(id<100){
        if(patternData().selectParameterTake(lane,target,id-1))applyParameterTakeChange(lane);
        else refreshParameterTakeSelector();
        return;
    }

    refreshParameterTakeSelector();
    const auto self=Component::SafePointer<Workstation>(this);
    const auto valid=[self,lane,target,p=pattern,revision=trackRevision,midiTake=patternData().takes[lane].selected]{
        return self && self->trackRevision==revision && self->pattern==p && self->currentLane()==lane &&
            self->patternData().takes[lane].selected==midiTake && self->roll.envelopeTarget()==target && !self->roll.readOnly;
    };
    const auto& banks=patternData().automation[size_t(lane)].parameterTakes;
    const auto existing=banks.find(target);
    const int count=existing==banks.end()?1:int(existing->second.takes.size());
    const String active=existing==banks.end()?String("Take 1"):existing->second.nameAt(existing->second.selected);
    if(id==103){
        if(count<2)return;
        confirmDelete("Delete take","Delete "+active+" for this parameter?","Delete",[self,valid,lane,target]{
            if(valid() && self->patternData().deleteParameterTake(lane,target))self->applyParameterTakeChange(lane);
        });
        return;
    }
    const String initial=id==102?active:id==101?active+" copy":"Take "+String(count+1);
    editText(id==102?"Rename parameter take":id==101?"Duplicate parameter take":"Name parameter take",initial,
        [self,valid,lane,target,id](String name){
            if(!valid())return;
            auto& pattern=self->patternData();
            if(id==102){
                auto& bank=pattern.automation[size_t(lane)].parameterTakes[target];
                bank.names[size_t(bank.selected)]=std::move(name);
                self->markDirty();self->refreshParameterTakeSelector();
            }else if(pattern.addParameterTake(lane,target,std::move(name),id==101))self->applyParameterTakeChange(lane);
            else self->setStatus("Unable to add a parameter take.");
        });
}
void parameterMenu() {
    PopupMenu menu,ideaMenu;
    const auto target=roll.envelopeTarget();
    const int lane=currentLane(),take=patternData().takes[lane].selected;
    const auto curve=patternData().viewEnvelope(lane,target);
    const bool editable=roll.hasEnvelope() && !curve.points.empty() && !roll.readOnly;
    menu.addItem(12,"Ghost parameter from another take",true,roll.ghostParameter);
    menu.addItem(1,"Show only active envelopes",parameterFxMode,showActiveEnvelopes);
    menu.addSeparator();
    menu.addItem(2,"Clear envelope",editable);
    menu.addItem(3,"Simplify envelope",editable && curve.points.size()>=3);
    menu.addItem(4,curve.enabled?"Deactivate envelope":"Reactivate envelope",editable);
    if(roll.hasEnvelope()){
        const auto& ideas=patternData().automation[lane].ideas;
        ideaMenu.addItem(10,"Save current as idea...",ideas.size()<maxParameterIdeas && !roll.readOnly);
        for(size_t i=0;i<ideas.size();++i){
            const auto& idea=ideas[i];if(idea.target!=target)continue;
            PopupMenu action;
            action.addItem(100+int(i),"Use this idea",!roll.readOnly);
            action.addItem(200+int(i),"Save current curve here",!roll.readOnly);
            action.addItem(300+int(i),"Delete saved idea",!roll.readOnly);
            const bool current=idea.curve.enabled==curve.enabled && idea.curve.points==curve.points && idea.curve.shapes==curve.shapes;
            ideaMenu.addSubMenu(idea.name,action,true,nullptr,current);
        }
        menu.addSeparator();
        menu.addSubMenu("Parameter idea pool",ideaMenu);
    }
    popup(menu,parameterBox,[this,target,lane,take,pat=pattern,revision=trackRevision](int id){
        if(id==1){showActiveEnvelopes=!showActiveEnvelopes;showParameterChoices();return;}
        if(revision!=trackRevision || lane!=currentLane() || pat!=pattern || roll.envelopeTarget()!=target ||
           take!=patternData().takes[lane].selected || roll.readOnly)return;
        if(id==12){roll.ghostParameter=!roll.ghostParameter;refreshGhostParameter();return;}
        if(id==10)storeParameterIdea(target,lane,pat,patternData().envelopeSnapshot(lane,target));
        if(id>=100){
            auto& ideas=patternData().automation[lane].ideas;
            const auto index=size_t(id%100);
            if(index>=ideas.size() || ideas[index].target!=target)return;
            if(id/100==1){roll.clearEnvelopeSelection();commitAutomation(target,ideas[index].curve);}
            if(id/100==2){ideas[index].curve=patternData().envelopeSnapshot(lane,target);markDirty();}
            if(id/100==3){ideas.erase(ideas.begin()+int(index));markDirty();}
        }
        if(id==2){roll.clearEnvelopeSelection();commitAutomation(target,{});}
        if(id==3)roll.editEnvelope(Roll::EnvelopeCommand::simplify,false);
        if(id==4){
            auto updated=patternData().envelopeSnapshot(lane,target);
            updated.enabled=!updated.enabled;
            commitAutomation(target,std::move(updated));
        }
    });
}
void commitAutomation(const EnvelopeTarget& target,AutomationCurve after) {
    const int lane=currentLane();
    if(target.builtin<=0 || target.builtin>4 || roll.readOnly)return;
    auto before=patternData().envelopeSnapshot(lane,target);
    if(before==after)return;
    if(target.builtin==4 && before.points.empty() && !after.points.empty()
       && patternData().automation[size_t(lane)].fx.size()>=maxPluginCurves){
        setStatus("This idea already has 128 plug-in envelopes.");return;
    }
    Edit edit{pattern,lane,{},{}};
    edit.bend=true;edit.envelopeTarget=target;
    edit.envelopeBefore=std::move(before);
    edit.envelopeAfter=after;
    patternData().setEnvelope(lane,target,std::move(after));
    history.push_back(std::move(edit));
    if(history.size()>90)history.pop_front();
    future.clear();updateUndo();changed();
    showParameterChoices();
    roll.repaint();
}

void setGridChoice(Grid grid,bool enabled) {
    gridChoice=grid;snapEnabled=enabled;
    roll.setGrid(grid,enabled);
    matrix.gridMode=grid;matrix.snapEnabled=enabled;matrix.repaint();
    snapButton.setToggleState(enabled,dontSendNotification);
}
void snapMenu(Component* anchor=nullptr) {
    PopupMenu menu,fixed,triplets;
    menu.addItem(1,"Snap to grid",true,snapEnabled);
    menu.addSeparator();
    for(auto grid:straightGrids)fixed.addItem(10+int(grid),gridLabels[size_t(grid)],true,gridChoice==grid);
    for(auto grid:tripletGrids)triplets.addItem(10+int(grid),gridLabels[size_t(grid)],true,gridChoice==grid);
    menu.addSubMenu("Fixed grid",fixed);
    menu.addSubMenu("Triplets",triplets);
    popup(menu,anchor?*anchor:snapButton,[this](int id){
        if(id==1)setGridChoice(gridChoice,!snapEnabled);
        else setGridChoice(Grid(id-10),true);
    });
}

void selectNotesMenu(int,Point<int> point) {
    const auto self=Component::SafePointer<Workstation>(this);
    const auto hasNotes=[self]{return self && !self->roll.readOnly && !self->roll.selectedNotes().empty();};
    const auto perform=[self,hasNotes,p=pattern,l=currentLane(),revision=trackRevision](int id){
        if(!self || p!=self->pattern || l!=self->currentLane() || revision!=self->trackRevision)return;
        if(id>=2 && id<=4 && !hasNotes())return;
        if(id==2)self->roll.toggleNotes();
        if(id==3){
            PianoToolOptions options;
            options.selectedOnly=true;options.chop.byLength=true;options.chop.gap=0;
            options.chop.velocity=0;options.chop.minimum=1;
            options.chop.length=gridDivision(self->gridChoice,self->patternData().meterAt(l,self->localPlayhead()).second);
            auto draft=makePianoToolDraft(PianoTool::chop,options,
                {self->patternData(),self->roll.selectedNotes(),l,self->patternData().tempo(self->project.bpm)});
            if(draft.changed){
                auto& notes=self->patternData().lanes[l];
                auto before=std::exchange(notes,std::move(draft.notes));
                self->roll.deselect();self->commitNotes(std::move(before));self->roll.repaint();
            }
        }
        if(id==4)self->roll.quantize();
        if(id==5)self->setGridChoice(self->gridChoice,!self->snapEnabled);
        if(id==6 || id==7)self->roll.zoom(id==6?1.25f:.8f);
        if(id==8)self->roll.fit();
        if(id>=20)self->setGridChoice(Grid(id-20),true);
    };
    const auto add=[self,perform](PopupMenu& target,int id,const String& label,std::function<bool()> enabled={}){
        target.addCustomItem(id,std::make_unique<StickyMenuChoice>(label,[self,id]{
            if(!self)return false;
            if(id==5)return self->snapEnabled;
            return id>=20 && self->gridChoice==Grid(id-20);
        },[perform,id]{perform(id);},std::move(enabled)),nullptr,label);
    };
    PopupMenu menu,fixed,triplets,zoom;
    add(menu,2,"Mute / unmute",hasNotes);
    add(menu,3,"Quick chop",hasNotes);
    add(menu,4,"Quantize",hasNotes);
    menu.addSeparator();
    add(menu,5,"Snap to grid");
    for(auto grid:straightGrids)add(fixed,20+int(grid),gridLabels[size_t(grid)]);
    for(auto grid:tripletGrids)add(triplets,20+int(grid),gridLabels[size_t(grid)]);
    menu.addSubMenu("Grid",fixed);menu.addSubMenu("Triplets",triplets);
    add(zoom,6,"Zoom in");add(zoom,7,"Zoom out");add(zoom,8,"Fit");
    menu.addSubMenu("Zoom",zoom);
    menu.setLookAndFeel(&theme);
    menu.showMenuAsync(PopupMenu::Options().withTargetScreenArea({point.x,point.y,1,1}),perform);
}

void comparison() {
    auto panel=std::make_unique<ActionPage>();
    panel->text("Choose up to three ideas, tracks or takes. Click a slot to audition.");
    struct Choice {int pattern,track,take;String label;};
    auto choices=std::make_shared<std::vector<Choice>>();
    for(int p=0;p<(int)project.patterns.size();++p){
        choices->push_back({p,-1,-1,project.patterns[p].name});
        for(int t=0;t<project.count;++t){
            auto& pattern=project.patterns[p];
            const auto& list=pattern.takes[t];
            int cursor=0;
            for(int i=0;i<=(int)list.alternatives.size();++i){
                String name=i==list.selected?list.name:list.alternatives[cursor++].name;
                choices->push_back({p,t,i,pattern.name+" / "+project.channels[t].name+" / "+name});
            }
        }
    }
    auto selected=std::make_shared<std::array<int,3>>(std::array<int,3>{-1,-1,-1});
    for(int slot=0;slot<3;++slot) {
        panel->action("Choose slot "+String(slot+1),[this,choices,selected,slot]{
            PopupMenu m;
            const int cap=std::min(180,(int)choices->size());
            for(int i=0;i<cap;++i)m.addItem(i+1,(*choices)[i].label);
            popup(m,viewMenu,[this,selected,slot](int id){
                (*selected)[slot]=id-1;setStatus("Comparison slot "+String(slot+1)+" set.");
            });
        });
        panel->action("Preview slot "+String(slot+1),[this,choices,selected,slot]{
            int index=(*selected)[slot];if(index<0){setStatus("Choose that comparison slot first.");return;}
            const auto item=(*choices)[index];
            const int home=playbackComparison?comparisonReturnPattern:pattern;
            selectPattern(item.pattern);ensurePatternPlugins();
            comparisonReturnPattern=home;comparisonAuditionPattern=item.pattern;
            auto cloned=project;
            if(item.track>=0){
                auto& idea=cloned.patterns[item.pattern];
                idea.switchTake(item.track,item.take);
                for(int i=0;i<cloned.count;++i){cloned.channels[i].solo=false;cloned.channels[i].mute=i!=item.track;}
            }
            engine.stop();engine.sync(cloned,item.pattern,false,true);
            engine.loopEnabled=false;playbackComparison=true;engine.play();
            setStatus("Comparison / "+item.label);
        });
    }
    showDialog("Comparison view",std::move(panel));
}
bool playbackComparison=false;
int comparisonReturnPattern=0,comparisonAuditionPattern=0;
void endComparison(){
    if(!playbackComparison || engine.playing())return;
    playbackComparison=false;
    if(pattern==comparisonAuditionPattern)selectPattern(comparisonReturnPattern);
    engine.sync(project,pattern,song,true);applyLoop();
}

static const StringArray& commandTitles() {
    static const StringArray names{
        "Toggle loop","Record","Quantize notes","Switch pattern / piano roll","Fit view","Computer MIDI keyboard","Toggle metronome",
        "Select tool","Pencil tool","Piano roll MIDI tools","Preview chord","Mute notes","Zoom in",
        "","","Eraser tool","Switch MIDI / plug-in parameters","Last tweaked parameter",
        "Paint notes","Zoom out","Toggle snap","","Slice notes","Note pitch","Sample editor / Parameter","Cycle Inspector / Sample Pool / FX Browser","",""
    };
    return names;
}
static KeyPress defaultShortcut(int id){
    using K=KeyPress;
    switch(id){
        case 1:return K('L',ModifierKeys::commandModifier,0);
        case 2:return K(K::F9Key);
        case 3:return K('U',ModifierKeys::commandModifier,0);
        case 4:return K(K::tabKey);
        case 5:return K('F');
        case 6:return K('M');
        case 7:return K('O');
        case 8:return K('V');
        case 9:return K('B');
        case 10:return K('Q');
        case 11:return K('Y');
        case 12:return K('T');
        case 13:return K('Z');
        case 16:return K('D');
        case 17:return K('E');
        case 18:return K('R');
        case 19:return K('P');
        case 20:return K('Z',ModifierKeys::shiftModifier,0);
        case 21:return K('G');
        case 23:return K('C');
        case 24:return K('X');
        case 25:return K('W',ModifierKeys::altModifier,0);
        case 26:return K('E',ModifierKeys::altModifier,0);
        default:return {};
    }
}
bool reservedShortcut(const KeyPress& key) const {
    const auto code=key.getKeyCode();
    if(code==KeyPress::escapeKey || code==KeyPress::spaceKey || code==KeyPress::deleteKey || code==KeyPress::backspaceKey ||
       code==KeyPress::homeKey || code==KeyPress::returnKey)return true;
    if(key.getModifiers().isCommandDown() && code==KeyPress::tabKey)return true;
    if(key.getModifiers().isCommandDown()) {
        const auto c=CharacterFunctions::toLowerCase((juce_wchar)code);
        return String("qnoszyacvxdertmf1234,+=-").containsChar(c);
    }
    return false;
}
void shortcutSettings() {
    auto panel=std::make_unique<ShortcutTable>(commandTitles(),[this](int id){
        return (shortcuts.contains(id)?shortcuts[id]:defaultShortcut(id)).getTextDescription();
    });
    auto safe=Component::SafePointer<ShortcutTable>(panel.get());
    panel->change=[this,safe](int id){
        if(id==26){setStatus("Alt+E is fixed to cycle the sidebar.");return;}
        const auto prior=shortcuts.contains(id)?shortcuts[id]:defaultShortcut(id);
        editText("Shortcut for "+commandTitles()[id-1],prior.getTextDescription(),[this,safe,id](String input){
            const auto key=KeyPress::createFromDescription(input);
            if(!key.isValid() || (reservedShortcut(key) && key!=defaultShortcut(id))){
                setStatus("Invalid or reserved shortcut.");return;
            }
            for(int i=1;i<=commandTitles().size();++i)
                if(i!=id && commandTitles()[i-1].isNotEmpty() && (shortcuts.contains(i)?shortcuts[i]:defaultShortcut(i))==key){
                    setStatus("Shortcut in use by "+commandTitles()[i-1]);return;
                }
            shortcuts[id]=key;savePreferences();if(safe)safe->refresh();
        });
    };
    panel->restore=[this]{shortcuts.clear();savePreferences();setStatus("Default shortcuts restored.");};
    showDialog("Keyboard shortcuts",std::move(panel));
}
bool userShortcut(const KeyPress& key,bool tools=false) {
    if(tools && sidebarShortcut(key)){cycleSidebar();return true;}
    if(tools && computerKeys && !key.getModifiers().isAnyModifierKeyDown())return false;
    for(int id=tools?8:1;id<=(tools?commandTitles().size():7);++id) {
        if(commandTitles()[id-1].isEmpty() || (shortcuts.contains(id)?shortcuts[id]:defaultShortcut(id))!=key)continue;
        if(id==1)enableLoop();
        if(id==2)recordBtn.onClick();
        if(id==3){if(matrixShown)showMatrix(false);if(!roll.readOnly && recLane<0)roll.quantize();}
        if(id==4)showMatrix(!matrixShown);
        if(id==5){if(matrixShown){matrix.resetZoom();resized();matrix.revealPattern(pattern);}else{roll.fit();roll.fitHeight();}}
        if(id==6)keyboardBtn.onClick();
        if(id==7)metroBtn.onClick();
        if(tools){
            if(id==26){cycleSidebar();return true;}
            const bool parameterFocused=roll.hasKeyboardFocus(true) && roll.parameterHasFocus() && !matrixShown;
            if(matrixShown)showMatrix(false);
            switch(id){
                case 8: case 9: case 16: {
                    const auto tool=id==8?Roll::ParameterTool::select:id==9?Roll::ParameterTool::pencil:Roll::ParameterTool::erase;
                    roll.paintNotes=false;
                    setRollTool(id==8?1:id==9?0:Roll::noteEraserTool);
                    selectParameterTool(tool,parameterFocused);
                    break;
                }
                case 10:editActions(toolsBtn);break;
                case 11:setRollTool(3);break;
                case 12:setRollTool(2);break;
                case 13:case 20:roll.zoomOutTool=id==20;setRollTool(4);break;
                case 17:selectDock(false);setParameterMode(!parameterFxMode);break;
                case 18:selectDock(false);useLastTouchedFx();break;
                case 19:roll.paintNotes=true;setRollTool(0);break;
                case 21:
                    {
                        const bool next=parameterFocused?!roll.snapParameterTime:!snapEnabled;
                        roll.snapParameterTime=next;updateParameterSnap();
                        setGridChoice(gridChoice,next);
                    }
                    break;
                case 23:setRollTool(5);break;
                case 24:setRollTool(Roll::notePitchTool);break;
                case 25:selectDock(!sampleDockWanted);break;
                default:break;
            }
        }
        return true;
    }
    return false;
}

void refreshDocuments() {
    documentBox.clear(dontSendNotification);
    documentBox.addItem(baseName()+(dirty?" *":""),1);
    for(int i=0;i<(int)documents.size();++i){
        auto& doc=documents[i];
        documentBox.addItem((doc.path==File()?"Untitled":doc.path.getFileNameWithoutExtension())+String(doc.dirty?" *":""),i+2);
    }
    documentBox.setSelectedId(1,dontSendNotification);
    documentBox.setVisible(true);
    projectLabel.setVisible(false);
}
Document captureDocument(){
    if(recLane>=0)finishRecording();
    engine.snapshotPlugins(project);
    return {project,projectPath,dirty,track,pattern,currentRecoveryId,hasNewRecordings,recoveredFrom};
}
void selectDocument(int i) {
    if(i<0 || i>=(int)documents.size() || changingDocuments)return;
    ScopedValueSetter<bool> guard(changingDocuments,true);
    auto target=std::move(documents[i]);documents[i]=captureDocument();
    installProject(std::move(target.project),target.path,false);
    currentRecoveryId=target.recoveryId;hasNewRecordings=target.newRecordings;recoveredFrom=target.recoveredLink;
    dirty=target.dirty;selectPattern(target.idea);selectTrack(jlimit(-1,project.count-1,target.lane));
    refreshDocuments();updateTitle();
}
void openSession(Project next,File path,bool demo,String warnings={}) {
    if(recLane>=0)finishRecording();
    if(sessionOpened || dirty || projectPath!=File() || !documents.empty())documents.push_back(captureDocument());
    installProject(std::move(next),path,demo,warnings);
}
void closeTab(bool all){
    protect([this,all]{
        auto close=[this,all]{
            discardDraft(currentRecoveryId);
            if(recoveredFrom.existsAsFile())forgetRecoveryLink(recoveredFrom);
            if(all){
                for(const auto& document:documents)
                    if(document.recoveredLink.existsAsFile())forgetRecoveryLink(document.recoveredLink);
                clearSessionRecovery();
                documents.clear();
            }
            if(!documents.empty()){
                auto next=std::move(documents.back());
                documents.pop_back();
                installProject(std::move(next.project),next.path,false);
                currentRecoveryId=next.recoveryId;hasNewRecordings=next.newRecordings;recoveredFrom=next.recoveredLink;
                dirty=next.dirty;selectPattern(next.idea);selectTrack(jlimit(-1,project.count-1,next.lane));
                refreshDocuments();updateTitle();
            }else{
                installProject(newDefaultProject(),File{},false);
                sessionOpened=false;refreshDocuments();
            }
        };
        if(all && std::any_of(documents.begin(),documents.end(),[](const auto& doc){return doc.dirty;}))
            confirm("Close all tabs","Some background tabs have unsaved changes.","Discard and close",
                    [this,close]{confirmUnsavedAudio(true,false,close);});
        else close();
    });
}

void contextEdit(int id) {
    if(recLane>=0 && id!=4)return;
    if(id==3 || id==4)loopClipboardActive=false;
    if(editDomain==1 && track>=0) {
        if(project.channels[track].locked && id!=4)return;
        if(id==6){
            if(project.count>=tracks){setStatus("Track limit reached.");return;}
            const int source=track;
            engine.snapshotPlugins(project);
            const int target=project.count;
            addTrack();
            project.channels[target]=project.channels[source];
            auto& lane=project.channels[target];
            lane.recordLane=false;lane.audioMonitor=false;lane.solo=false;lane.name+=" copy";
            for(auto& p:project.patterns){
                restoreTakeContent(p,target,p.currentTake(source));
                p.takes[target]=p.takes[source];p.clipTints[target]=p.clipTints[source];
                p.editorTimelines[target]=p.editorTimelines[source];
                p.recordings[target]=p.recordings[source];p.audioTakes[target]=p.audioTakes[source];p.frozenAudio[target]=p.frozenAudio[source];
            }
            String warnings;restoreTrackPlugins(target,warnings);
            resetSampleDock();changed();refresh();
            setStatus(warnings.isEmpty()?"Track duplicated in all patterns.":warnings);return;
        }
        if(id==3 || id==4) {
            engine.snapshotPlugins(project);trackClipboardNewest=true;clipboardTrack=project.channels[track];clipboardTake=patternData().currentTake(track);clipboardTimeline=patternData().editorTimelines[size_t(track)];
            clipboardRecording=patternData().recordings[track];clipboardAudioTakes=patternData().audioTakes[track];clipboardIdeas=patternData().takes[track];clipboardTint=patternData().clipTints[track];
        }
        if(id==3 || id==7){removeTrack(track,id==7);return;}
        if(id==5 && clipboardTrack && clipboardTake){
            const auto tooLong=[this](const Notes& ns){return std::any_of(ns.begin(),ns.end(),[this](const Note& n){return n.tick+n.length>patternData().length();});};
            if(tooLong(clipboardTake->notes) || std::any_of(clipboardIdeas.alternatives.begin(),clipboardIdeas.alternatives.end(),[&](const Take& t){return tooLong(t.notes);})){
                setStatus("Extend the target pattern to fit the copied notes.");return;
            }
            if(trackIsLocked())return;
            auto target=track;
            std::erase_if(pluginWindows,[target](const auto& entry){return entry.first.first==target;});
            engine.removePlugin(target);engine.clearEffects(target);
            project.channels[target]=*clipboardTrack;
            project.channels[target].recordLane=false;project.channels[target].audioMonitor=false;
            if(!project.groupById(project.channels[target].group))project.channels[target].group=0;
            patternData().recordings[target]=clipboardRecording;patternData().audioTakes[target]=clipboardAudioTakes;patternData().takes[target]=clipboardIdeas;patternData().clipTints[target]=clipboardTint;
            pruneGroups();resetSampleDock();
            String warnings;
            restoreTrackPlugins(target,warnings);
            if(warnings.isNotEmpty())setStatus(warnings.upToFirstOccurrenceOf("\n",false,false));
            patternData().lanes[target]=clipboardTake->notes;patternData().bends[target]=clipboardTake->bends;patternData().pans[target]=clipboardTake->pan;patternData().gains[target]=clipboardTake->gain;
            patternData().editorTimelines[size_t(target)]=clipboardTimeline;
            patternData().automation[target]=clipboardTake->automation;
            trimPatternMeta();
            updateTake();return;
        }
        if(id==3 || id==4 || id==5 || id==6 || id==7)return;
    }
    if(!matrixShown && roll.parameterHasFocus() && (id==3 || id==4 || id==5 || id==7)){
        roll.keyPressed(id==7?KeyPress(KeyPress::deleteKey):
                        KeyPress(id==3?'X':id==4?'C':'V',ModifierKeys::commandModifier,0));
        return;
    }
    if(id==3 || id==4) roll.copy();
    if(id==3 || id==7) roll.erase();
    if(id==5) roll.paste();
    if(id==6) roll.duplicate();
    if(id==8) roll.quantize();
}

bool canPastePatternLoop() const {return clipboardLoop.has_value() && loopTracks!=0;}
int rangeClipboardLane=-1;
void loopEdit(int command,int destination=-1,int onlyLane=-1,LoopRegion range={}) {
    if(recLane>=0)return;
    auto& data=patternData();
    const int total=data.length();
    auto edit=fitLoop(onlyLane>=0?range:viewLoopRegion(),total);
    if(command==4){
        if(!canPastePatternLoop())return;
        const int at=jlimit(0,total-1,destination>=0?destination:localPlayhead());
        edit={at,std::min(total,at+clipboardLoop->end)};
    }
    if(!edit.valid())return;
    const auto [first,last]=edit;
    const TrackMask mask=onlyLane>=0?TrackMask{1}<<onlyLane:(TrackMask{1}<<project.count)-1;
    const int pasteSource=onlyLane>=0 && rangeClipboardLane>=0?rangeClipboardLane:-1;
    const bool copy=command==2 || command==3;
    const bool remove=command==1 || command==3;
    const double secondsPerTick=60./(data.tempo(project.bpm)*ppq);
    std::map<int,std::shared_ptr<Sample>> recordings;
    if(remove || command==4)for(int lane=0;lane<project.count;++lane){
        if(!(mask&(TrackMask{1}<<lane)) || project.channels[lane].locked || data.frozenAudio[lane] ||
           (command==4 && pasteSource<0 && !(loopTracks&(TrackMask{1}<<lane))))continue;
        const auto& current=data.recordings[size_t(lane)];
        const auto next=editRecordedRange(current,first*secondsPerTick,last*secondsPerTick,
            command==4?loopAudio[size_t(pasteSource>=0?pasteSource:lane)]:AudioExcerpt{},total*secondsPerTick);
        if(!next){setStatus("This loop would exceed the recorded clip size limit.");return;}
        if(*next!=current)recordings.emplace(lane,*next);
    }
    if(copy){clipboardLoop=LoopRegion{0,last-first};loopTracks=mask;rangeClipboardLane=onlyLane;loopClipboardActive=true;}
    Edit change{pattern,currentLane(),{},{}};
    if(command!=2){
        change.loopInRoll=!matrixShown;
        change.loopBefore=Edit::LoopState{viewLoopRegion(),viewLoopEnabled(),{}};
        change.loopAfter=Edit::LoopState{};
    }
    for(int lane=0;lane<project.count;++lane){
        if(!(mask&(TrackMask{1}<<lane)))continue;
        auto& clip=loopMaterial[pasteSource>=0?pasteSource:lane];
        if(copy){
            clip=copyTakeRange(data,lane,edit,true);
            loopAudio[size_t(lane)]=excerptFrom(data.recordings[size_t(lane)],first*secondsPerTick,last*secondsPerTick);
        }
        if(project.channels[lane].locked || data.frozenAudio[lane])continue;
        if(command==4 && pasteSource<0 && !(loopTracks&(TrackMask{1}<<lane)))continue;
        if(change.loopBefore)change.loopBefore->lanes.push_back({lane,data.currentTake(lane),data.recordings[size_t(lane)]});
        auto& notes=data.lanes[lane];
        if(command==5){
            const bool mute=std::any_of(notes.begin(),notes.end(),[&](const Note& n){return !n.muted && n.tick<last && n.tick+n.length>first;});
            Notes pieces;
            for(const auto& note:notes){
                const int end=note.tick+note.length;
                if(end<=first || note.tick>=last){pieces.push_back(note);continue;}
                if(note.tick<first)pieces.push_back(sliceNote(note,note.tick,first));
                auto middle=sliceNote(note,std::max(note.tick,first),std::min(end,last));
                middle.muted=mute;pieces.push_back(std::move(middle));
                if(end>last)pieces.push_back(sliceNote(note,last,end));
            }
            if(pieces.size()<=maxRollNotes)notes=std::move(pieces);
        }
        if(remove){
            Notes kept;
            for(const auto& note:notes){
                const int end=note.tick+note.length;
                if(end<=first || note.tick>=last){kept.push_back(note);continue;}
                if(note.tick<first)kept.push_back(sliceNote(note,note.tick,first));
                if(end>last)kept.push_back(sliceNote(note,last,end));
            }
            notes=std::move(kept);
            const auto erase=[&](auto& items){items.erase(items.lower_bound(first),items.lower_bound(last));};
            for(int parameter=1;parameter<=3;++parameter){
                erase(data.envelope(lane,parameter));erase(data.automation[lane].shapes[size_t(parameter-1)]);
            }
            for(auto& [key,curve]:data.automation[lane].fx){erase(curve.points);erase(curve.shapes);}
            std::erase_if(data.automation[lane].fx,[](auto& pair){return pair.second.points.empty();});
        }
        if(command==4 && (pasteSource>=0 || (loopTracks&(TrackMask{1}<<lane)))){
            std::set<size_t> pasted;
            for(const auto& note:clip.notes){
                if(note.tick>=last-first || notes.size()>=maxRollNotes)continue;
                auto next=note;
                next.tick+=first;
                if(next.tick+next.length>last)next=sliceNote(next,next.tick,last);
                pasted.insert(notes.size());notes.push_back(std::move(next));
            }
            overwriteNotes(notes,pasted);
            std::erase_if(notes,[](const Note& note){return note.length<=0;});
            pasteTakeAutomation(data,lane,project.channels[lane],clip,first,last-first);
        }
        if(const auto edited=recordings.find(lane);edited!=recordings.end())data.recordings[size_t(lane)]=edited->second;
        if(change.loopAfter)change.loopAfter->lanes.push_back({lane,data.currentTake(lane),data.recordings[size_t(lane)]});
    }
    if(remove && onlyLane<0){viewLoopRegion()={};viewLoopEnabled()=false;}
    if(command==4 && onlyLane<0){viewLoopRegion()=edit;viewLoopEnabled()=true;}
    if(command==4 && onlyLane>=0)matrix.range={pattern,onlyLane,edit};
    if(change.loopAfter){
        change.loopAfter->region=viewLoopRegion();change.loopAfter->enabled=viewLoopEnabled();
        history.push_back(std::move(change));
        if(history.size()>90)history.pop_front();
        future.clear();updateUndo();changed();roll.deselect();refreshRoll();refreshTakes();showParameterChoices();
    }
    applyLoop();
    setStatus(command==5?"MIDI range mute updated.":command==1?"Range contents deleted.":command==2?"Loop contents copied.":command==3?"Loop contents cut.":"Loop contents pasted.");
}

int learningMidi=0,lastMidiPacket=0;
std::map<int,int> midiAssignments;
void midiLearnMenu(Component* anchor=nullptr){
    PopupMenu m;
    const StringArray labels{"Master gain","Selected track pan","Play / pause","Toggle loop"};
    for(int i=0;i<labels.size();++i)m.addItem(i+1,labels[i]+(midiAssignments.contains(i+1)?" - mapped":""));
    m.addItem(5,"Clear mappings",!midiAssignments.empty());
    popup(m,anchor?*anchor:optionsMenu,[this](int id){
        if(id==5){midiAssignments.clear();learningMidi=0;savePreferences();return;}
        auto issue=engine.enableMidiControl();
        if(issue.isNotEmpty()){setStatus(issue);return;}
        learningMidi=id;
        lastMidiPacket=engine.midiControl.load();
        setStatus("Move a knob or press a controller button to map it.");
    });
}

void serviceMidiLearn(){
    const int packet=engine.midiControl.load();
    if(packet==0 || packet==lastMidiPacket)return;
    lastMidiPacket=packet;
    const int source=(packet>>7)&0x7ff,value=packet&127;
    if(learningMidi>0){
        std::erase_if(midiAssignments,[source](const auto& item){return item.second==source;});
        midiAssignments[learningMidi]=source;learningMidi=0;acquiredKnobs.clear();lastMappedValue.clear();savePreferences();setStatus("MIDI control mapped.");
        return;
    }
    for(auto [id,cc]:midiAssignments){
        if(source!=cc)continue;
        if(id==1 && applyMappedKnob(id,value,project.master.gain,-60.f,12.f)){mixChanged(-1);if(track<0)refreshInspector();}
        if(id==2 && track>=0 && applyMappedKnob(id,value,project.channels[track].mix.pan,-100.f,100.f)){
            mixChanged(track);refreshInspector();
        }
        if(id==3 && value>0)togglePlay();
        if(id==4 && value>0)enableLoop();
    }
}
