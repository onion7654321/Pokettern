struct WorkspacePreferences {
    int startup=0,tempo=118,meter=0,bars=4,autosaveMinutes=5,backups=5,recentCount=12;
    bool autosave=true,offerRecovery=true,confirmDeletion=false,diagnosticLog=false;
    bool scanOnStartup=false,pinEditors=false,blockFailed=true,relativeKnobs=false,softTakeover=true;
};
WorkspacePreferences prefs;
StringArray blockedPlugins;
int indexedPlugins=0;
File recoveredFrom;
String currentRecoveryId=Uuid().toString();
bool hasNewRecordings=false;
std::map<int,int> lastMappedValue;
std::set<int> acquiredKnobs;
Component::SafePointer<SettingsWindow> settingsPanel;
static inline const StringArray meters{"4/4","3/4","6/8","5/4","7/8","2/4","12/8"};
static constexpr std::array<Meter,7> defaultMeters{{{4,4},{3,4},{6,8},{5,4},{7,8},{2,4},{12,8}}};
ThreadPool recoveryWriter{1};
const String recoverySession=Uuid().toString();
InterProcessLock recoveryGuard{"PocketPattern-"+recoverySession};
const bool recoveryGuardLocked=recoveryGuard.enter(0);
uint32 lastRecovery=Time::getMillisecondCounter();

Project newDefaultProject() const {
    Project result;
    result.bpm=prefs.tempo;
    result.count=1;
    result.channels[0]=Track{};
    result.channels[0].name="Track 1";
    result.channels[0].sound=Sound::empty;
    auto& pattern=result.patterns.front();
    pattern.bars=prefs.bars;
    const auto meter=defaultMeters[size_t(prefs.meter)];
    pattern.numerator=meter.numerator;pattern.denominator=meter.denominator;
    return result;
}
void logDiagnostic(const String& message) {
    if(prefs.diagnosticLog){
        const auto dir=scanPathFile().getParentDirectory();
        dir.createDirectory();
        dir.getChildFile("PocketPattern.log").appendText(Time::getCurrentTime().toISO8601(true)+"  "+message+"\n");
    }
}
void restartSettingsPage() {
    const auto safe=settingsPanel;
    MessageManager::callAsync([safe]{if(safe)safe->open(safe->currentPage());});
}
void showMidiDeviceMenu(Component& anchor) {
    engine.refreshMidiDevices();
    const auto devices=MidiInput::getAvailableDevices();
    PopupMenu list;
    if(devices.isEmpty())list.addItem(1,"No MIDI controllers connected",false);
    for(int i=0;i<devices.size();++i)
        list.addItem(i+1,devices[i].name,true,engine.openMidi.contains(devices[i].identifier));
    popup(list,anchor,[this,devices](int id){
        if(!isPositiveAndBelow(id-1,devices.size()))return;
        if(!engine.explicitMidiDevices){
            engine.enabledMidi=engine.openMidi;engine.explicitMidiDevices=true;
        }
        const auto key=devices[id-1].identifier;
        if(engine.enabledMidi.contains(key))engine.enabledMidi.removeString(key);
        else engine.enabledMidi.add(key);
        engine.refreshMidiDevices();
        if(engine.enabledMidi.contains(key) && !engine.openMidi.contains(key))logDiagnostic("MIDI input failed: "+devices[id-1].name);
        savePreferences();restartSettingsPage();
    });
}
void updateAudioSetup(AudioDeviceManager::AudioDeviceSetup setup) {
    if(recLane>=0){setStatus("Finish recording before changing the audio device.");restartSettingsPage();return;}
    const auto previous=engine.devices.getAudioDeviceSetup();
    const auto issue=engine.devices.setAudioDeviceSetup(setup,true);
    if(issue.isNotEmpty()){
        engine.devices.setAudioDeviceSetup(previous,true);
        logDiagnostic("Audio setup: "+issue);
        AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon,"Audio device",issue,"OK",settingsPanel.getComponent());
    }else if(auto xml=engine.devices.createStateXml()){
        prefsFile().getParentDirectory().createDirectory();
        xml->writeTo(prefsFile().getSiblingFile("audio.xml"));
    }
    refreshDevice(issue);restartSettingsPage();
}
void changeRecordInput(String port,int channel){
    const auto old=engine.micPort;const int previous=engine.inputChannel;
    engine.micPort=port;engine.inputChannel=channel;
    if(auto* dev=engine.devices.getCurrentAudioDevice();dev && !dev->getActiveInputChannels().isZero()){
        if(auto error=engine.ensureAudioInput();error.isNotEmpty()){
            engine.micPort=old;engine.inputChannel=previous;
            AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon,"Audio input",error,"OK",settingsPanel.getComponent());
        }
    }
    refreshInspector();
}
void audioSettingsRows(SettingsForm& page) {
    page.section(0,"OUTPUT");
    const auto& types=engine.devices.getAvailableDeviceTypes();
    StringArray driverNames;
    for(auto* t:types)driverNames.add(t->getTypeName());
    page.select(0,"Audio driver",driverNames,std::max(0,driverNames.indexOf(engine.devices.getCurrentAudioDeviceType())),[this,driverNames](int i){
        if(recLane>=0){restartSettingsPage();return;}
        engine.devices.setCurrentAudioDeviceType(driverNames[i],true);
        updateAudioSetup(engine.devices.getAudioDeviceSetup());
    });
    auto* type=engine.devices.getCurrentDeviceTypeObject();
    StringArray inputs,outputs;
    if(type){type->scanForDevices();outputs=type->getDeviceNames(false);inputs=type->getDeviceNames(true);}
    const auto setup=engine.devices.getAudioDeviceSetup();
    page.select(0,"Output device",outputs,std::max(0,outputs.indexOf(setup.outputDeviceName)),[this,outputs](int i){
        auto next=engine.devices.getAudioDeviceSetup();next.outputDeviceName=outputs[i];next.sampleRate=0;next.bufferSize=0;
        if(auto* driver=engine.devices.getCurrentDeviceTypeObject();driver && !driver->hasSeparateInputsAndOutputs()){
            if(next.inputDeviceName.isNotEmpty())next.inputDeviceName=outputs[i];
            const bool active=!next.inputChannels.isZero();
            next.inputChannels.clear();next.useDefaultInputChannels=false;
            if(active)next.inputChannels.setBit(engine.inputChannel.load());
        }
        updateAudioSetup(next);
    });
    Array<double> rates;
    Array<int> buffers;
    if(auto* device=engine.devices.getCurrentAudioDevice()){rates=device->getAvailableSampleRates();buffers=device->getAvailableBufferSizes();}
    StringArray rateText,bufferText;
    for(double rate:rates)rateText.add(String(rate/1000.,std::fmod(rate,1000.)!=0.?1:0)+" kHz");
    for(int frames:buffers)bufferText.add(String(frames));
    page.select(0,"Sample rate",rateText,std::max(0,rates.indexOf(setup.sampleRate)),[this,rates](int i){
        auto next=engine.devices.getAudioDeviceSetup();next.sampleRate=rates[i];updateAudioSetup(next);
    },131);
    page.select(0,"Buffer size",bufferText,std::max(0,buffers.indexOf(setup.bufferSize)),[this,buffers](int i){
        auto next=engine.devices.getAudioDeviceSetup();next.bufferSize=buffers[i];updateAudioSetup(next);
    },131);
    page.readout(0,"Reported latency",[this]{
        const double rate=engine.deviceRate.load();
        if(rate<=0)return String("Audio offline");
        return "In "+String(1000.*engine.inputLatency.load()/rate,2)+" ms  /  Out "+String(1000.*engine.outputLatency.load()/rate,2)+" ms";
    },226);
    page.readout(0,"Blocks missed in playback",[this]{return String(engine.missedBlocks.load())+" this session";});
    if(auto* device=engine.devices.getCurrentAudioDevice();device && device->hasControlPanel())
        page.action(0,"Driver control panel","Open",[this](Component&){
        if(recLane>=0){setStatus("Finish recording before opening the driver panel.");return;}
        if(auto* dev=engine.devices.getCurrentAudioDevice();dev && dev->hasControlPanel()){dev->showControlPanel();restartSettingsPage();}
        else setStatus("The active driver has no control panel.");
    },{},95);
    page.section(1,"INPUT");
    const bool shared=type && !type->hasSeparateInputsAndOutputs();
    const int fallback=type?type->getDefaultDeviceIndex(true):-1;
    const String defaultName=inputs.isEmpty()?String{}:inputs[jlimit(0,inputs.size()-1,fallback)];
    const auto inputName=shared?setup.outputDeviceName:engine.micPort.isNotEmpty()?engine.micPort:defaultName;
    if(shared)page.readout(1,"Record input",[inputName]{return inputName;},234);
    else{
        if(engine.micPort.isNotEmpty() && !inputs.contains(engine.micPort))inputs.add(engine.micPort+" (offline)");
        inputs.insert(0,defaultName.isEmpty()?"No inputs":"Default / "+defaultName);
        const int selected=engine.micPort.isEmpty()?0:inputs.indexOf(engine.micPort)>0?inputs.indexOf(engine.micPort):inputs.size()-1;
        page.select(1,"Record input",inputs,selected,[this,inputs](int i){
            if(recLane<0 && !inputs[i].endsWith(" (offline)"))changeRecordInput(i>0?inputs[i]:String{},0);
            restartSettingsPage();
        },226);
    }
    StringArray channels;
    if(type && inputName.isNotEmpty()){
        if(auto* active=engine.devices.getCurrentAudioDevice();active &&
           (setup.inputDeviceName==inputName || shared))
            channels=active->getInputChannelNames();
        if(channels.isEmpty() && recLane<0 && type->getDeviceNames(true).contains(inputName)){
            std::unique_ptr<AudioIODevice> probe(type->createDevice(setup.outputDeviceName,inputName));
            if(probe)channels=probe->getInputChannelNames();
        }
    }
    if(channels.isEmpty())page.readout(1,"Input channel",[]{return "Unavailable";});
    else{
        for(int i=0;i<channels.size();++i)channels.set(i,"Ch "+String(i+1)+" / "+channels[i]);
        const int current=engine.inputChannel.load();
        const int count=channels.size();
        if(current>=count)channels.add("Ch "+String(current+1)+" (offline)");
        page.select(1,"Input channel",channels,std::min(current,count),[this,count](int i){
            if(i<count && recLane<0)changeRecordInput(engine.micPort,i);
            restartSettingsPage();
        },222);
    }
    page.toggle(1,"Monitor while recording","Hear the input through the recording track",
                [this]{return engine.inputMonitoring.load();},[this](bool b){engine.inputMonitoring=b;refreshInspector();});
    page.readout(1,"Input level",[this]{
        return engine.deviceRate.load()>0 && engine.devices.getCurrentAudioDevice() &&
            !engine.devices.getCurrentAudioDevice()->getActiveInputChannels().isZero()
            ?Decibels::toString(Decibels::gainToDecibels(engine.inputPeak.load()),1):String("Input closed");
    });
    const bool inputOpen=engine.devices.getCurrentAudioDevice() &&
                         !engine.devices.getCurrentAudioDevice()->getActiveInputChannels().isZero();
    page.action(1,"Check input",inputOpen?"Close input":"Enable input",[this,inputOpen](Component&){
        if(recLane>=0)return;
        String error;
        if(inputOpen){
            const auto previous=engine.devices.getAudioDeviceSetup();
            auto next=previous;
            next.inputChannels.clear();next.useDefaultInputChannels=false;
            if(auto* driver=engine.devices.getCurrentDeviceTypeObject();driver && driver->hasSeparateInputsAndOutputs())
                next.inputDeviceName.clear();
            error=engine.devices.setAudioDeviceSetup(next,true);
            if(error.isNotEmpty())engine.devices.setAudioDeviceSetup(previous,true);
            else{
                bool modified=false;
                for(int i=0;i<project.count;++i)if(project.channels[i].audioMonitor){
                    project.channels[i].audioMonitor=false;modified=true;
                }
                if(modified)changed();
                if(auto xml=engine.devices.createStateXml())xml->writeTo(prefsFile().getSiblingFile("audio.xml"));
                refreshInspector();
            }
        }else {
           #if JUCE_MAC
            if(!RuntimePermissions::isGranted(RuntimePermissions::recordAudio)){
                RuntimePermissions::request(RuntimePermissions::recordAudio,[self=Component::SafePointer<Workstation>(this)](bool granted){
                    if(!self || self->recLane>=0)return;
                    const auto failure=granted?self->engine.ensureAudioInput():
                        String("Allow microphone access in System Settings to test an input.");
                    if(failure.isNotEmpty())AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon,
                        "Audio input",failure,"OK",self->settingsPanel.getComponent());
                    self->restartSettingsPage();
                });
                return;
            }
           #endif
            error=engine.ensureAudioInput();
        }
        if(error.isNotEmpty())AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon,"Audio input",error,"OK",settingsPanel.getComponent());
        restartSettingsPage();
    });
    page.section(1,"TEST");
    page.action(1,"Output test","Play test tone",[this](Component&){if(engine.deviceRate>0)engine.playTestTone();});
    page.action(1,"Stuck notes","All notes off",[this](Component&){releaseTypingNotes();roll.stopAudition();engine.allNotesOff();});
}
void vstBlocklist(Component& anchor) {
    PopupMenu menu;
    if(blockedPlugins.isEmpty())menu.addItem(1,"Blocklist is empty",false);
    for(int i=0;i<blockedPlugins.size();++i)menu.addItem(i+1,"Unblock "+File(blockedPlugins[i]).getFileName());
    popup(menu,anchor,[this](int id){blockedPlugins.remove(id-1);savePreferences();restartSettingsPage();});
}
std::unique_ptr<SettingsForm> settingsPage(int pageIndex) {
    auto page=std::make_unique<SettingsForm>();
    page->persist=[this]{savePreferences();};
    auto flag=[&](int column,const String& title,bool& setting,const String& help=String{}) {
        auto* ref=&setting;
        page->toggle(column,title,help,[ref]{return *ref;},[ref](bool value){*ref=value;});
    };
    auto integer=[&](int column,const String& title,int& setting,int low,int high,const String& help=String{}) {
        auto* ref=&setting;
        page->number(column,title,help,*ref,low,high,[ref](int value){*ref=value;});
    };
    auto folder=[&](int column,const String& title,File& selected,std::function<void()> open) {
        auto* ref=&selected;
        page->action(column,title,"Browse...",[open](Component&){open();},[ref]{
            return *ref==File()?String("Not set"):ref->getFullPathName();
        },103);
    };
    if(pageIndex==0) {
        page->section(0,"PROJECT");
        page->segmented(0,"On startup",{"Last project","Empty","Ask"},prefs.startup,[this](int i){prefs.startup=i;});
        integer(0,"Default tempo",prefs.tempo,40,240);
        page->select(0,"Default time signature",meters,prefs.meter,[this](int i){prefs.meter=i;},73);
        integer(0,"Bars per new pattern",prefs.bars,1,maxPatternBars);
        page->section(0,"SAFETY");
        flag(0,"Autosave",prefs.autosave,"Writes a recovery copy while you work");
        page->segmented(0,"Interval",{"1 min","2 min","5 min","10 min"},
                        prefs.autosaveMinutes==1?0:prefs.autosaveMinutes==2?1:prefs.autosaveMinutes==10?3:2,
                        [this](int i){prefs.autosaveMinutes=std::array{1,2,5,10}[size_t(i)];});
        integer(0,"Backups kept",prefs.backups,1,20);
        flag(0,"Offer recovery on startup",prefs.offerRecovery);
        page->section(1,"INTERFACE");
        page->toggle(1,"Show quick-action hint",{},[this]{return showQuickAction;},[this](bool b){showQuickAction=b;repaint();});
        page->toggle(1,"Keep pattern scale highlighting",{},[this]{return keyFollowing;},[this](bool b){keyFollowing=b;refreshRoll();});
        flag(1,"Confirm before deleting",prefs.confirmDeletion,"Unsaved-changes prompts always stay on");
        integer(1,"Recent projects shown",prefs.recentCount,1,30);
        page->section(1,"DIAGNOSTICS");
        flag(1,"Write log file",prefs.diagnosticLog,"Audio device, MIDI port and plug-in load errors");
    }else if(pageIndex==1)audioSettingsRows(*page);
    else if(pageIndex==2){
        page->section(0,"DEVICES");
        const auto ports=MidiInput::getAvailableDevices();
        for(int i=0;i<std::min(2,ports.size());++i){
            const auto port=ports[i];
            page->toggle(0,port.name,"Notes, pitch bend, CC",[this,port]{return engine.openMidi.contains(port.identifier);},[this,port](bool enabled){
                if(!engine.explicitMidiDevices){engine.enabledMidi=engine.openMidi;engine.explicitMidiDevices=true;}
                if(enabled)engine.enabledMidi.addIfNotAlreadyThere(port.identifier);else engine.enabledMidi.removeString(port.identifier);
                engine.refreshMidiDevices();
                if(enabled && !engine.openMidi.contains(port.identifier))logDiagnostic("MIDI input failed: "+port.name);
            });
        }
        page->action(0,"Device list","Rescan / manage",[this](Component& anchor){showMidiDeviceMenu(anchor);},[this]{
            return String(engine.openMidi.size())+" active / "+String(engine.midiActivity.load())+" incoming events";
        },139);
        page->section(0,"INPUT HANDLING");
        StringArray channels{"Omni"};for(int i=1;i<=16;++i)channels.add("Ch "+String(i));
        page->select(0,"Channel filter",channels,engine.midiChannelFilter.load(),[this](int i){engine.midiChannelFilter=i;engine.allNotesOff();},140);
        page->segmented(0,"Velocity curve",{"Soft","Linear","Hard","Fixed"},engine.velocityCurve.load(),[this](int i){engine.velocityCurve=i;});
        page->toggle(0,"Forward pitch bend, mod wheel, sustain",{},[this]{return engine.forwardPerformance.load();},
                     [this](bool b){engine.forwardPerformance=b;if(!b)engine.allNotesOff();});
        page->toggle(0,"Play selected track live","Works without recording",[this]{return engine.playSelectedLive.load();},
                     [this](bool b){engine.playSelectedLive=b;});
        
        page->section(1,"CONTROLLER MAPPING");
        page->segmented(1,"Knob mode",{"Absolute","Relative"},prefs.relativeKnobs?1:0,[this](int i){prefs.relativeKnobs=i==1;acquiredKnobs.clear();});
        page->toggle(1,"Soft takeover","Avoids gain or pan jumps",[this]{return prefs.softTakeover;},
                     [this](bool b){prefs.softTakeover=b;lastMappedValue.clear();acquiredKnobs.clear();});
        page->action(1,"Learn controls","MIDI mapping...",[this](Component& c){midiLearnMenu(&c);});
        page->section(1,"COMPUTER KEYBOARD");
        page->toggle(1,"Computer MIDI keyboard","A W S E D F ... / Z and X change octave",
                     [this]{return computerKeys;},[this](bool b){if(b!=computerKeys)keyboardBtn.triggerClick();});
    }else if(pageIndex==3){
        page->section(0,"TAKES");
        const std::array ticks{0,48,24,12,32};
        page->segmented(0,"Record quantization",{"Off","1/8","1/16","1/32","Triplet"},
                       int(std::find(ticks.begin(),ticks.end(),recordQuantize)-ticks.begin()),[this,ticks](int i){recordQuantize=ticks[size_t(i)];});
        flag(0,"Merge MIDI with existing notes",recordOverdub,"Off replaces the notes already in the lane");
        integer(0,"MIDI input offset (ms)",recordOffset,-500,500,"Positive values advance recorded notes");
        page->section(0,"RECORD ALIGNMENT");
        page->toggle(0,"Compensate driver latency","Input + output for audio, output for MIDI",
            [this]{return engine.compensateRecording.load();},[this](bool b){if(recLane<0)engine.compensateRecording=b;});
        page->number(0,"Audio offset (ms)","Positive values advance the take",engine.audioOffsetMs.load(),-500,500,
            [this](int n){engine.audioOffsetMs=n;});
        page->readout(0,"Audio take limit",[this]{
            const auto rate=engine.deviceRate.load();
            return rate>0?String(int(LiveCapture::capacity/rate))+" s at "+String(rate,0)+" Hz":String("Audio offline");
        });
        page->section(1,"METRONOME");
        page->segmented(1,"Count-in (bars)",{"Off","1","2","3","4"},engine.countInBars.load(),[this](int i){engine.countInBars=i;});
        page->segmented(1,"Click sound",{"Click","Low","Bright"},engine.clickSound.load(),[this](int i){engine.clickSound=i;});
        StringArray rhythms;for(auto choice:clickChoices)rhythms.add(choice.label);
        page->select(1,"Click rhythm",rhythms,engine.clickRhythm.load(),[this](int i){engine.clickRhythm=i;});
        page->toggle(1,"Click only while recording",{},[this]{return engine.clickRecordingOnly.load();},[this](bool b){engine.clickRecordingOnly=b;});
    }else if(pageIndex==4){
        page->section(0,"PLUG-INS");
        KnownPluginList indexed;
        if(auto xml=parseXML(scanPathFile().getSiblingFile("vst3-list.xml")))indexed.recreateFromXml(*xml);
        indexedPlugins=indexed.getNumTypes();
        page->action(0,"Installed VST plug-ins","Scan",[this](Component&){scanPlugins();},[this]{
            return scanner.busy()?String("Scanning..."):String(indexedPlugins)+" plug-ins indexed";
        },95);
        page->action(0,"Search folders","Add folder...",[this](Component&){chooseVSTFolder();});
        flag(0,"Scan on startup",prefs.scanOnStartup,"Rescan when the app opens");
        page->section(0,"PLAYBACK");
        page->toggle(0,"Reduce delay compensation","Offline render still compensates", [this]{return engine.reduceLatency.load();},
                     [this](bool b){engine.reduceLatency=b;});
        page->section(1,"EDITORS");
        page->action(1,"Open plug-in windows","Close all",[this](Component&){refreshInterface();});
        flag(1,"Keep plug-in editors pinned by default",prefs.pinEditors);
        page->section(1,"SAFETY");
        page->action(1,"Plug-in blocklist","Manage...",[this](Component& c){vstBlocklist(c);});
        flag(1,"Disable a plug-in after a failed load",prefs.blockFailed,"Keeps the project opening without it");
    }else if(pageIndex==5){
        page->section(0,"SAMPLE POOL");
        if(!poolScanning && !poolIndexed && workspaceSamples.isDirectory())refreshSamplePool();
        page->toggle(0,"Include subfolders","Search audio inside nested folders",[this]{return includeSubfolders;},
            [this](bool b){includeSubfolders=b;refreshSamplePool();});
        folder(0,"Sample folder",workspaceSamples,[this]{selectSampleFolder();});
        page->action(0,"Refresh Sample Pool","Rescan",[this](Component&){refreshSamplePool();},[this]{return poolScanning?String("Scanning..."):String(poolIndex.size())+" audio files";});
        page->section(0,"APPLICATION");
        page->action(0,"Settings and cache","Open folder",[this](Component&){openSettingsFolder();});
        page->section(1,"EXTERNAL TOOLS");
        folder(1,"Sample editor",sampleEditor,[this]{selectExecutable("Choose a sample editor executable",sampleEditor);});
        folder(1,"MP3 export (FFmpeg)",ffmpegTool,[this]{selectExecutable("Choose FFmpeg executable",ffmpegTool);});
    }else{
        page->section(0,"INTERFACE");
        page->select(0,"Theme",{"Dark","Light"},ui::lightTheme?1:0,[this](int choice){
            setWorkspaceTheme(choice==1);restartSettingsPage();
        });
        page->readout(0,"Font",[]{return "Lexend";});
        page->number(0,"Interface zoom (%)","80 to 150",displayZoom,80,150,[this](int i){displayZoom=i;
            MessageManager::callAsync([i]{Desktop::getInstance().setGlobalScaleFactor(i/100.f);});
        });
        page->section(1,"PIANO ROLL");
        page->toggle(1,"High-contrast piano roll",{},[this]{return highContrast;},[this](bool b){highContrast=b;roll.highContrast=b;roll.repaint();});
        page->toggle(1,"Preview notes while editing",{},[this]{return roll.notePreviewEnabled;},[this](bool b){
            roll.notePreviewEnabled=b;if(!b)roll.stopAudition();notePreview.setToggleState(b,dontSendNotification);roll.repaint();
        });
        page->section(1,"METERS");
        page->toggle(1,"Show numeric output peaks",{},[this]{return peakLabels;},[this](bool b){
            peakLabels=b;inspectorMeter.display(inspectorTarget()==-1,meterFloor,peakLabels);
        });
        page->number(1,"Meter floor (dB)","-84 to -12",meterFloor,-84,-12,[this](int i){
            meterFloor=i;inspectorMeter.display(inspectorTarget()==-1,meterFloor,peakLabels);
        });
    }
    page->finish();return page;
}
void openSettingsFolder() {auto dir=prefsFile().getParentDirectory();dir.createDirectory();dir.revealToUser();}
void openSettings(int selected=0) {
    if(settingsPanel){settingsPanel->open(selected);settingsPanel->getTopLevelComponent()->toFront(true);return;}
    auto tabs=std::make_unique<SettingsWindow>();
    settingsPanel=tabs.get();
    tabs->makePage=[this](int page){return settingsPage(page);};
    auto action=[&](const String& caption,int x,int w,std::function<void()> callback) {
        tabs->addFooterButton(caption,{x,10,w,30},std::move(callback));
    };
    action("Keyboard shortcuts...",24,159,[this]{shortcutSettings();});
    action("Open settings folder",191,166,[this]{openSettingsFolder();});
    action("Restore defaults",365,139,[this]{
        confirm("Restore preferences","Restore the default Settings values?","Restore",[this]{restorePreferences();restartSettingsPage();});
    });
    tabs->open(selected);
    showDialog("Settings",std::move(tabs));
}

void writeWorkspacePrefs(XmlElement& xml) {
    xml.setAttribute("startup",prefs.startup);xml.setAttribute("defaultTempo",prefs.tempo);
    xml.setAttribute("defaultMeter",prefs.meter);xml.setAttribute("defaultBars",prefs.bars);
    xml.setAttribute("autosave",prefs.autosave);xml.setAttribute("autosaveMinutes",prefs.autosaveMinutes);
    xml.setAttribute("backups",prefs.backups);xml.setAttribute("offerRecovery",prefs.offerRecovery);
    xml.setAttribute("confirmDeletion",prefs.confirmDeletion);xml.setAttribute("recentCount",prefs.recentCount);
    xml.setAttribute("writeLog",prefs.diagnosticLog);xml.setAttribute("scanAtStartup",prefs.scanOnStartup);
    xml.setAttribute("pinEditors",prefs.pinEditors);xml.setAttribute("blockFailed",prefs.blockFailed);
    xml.setAttribute("relativeKnobs",prefs.relativeKnobs);xml.setAttribute("softTakeover",prefs.softTakeover);
    for(auto path:blockedPlugins)xml.createNewChildElement("blockedPlugin")->setAttribute("path",path);
}
void readWorkspacePrefs(const XmlElement& xml) {
    prefs.startup=jlimit(0,2,xml.getIntAttribute("startup",0));
    prefs.tempo=jlimit(40,240,xml.getIntAttribute("defaultTempo",118));
    prefs.meter=jlimit(0,int(defaultMeters.size())-1,xml.getIntAttribute("defaultMeter"));
    prefs.bars=jlimit(1,maxPatternBars,xml.getIntAttribute("defaultBars",4));
    prefs.autosave=xml.getBoolAttribute("autosave",true);
    const int interval=xml.getIntAttribute("autosaveMinutes",5);
    prefs.autosaveMinutes=interval==1 || interval==2 || interval==10?interval:5;
    prefs.backups=jlimit(1,20,xml.getIntAttribute("backups",5));
    prefs.offerRecovery=xml.getBoolAttribute("offerRecovery",true);
    prefs.confirmDeletion=xml.getBoolAttribute("confirmDeletion");
    prefs.recentCount=jlimit(1,30,xml.getIntAttribute("recentCount",12));
    prefs.diagnosticLog=xml.getBoolAttribute("writeLog");
    prefs.scanOnStartup=xml.getBoolAttribute("scanAtStartup");
    prefs.pinEditors=xml.getBoolAttribute("pinEditors");prefs.blockFailed=xml.getBoolAttribute("blockFailed",true);
    prefs.relativeKnobs=xml.getBoolAttribute("relativeKnobs");prefs.softTakeover=xml.getBoolAttribute("softTakeover",true);
    for(auto* item:xml.getChildWithTagNameIterator("blockedPlugin"))
        blockedPlugins.addIfNotAlreadyThere(item->getStringAttribute("path"));
}
void restorePreferences() {
    if(recLane>=0){setStatus("Finish recording before restoring settings.");return;}
    prefs=WorkspacePreferences{};
    engine.compensateRecording=true;includeSubfolders=true;roll.snapParameterTime=true;updateParameterSnap();
    roll.highlight=true;highlightRoot=-1;effectsOpen=true;
    engine.browserLevel=.6f;sampleVolume.setValue(Decibels::gainToDecibels(.6f),dontSendNotification);
    updatePoolLevel();
    sampleFiles.sort=SampleTree::Sort::name;sampleFiles.ascending=true;
    sampleFiles.showExtension=true;sampleFiles.showColumn=false;
    setSamplePreviewMode(0);
    showQuickAction=true;keyFollowing=true;peakLabels=true;meterFloor=-60;highContrast=false;
    recordQuantize=0;recordOffset=0;recordOverdub=true;engine.countInBars=0;engine.clickSound=0;engine.clickRhythm=0;
    engine.clickRecordingOnly=false;engine.reduceLatency=false;engine.midiChannelFilter=0;engine.velocityCurve=1;
    engine.forwardPerformance=true;engine.playSelectedLive=true;engine.inputChannel=0;engine.audioOffsetMs=0;engine.inputMonitoring=false;
    if(computerKeys)keyboardBtn.onClick();
    sampleEditor=File{};workspaceSamples=File{};sampleRoots.clear();setWorkspaceTheme(false);ffmpegTool=File{};
    engine.enabledMidi.clear();engine.midiPort.clear();engine.micPort.clear();
    engine.explicitMidiDevices=false;engine.refreshMidiDevices();engine.allNotesOff();
    midiAssignments.clear();lastMappedValue.clear();acquiredKnobs.clear();shortcuts.clear();
    roll.noteTint=Colour(editorColours[0]);roll.highContrast=false;roll.notePreviewEnabled=true;
    notePreview.setToggleState(true,dontSendNotification);
    displayZoom=100;preferredTrackWidth=preferredInspectorWidth=0;
    roll.preferredParameterHeight=Roll::defaultParameterHeight;
    stopReturnsToMarker=seekWhilePlaying=true;
    Desktop::getInstance().setGlobalScaleFactor(1.f);
    refreshSamplePool();refresh();savePreferences();
}
bool applyMappedKnob(int id,int value,float& target,float lower,float upper) {
    const float range=upper-lower;
    const float previous=target;
    if(prefs.relativeKnobs){
        // Two's-complement encoders: 1..63 advance, 65..127 retreat.
        const int delta=value<64?value:value>64?value-128:0;
        target=jlimit(lower,upper,target+delta*range/127.f);
    }else{
        const int desired=roundToInt((target-lower)*127.f/range);
        const auto prev=lastMappedValue.find(id);
        const bool crossed=prev!=lastMappedValue.end() && (prev->second-desired)*(value-desired)<=0;
        lastMappedValue[id]=value;
        if(prefs.softTakeover && !acquiredKnobs.contains(id) && !crossed && std::abs(desired-value)>2)return false;
        acquiredKnobs.insert(id);target=lower+range*value/127.f;
    }
    return target!=previous;
}
File recoveryFolder() const {return prefsFile().getSiblingFile("Recovery");}
File backupFolder(const File& path) const {
    return path.getSiblingFile(path.getFileNameWithoutExtension()+" Backups");
}
static void pruneBackups(const File& folder,const String& filter,int keep) {
    auto files=folder.findChildFiles(File::findFiles,false,filter);
    std::sort(files.begin(),files.end(),[](const File& a,const File& b){
        return a.getLastModificationTime()>b.getLastModificationTime();
    });
    for(int i=keep;i<files.size();++i)files[i].deleteFile();
}
File recoveryLink(const String& id) const {
    return recoveryFolder().getChildFile(recoverySession+"-"+id+".pending");
}
void forgetRecoveryLink(const File& link) {
    if(auto data=parseXML(link)){
        const File snapshot(data->getStringAttribute("snapshot"));
        if(snapshot.isAChildOf(recoveryFolder()) && snapshot.hasFileExtension("pocket"))
            snapshot.deleteFile();
    }
    link.deleteFile();
}
void discardDraft(const String& id) {
    recoveryWriter.removeAllJobs(false,-1);
    forgetRecoveryLink(recoveryLink(id));
}
void serviceRecovery() {
    const auto now=Time::getMillisecondCounter();
    if(!recoveryGuardLocked || !prefs.autosave || recLane>=0 || recoveryWriter.getNumJobs()>0
        || now-lastRecovery<uint32(prefs.autosaveMinutes*60000))return;
    lastRecovery=now;
    struct Draft {String id;File path;Project data;};
    std::vector<Draft> snapshots;
    if(dirty){
        engine.snapshotPlugins(project);
        snapshots.push_back({currentRecoveryId,projectPath,project});
    }
    for(const auto& document:documents)
        if(document.dirty)snapshots.push_back({document.recoveryId,document.path,document.project});
    if(snapshots.empty())return;
    const auto folder=recoveryFolder();
    const auto session=recoverySession;
    const int retain=prefs.backups;
    recoveryWriter.addJob(std::function<void()>{[snapshots=std::move(snapshots),folder,session,retain]{
        if(folder.createDirectory().failed())return;
        for(const auto& draft:snapshots){
            const auto marker=folder.getChildFile(session+"-"+draft.id+".pending");
            const bool named=draft.path!=File();
            const auto base=draft.path.getFileNameWithoutExtension();
            const auto directory=named?draft.path.getSiblingFile(base+" Backups"):folder;
            if(directory.createDirectory().failed())continue;
            const auto destination=named
                ?directory.getNonexistentChildFile(base+" - Autosave "+Time::getCurrentTime().formatted("%Y-%m-%d %H%M%S"),".pocket",false)
                :folder.getChildFile(session+"-"+draft.id+".pocket");
            if(!writeProject(draft.data,destination))continue;
            XmlElement link("Draft");
            link.setAttribute("session",session);
            link.setAttribute("snapshot",destination.getFullPathName());
            link.writeTo(marker);
            if(named)pruneBackups(directory,base+" - Autosave *.pocket",retain);
        }
    }});
}
void clearSessionRecovery() {
    recoveryWriter.removeAllJobs(false,-1);
    for(const auto& f:recoveryFolder().findChildFiles(File::findFiles,false,recoverySession+"-*.pending"))
        forgetRecoveryLink(f);
}
void startupProject() {
    if(prefs.scanOnStartup)scanPlugins();
    if(prefs.offerRecovery){
        auto markers=recoveryFolder().findChildFiles(File::findFiles,false,"*.pending");
        std::sort(markers.begin(),markers.end(),[](const File& a,const File& b){
            return a.getLastModificationTime()>b.getLastModificationTime();
        });
        for(const auto& marker:markers){
            auto link=parseXML(marker);
            if(!link || !link->hasTagName("Draft"))continue;
            const auto session=link->getStringAttribute("session");
            if(session.isEmpty() || session==recoverySession)continue;
            InterProcessLock other("PocketPattern-"+session);
            if(!other.enter(0))continue;
            other.exit();
            const File snapshot(link->getStringAttribute("snapshot"));
            if(!snapshot.existsAsFile()){marker.deleteFile();continue;}
            ask("Recover project","Pocket Pattern closed unexpectedly. Open the last autosave?",
                "Recover","Skip",[this,snapshot,marker](int choice){
                    if(choice==2){forgetRecoveryLink(marker);openStartupChoice();return;}
                    if(choice!=1)return;
                    String warnings;
                    auto data=readProject(snapshot,warnings);
                    if(!data){setStatus("Unable to read recovery copy.");return;}
                    installProject(std::move(*data),{},false,warnings);
                    recoveredFrom=marker;
                    markDirty();
                    setStatus("Recovered project. Save to a new project file.");
                });
            return;
        }
    }
    openStartupChoice();
}
void openStartupChoice() {
    if(prefs.startup==0 && !recent.isEmpty() && File(recent[0]).existsAsFile())openProject(File(recent[0]));
    else if(prefs.startup==2)chooseOpen();
}
bool loadPluginGuarded(int lane,const PluginDescription& desc,const MemoryBlock& state,String& issue,int insert=-1,const String& automationId={},bool bypassed=false) {
    const auto path=desc.fileOrIdentifier;
    if(blockedPlugins.contains(path)){issue="Plug-in is blocked. Open Settings > VST to unblock it.";return false;}
    const auto guard=prefsFile().getSiblingFile("vst-loading.txt");
    if(prefs.blockFailed){guard.getParentDirectory().createDirectory();guard.replaceWithText(path);}
    const bool loaded=insert<0?engine.loadPlugin(lane,desc,state,issue,automationId):
        engine.loadEffect(lane,insert,{desc,state,bypassed,automationId},issue);
    if(prefs.blockFailed)guard.deleteFile();
    if(!loaded){
        logDiagnostic("VST3 "+desc.name+": "+issue);
        if(prefs.blockFailed){blockedPlugins.addIfNotAlreadyThere(path);savePreferences();}
    }
    return loaded;
}
void detectInterruptedPluginLoad() {
    const auto guard=prefsFile().getSiblingFile("vst-loading.txt");
    const auto last=guard.loadFileAsString().trim();
    if(last.isEmpty())return;
    blockedPlugins.addIfNotAlreadyThere(last);guard.deleteFile();savePreferences();
    logDiagnostic("Blocked after interrupted VST3 load: "+last);
}
