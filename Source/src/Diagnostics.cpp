#include "SampleIndex.h"
#include "Engine.h"
#include "Roll.h"
#include "TrackLayout.h"
#include "ImportMatch.h"
#include "PluginEditorPanel.h"
#include "PianoTools.h"
#include "RangeEditing.h"
#include <iostream>

namespace pp {
int smokeTest(const File& folder, const File& plugin) {
    if (folder.createDirectory().failed()) return 1;
    auto report=folder.getChildFile("checks.txt");
    report.replaceWithText("");
    int failures=0;
    const auto check=[&](bool pass,const String& label) {
        report.appendText((pass?"PASS  ":"FAIL  ")+label+"\n");
        if(!pass) ++failures;
    };
    const std::array weights{ui::Weight::regular,ui::Weight::medium,ui::Weight::semibold,ui::Weight::bold};
    const StringArray styleNames{"Regular","Medium","SemiBold","Bold"};
    for(size_t i=0;i<weights.size();++i){
        auto face=ui::lexend(14,weights[i]).getTypefacePtr();
        const auto description=face->getName()+" "+face->getStyle();
        check(description.containsIgnoreCase("Lexend") && description.containsIgnoreCase(styleNames[(int)i]),
              "Embedded "+styleNames[(int)i]+" font loads as "+description);
    }
    auto p=demoProject();
    Random generator(42);
    for(int scale=0;scale<6;++scale) for(int genre=0;genre<6;++genre) {
        for(const bool chords : {false,true}) {
            const auto notes=generateNotes(7,10,scale,genre,chords,generator);
            const bool valid=!notes.empty() && std::all_of(notes.begin(),notes.end(),[scale](const Note& n) {
                return inScale(n.key,10,scale) && n.tick+n.length<=7*barTicks && n.length>0;
            });
            check(valid,"Generator "+scaleNames()[scale]+" / "+genres()[genre]+(chords?" / chords":" / melody"));
        }
    }
    Project empty;
    check(empty.count==2 && empty.channels[0].sound==Sound::empty && empty.channels[1].sampleLane && !empty.channels[1].sample,"Blank MIDI and sample lanes");
    check(empty.channels.size()==60,"60 channel capacity");
    {
        auto session=std::make_unique<Project>();
        session->enablePatternRacks(0);
        session->channels[0].sound=Sound::supersaw;
        session->channels[0].mix.fx[0]=true;
        session->patterns.push_back({"Different rack",2,{}});
        session->activatePatternRack(1);
        check(session->channels[0].sound==Sound::empty && !session->channels[0].mix.fx[0],
              "New patterns start without the previous instrument or effects");
        session->channels[0].sound=Sound::drumRack;
        session->activatePatternRack(0);
        check(session->channels[0].sound==Sound::supersaw && session->channels[0].mix.fx[0] &&
              session->rackAt(1,0).sound==Sound::drumRack,"Switching patterns restores independent track racks");
        const auto file=folder.getChildFile("pattern-racks.pocket");
        String warning;
        const auto reopened=writeProject(*session,file)?readProject(file,warning):nullptr;
        check(reopened && reopened->rackPattern==0 && reopened->rackAt(1,0).sound==Sound::drumRack,
              "Saving and loading keeps the active and inactive pattern racks");
    }
    {
        Pattern idea{"Piano tools",4,{}};
        idea.timeSignatures[1]={3,4};
        idea.lanes[0]={{0,ppq,60,96},{0,ppq,64,94},{0,ppq,67,100},{ppq/4,ppq/4,69,88},{790,14,72,80}};
        const std::set<size_t> chord{0,1,2};
        const PianoToolContext context{idea,chord,0,120.};
        PianoToolOptions options;
        const auto contains=[](const Notes& notes,int tick,int key,int length){
            return std::any_of(notes.begin(),notes.end(),[=](const Note& n){return n.tick==tick && n.key==key && n.length==length;});
        };
        options.selectedOnly=true;
        const auto chop=makePianoToolDraft(PianoTool::chop,options,context);
        check(chop.changed && contains(chop.notes,0,60,22) && contains(chop.notes,24,60,22)
              && contains(chop.notes,24,69,24),
              "Chop cuts selected notes and leaves the notes outside the selection alone");
        const auto strum=makePianoToolDraft(PianoTool::strum,options,context);
        check(strum.changed && contains(strum.notes,8,64,88) && contains(strum.notes,15,67,81),
              "Strum converts milliseconds at pattern tempo and preserves original ends");
    }
    {
        Project expression;
        auto& idea=expression.patterns[0];
        idea.lanes[0]={{0,ppq,60,96,false,47}};
        expression.channels[0].instrumentBypassed=true;
        const EnvelopeTarget pitch{1,{}};
        const EnvelopeTarget plug{4,{"plug","gain"}};
        const AutomationCurve disabled{{{0,4096},{ppq,12288}},{{0,EnvelopeShape::linear}},false};
        idea.setEnvelope(0,pitch,disabled);
        idea.setEnvelope(0,plug,disabled);
        const auto plan=makePlan(expression,0,false);
        check(plan.controls.empty() && plan.events.size()==2
              && !plan.events.back().on && plan.events.back().velocity==47,
              "Inactive envelopes are skipped while the note-off velocity is scheduled");
        const auto midi=folder.getChildFile("release-velocity.mid");
        const bool written=writeMidi(expression,plan,midi);
        const auto imported=readMidiNotes(midi);
        check(written && imported.notes.size()==1 && imported.notes.front().releaseVelocity==47,
              "Release velocity survives MIDI file export and import");
        const auto file=folder.getChildFile("expression-v6.pocket");
        String warning;
        const bool saved=writeProject(expression,file);
        const auto opened=readProject(file,warning);
        check(saved && opened && opened->channels[0].instrumentBypassed
              && opened->patterns[0].lanes[0]==idea.lanes[0]
              && opened->patterns[0].envelopeSnapshot(0,pitch)==disabled
              && opened->patterns[0].envelopeSnapshot(0,plug)==disabled,
              "Project stores instrument power, release velocity and inactive envelopes");
    }
    {
        Project grouped;
        grouped.groups.push_back({1,"Rhythm",false});
        grouped.channels[0].group=grouped.channels[1].group=1;
        grouped.channels[0].rowHeight=86;grouped.channels[1].compact=true;
        TrackLayout rows;
        rows.rebuild(grouped);
        check(rows.height()==TrackLayout::groupHeight+86+TrackLayout::compactHeight
            && rows.laneAt(TrackLayout::groupHeight)==0 && rows.laneAt(rows.height()-1)==1,
            "Track and group rows share hit testing at expanded and compact heights");
        grouped.groups[0].collapsed=true;
        rows.rebuild(grouped);
        check(rows.height()==TrackLayout::groupHeight && rows.forLane(0)==nullptr,
            "Collapsing a group hides its member rows");
        const auto file=folder.getChildFile("grouped-layout.pocket");
        String warning;
        const bool saved=writeProject(grouped,file);
        const auto restored=readProject(file,warning);
        check(saved && restored && restored->groups.size()==1 && restored->groups[0].collapsed
            && restored->channels[0].rowHeight==86 && restored->channels[1].compact
            && restored->channels[0].group==restored->groups[0].id,
            "Group and track height state survive reopening a project");
        const EnvelopeTarget pitch{1,{}};
        const AutomationCurve curve{{{0,8192},{96,16382}},{{0,EnvelopeShape::smooth}}};
        auto& idea=grouped.patterns[0];
        idea.setEnvelope(0,pitch,curve);
        check(envelopeValue(curve.points,curve.shapes,48,0)==12287.
            && idea.addTake(0,false) && idea.envelopeSnapshot(0,pitch).points.empty()
            && idea.switchTake(0,0) && idea.envelopeSnapshot(0,pitch)==curve,
            "Pitch interpolation shape belongs to the active idea");
        const auto plan=makePlan(grouped,0,false);
        check(std::any_of(plan.events.begin(),plan.events.end(),[](const auto& e){return e.tick==48 && e.bend==12287;}),
            "Curved pitch envelope adds interpolated bends to MIDI playback/export");
    }
    {
        Project expanded;
        expanded.count=60;
        expanded.groups={{1,"Music"},{2,"Harmony",false,1}};
        expanded.groups[0].mix.gain=-3.f;
        auto& track=expanded.channels[59];
        track.group=2;track.tint=0xff7151d2;track.sends[1]=.35f;
        track.synth={16,120,62};
        track.mix.fx[comp]=track.mix.fx[equalizer]=true;
        track.mix.names[comp]="Peak control";
        track.insertOrder={comp,equalizer};
        expanded.returns.push_back(makeReturn(2));
        auto& pattern=expanded.patterns[0];
        pattern.scaleChanges[48]={2,1};
        pattern.editorTimelines[59].scales[96]={4,2};
        pattern.lanes[59]={{0,95,60,110,false,32,{{0,0},{48,300},{94,-200}}},{0,96,64,100}};
        const auto plan=makePlan(expanded,0,false);
        check(plan.mpe[59] && std::count_if(plan.events.begin(),plan.events.end(),[](const auto& event){
            return event.on && event.track==59 && event.channel>1;
        })==2 && std::any_of(plan.events.begin(),plan.events.end(),[](const auto& event){
            return event.tick==48 && event.track==59 && event.channel==2 && event.bend==8704;
        }),"Two simultaneous notes receive separate MPE voices and only the edited voice bends");
        check(pattern.scaleAt(59,80,{0,0})==MusicalScale{2,1} && pattern.scaleAt(59,100,{0,0})==MusicalScale{4,2},
            "Pattern and track scale markers apply in chronological order");
        TrackLayout layout;
        layout.rebuild(expanded);
        check(layout.forLane(59) && layout.forLane(59)->depth==2 &&
              expanded.groupMembers(1)==(TrackMask{1}<<59),"Nested group retains the sixtieth track in its selection");
        const auto path=folder.getChildFile("mix-layout-v7.pocket");
        const bool saved=writeProject(expanded,path);
        String warnings;
        const auto opened=readProject(path,warnings);
        check(saved && opened && opened->count==60 && opened->groups.size()==2 && opened->groups[1].parent==1
            && opened->groups[0].mix.gain==-3.f && opened->channels[59].synth==track.synth
            && opened->channels[59].sends==track.sends && orderedInserts(opened->channels[59])==track.insertOrder
            && opened->channels[59].mix.names[comp]=="Peak control" && opened->returns.size()==3
            && opened->patterns[0].lanes[59]==pattern.lanes[59] && opened->patterns[0].scaleChanges==pattern.scaleChanges,
            "Project round trip preserves all 60 track slots, expression, routing, return levels and insert aliases");
        const auto pathMidi=folder.getChildFile("mpe-voices.mid");
        const bool midiSaved=writeMidi(expanded,plan,pathMidi);
        const auto midi=readMidiNotes(pathMidi);
        check(midiSaved && midi.error.isEmpty() && midi.notes.size()==2 && midi.notes.front().key==60
            && std::abs(notePitchAt(midi.notes.front(),48)-300)<3 && midi.notes.back().pitchCurve.empty(),
            "MPE bend range and independent notes round-trip through MIDI import");
        const EnvelopeTarget bend{1,{}};
        pattern.setEnvelope(59,bend,{{{0,4000},{96,10000}},{{0,EnvelopeShape::linear}}});
        const auto clip=copyTakeRange(pattern,59,{24,72},true);
        pasteTakeAutomation(pattern,0,expanded.channels[0],clip,192,48);
        check(clip.notes.size()==2 && clip.notes[0].length==48 && clip.notes[0].pitchCurve.front()==PitchPoint{0,150}
            && clip.bends.at(0)==5500 && pattern.bends[0].at(192)==5500 && pattern.bends[0].contains(239),
            "Copying a range slices notes while retaining the expression and interpolated boundary values");
    }
    {
        Project routing;
        auto& channel=routing.channels[0];
        channel.midiInputId="controller-a";channel.midiMonitor=false;channel.audioMonitor=true;
        channel.mix.presentFx[equalizer]=true;
        const EnvelopeTarget pitch{1,{}};
        const AutomationCurve curved{{{0,2400},{96,10200},{192,13300}},
                                      {{0,{EnvelopeShape::linear,64}},{96,EnvelopeShape::spline}}};
        routing.patterns[0].setEnvelope(0,pitch,curved);
        routing.patterns[0].automation[0].ideas.push_back({pitch,"Pitch sweep",curved});
        const EnvelopeTarget pluginParameter{4,{"example-plugin","gain"}};
        routing.patterns[0].automation[0].ideas.push_back({pluginParameter,"Dry",{}});
        const double middle=envelopeValue(curved.points,curved.shapes,48,0);
        const double smooth=envelopeValue(curved.points,curved.shapes,140,0);
        check(middle>6300. && middle<10200. && smooth>10200. && smooth<13300.,
              "Bend changes the curve without moving the endpoints, and the spline stays within range");
        const auto file=folder.getChildFile("v5-routing-and-envelope.pocket");
        String warning;
        const bool saved=writeProject(routing,file);
        const auto restored=readProject(file,warning);
        check(saved && restored && restored->channels[0].midiInputId=="controller-a"
            && !restored->channels[0].midiMonitor && restored->channels[0].audioMonitor
            && restored->channels[0].mix.hasEffect(equalizer) && !restored->channels[0].mix.fx[equalizer]
            && restored->patterns[0].envelopeSnapshot(0,pitch)==curved,
            "V5 stores per-track routing, bypassed inserts and continuous envelope curves");
        const auto hasIdeas=restored && restored->patterns[0].automation[0].ideas.size()==2;
        check(hasIdeas && restored->patterns[0].automation[0].ideas[0].name=="Pitch sweep"
              && restored->patterns[0].automation[0].ideas[0].curve==curved
              && restored->patterns[0].automation[0].ideas[1].target==pluginParameter
              && restored->patterns[0].automation[0].ideas[1].curve.points.empty(),
              "Saved parameter ideas reopen with their own target and curve, including empty ideas");
    }
    {
        Pattern automation{"Expression",2,{}};
        const EnvelopeTarget pitch{1,{}};
        Roll editor;
        editor.setSize(930,550);
        editor.view(&automation,0,0,0);
        editor.showEnvelope(pitch);
        editor.snapParameterTime=false;
        editor.automationChanged=[&](const EnvelopeTarget& target,AutomationCurve data){automation.setEnvelope(0,target,std::move(data));};
        const auto position=[&](int tick,int value){
            const auto lane=editor.parameterBounds();
            const float scale=float(editor.getWidth()-Roll::keys-Roll::sideGutter)/automation.length();
            const int floor=lane.getBottom()-Roll::footer-8;
            return Point<int>(Roll::keys+roundToInt(tick*scale),
                              floor-roundToInt(value*(floor-lane.getY()-Roll::parameterHeader-8)/float(envelopeValueMax)));
        };
        const auto event=[&](Point<int> at,Point<int> from,int flags,bool dragged){
            const auto now=Time::getCurrentTime();
            return MouseEvent(Desktop::getInstance().getMainMouseSource(),at.toFloat(),ModifierKeys(flags),
                              0.f,0.f,0.f,0.f,0.f,&editor,&editor,now,from.toFloat(),now,1,dragged);
        };
        const auto gesture=[&](Point<int> from,Point<int> to,int modifiers=ModifierKeys::leftButtonModifier){
            editor.mouseDown(event(from,from,modifiers,false));
            if(from!=to)editor.mouseDrag(event(to,from,modifiers,true));
            editor.mouseUp(event(to,from,modifiers,from!=to));
        };
        Pattern notePitch{"On-note pitch",2,{}};
        notePitch.lanes[0]={{24,96,60},{24,96,67}};
        editor.view(&notePitch,0,0,0);
        editor.tool=Roll::notePitchTool;
        const int halfRows=(editor.parameterBounds().getY()-Roll::ruler)/40;
        const int noteY=Roll::ruler+(halfRows+3)*20+10;
        const auto noteAt=Point<int>(position(48,0).x,noteY);
        gesture(noteAt,noteAt.translated(0,-20));
        check(notePitch.lanes[0][0].pitchCurve==std::vector<PitchPoint>{{24,100}}
              && notePitch.lanes[0][1].pitchCurve.empty() && editor.envelopeTarget()==pitch,
              "Dragging directly on a note edits its MPE pitch without changing the Parameter lane");
        notePitch.overviewLoop={0,384};notePitch.overviewLoopEnabled=true;
        editor.loopEdited=[&](LoopRegion range){notePitch.loop=range;notePitch.rollLoopEnabled=true;};
        gesture({position(48,0).x,3},{position(144,0).x,3},ModifierKeys::leftButtonModifier|ModifierKeys::commandModifier|ModifierKeys::shiftModifier);
        check(notePitch.rollLoopEnabled && notePitch.loop==LoopRegion{48,144}
              && notePitch.overviewLoopEnabled && notePitch.overviewLoop==LoopRegion{0,384},
              "Drawing a Piano Roll loop leaves the Pattern loop enabled and at its original bounds");
        editor.tool=0;
        editor.view(&automation,0,0,0);
        auto points=position(96,4200);
        gesture(points,points);
        check(automation.viewEnvelope(0,pitch).points.size()==1
              && pointShape(automation.viewEnvelope(0,pitch).shapes,96)==EnvelopeShape::linear,
              "Parameter pencil adds one linear point on click");
        gesture(position(144,5400),position(223,11000));
        auto curve=automation.envelopeSnapshot(0,pitch);
        check(curve.points.size()==2 && curve.points.contains(144) && !curve.points.contains(223)
              && pointShape(curve.shapes,144)==EnvelopeShape::linear,
              "Holding the pencil without Alt places only its first point");
        gesture(position(297,3400),position(361,13200),ModifierKeys::leftButtonModifier|ModifierKeys::altModifier);
        curve=automation.envelopeSnapshot(0,pitch);
        const auto splinePoints=std::count_if(curve.shapes.begin(),curve.shapes.end(),
            [](const auto& item){return item.second.shape==EnvelopeShape::spline;});
        check(splinePoints>=2 && splinePoints<=5,"Alt-pencil creates a spline and removes redundant points");
        const auto pointCount=curve.points.size();
        editor.mouseMove(event(points,points,0,false));
        check(editor.getMouseCursor()==MouseCursor(MouseCursor::DraggingHandCursor),"Pencil shows a hand over an existing point");
        gesture(points,position(110,4600));
        const auto moved=automation.viewEnvelope(0,pitch);
        check(moved.points.size()==pointCount && moved.points.contains(110) && !moved.points.contains(96),
              "Pencil still drags one existing point without drawing new points");
        automation.setEnvelope(0,pitch,{{{96,4200},{192,6900}},{}});
        const auto onHeldLine=position(144,4200).translated(0,5);
        gesture(onHeldLine,onHeldLine);
        curve=automation.envelopeSnapshot(0,pitch);
        check(curve.points.size()==3 && curve.points.at(144)==4200 && pointShape(curve.shapes,144)==EnvelopeShape::linear,
              "A new pencil point takes the value on the line and starts a linear segment");
        editor.setParameterTool(Roll::ParameterTool::erase);
        const auto nearPoint=position(144,4200).translated(0,11);
        gesture(nearPoint,nearPoint);
        check(!automation.viewEnvelope(0,pitch).points.contains(144),
              "Parameter eraser catches a nearby point immediately");
        AutomationCurve ramp{{{100,4000},{200,12000}},{{100,EnvelopeShape::linear}}};
        check(insertValuePoint(ramp,125,8192) && ramp.points.at(125)==6000
              && envelopeValue(ramp.points,ramp.shapes,175,8192)==10000,
              "Add Value Point preserves the value and the slope of a linear ramp");
        automation.setEnvelope(0,pitch,{{{100,5000},{200,10000}},{{100,EnvelopeShape::linear}}});
        editor.setParameterTool(Roll::ParameterTool::select);
        gesture(position(150,7500),position(150,11900),ModifierKeys::leftButtonModifier|ModifierKeys::altModifier);
        curve=automation.envelopeSnapshot(0,pitch);
        check(curve.points==std::map<int,int>{{100,5000},{200,10000}} && pointSegment(curve.shapes,100).bend>0,
              "Select Alt-drag bends the line between stationary endpoints");
        automation.setEnvelope(0,pitch,{{{100,8000},{200,8000},{300,8000}},{}});
        editor.setParameterTool(Roll::ParameterTool::erase);
        gesture(position(65,8000),position(340,8000));
        check(automation.viewEnvelope(0,pitch).points.empty(),"One fast erase stroke removes every crossed point");
    }
    {
        Pattern timeline{"Paste at playhead",2,{}};
        timeline.lanes[0]={{12,24,60,94},{48,16,65,90}};
        Roll editor;
        editor.setSize(900,500);
        editor.view(&timeline,0,0,0);
        int playhead=192;
        editor.pastePosition=[&]{return playhead;};
        editor.pasteFinished=[&](int tick){playhead=tick;};
        editor.selectAll();
        editor.copy();editor.paste();
        check(playhead==244 && std::any_of(timeline.lanes[0].begin(),timeline.lanes[0].end(),
             [](const Note& n){return n.tick==192 && n.key==60;}),
             "Note paste starts at the playhead and advances to the last note end");
        const EnvelopeTarget pitch{1,{}};
        timeline.setEnvelope(0,pitch,{{{36,7200},{72,9400}},{}});
        editor.showEnvelope(pitch);
        editor.setParameterTool(Roll::ParameterTool::select);
        editor.automationChanged=[&](const EnvelopeTarget& target,AutomationCurve data){timeline.setEnvelope(0,target,std::move(data));};
        editor.keyPressed(KeyPress('A',ModifierKeys::commandModifier,0));
        editor.keyPressed(KeyPress('C',ModifierKeys::commandModifier,0));
        editor.keyPressed(KeyPress('V',ModifierKeys::commandModifier,0));
        const auto copied=timeline.viewEnvelope(0,pitch);
        check(playhead==280 && copied.points.contains(244) && copied.points.contains(280),
              "Envelope paste starts at the playhead and advances to the final pasted point");
    }
    auto& phrase=empty.patterns[0];phrase.numerator=3;phrase.lanes[0]={{0,96,60,110},{96,96,64,100,true}};phrase.bends[0][24]=10000;
    auto meterPlan=makePlan(empty,0,false);check(meterPlan.length==2*3*ppq && meterPlan.spans.front().num==3,"Three-four pattern length");
    check(std::none_of(meterPlan.events.begin(),meterPlan.events.end(),[](auto ev){return ev.pitch==64;}) && std::any_of(meterPlan.events.begin(),meterPlan.events.end(),[](auto ev){return ev.bend==10000;}),"Mute and pitch bend in playback");
    auto bendMidi=folder.getChildFile("pitchbend.mid");check(writeMidi(empty,meterPlan,bendMidi),"Export pitch bend");
    MidiFile bendFile;auto stream=bendMidi.createInputStream();bool wheel=false;if(stream && bendFile.readFrom(*stream))for(int t=0;t<bendFile.getNumTracks();++t)for(auto event:*bendFile.getTrack(t))wheel|=event->message.isPitchWheel() && event->message.getPitchWheelValue()==10000;
    check(wheel,"Pitch wheel in reopened MIDI");
    const auto imported=readMidiNotes(bendMidi);
    check(imported.error.isEmpty() && imported.notes.size()==1 && imported.notes[0].key==60 && imported.notes[0].length==96,
          "MIDI import preserves beat-based note position and duration");
    check(nearestScaleNote(61,0,0)==60 && nearestScaleNote(63,0,1)==63,"MIDI conforms to selected scale");
    const auto tags=sampleTags("Arp_100BPM_Dm");
    check(tags.bpm==100 && tags.tonic==2 && tags.minor,"Read source key and BPM from sample name");
    Sample tone;
    tone.rate=16000;
    tone.name="Matching test";
    tone.audio.setSize(1,16000);
    for(int i=0;i<16000;++i)tone.audio.setSample(0,i,.5f*std::sin(i*440.f*MathConstants<float>::twoPi/16000));
    auto matched=renderMatchedSample(tone,1.5,3);
    check(matched && matched->audio.getNumSamples()==24000,"Sample match sets duration independently of pitch");
    if(matched) {
        int crossings=0;auto* data=matched->audio.getReadPointer(0);
        for(int i=4001;i<20000;++i)crossings+=data[i-1]<=0 && data[i]>0;
        check(std::abs(crossings-523)<19,"Pitch-shifted sample is near C5 after stretching");
    }

    Pattern edit{"Overlap",2,{}};edit.lanes[0]={{0,52,60,90},{60,96,60,75},{60,96,64,100}};
    Roll roll;roll.setSize(800,500);roll.view(&edit,0,0,0);roll.setGrid(Grid::quarter,true);roll.editNotes(NoteCommand::span,{0,1});
    check(edit.lanes[0].size()==3 && edit.lanes[0][0].length==60 && edit.lanes[0][1].key!=edit.lanes[0][2].key,"Roll trims same-pitch overlap and preserves chord");
    roll.editNotes(NoteCommand::split,{0,2});check(edit.lanes[0].size()==6,"Split each selected note");
    roll.editNotes(NoteCommand::join);check(edit.lanes[0].size()==2,"Join same-pitch fragments");
    Notes crowded{{0,24,60,100},{48,48,60,80}};
    check(addRollNote(crowded,{12,72,60,100}) && crowded.size()==3
          && crowded[0].length==12 && crowded[1].tick==84 && crowded[1].length==12,
          "New notes trim both overlapping neighbours and keep the remainder");
    check(cutRollNote(crowded,1,90) && crowded[1].length==6 && crowded.back().tick==90
          && crowded.back().velocity==80,"A clipped note keeps its velocity");
    Notes moved{{0,72,60,100},{48,48,60,80}};
    overwriteNotes(moved,{1});
    check(moved[0].length==48 && moved[1].length==48,"Dragging a note shortens the note it covers");
    const auto grid=[](int){return std::pair{0,24};};
    Notes quantized{{10,25,60,90},{36,24,67,90}};
    processNotes(quantized,{0},384,NoteCommand::quantize,{24,50},grid);
    check(quantized[0].tick==5 && quantized[0].length==25 && quantized[1].tick==36,
          "Partial-strength quantization preserves note duration and leaves other notes alone");
    Notes strummed{{0,60,62},{0,60,65},{0,60,70}};
    processNotes(strummed,{},384,NoteCommand::strum,{0,7,1,true},grid);
    check(strummed[2].tick==0 && strummed[1].tick==7 && strummed[0].tick==14 && strummed[0].length==46,
          "Descending strum obeys spacing and preserves note endpoints");
    Notes legato{{0,12,60},{48,24,62},{96,24,64}};
    processNotes(legato,{},384,NoteCommand::legato,{0,75},grid);
    check(legato[0].length==36 && legato[1].length==36 && legato[2].length==24,
          "Legato gate moves the selected phrases towards the next onset");
    Notes swung{{0,12,60},{24,12,62},{48,12,64}};
    processNotes(swung,{},384,NoteCommand::swing,{24,62},grid);
    check(swung[0].tick==0 && swung[1].tick==30 && swung[2].tick==48,
          "Swing moves alternate grid steps by the configured amount");
    check(clickDivision(0,{6,8})==48 && clickDivision(1,{6,8})==288
          && availableClickDivision(2,{4,4}) && !availableClickDivision(2,{3,4})
          && clickDivision(2,{3,4})==96 && clickDivision(9,{4,4})==16,
          "Metronome Auto follows denominator and unsuitable fixed divisions fall back to Auto");
    check(dragLoop({24,96},LoopHandle::right,96,384,384)==LoopRegion{24,384}
          && dragLoop({24,96},LoopHandle::body,48,384,384)==LoopRegion{312,384},
          "Loop handles keep valid start and end at the pattern boundary");
    phrase.editorTimelines[0].markers[25]="Chorus";
    phrase.editorTimelines[0].meters[48]={7,8};
    phrase.editorTimelines[0].scales[72]={2,1};
    phrase.overviewLoop={96,216};
    phrase.overviewLoopEnabled=true;
    phrase.loop={24,72};
    phrase.rollLoopEnabled=false;
    auto savedMeter=folder.getChildFile("expression.pocket");String issues;
    check(writeProject(empty,savedMeter),"Save pitch expression");
    auto back=readProject(savedMeter,issues);
    check(back && back->patterns[0].numerator==3 && back->patterns[0].bends[0]==phrase.bends[0] && back->patterns[0].lanes[0][1].muted,"Restore meter, pitch bend and note mute");
    check(back && back->patterns[0].editorTimelines[0]==phrase.editorTimelines[0]
          && back->patterns[0].editorTimelines[1].empty() && back->patterns[0].overviewLoop==phrase.overviewLoop
          && back->patterns[0].meterAt(0,96).second==Meter{7,8}
          && back->patterns[0].meterAt(1,96).second==Meter{3,4},
          "Track-local markers, meter, scale and independent pattern loop survive project reopen");
    check(back && back->patterns[0].rollLoopEnabled==false && back->patterns[0].overviewLoopEnabled
          && back->patterns[0].loop==LoopRegion{24,72},
          "Project preserves both loop ranges and each view's enabled state");
    Project independent;
    independent.patterns.push_back(Pattern{"Second",2,{}});
    independent.patterns[0].lanes[0]={{0,24,60}};
    independent.patterns[1].lanes[0]={{0,24,74}};
    const auto plan2=makePlan(independent,1,false);
    check(plan2.spans.size()==1 && plan2.spans[0].pattern==1
          && !plan2.events.empty() && plan2.events.front().pitch==74,
          "An independently selected pattern plays only its own notes");
    Project takesProject;
    auto& takes=takesProject.patterns[0];
    takes.lanes[0]={{0,24,65,90}};takes.bends[0][10]=9000;takes.pans[0][10]=12000;takes.lanes[1]={{5,24,60,85}};
    check(takes.addTake(0,false) && takes.lanes[0].empty() && takes.lanes[1].size()==1,"A new MIDI take is local to its lane and pattern");
    takes.lanes[0]={{48,24,69,98}};
    check(takes.switchTake(0,0) && takes.lanes[0].front().key==65 && takes.pans[0].at(10)==12000,"Switch takes preserves notes, pitch, and pan envelopes");
    check(takes.switchTake(0,1) && takes.lanes[0].front().key==69,"Switching back restores the alternate note");
    takes.loop={24,72};takesProject.playlistLoop={96,192};
    takesProject.channels[1].recordLane=true;takesProject.channels[1].sampleLane=false;takesProject.channels[1].recordAudio=true;
    takesProject.channels[1].memo="Recorded idea";
    takes.recordings[1]=matched;
    takes.frozenAudio[0]=matched;
    const auto session=folder.getChildFile("takes-and-regions.pocket");
    check(writeProject(takesProject,session),"Write alternate takes and embedded recordings");
    String takeWarnings;
    const auto reopened=readProject(session,takeWarnings);
    check(reopened && reopened->patterns[0].takes[0].alternatives.size()==1 && reopened->patterns[0].takes[0].alternatives[0].pan.at(10)==12000
        && reopened->channels[1].recordLane && reopened->channels[1].recordAudio && reopened->channels[1].memo=="Recorded idea"
        && reopened->patterns[0].recordings[1] && reopened->patterns[0].frozenAudio[0]
        && reopened->patterns[0].loop==LoopRegion{24,72} && reopened->playlistLoop==LoopRegion{96,192},
        "Reload take data, independent loops, record type, freeze and inline audio");
    const auto frozenPlan=makePlan(takesProject,0,false);
    const auto midiPlan=makePlan(takesProject,0,false,false);
    check(frozenPlan.clips.size()==2 && std::none_of(frozenPlan.events.begin(),frozenPlan.events.end(),[](auto event){return event.track==0;})
          && std::any_of(midiPlan.events.begin(),midiPlan.events.end(),[](auto event){return event.track==0 && event.on;}),
        "Frozen audio replaces playback while MIDI export still reads the source notes");
    p.count=4;
    const auto demo=makePlan(p,0,true);
    check(demo.spans.size()==2 && demo.spans[1].start==4*barTicks,"Pattern chain order and timestamps");
    const auto midi=folder.getChildFile("demo.mid");
    check(writeMidi(p,demo,midi),"Export MIDI");
    MidiFile in;
    auto midiStream=midi.createInputStream();
    const bool midiOk=midiStream && in.readFrom(*midiStream);
    check(midiOk && in.getNumTracks()==5 && in.getTimeFormat()==ppq,"Read MIDI conductor and four musical tracks");
    if(midiOk) {
        MidiMessageSequence tempo; in.findAllTempoEvents(tempo);
        check(tempo.getNumEvents()==1 && std::abs(tempo.getEventPointer(0)->message.getTempoSecondsPerQuarterNote()-60./p.bpm)<.000002,
              "MIDI tempo matches project");
        size_t noteCount=0;
        for(int t=1;t<in.getNumTracks();++t)
            for(int i=0;i<in.getTrack(t)->getNumEvents();++i)
                if(in.getTrack(t)->getEventPointer(i)->message.isNoteOn()) ++noteCount;
        check(noteCount==(size_t)std::count_if(demo.events.begin(),demo.events.end(),[](const Event& e){return e.on;}),
              "MIDI note count round trip");
    }
    Project mixed;
    mixed.patterns.front().bpm=120;
    mixed.patterns.front().bars=2;
    mixed.patterns.front().timeSignatures[1]={3,4};
    mixed.patterns.push_back({"Slow",2,{}});
    mixed.patterns.back().bpm=60;
    mixed.patterns.back().deactivated=true;
    mixed.patterns.back().lanes[0]={{0,24,60,90}};
    mixed.chain={0,1};
    const auto tempoPlan=makePlan(mixed,0,true);
    check(tempoPlan.length==1440 && tempoPlan.events.empty() && tempoPlan.meters.at(384)==Meter{3,4}
         && std::abs(tempoPlan.secondsAt(672)-3.5)<.0001
         && std::abs(tempoPlan.tickAt(4.5)-768)<.0001
         && std::abs(tempoPlan.secondsAt(tempoPlan.length)-11.5)<.0001,"Mixed-tempo chain, meter markers and deactivated patterns");
    const auto tempoStore=folder.getChildFile("pattern-tempo-roundtrip.pocket");
    String tempoWarnings;
    const bool tempoSaved=writeProject(mixed,tempoStore);
    auto reopenedTempo=readProject(tempoStore,tempoWarnings);
    check(tempoSaved && reopenedTempo && reopenedTempo->patterns[0].timeSignatures.at(1)==Meter{3,4}
          && reopenedTempo->patterns[1].tempo(100)==60 && reopenedTempo->patterns[1].deactivated,
          "Per-pattern tempo and marker state survive a project round trip");
    const auto tempoMidi=folder.getChildFile("pattern-tempo-chain.mid");
    MidiFile tempoFile;
    const bool midiSaved=writeMidi(mixed,tempoPlan,tempoMidi);
    auto tempoInput=tempoMidi.createInputStream();
    bool foundTempo=false;
    if(tempoInput && tempoFile.readFrom(*tempoInput) && tempoFile.getNumTracks()>0)
        for(auto* event:*tempoFile.getTrack(0))
            if(event->message.isTempoMetaEvent() && event->message.getTimeStamp()==672
               && std::abs(event->message.getTempoSecondsPerQuarterNote()-1.)<.0001)foundTempo=true;
    check(midiSaved && foundTempo,"MIDI export writes the tempo change at the second pattern");
    Engine engine;
    engine.sync(p,0,false,true);
    String error;
    const auto stems=folder.getChildFile("stems");
    check(engine.exportAudio(p,demo,stems,true,error),"Render master plus stems "+error);
    AudioFormatManager formats; formats.registerBasicFormats();
    {
        Project routing;
        auto& t=routing.channels[0];
        t.sound=Sound::piano;t.mix.gain=0;
        routing.patterns[0].lanes[0]={{0,12,60,100}};
        routing.master.gain=0;routing.master.fx[limit]=false;
        const auto level=[&](String name,int at){
            const auto path=folder.getChildFile(name+".wav");
            if(!engine.exportAudio(routing,makePlan(routing,0,false),path,false,error))return 0.f;
            std::unique_ptr<AudioFormatReader> reader(formats.createReaderFor(path));
            AudioBuffer<float> measure(2,1600);
            if(!reader || !reader->read(&measure,0,1600,at,true,true))return 0.f;
            return measure.getMagnitude(0,0,1600);
        };
        const float dry=level("dry-group-reference",400);
        routing.groups={{1,"Parent"},{2,"Child",false,1}};
        routing.groups[0].mix.gain=-6;routing.groups[1].mix.gain=-6;
        t.group=2;
        const float grouped=level("nested-group-output",400);
        check(dry>.01f && std::abs(grouped/dry-Decibels::decibelsToGain(-12.f))<.01f,
            "Audio from a nested track passes through both group faders");
        t.group=0;t.sends[1]=1;
        routing.returns[1].mix.feedback=0;
        const auto echo=level("parallel-delay-return",roundToInt(.283*48000));
        routing.returns[1].mute=true;
        const auto muted=level("muted-delay-return",roundToInt(.283*48000));
        check(echo>muted*3.f && echo>.01f,"The Delay send adds a delayed signal and muting it retains the dry path");
    }
    int64 expected=0;
    for(const auto& file:stems.findChildFiles(File::findFiles,false,"*.wav")) {
        std::unique_ptr<AudioFormatReader> wave(formats.createReaderFor(file));
        check(wave && wave->sampleRate==48000 && wave->numChannels==2,"WAV header "+file.getFileName());
        if(!wave) continue;
        if(expected==0) expected=wave->lengthInSamples;
        check(wave->lengthInSamples==expected,"Aligned export length "+file.getFileName());
        AudioBuffer<float> data(2,48000);
        wave->read(&data,0,data.getNumSamples(),0,true,true);
        check(data.getMagnitude(0,0,48000)>.003f,"Audible "+file.getFileName());
    }
    check(expected>0 && stems.getNumberOfChildFiles(File::findFiles,"*.wav")==5,"Rendered master and all four stems");
    const auto sampleFile=stems.getChildFile("04 Drums.wav");
    auto source=sampleFile.createInputStream();
    auto sample=source?decodeSample(*source,sampleFile.getFileName()):nullptr;
    check((bool)sample,"Decode a stereo WAV into the sampler");
#include "CaptureChecks.inc"
    p.count=5;p.channels[4].sampleLane=true;p.channels[4].sample=sample; p.channels[4].sound=Sound::sample; p.channels[4].gate=true;
    p.channels[4].name="Imported drums";
    p.channels[4].mix.width=137; p.channels[4].mix.fx.fill(true);
    p.patterns[0].lanes[4]={{0,ppq,60,100}};
    const auto project=folder.getChildFile("roundtrip.pocket");
    check(writeProject(p,project),"Write project with embedded audio");
    String warnings;
    const auto opened=readProject(project,warnings);
    check(opened && warnings.isEmpty() && opened->channels[4].sample && sample
          && opened->channels[4].sample->source == sample->source
          && opened->channels[4].mix.fx[echo] && opened->channels[4].mix.width==137
          && opened->patterns[0].lanes[4]==p.patterns[0].lanes[4] && opened->chain==p.chain,"Read embedded sample, notes, settings and chain");
    if (opened) {
        opened->channels[4].solo=true;
        const auto sampleExport=folder.getChildFile("sampler-and-fx.wav");
        check(engine.exportAudio(*opened,makePlan(*opened,0,false),sampleExport,false,error),"Render imported sample through enabled effects");
        std::unique_ptr<AudioFormatReader> reader(formats.createReaderFor(sampleExport));
        if (reader) {
            AudioBuffer<float> data(2,48000);
            reader->read(&data,0,48000,0,true,true);
            check(data.getMagnitude(0,0,48000)>.003f,"Sampler and mix render audible");
        } else check(false,"Read sampler and mix render");
    }

    if(plugin!=File()) {
        AudioPluginFormat* vst=nullptr;
        for(auto* format:engine.formats.getFormats()) if(format->getName()=="VST3") vst=format;
        OwnedArray<PluginDescription> found;
        if(vst) vst->findAllTypesForFile(found,plugin.getFullPathName());
        check(!found.isEmpty(),"Discover installed VST3 instrument");
        if(!found.isEmpty()) {
            check(engine.loadPlugin(0,*found.getFirst(),{},error),"Instantiate and prepare VST3: "+error);
            if(engine.instance(0)) {
                Project instrument;
                instrument.channels[0].sound=Sound::plug;
                instrument.channels[0].plugin=*found.getFirst();
                instrument.patterns[0].lanes[0]={{0,2*ppq,60,112},{2*ppq,2*ppq,64,106}};
                const auto exportFile=folder.getChildFile("instrument.wav");
                check(engine.exportAudio(instrument,makePlan(instrument,0,false),exportFile,false,error),"Render MIDI through VST3 instrument");
                std::unique_ptr<AudioFormatReader> stream(formats.createReaderFor(exportFile));
                AudioBuffer<float> data(2,48000);
                if(stream) stream->read(&data,0,48000,0,true,true);
                check(stream && data.getMagnitude(0,0,48000)>.001f,"VST3 instrument render audible");
                engine.snapshotPlugins(instrument);
                check(instrument.channels[0].state.getSize()>0,"Capture VST3 state");
            }
        }
    }
    const auto effectPath=SystemStats::getEnvironmentVariable("POCKET_TEST_EFFECT","");
    if(effectPath.isNotEmpty()) {
        Engine inserts;
        OwnedArray<PluginDescription> found;
        for(auto* format:inserts.formats.getFormats())
            if(format->getName()=="VST3")format->findAllTypesForFile(found,effectPath);
        check(!found.isEmpty() && isAudioEffect(*found.getFirst()),"Discover a VST3 audio effect");
        if(!found.isEmpty() && isAudioEffect(*found.getFirst())) {
            Project fxProject;
            auto& lane=fxProject.channels[1];
            lane.sample=sample;
            lane.mix.gain=0;
            lane.externalEffects.push_back({*found.getFirst(),{},false,"insert-automation-check"});
            fxProject.patterns[0].lanes[1]={{0,ppq,60,110}};
            fxProject.patterns[0].tint=0xff6acde8;
            fxProject.patterns[0].clipTints[0]=0xffc6a9ff;
            fxProject.patterns[0].takes[0].name="Verse motif";
            check(!inserts.loadPlugin(1,*found.getFirst(),{},error),"Reject an audio effect in the VSTi slot");
            error.clear();
            check(inserts.loadEffect(1,0,lane.externalEffects.front(),error),"Load a VST3 effect on a Sample track "+error);
            if(auto* effect=inserts.effectInstance(1,0)){
                AudioProcessorParameter* gain=nullptr;
                for(auto* parameter:effect->getParameters()){
                    if(parameter->isAutomatable() && parameter->getName(24).containsIgnoreCase("gain")){
                        gain=parameter;break;
                    }
                }
                check(gain!=nullptr,"Find the reference effect gain parameter");
                if(gain){
                    gain->beginChangeGesture();
                    gain->setValueNotifyingHost(0.f);
                    gain->endChangeGesture();
                }
                inserts.sync(fxProject,0,false,true);
                const auto touched=inserts.lastAutomationTouch();
                const auto list=inserts.automationParameters(1);
                check(touched && touched->track==1 && touched->parameter.key.plugin==lane.externalEffects.front().automationId
                      && touched->parameter.name.containsIgnoreCase("gain") && touched->parameter.value==0
                      && std::any_of(list.begin(),list.end(),[&](const auto& param){return param.key==touched->parameter.key;}),
                      "VST3 gesture resolves to the correct track, insert instance and hosted parameter ID");
                const auto peak=[&](bool bypassed){
                    lane.externalEffects[0].bypassed=bypassed;
                    inserts.sync(fxProject,0,false,true);
                    const auto file=folder.getChildFile(bypassed?"insert-bypassed.wav":"insert-active.wav");
                    if(!inserts.exportAudio(fxProject,makePlan(fxProject,0,false),file,false,error))return -1.f;
                    std::unique_ptr<AudioFormatReader> reader(formats.createReaderFor(file));
                    if(!reader)return -1.f;
                    AudioBuffer<float> data(2,48000);
                    reader->read(&data,0,48000,0,true,true);
                    return data.getMagnitude(0,48000);
                };
                const float wet=peak(false), dry=peak(true);
                check(dry>.001f && wet>=0 && wet<dry*.15f,"Effect changes the WAV signal and bypass preserves it");
                if(touched && gain && matched){
                    const auto display=inserts.formatParameter(1,touched->parameter,true);
                    check(display.ticks.size()>=2 && display.value.isNotEmpty(),
                          "Read a hosted parameter's native labels and current value");
                    Component workspace;
                    workspace.setSize(1100,800);
                    auto editor=std::make_unique<GenericAudioProcessorEditor>(*effect);
                    auto* editorView=editor.get();
                    editorView->setSize(320,160);
                    PluginEditorPanel host("Test effect",std::move(editor),true);
                    workspace.addAndMakeVisible(host);
                    host.resetPosition();
                    const bool initial=host.getWidth()==322 && host.getHeight()==191;
                    editorView->setSize(590,260);
                    const bool grew=host.getWidth()==592 && host.getHeight()==291;
                    editorView->setSize(260,130);
                    check(initial && grew && host.getWidth()==262 && host.getHeight()==161
                          && host.getParentComponent()==&workspace && !host.isOnDesktop(),
                          "The embedded editor's host follows both growth and shrink");
                    const auto original=host.getBounds();
                    const auto now=Time::getCurrentTime();
                    const auto from=Point<float>(40.f,14.f);
                    const auto event=[&](Point<float> at,bool moving){
                        return MouseEvent(Desktop::getInstance().getMainMouseSource(),at,
                            ModifierKeys(ModifierKeys::leftButtonModifier),0.f,0.f,0.f,0.f,0.f,
                            &host,&host,now,from,now,1,moving);
                    };
                    host.mouseDown(event(from,false));
                    host.mouseDrag(event(from+Point<float>(36.f,18.f),true));
                    host.mouseUp(event(from,true));
                    check(host.getBounds()==original.translated(36,18)
                          && editorView->getLocalBounds().getWidth()==260,
                          "Dragging the editor translates its host without resizing its contents");
                    lane.sample=matched;
                    lane.externalEffects[0].bypassed=false;
                    const EnvelopeTarget target{4,touched->parameter.key};
                    const AutomationCurve curve{{{0,0},{ppq,0},{2*ppq,envelopeValueMax}},{{ppq,EnvelopeShape::smooth}}};
                    fxProject.patterns[0].setEnvelope(1,target,curve);
                    const auto automatic=folder.getChildFile("vst3-envelope.wav");
                    inserts.sync(fxProject,0,false,true);
                    const auto previous=gain->getValue();
                    const auto rendered=inserts.exportAudio(fxProject,makePlan(fxProject,0,false),automatic,false,error);
                    std::unique_ptr<AudioFormatReader> wav(formats.createReaderFor(automatic));
                    AudioBuffer<float> audio(2,65000);
                    if(wav)wav->read(&audio,0,65000,0,true,true);
                    const auto quiet=audio.getMagnitude(2500,14500),ramp=audio.getMagnitude(34000,2800),loud=audio.getMagnitude(51000,9000);
                    check(rendered && wav && quiet<.001f && ramp>quiet+.01f && loud>ramp*1.4f,
                          "Rendered audio follows the VST3 curve including its interpolation");
                    check(std::abs(gain->getValue()-previous)<.001f,"VST3 parameter returns to its manual setting after export");
                    lane.externalEffects[0].bypassed=true;
                }
                inserts.snapshotPlugins(fxProject);
                const auto file=folder.getChildFile("effects-roundtrip.pocket");
                check(writeProject(fxProject,file),"Save VST3 effects and colour metadata");
                String issues;
                if(const auto open=readProject(file,issues)){
                    const auto& restored=open->channels[1].externalEffects;
                    check(restored.size()==1 && restored.front().bypassed && !restored.front().state.isEmpty()
                          && restored.front().description.name==lane.externalEffects.front().description.name
                          && restored.front().automationId==lane.externalEffects.front().automationId,
                          "Restore effect classification, bypass and state");
                    check(open->patterns[0].tint==fxProject.patterns[0].tint
                          && open->patterns[0].clipTints[0]==fxProject.patterns[0].clipTints[0]
                          && open->patterns[0].takes[0].name=="Verse motif","Restore colours and named Idea Pool");
                    if(touched && gain && matched){
                        const EnvelopeTarget target{4,touched->parameter.key};
                        check(open->patterns[0].envelopeSnapshot(1,target)==fxProject.patterns[0].envelopeSnapshot(1,target),
                              "Project reload retains VST3 parameter identity, points and shapes");
                    }
                } else check(false,"Reopen project with external effects");
            }
        }
    }
    if(SystemStats::getEnvironmentVariable("POCKET_TEST_MIC","")=="1"){
        Engine recorder;Project test;test.bpm=240;test.patterns[0].bars=1;
        recorder.sync(test,0,false,true);auto deviceError=recorder.init();
        check(deviceError.isEmpty(),"Open virtual audio output");
        auto captureError=recorder.startTake(1,true);check(captureError.isEmpty(),"Open virtual microphone "+captureError);
        if(captureError.isEmpty()){
            for(int wait=0;wait<75 && !recorder.takeComplete();++wait)Thread::sleep(40);
            Notes notes;std::shared_ptr<Sample> clip;recorder.finishTake(notes,clip);
            check(clip && clip->audio.getNumChannels()==1 && std::abs(clip->audio.getNumSamples()/clip->rate-1.)<.03 && notes.empty(),"Microphone creates a pattern-length mono clip without MIDI notes");
        }
    }
    if (SystemStats::getEnvironmentVariable("POCKET_TEST_MIC","")=="1") {
        Engine click;
        Project emptyProject;
        click.sync(emptyProject,0,false,true);
        const auto issue = click.init();
        check(issue.isEmpty(),"Open virtual device for the stopped metronome");
        if (issue.isEmpty()) {
            click.devices.removeAudioCallback(&click);
            AudioIODeviceCallback& callback=click;
            constexpr int frames=256;
            AudioBuffer<float> block(2,frames);
            auto* channels=block.getArrayOfWritePointers();
            callback.audioDeviceIOCallbackWithContext(nullptr,0,channels,2,frames,{});
            check(block.getMagnitude(0,frames)==0 && !click.playing(),"Silent stopped transport with click disabled");
            click.clickEnabled=true;
            callback.audioDeviceIOCallbackWithContext(nullptr,0,channels,2,frames,{});
            check(block.getMagnitude(0,frames)>.03f && !click.playing(),"Audible metronome with playback stopped");
            click.clickEnabled=false;
            callback.audioDeviceIOCallbackWithContext(nullptr,0,channels,2,frames,{});
            check(block.getMagnitude(0,frames)==0,"Stopping the idle metronome clears the audio output");
            Project frozenPlay;
            frozenPlay.channels[0].sound=Sound::piano;
            auto silent=std::make_shared<Sample>();
            silent->audio.setSize(1,4096);silent->audio.clear();
            frozenPlay.patterns[0].frozenAudio[0]=silent;
            click.stop();click.sync(frozenPlay,0,false,true);click.play();
            click.preview(0,60,100,true);
            callback.audioDeviceIOCallbackWithContext(nullptr,0,channels,2,frames,{});
            check(block.getMagnitude(0,frames)>.001f,"Live instrument audition remains audible over a frozen lane");
            click.stop();
            frozenPlay.channels[0].deactivated=true;
            click.sync(frozenPlay,0,false,true);click.play();
            click.preview(0,60,100,true);
            callback.audioDeviceIOCallbackWithContext(nullptr,0,channels,2,frames,{});
            check(block.getMagnitude(0,frames)==0,"Deactivated track stays silent during audition");
            click.stop();
            Project heldNote;
            heldNote.channels[0].sound=Sound::piano;
            heldNote.patterns[0].lanes[0]={{0,ppq,60,105}};
            click.sync(heldNote,0,false,true);click.seek(ppq/2);click.play();
            callback.audioDeviceIOCallbackWithContext(nullptr,0,channels,2,frames,{});
            check(block.getMagnitude(0,frames)>.001f,"Starting from an edited playhead resumes sustained MIDI notes");
            click.stop();

        }
    }
    if(SystemStats::getEnvironmentVariable("POCKET_TEST_MIC","")=="1") {
        Engine recorder;
        Project session;
        session.bpm=240;
        recorder.sync(session,0,false);
        const auto issue=recorder.init();
        recorder.countInBars=1;
        if(issue.isEmpty())recorder.devices.removeAudioCallback(&recorder);
        auto error=issue.isEmpty()?recorder.startTake(0,false,true):issue;
        check(error.isEmpty(),"Computer MIDI can arm recording without external hardware");
        if(error.isEmpty()) {
            AudioIODeviceCallback& callback=recorder;
            constexpr int frames=256;
            AudioBuffer<float> block(2,frames);
            auto* outputs=block.getArrayOfWritePointers();
            recorder.computerNote(0,60,100,true);
            recorder.computerNote(0,60,0,false);
            callback.audioDeviceIOCallbackWithContext(nullptr,0,outputs,2,frames,{});
            check(recorder.tick()<0 && block.getMagnitude(0,frames)>.03f,"Count-in clicks before timeline advances");
            for(int i=0;i<1200 && recorder.tick()<0;++i)
                callback.audioDeviceIOCallbackWithContext(nullptr,0,outputs,2,frames,{});
            recorder.computerNote(0,64,100,true);
            callback.audioDeviceIOCallbackWithContext(nullptr,0,outputs,2,frames,{});
            const auto pending=recorder.liveMidi();
            check(pending && pending->size()==1 && pending->front().key==64 &&
                  pending->front().length>1,"Held MIDI note is visible before recording stops");
            recorder.computerNote(0,64,0,false);
            Notes notes;std::shared_ptr<Sample> audio;
            recorder.finishTake(notes,audio);
            check(notes.size()==1 && notes.front().key==64 && !audio,"Keyboard input records MIDI after the count-in only");
        }
    }
    if(SystemStats::getEnvironmentVariable("POCKET_TEST_MIC","")=="1") {
        Engine loopTest;
        Project number;
        loopTest.sync(number,0,false,true);
        auto issue=loopTest.init();
        check(issue.isEmpty(),"Open output for loop range verification");
        if(issue.isEmpty()){
            loopTest.devices.removeAudioCallback(&loopTest);
            loopTest.setLoopRegion({96,144});
            loopTest.play();
            AudioBuffer<float> block(2,256);
            AudioIODeviceCallback& callback=loopTest;
            bool inRegion=true;
            int before=96;
            bool wrapped=false;
            for(int i=0;i<180;++i){
                callback.audioDeviceIOCallbackWithContext(nullptr,0,block.getArrayOfWritePointers(),2,256,{});
                const int position=loopTest.timelineTick();
                inRegion &= position>=96 && position<=144;
                if(position<before)wrapped=true;
                before=position;
            }
            check(inRegion && wrapped,"Engine repeatedly wraps inside the selected loop region");
        }
    }
    return failures==0?0:1;
}
}
