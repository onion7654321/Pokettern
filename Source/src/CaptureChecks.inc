// Included by the native diagnostic runner. The callback tests supply deterministic
// PCM after disconnecting the virtual driver's worker from the engine.
{
    const File root=folder.getChildFile("nested-pool");
    const auto deep=root.getChildFile("Drums/Kicks/Vintage");
    deep.createDirectory();
    root.getChildFile("Kick.wav").create();
    deep.getChildFile("Kick.wav").create();
    deep.getChildFile("notes.txt").create();
    for(int i=0;i<510;++i)deep.getChildFile("Hit "+String(i)+".WAV").create();
    const auto files=indexAudioFiles(root,true);
    check(files.size()==512 && files.contains(deep.getChildFile("Kick.wav")) && files.contains(root.getChildFile("Kick.wav")),
          "Nested sample index includes duplicate basenames and more than 500 files");
    check(indexAudioFiles(root,false).size()==1 && relativeAudioName(deep.getChildFile("Kick.wav"),root)=="Drums/Kicks/Vintage/Kick.wav",
          "Sample index respects recursive toggle and relative paths");
    check(indexAudioFiles(root,true,[]{return true;}).isEmpty(),"Superseded scan cancels cleanly");
}
{
    LiveCapture capture;
    AudioBuffer<float> buffer(1,19);buffer.clear();
    const float input[]={.1f,.2f,.3f,.4f,.5f,.6f,.7f,.8f};
    capture.begin(std::move(buffer),2,11,48000.);
    capture.push(input,8);capture.push(input,8);capture.push(input,7);capture.push(input,8);
    auto d=capture.display();int frames=0;
    auto audio=capture.finish(frames);
    check(frames==19 && d.position==19 && d.lead==0 && audio.getSample(0,2)==.4f && audio.getSample(0,18)==.5f,
          "Count-in can end mid-block and recording stops at the exact pattern boundary");
    check(*std::max_element(d.peaks.begin(),d.peaks.end())==.8f,"Meter and waveform update from live input");
    capture.begin(std::move(audio),0,0,48000.);
    capture.push(nullptr,16);capture.finish(frames);
    check(frames==0,"A disconnected input cannot overwrite a previous take");
}
{
    auto asset=std::make_shared<Sample>();
    asset->rate=1000;asset->audio.setSize(1,10);
    for(int i=0;i<10;++i)asset->audio.setSample(0,i,i*.1f);
    auto trim=asset->edited({2,8,0,12,0,true,true});
    const SamplePlayback playback(*trim);
    check(trim->data==asset->data && asset->edit.start==0 && playback.length==6 && playback.ratio==2.,
          "Non-destructive selection and octave transposition share the original PCM");
    check(std::abs(playback.read(*trim,1,0)-.7f)<1e-5f && std::abs(playback.read(*trim,0,4.5)-.25f)<1e-5f
          && playback.read(*trim,0,6)==0,"Reversed selection interpolates inside trim boundaries only");
    asset->rate=trim->rate=48000;
    const auto pasted=editRecordedRange({},0,9./48000,excerptFrom(trim,0,9./48000),9./48000);
    check(pasted && *pasted && (*pasted)->audio.getNumSamples()==9 &&
          std::abs((*pasted)->audio.getSample(0,4)-.5f)<.0001f && std::abs((*pasted)->audio.getSample(0,6)-.7f)<.0001f,
          "Loop copy and paste renders the audible trim, transpose, reverse and repeat edits");
    asset->rate=1000;
    auto faded=asset->edited({2,8,-6,0,1,false,false});
    const SamplePlayback fade(*faded);
    check(fade.read(*faded,0,0)==0 && fade.read(*faded,0,5)==0 && std::abs(fade.read(*faded,0,2)-.200475f)<1e-5f,
          "Gain and two-sided fade respect trimmed audio");
}
if(sample){
    Project test;
    test.channels[1].sample=sample->edited({21,7000,-4,3,4,true,true});
    test.channels[1].sound=Sound::sample;
    test.patterns[0].recordings[0]=sample->edited({32,4900,1,-1,7,false,true});
    test.patterns[0].audioTakes[0]={test.patterns[0].recordings[0],sample->edited({7,7000,0,0,0,false,false})};
    auto file=folder.getChildFile("sample-settings.pocket");
    String warnings;
    auto opened=writeProject(test,file)?readProject(file,warnings):nullptr;
    check(opened && warnings.isEmpty() && opened->channels[1].sample && opened->patterns[0].recordings[0] &&
         opened->channels[1].sample->edit==test.channels[1].sample->edit &&
         opened->patterns[0].recordings[0]->edit==test.patterns[0].recordings[0]->edit,
         "Project round-trip keeps sampler edits separate from recording edits");
    check(opened && opened->patterns[0].audioTakes[0].size()==2 &&
          opened->patterns[0].audioTakes[0].front()==opened->patterns[0].recordings[0] &&
          opened->patterns[0].audioTakes[0][1]->edit==test.patterns[0].audioTakes[0][1]->edit,
          "Project round-trip keeps every take and shares the active comp asset");
}
if(SystemStats::getEnvironmentVariable("POCKET_TEST_MIC","")=="1"){
    Engine live;Project session;session.bpm=120;session.patterns[0].bars=2;
    live.sync(session,0,false,true);
    auto issue=live.init();
    if(issue.isEmpty())issue=live.ensureAudioInput();
    live.devices.removeAudioCallback(&live);
    live.compensateRecording=false;live.inputMonitoring=true;live.audioOffsetMs=0;
    if(issue.isEmpty())issue=live.startTake(1,true,false,ppq);
    check(issue.isEmpty(),"Prepare callback injection with audio input at beat two "+issue);
    if(issue.isEmpty()){
        constexpr int count=256;
        AudioIODeviceCallback& cb=live;
        AudioBuffer<float> in(1,count),out(2,count);
        const auto process=[&]{cb.audioDeviceIOCallbackWithContext(in.getArrayOfReadPointers(),1,out.getArrayOfWritePointers(),2,count,{});};
        std::fill_n(in.getWritePointer(0),count,.375f);
        for(int i=0;i<24;++i)process();
        const auto view=live.liveTake();
        check(view.position-view.start==24*count && view.start==roundToInt(view.rate*.5) && std::abs(view.level-.375f)<.0001f,
              "Real-time input advances from playhead by exactly the injected block count");
        check(out.getMagnitude(0,count)>.02f,"Input monitoring reaches the selected output");
        Notes notes;std::shared_ptr<Sample> clip;live.finishTake(notes,clip);
        check(clip && clip->audio.getNumSamples()==view.position && clip->audio.getMagnitude(0,view.start)<.0001f &&
              std::abs(clip->audio.getSample(0,view.start)-.375f)<.0001f && notes.empty(),
              "Recorded WAV preserves leading silence and the first sample of a mid-pattern take");
        if(clip){
            live.browserLevel=1;live.browserLoop=true;
            live.previewSample(clip,view.start-128,view.start+128,view.start);in.clear();process();
            check(std::abs(out.getSample(0,0)-.375f)<.001f && std::abs(out.getSample(0,160))<.001f &&
                  std::abs(live.browserProgress.load()-float(view.start)/view.position)<.0001f,
                  "Right-click preview seeks within the current loop and preserves its original start");
            live.pauseSamplePreview(true);
            const auto paused=live.browserProgress.load();
            in.clear();process();
            check(out.getMagnitude(0,count)<.0001f && live.browserProgress.load()==paused,
                  "Pausing sample preview keeps the playback cursor and silences the output");
            live.pauseSamplePreview(false);
            in.clear();process();
            check(std::abs(out.getSample(0,0)-.375f)<.001f,"Sample preview resumes at the paused position");
            live.previewSample(nullptr);
        }
        live.inputMonitoring=false;
        live.audioOffsetMs=10;live.compensateRecording=true;live.inputLatency=37;live.outputLatency=23;
        issue=live.startTake(1,true);
        if(issue.isEmpty()){
            for(int i=0;i<12;++i){
                in.clear();if(i==7)in.setSample(0,8,.75f);process();
            }
            clip.reset();live.finishTake(notes,clip);
            const int aligned=1800-60-roundToInt(view.rate*.01);
            check(clip && aligned>0 && std::abs(clip->audio.getSample(0,aligned)-.75f)<.0001f && clip->audio.getSample(0,1800)==0,
                  "Impulse advances by input latency + output latency + manual recording offset");
        }else check(false,"Prepare latency test "+issue);
        const int delay=60+roundToInt(view.rate*.01);
        issue=live.startTake(1,true);
        if(issue.isEmpty()){
            const auto end=live.liveTake().limit;
            const auto inputFrame=end+delay-2;
            for(int at=0;at<inputFrame+count && !live.takeComplete();at+=count){
                in.clear();
                if(inputFrame>=at && inputFrame<at+count)in.setSample(0,inputFrame-at,.7f);
                process();
            }
            const auto complete=live.takeComplete();
            clip.reset();live.finishTake(notes,clip);
            check(complete && clip && clip->audio.getNumSamples()==end &&
                  std::abs(clip->audio.getSample(0,end-2)-.7f)<.0001f,
                  "Late microphone input is captured through the final beat without extending the pattern");
        }else check(false,"Prepare last beat latency test "+issue);
        live.compensateRecording=false;live.audioOffsetMs=0;
        const auto missedBefore=live.missedBlocks.load();
        issue=live.startTake(1,true);
        if(issue.isEmpty()){
            constexpr int oversized=32768;
            AudioBuffer<float> source(1,oversized),output(2,oversized);
            source.clear();source.setSample(0,3456,.6f);
            cb.audioDeviceIOCallbackWithContext(source.getArrayOfReadPointers(),1,output.getArrayOfWritePointers(),2,oversized,{});
            in.clear();in.setSample(0,15,.2f);process();
            clip.reset();live.finishTake(notes,clip);
            check(clip && live.missedBlocks.load()==missedBefore+1 && clip->audio.getNumSamples()==oversized+count &&
                  std::abs(clip->audio.getSample(0,3456)-.6f)<.0001f && std::abs(clip->audio.getSample(0,oversized+15)-.2f)<.0001f,
                  "An oversized callback can skip output rendering without dropping or shifting the recorded input");
            if(clip){
                session.patterns[0].recordings[1]=clip->edited({3300,3600,0,0,0,true,true});
                live.sync(session,0,false,true);live.loopEnabled=false;live.play();in.clear();process();
                check(out.getMagnitude(0,0,140)<.0001f && out.getMagnitude(0,143,1)>.01f,
                      "Pattern playback reads the reversed trim at its edited position");
                live.stop();
            }
        }else check(false,"Prepare missed render test "+issue);
    }
}
if(const auto legacy=SystemStats::getEnvironmentVariable("POCKET_LEGACY_PROJECT","");legacy.isNotEmpty()){
    String warnings;
    auto loaded=readProject(File(legacy),warnings);
    check(loaded && warnings.isEmpty() && loaded->count>=5 && loaded->channels[4].sample
          && loaded->channels[4].sample->edit==SampleEdit{},"Read a 0.9.10 project with unedited embedded audio");
    if(loaded){
        const auto path=folder.getChildFile("upgraded.pocket");
        auto copy=writeProject(*loaded,path)?readProject(path,warnings):nullptr;
        check(copy && warnings.isEmpty() && copy->channels[4].sample && loaded->channels[4].sample &&
              copy->channels[4].sample->source==loaded->channels[4].sample->source &&
              copy->patterns[0].lanes[4]==loaded->patterns[0].lanes[4],"Upgrade legacy project without changing audio bytes or MIDI notes");
    }
}
