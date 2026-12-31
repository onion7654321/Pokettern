#include "Project.h"
#include <algorithm>
#include <numeric>
#include <set>

namespace pp {
Project::Project() {
    for (int i = 0; i < tracks; ++i) channels[i].name = "Track " + String(i + 1);
    channels[0].name = "Keys";
    channels[1].name = "Synth"; channels[1].sound = Sound::synth;
    channels[2].name = "Bass"; channels[2].sound = Sound::bass;
    channels[3].name = "Drums"; channels[3].sound = Sound::drums;
    channels[0].name="MIDI 1"; channels[0].sound=Sound::empty;
    channels[1].name="Sample 1"; channels[1].sound=Sound::sample; channels[1].sampleLane=true;
    master.gain = -2; master.fx[limit] = true;
    patterns.push_back({"Pattern 1", 2, {}});
    chain.push_back(0);
}

const StringArray& pitchNames() {
    static const StringArray names {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return names;
}
const StringArray& scaleNames() {
    static const StringArray names {"Major", "Natural minor", "Dorian", "Harmonic minor", "Major pentatonic", "Minor pentatonic"};
    return names;
}
const StringArray& genres() {
    static const StringArray names {"Pop", "EDM", "Hip-hop", "R&B / Neo-soul", "Rock", "J-pop"};
    return names;
}
static const std::array<std::vector<int>, 6> scales {{{0,2,4,5,7,9,11}, {0,2,3,5,7,8,10},
    {0,2,3,5,7,9,10}, {0,2,3,5,7,8,11}, {0,2,4,7,9}, {0,3,5,7,10}}};
String noteName(int key) { return pitchNames()[key % 12] + String(key / 12 - 1); }
bool inScale(int pitch, int root, int scale) {
    const auto& steps = scales[size_t(jlimit(0, 5, scale))];
    return std::find(steps.begin(), steps.end(), (pitch - root + 120) % 12) != steps.end();
}
Notes generateNotes(int bars, int root, int scale, int genre, bool chords, Random& rng) {
    static constexpr int progression[6][3][4] = {
        {{0,4,5,3},{5,3,0,4},{0,5,1,4}}, {{5,3,0,4},{0,5,3,4},{0,3,5,4}},
        {{0,3,5,3},{0,5,1,0},{0,0,3,4}}, {{1,4,0,5},{0,5,1,4},{3,2,5,1}},
        {{0,3,4,0},{0,5,3,4},{0,4,3,4}}, {{3,4,2,5},{0,4,5,2},{1,4,0,5}}
    };
    const auto& steps = scales[size_t(scale)];
    const int count = (int) steps.size();
    auto degreeToKey = [&](int degree, int base) {
        return base + root + steps[size_t(degree % count)] + 12 * (degree / count);
    };
    Notes notes;
    const int variation = rng.nextInt(3);
    for (int bar = 0; bar < bars; ++bar) {
        int degree = progression[genre][variation][bar % 4] % count;
        if (chords) {
            const int voices = (genre == 3 || genre == 5) ? 4 : 3;
            const int pulses = (genre == 1 || genre == 4) ? 2 : 1;
            for (int pulse = 0; pulse < pulses; ++pulse) {
                const int duration = barTicks / pulses;
                for (int voice = 0; voice < voices; ++voice) {
                    const int offset = genre == 3 ? 3 * voice : 0;
                    int pitch = degreeToKey(degree + 2 * voice, 48);
                    if (pitch > 77) pitch -= 12;
                    const int release = genre == 1 ? duration / 4 : 12;
                    notes.push_back({bar * barTicks + pulse * duration + offset, duration - release - offset,
                                     pitch, 82 + rng.nextInt(18)});
                }
            }
        } else {
            static constexpr int rhythms[6][6] = {
                {0,48,144,192,288,336}, {0,48,96,192,240,336}, {0,72,144,192,264,336},
                {0,60,132,204,276,348}, {0,96,144,192,288,336}, {0,48,120,192,264,312}
            };
            const auto& rhythm = rhythms[genre];
            int position = degree;
            for (int i = 0; i < 6; ++i) {
                if (i != 0 && rng.nextInt(9) < 2) continue;
                if (i == 5 && bar == bars - 1) position = 0;
                else if (i > 0) position = jlimit(0, count + 1, position + rng.nextInt(5) - 2);
                const int next = i == 5 ? barTicks : rhythm[i + 1];
                notes.push_back({bar * barTicks + rhythm[i], next - rhythm[i] - 5,
                                 degreeToKey(position, 60), 78 + rng.nextInt(30)});
            }
        }
    }
    return notes;
}

Take Pattern::currentTake(int lane) const {
    return {takes[lane].name,lanes[lane],bends[lane],pans[lane],gains[lane],automation[lane]};
}

bool Pattern::switchTake(int lane,int index) {
    auto& list=takes[lane];
    if(index<0 || index>(int)list.alternatives.size() || index==list.selected)return false;
    const int position=index-(index>list.selected?1:0);
    auto next=std::move(list.alternatives[position]);
    list.alternatives.erase(list.alternatives.begin()+position);
    const int previous=list.selected-(index<list.selected?1:0);
    list.alternatives.insert(list.alternatives.begin()+previous,currentTake(lane));
    list.name=std::move(next.name);
    list.selected=index;
    lanes[lane]=std::move(next.notes);
    bends[lane]=std::move(next.bends);pans[lane]=std::move(next.pan);gains[lane]=std::move(next.gain);
    automation[lane]=std::move(next.automation);
    return true;
}

bool Pattern::addTake(int lane,bool copy) {
    auto& list=takes[lane];
    if(list.alternatives.size()>=31)return false;
    list.alternatives.insert(list.alternatives.begin()+list.selected,currentTake(lane));
    list.selected=(int)list.alternatives.size();
    int number=list.selected+1;
    do {list.name="Idea "+String(number++);}
    while(std::any_of(list.alternatives.begin(),list.alternatives.end(),[&](const Take& t){return t.name==list.name;}));
    if(!copy){lanes[lane].clear();bends[lane].clear();pans[lane].clear();gains[lane].clear();automation[lane]={};}
    return true;
}

bool Pattern::eraseTake(int lane) {
    auto& list=takes[lane];
    if(list.alternatives.empty())return false;
    const int next=std::min(list.selected,(int)list.alternatives.size()-1);
    auto take=std::move(list.alternatives[next]);
    list.alternatives.erase(list.alternatives.begin()+next);
    list.selected=next;list.name=std::move(take.name);
    lanes[lane]=std::move(take.notes);bends[lane]=std::move(take.bends);pans[lane]=std::move(take.pan);gains[lane]=std::move(take.gain);
    automation[lane]=std::move(take.automation);
    return true;
}

void randomiseNoteVelocity(Notes& notes,Random& rng) {
    for(auto& note:notes)note.velocity=jlimit(1,127,note.velocity+rng.nextInt(21)-10);
}

Plan makePlan(const Project& project, int current, bool song,bool renderFrozen) {
    Plan plan;
    const auto sequence = song && !project.chain.empty() ? project.chain : std::vector<int>{current};
    for(int index:sequence){
        if(!isPositiveAndBelow(index,int(project.patterns.size())))continue;
        const auto& pattern=project.patterns[size_t(index)];
        if(pattern.deactivated)continue;
        for(int lane=0;lane<project.count;++lane)
            if(!renderFrozen || !pattern.frozenAudio[lane])
                plan.mpe[lane]|=std::any_of(pattern.lanes[lane].begin(),pattern.lanes[lane].end(),
                    [](const Note& note){return !note.muted && !note.pitchCurve.empty();});
    }
    for(int lane=0;lane<project.count;++lane)if(plan.mpe[lane]){
        const auto cc=[&](int channel,int controller,int value){
            plan.events.push_back({0,lane,0,value,false,-1,channel,controller});
        };
        cc(1,101,0);cc(1,100,6);cc(1,6,15);cc(1,101,127);cc(1,100,127);
        for(int channel=2;channel<=16;++channel){
            cc(channel,101,0);cc(channel,100,0);cc(channel,6,48);cc(channel,38,0);
            cc(channel,101,127);cc(channel,100,127);
        }
    }
    for (int index : sequence) {
        if (index < 0 || index >= (int)project.patterns.size()) continue;
        const auto& pattern = project.patterns[size_t(index)];
        const int duration=pattern.length();
        plan.spans.push_back({index,plan.length,duration,pattern.numerator,pattern.denominator,pattern.tempo(project.bpm)});
        plan.meters[plan.length]=pattern.meter();
        for(auto [tick,meter]:pattern.meterChanges(-1))plan.meters[plan.length+tick]=meter;
        if(pattern.deactivated){plan.length+=duration;continue;}
        for (int track = 0; track < project.count; ++track) {
            if(renderFrozen && pattern.frozenAudio[track]){
                plan.clips.push_back({plan.length,plan.length+duration,track,pattern.frozenAudio[track],true});
                continue;
            }
            const auto& envelopes=pattern.automation[track];
            ControlCurve control;
            control.start=plan.length;control.end=plan.length+duration;control.track=track;
            if(!envelopes.disabled[1]){control.pan=pattern.pans[track];control.panShapes=envelopes.shapes[1];}
            if(!envelopes.disabled[2]){control.gain=pattern.gains[track];control.gainShapes=envelopes.shapes[2];}
            for(const auto& [key,curve]:envelopes.fx)if(curve.enabled && !curve.points.empty())control.fx.emplace(key,curve);
            if(!control.pan.empty() || !control.gain.empty() || !control.fx.empty())plan.controls.push_back(std::move(control));
            if(pattern.recordings[track])plan.clips.push_back({plan.length,plan.length+duration,track,pattern.recordings[track],false});
            const auto& bends=pattern.bends[size_t(track)];
            if (!bends.empty() && !envelopes.disabled[0]) {
                for(auto it=bends.begin();it!=bends.end() && it->first<duration;++it){
                    const auto [at,value]=*it;
                    plan.events.push_back({plan.length+at,track,0,0,false,value});
                    const auto next=std::next(it);
                    if(next!=bends.end() && pointShape(envelopes.shapes[0],at)!=EnvelopeShape::hold){
                        const int step=std::max(2,duration/4096);
                        for(int t=at+step;t<std::min(next->first,duration);t+=step)
                            plan.events.push_back({plan.length+t,track,0,0,false,
                                roundToInt(envelopeValue(bends,envelopes.shapes[0],t,8192))});
                    }
                }
                plan.events.push_back({plan.length+duration,track,0,0,false,8192});
            }
            auto phrase=pattern.lanes[size_t(track)];
            if(std::find(project.channels[track].generators.begin(),project.channels[track].generators.end(),2)!=project.channels[track].generators.end()){
                Random rng(1009+track*31+index);
                randomiseNoteVelocity(phrase,rng);
            }
            if(plan.mpe[track])std::stable_sort(phrase.begin(),phrase.end(),[](const Note& a,const Note& b){return a.tick<b.tick;});
            std::array<int,16> heldUntil{};
            for (const auto& n : phrase) {
                if (n.muted || n.tick >= duration) continue;
                const int end=std::min(duration,n.tick+n.length);
                int channel=1;
                if(plan.mpe[track]){
                    const auto found=std::find_if(heldUntil.begin()+1,heldUntil.end(),[&](int tick){return tick<=n.tick;});
                    if(found!=heldUntil.end()){
                        channel=int(found-heldUntil.begin())+1;
                        *found=end;
                        const auto bend=[&](int offset){
                            return jlimit(0,16383,8192+roundToInt(notePitchAt(n,offset)*8192./notePitchRange));
                        };
                        plan.events.push_back({plan.length+n.tick,track,0,0,false,bend(0),channel});
                        int previous=bend(0);
                        if(!n.pitchCurve.empty()){
                            const int tail=std::min(end-n.tick-1,n.pitchCurve.back().offset);
                            const int step=std::max(2,tail/256);
                            for(int at=std::min(step,tail);at>0;at=std::min(at+step,tail)){
                                const int value=bend(at);
                                if(value!=previous)plan.events.push_back({plan.length+n.tick+at,track,0,0,false,value,channel});
                                previous=value;
                                if(at==tail)break;
                            }
                        }
                    }
                }
                plan.events.push_back({plan.length+n.tick,track,n.key,n.velocity,true,-1,channel});
                plan.events.push_back({plan.length+end,track,n.key,n.releaseVelocity,false,-1,channel});
            }
        }
        plan.length += duration;
    }
    std::stable_sort(plan.events.begin(), plan.events.end(), [](const Event& a, const Event& b) {
        if (a.tick != b.tick) return a.tick < b.tick;
        const auto order=[](const Event& e){return e.controller>=0?0:e.on?3:e.bend>=0?2:1;};
        return order(a)<order(b);
    });
    plan.updateTimes();
    return plan;
}

std::shared_ptr<Sample> decodeSample(InputStream& stream, const String& name) {
    const auto size = stream.getTotalLength();
    if (size <= 0 || size > (int64)maxSampleBytes) return {};
    auto sample = std::make_shared<Sample>();
    if (stream.readIntoMemoryBlock(sample->source, size) != size) return {};
    AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> reader(formats.createReaderFor(
        std::make_unique<MemoryInputStream>(sample->source, false)));
    if (!reader || reader->sampleRate < 8000 || reader->sampleRate > 384000
        || reader->lengthInSamples <= 0 || !std::isfinite(reader->sampleRate)
        || reader->lengthInSamples > 22000000 || reader->numChannels == 0) return {};
    sample->name = name;
    sample->rate = reader->sampleRate;
    sample->audio.setSize((int)std::min(2u, reader->numChannels), (int)reader->lengthInSamples);
    if (!reader->read(&sample->audio, 0, sample->audio.getNumSamples(), 0, true, true)) return {};
    sample->cachePeaks();
    return sample;
}

static void writeSampleEdit(XmlElement& node,const Sample& sample) {
    auto* e=node.createNewChildElement("playback");
    const auto& p=sample.edit;
    e->setAttribute("start",p.start);e->setAttribute("end",p.end);
    e->setAttribute("gain",p.gain);e->setAttribute("tune",p.tune);e->setAttribute("fade",p.fade);e->setAttribute("fadeMode",int(p.fadeMode));
    e->setAttribute("root",p.rootNote);
    if(p.fadeInMs>=0)e->setAttribute("fadeInMs",p.fadeInMs);
    if(p.fadeOutMs>=0)e->setAttribute("fadeOutMs",p.fadeOutMs);
    if(p.fadeInCurve!=0)e->setAttribute("fadeInCurve",p.fadeInCurve);
    if(p.fadeOutCurve!=0)e->setAttribute("fadeOutCurve",p.fadeOutCurve);
    if(p.crossfadeMs>0)e->setAttribute("crossfadeMs",p.crossfadeMs);
    if(p.pan!=0)e->setAttribute("pan",p.pan);
    if(p.mono)e->setAttribute("mono",true);
    e->setAttribute("reverse",p.reverse);e->setAttribute("loop",p.loop);
}
static void readSampleEdit(const XmlElement& node,const std::shared_ptr<Sample>& sample) {
    if(!sample)return;
    if(const auto* e=node.getChildByName("playback")){
        auto& p=sample->edit;
        p.start=e->getIntAttribute("start");p.end=e->getIntAttribute("end");
        p.gain=float(e->getDoubleAttribute("gain"));p.tune=float(e->getDoubleAttribute("tune"));
        p.fade=float(e->getDoubleAttribute("fade"));
        p.fadeMode=SampleFade(jlimit(0,int(SampleFade::smooth),e->getIntAttribute("fadeMode")));
        p.rootNote=e->getIntAttribute("root",60);
        p.fadeInMs=float(e->getDoubleAttribute("fadeInMs",-1));
        p.fadeOutMs=float(e->getDoubleAttribute("fadeOutMs",-1));
        p.fadeInCurve=float(e->getDoubleAttribute("fadeInCurve"));
        p.fadeOutCurve=float(e->getDoubleAttribute("fadeOutCurve"));
        p.crossfadeMs=float(e->getDoubleAttribute("crossfadeMs"));
        p.pan=float(e->getDoubleAttribute("pan",0));p.mono=e->getBoolAttribute("mono");
        p.reverse=e->getBoolAttribute("reverse");p.loop=e->getBoolAttribute("loop");
        p.clamp(sample->audio.getNumSamples());
    }
}

static void saveMix(XmlElement& e, const Mix& m) {
    const std::array<std::pair<const char*, float>, 11> values {{{"gain",m.gain},{"pan",m.pan},{"width",m.width},
        {"threshold",m.threshold},{"ratio",m.ratio},{"time",m.time},{"feedback",m.feedback},
        {"dw",m.delayWet},{"room",m.room},{"rw",m.reverbWet},{"ceiling",m.ceiling}}};
    for (auto [name, value] : values) e.setAttribute(name, value);
    for(int i=0;i<fxCount;++i){
        e.setAttribute("fx"+String(i),m.fx[size_t(i)]);
        if(m.presentFx[size_t(i)] && !m.fx[size_t(i)])e.setAttribute("insert"+String(i),true);
        if(m.names[size_t(i)].isNotEmpty())e.setAttribute("fxName"+String(i),m.names[size_t(i)]);
    }
    for(int i=0;i<fxCount;++i)e.setAttribute("order"+String(i),m.order[i]);
    for (const auto& band : m.eq) {
        auto* b = e.createNewChildElement("band"); b->setAttribute("f", band.freq);
        b->setAttribute("g", band.gain); b->setAttribute("q", band.q);
    }
}
static void loadMix(const XmlElement& e, Mix& m) {
    const auto val = [&](const char* key, float init, float low, float high) {
        const auto n = (float)e.getDoubleAttribute(key, init);
        return std::isfinite(n) ? jlimit(low, high, n) : init;
    };
    m.gain = val("gain",m.gain,-60,12); m.pan = val("pan",m.pan,-100,100);
    m.width = val("width",m.width,0,200); m.threshold = val("threshold",m.threshold,-55,0);
    m.ratio = val("ratio",m.ratio,1,20); m.time = val("time",m.time,10,1500);
    m.feedback = val("feedback",m.feedback,0,88); m.delayWet = val("dw",m.delayWet,0,100);
    m.room = val("room",m.room,0,95); m.reverbWet = val("rw",m.reverbWet,0,100);
    m.ceiling = val("ceiling",m.ceiling,-12,0);
    for(int i=0;i<fxCount;++i){
        m.fx[size_t(i)]=e.getBoolAttribute("fx"+String(i),m.fx[size_t(i)]);
        m.presentFx[size_t(i)]=e.getBoolAttribute("insert"+String(i));
        m.names[size_t(i)]=e.getStringAttribute("fxName"+String(i)).substring(0,80);
    }
    auto order=m.order;for(int i=0;i<fxCount;++i)order[i]=e.getIntAttribute("order"+String(i),order[i]);
    if(std::set<int>(order.begin(),order.end())==std::set<int>{0,1,2,3,4})m.order=order;
    int index = 0;
    for (auto* b : e.getChildWithTagNameIterator("band")) {
        if (index == 8) break;
        auto& band = m.eq[size_t(index++)];
        auto read = [&](const char* key, float init, float low, float high) {
            const auto n = (float)b->getDoubleAttribute(key, init);
            return std::isfinite(n) ? jlimit(low, high, n) : init;
        };
        band = {read("f",band.freq,20,20000),read("g",band.gain,-18,18),read("q",band.q,.15f,12)};
    }
}

static void saveEnvelope(XmlElement& xml,const char* tag,const std::map<int,int>& points) {
    for(auto [tick,value]:points){auto* e=xml.createNewChildElement(tag);e->setAttribute("t",tick);e->setAttribute("v",value);}
}
static void loadEnvelope(const XmlElement& xml,const char* tag,std::map<int,int>& points,int end) {
    for(auto* e:xml.getChildWithTagNameIterator(tag))points[jlimit(0,end-1,e->getIntAttribute("t"))]=jlimit(0,16383,e->getIntAttribute("v",8192));
}
static void writeCurve(XmlElement& item,const AutomationCurve& curve) {
    if(!curve.enabled)item.setAttribute("bypassed",true);
    for(auto [tick,value]:curve.points){
        auto& pt=*item.createNewChildElement("pt");
        pt.setAttribute("t",tick);pt.setAttribute("v",value);
        const auto segment=pointSegment(curve.shapes,tick);
        pt.setAttribute("shape",int(segment.shape));
        if(segment.bend!=0)pt.setAttribute("bend",segment.bend);
    }
}
static AutomationCurve readCurve(const XmlElement& item,int end) {
    AutomationCurve curve;
    curve.enabled=!item.getBoolAttribute("bypassed");
    for(auto* pt:item.getChildWithTagNameIterator("pt")){
        if(curve.points.size()>=maxAutomationPoints)break;
        const int tick=pt->getIntAttribute("t",-1);
        if(!isPositiveAndBelow(tick,end))continue;
        curve.points[tick]=jlimit(0,envelopeValueMax,pt->getIntAttribute("v"));
        const int shape=pt->getIntAttribute("shape");
        if(shape>0 && shape<=int(EnvelopeShape::spline))curve.shapes[tick]={EnvelopeShape(shape),jlimit(-100,100,pt->getIntAttribute("bend"))};
    }
    return curve;
}
static void saveAutomation(XmlElement& owner,const TakeAutomation& automation) {
    if(automation.empty())return;
    auto& node=*owner.createNewChildElement("automation");
    for(int i=0;i<3;++i)if(automation.disabled[size_t(i)])node.setAttribute("bypass"+String(i),true);
    for(int i=0;i<3;++i)for(auto [tick,shape]:automation.shapes[size_t(i)]){
        auto& item=*node.createNewChildElement("shape");
        item.setAttribute("lane",i);item.setAttribute("t",tick);item.setAttribute("kind",int(shape.shape));
        if(shape.bend!=0)item.setAttribute("bend",shape.bend);
    }
    for(const auto& [target,curve]:automation.fx){
        if(curve.points.empty())continue;
        auto& item=*node.createNewChildElement("fx");
        item.setAttribute("plugin",target.plugin);item.setAttribute("param",target.parameter);
        writeCurve(item,curve);
    }
    for(const auto& idea:automation.ideas){
        auto& item=*node.createNewChildElement("idea");
        item.setAttribute("kind",idea.target.builtin);
        item.setAttribute("name",idea.name);
        if(idea.target.builtin==4){
            item.setAttribute("plugin",idea.target.fx.plugin);
            item.setAttribute("param",idea.target.fx.parameter);
        }
        writeCurve(item,idea.curve);
    }
    for(const auto& [target,bank]:automation.parameterTakes){
        auto& item=*node.createNewChildElement("parameterTakes");
        item.setAttribute("kind",target.builtin);
        item.setAttribute("selected",bank.selected);
        if(target.builtin==4){
            item.setAttribute("plugin",target.fx.plugin);
            item.setAttribute("param",target.fx.parameter);
        }
        for(size_t index=0;index<bank.takes.size();++index){
            auto& take=*item.createNewChildElement("take");
            if(index<bank.names.size() && bank.names[index].isNotEmpty())take.setAttribute("name",bank.names[index]);
            writeCurve(take,bank.takes[index]);
        }
    }
}
static void readAutomation(const XmlElement& owner,TakeAutomation& automation,int end) {
    const auto* node=owner.getChildByName("automation");
    if(!node)return;
    for(int i=0;i<3;++i)automation.disabled[size_t(i)]=node->getBoolAttribute("bypass"+String(i));
    for(auto* item:node->getChildWithTagNameIterator("shape")){
        const int lane=item->getIntAttribute("lane",-1),tick=item->getIntAttribute("t",-1),shape=item->getIntAttribute("kind");
        if(isPositiveAndBelow(lane,3) && isPositiveAndBelow(tick,end) && shape>0 && shape<=int(EnvelopeShape::spline)
           && automation.shapes[size_t(lane)].size()<maxAutomationPoints)
            automation.shapes[size_t(lane)][tick]={EnvelopeShape(shape),jlimit(-100,100,item->getIntAttribute("bend"))};
    }
    for(auto* item:node->getChildWithTagNameIterator("fx")){
        if(automation.fx.size()>=maxPluginCurves)break;
        FxParameterKey key{item->getStringAttribute("plugin").substring(0,120),item->getStringAttribute("param").substring(0,180)};
        if(key.plugin.isEmpty() || key.parameter.isEmpty())continue;
        auto curve=readCurve(*item,end);
        if(!curve.points.empty())automation.fx[std::move(key)]=std::move(curve);
    }
    for(auto* item:node->getChildWithTagNameIterator("idea")){
        if(automation.ideas.size()>=maxParameterIdeas)break;
        const int kind=item->getIntAttribute("kind");
        const auto name=item->getStringAttribute("name").trim().substring(0,80);
        if(kind<1 || kind>4 || name.isEmpty())continue;
        FxParameterKey key;
        if(kind==4){
            key={item->getStringAttribute("plugin").substring(0,120),item->getStringAttribute("param").substring(0,180)};
            if(key.plugin.isEmpty() || key.parameter.isEmpty())continue;
        }
        automation.ideas.push_back({{kind,std::move(key)},name,readCurve(*item,end)});
    }
    for(auto* item:node->getChildWithTagNameIterator("parameterTakes")){
        if(automation.parameterTakes.size()>=maxPluginCurves)break;
        const int kind=item->getIntAttribute("kind");
        if(kind<1 || kind>4)continue;
        FxParameterKey key;
        if(kind==4){
            key={item->getStringAttribute("plugin").substring(0,120),item->getStringAttribute("param").substring(0,180)};
            if(key.plugin.isEmpty() || key.parameter.isEmpty())continue;
        }
        ParameterTakeBank bank;
        bank.takes.clear();bank.names.clear();
        for(auto* take:item->getChildWithTagNameIterator("take")){
            if(bank.takes.size()>=maxParameterIdeas)break;
            bank.takes.push_back(readCurve(*take,end));
            bank.names.push_back(take->getStringAttribute("name").trim().substring(0,80));
        }
        if(bank.takes.empty())continue;
        bank.selected=jlimit(0,int(bank.takes.size())-1,item->getIntAttribute("selected"));
        bank.takes[size_t(bank.selected)]={};
        automation.parameterTakes[{kind,std::move(key)}]=std::move(bank);
    }
}
static void saveNotes(XmlElement& xml,const Notes& notes,const std::map<int,int>& bends) {
    for(auto [tick,value]:bends){auto* e=xml.createNewChildElement("bend");e->setAttribute("t",tick);e->setAttribute("v",value);}
    for(const auto& note:notes){
        auto* e=xml.createNewChildElement("n");
        e->setAttribute("t",note.tick);e->setAttribute("l",note.length);
        e->setAttribute("p",note.key);e->setAttribute("v",note.velocity);e->setAttribute("muted",note.muted);
        if(note.releaseVelocity!=0)e->setAttribute("release",note.releaseVelocity);
        for(const auto& point:note.pitchCurve){
            auto& pitch=*e->createNewChildElement("pitch");
            pitch.setAttribute("t",point.offset);pitch.setAttribute("cents",point.cents);
        }
    }
}
static void readNotes(const XmlElement& xml,Notes& notes,std::map<int,int>& bends,int end) {
    for(auto* e:xml.getChildWithTagNameIterator("bend"))
        bends[jlimit(0,end-1,e->getIntAttribute("t"))]=jlimit(0,16383,e->getIntAttribute("v",8192));
    for(auto* e:xml.getChildWithTagNameIterator("n")){
        if(notes.size()>=8000)break;
        const auto start=jlimit(0,end-1,e->getIntAttribute("t"));
        auto& note=notes.emplace_back(Note{start,jlimit(1,end-start,e->getIntAttribute("l",ppq/2)),
            jlimit(0,127,e->getIntAttribute("p",60)),jlimit(1,127,e->getIntAttribute("v",96)),e->getBoolAttribute("muted"),
            jlimit(0,127,e->getIntAttribute("release"))});
        std::map<int,int> points;
        for(auto* p:e->getChildWithTagNameIterator("pitch")){
            if(points.size()>=maxNotePitchPoints)break;
            const auto offset=p->getIntAttribute("t",-1);
            if(isPositiveAndBelow(offset,note.length))
                points[offset]=jlimit(-notePitchRange,notePitchRange,p->getIntAttribute("cents"));
        }
        for(auto [offset,cents]:points)note.pitchCurve.push_back({offset,cents});
    }
}
bool writeProject(const Project& p, const File& file) {
    XmlElement root("PocketPattern");
    root.setAttribute("count",p.count); root.setAttribute("version", 9); root.setAttribute("bpm", p.bpm);
    root.setAttribute("root", p.root); root.setAttribute("scale", p.scale); root.setAttribute("genre", p.genre);
    saveMix(*root.createNewChildElement("master"), p.master);
    for(const auto& group:p.groups){
        auto& item=*root.createNewChildElement("trackGroup");
        item.setAttribute("id",group.id);item.setAttribute("name",group.name);item.setAttribute("collapsed",group.collapsed);
        item.setAttribute("parent",group.parent);item.setAttribute("mute",group.mute);item.setAttribute("solo",group.solo);
        saveMix(item,group.mix);
    }
    for(const auto& channel:p.returns){
        auto& item=*root.createNewChildElement("return");
        item.setAttribute("name",channel.name);item.setAttribute("mute",channel.mute);
        saveMix(item,channel.mix);
    }
    root.setAttribute("loopFrom",p.playlistLoop.start);root.setAttribute("loopTo",p.playlistLoop.end);
    ZipFile::Builder zip;
    root.setAttribute("rackPattern",p.rackPattern);
    std::map<const Sample::Data*,String> sampleEntries;
    const auto sampleEntry=[&](const Sample& sample){
        const auto [it,added]=sampleEntries.try_emplace(sample.data.get(),"audio-"+String(sampleEntries.size()+1));
        if(added)zip.addEntry(new MemoryInputStream(sample.source,false),0,it->second,Time::getCurrentTime());
        return it->second;
    };
    const auto writeTrack=[&](XmlElement* c,const Track& t,const String& key){
        c->setAttribute("group",t.group);c->setAttribute("rowHeight",t.rowHeight);c->setAttribute("compact",t.compact);
        c->setAttribute("instrumentAutomationId",t.instrumentAutomationId);
        if(t.instrumentBypassed)c->setAttribute("instrumentBypassed",true);
        if(t.midiInputId.isNotEmpty())c->setAttribute("midiInput",t.midiInputId);
        c->setAttribute("midiMonitor",t.midiMonitor);
        c->setAttribute("audioMonitor",t.audioMonitor);
        c->setAttribute("sampleLane",t.sampleLane); c->setAttribute("name", t.name); c->setAttribute("sound", (int)t.sound);
        c->setAttribute("recordLane",t.recordLane);c->setAttribute("recordAudio",t.recordAudio);
        c->setAttribute("locked",t.locked);c->setAttribute("outputEnabled",t.outputEnabled);c->setAttribute("deactivated",t.deactivated);
        c->setAttribute("memo",t.memo);c->setAttribute("tint",String::toHexString((int64)t.tint));
        c->setAttribute("mute", t.mute); c->setAttribute("solo", t.solo); c->setAttribute("gate", t.gate);
        for(int i=0;i<maxSends;++i)if(t.sends[i]>0)c->setAttribute("send"+String(i),t.sends[i]);
        if(t.synth!=SynthPatch{}){
            c->setAttribute("synthAttack",t.synth.attack);c->setAttribute("synthRelease",t.synth.release);
            c->setAttribute("synthTone",t.synth.tone);
        }
        for(int g:t.generators)c->createNewChildElement("generator")->setAttribute("id",g);
        saveMix(*c, t.mix);
        for(int id:t.insertOrder)c->createNewChildElement("insertOrder")->setAttribute("slot",id);
        if (t.sample) {
            const auto entry=sampleEntry(*t.sample);
            writeSampleEdit(*c,*t.sample);
            c->setAttribute("sample", entry); c->setAttribute("sampleName", t.sample->name);
        }
        for(const auto& [note,asset]:t.drumPads)if(asset){
            auto& pad=*c->createNewChildElement("pad");
            const auto entry=sampleEntry(*asset);
            pad.setAttribute("key",note);pad.setAttribute("sample",entry);pad.setAttribute("name",asset->name);
            writeSampleEdit(pad,*asset);
        }
        if (t.plugin.name.isNotEmpty()) {
            c->addChildElement(t.plugin.createXml().release());
            if (t.state.getSize() > 0) {
                const String entry = "plugin-" + key;
                zip.addEntry(new MemoryInputStream(t.state, false), 4, entry, Time::getCurrentTime());
                c->setAttribute("state", entry);
            }
        }
        for(int i=0;i<int(t.externalEffects.size());++i){
            const auto& effect=t.externalEffects[size_t(i)];
            auto* node=c->createNewChildElement("externalEffect");
            node->setAttribute("automationId",effect.automationId);
            if(effect.name.isNotEmpty())node->setAttribute("name",effect.name);
            node->addChildElement(effect.description.createXml().release());
            node->setAttribute("bypassed",effect.bypassed);
            if(effect.state.getSize()>0){
                const auto entry="fx-"+key+"-"+String(i);
                zip.addEntry(new MemoryInputStream(effect.state,false),4,entry,Time::getCurrentTime());
                node->setAttribute("state",entry);
            }
        }
    };
    for(int lane=0;lane<tracks;++lane)writeTrack(root.createNewChildElement("track"),p.channels[lane],String(lane));
    for (const auto& pattern : p.patterns) {
        auto* s = root.createNewChildElement("pattern"); s->setAttribute("name",pattern.name);
        const int id=int(&pattern-p.patterns.data());
        if(p.rackPattern>=0 && p.rackPattern!=id)for(const auto& [lane,rack]:pattern.racks){
            auto* node=s->createNewChildElement("rack");node->setAttribute("i",lane);
            writeTrack(node,rack,"p"+String(id)+"-"+String(lane));
        }
        s->setAttribute("bpm",pattern.tempo(p.bpm));
        s->setAttribute("deactivated",pattern.deactivated);
        for(auto [bar,m]:pattern.timeSignatures){
            auto* item=s->createNewChildElement("meterAtBar");
            item->setAttribute("bar",bar);item->setAttribute("num",m.numerator);item->setAttribute("den",m.denominator);
        }
        for(auto [tick,scale]:pattern.scaleChanges){
            auto& item=*s->createNewChildElement("scaleAt");
            item.setAttribute("t",tick);item.setAttribute("tonic",scale.tonic);item.setAttribute("mode",scale.mode);
        }
        if(pattern.tint)s->setAttribute("tint",String::toHexString(int64(pattern.tint)));
        s->setAttribute("tonic",pattern.tonic); s->setAttribute("mode",pattern.mode);
        s->setAttribute("num",pattern.numerator); s->setAttribute("den",pattern.denominator);
        s->setAttribute("bars",pattern.bars);
        s->setAttribute("loopFrom",pattern.loop.start);s->setAttribute("loopTo",pattern.loop.end);
        s->setAttribute("overviewFrom",pattern.overviewLoop.start);s->setAttribute("overviewTo",pattern.overviewLoop.end);
        s->setAttribute("rollLoopEnabled",pattern.rollLoopEnabled);
        s->setAttribute("overviewLoopEnabled",pattern.overviewLoopEnabled);
        for(auto [tick,title]:pattern.markers){auto* m=s->createNewChildElement("marker");m->setAttribute("t",tick);m->setAttribute("name",title);}
        for(int i=0;i<tracks;++i) {
            const auto& takes=pattern.takes[i];
            const auto& timeline=pattern.editorTimelines[i];
            if(pattern.lanes[i].empty() && pattern.bends[i].empty() && pattern.pans[i].empty() && pattern.gains[i].empty() && takes.alternatives.empty()
               && takes.name=="Idea 1" && !pattern.clipTints[i] && !pattern.recordings[i] && pattern.audioTakes[i].empty() && !pattern.frozenAudio[i] && timeline.empty() && pattern.automation[i].empty())continue;
            auto* lane=s->createNewChildElement("lane");lane->setAttribute("i",i);
            if(pattern.clipTints[i])lane->setAttribute("tint",String::toHexString(int64(pattern.clipTints[i])));
            lane->setAttribute("takeName",takes.name);lane->setAttribute("selectedTake",takes.selected);
            for(const auto& [tick,name]:timeline.markers) {
                auto& item=*lane->createNewChildElement("localMarker");
                item.setAttribute("t",tick);item.setAttribute("name",name);
            }
            for(const auto& [tick,meter]:timeline.meters) {
                auto& item=*lane->createNewChildElement("localMeter");
                item.setAttribute("t",tick);item.setAttribute("num",meter.numerator);item.setAttribute("den",meter.denominator);
            }
            for(const auto& [tick,scale]:timeline.scales) {
                auto& item=*lane->createNewChildElement("localScale");
                item.setAttribute("t",tick);item.setAttribute("tonic",scale.tonic);item.setAttribute("mode",scale.mode);
            }
            saveNotes(*lane,pattern.lanes[i],pattern.bends[i]);
            saveEnvelope(*lane,"pan",pattern.pans[i]);saveEnvelope(*lane,"gain",pattern.gains[i]);
            saveAutomation(*lane,pattern.automation[i]);
            for(const auto& t:takes.alternatives){
                auto* xml=lane->createNewChildElement("take");xml->setAttribute("name",t.name);
                saveNotes(*xml,t.notes,t.bends);saveEnvelope(*xml,"pan",t.pan);saveEnvelope(*xml,"gain",t.gain);
                saveAutomation(*xml,t.automation);
            }
            for(bool frozen:{false,true}) {
                auto ptr=frozen?pattern.frozenAudio[i]:pattern.recordings[i];
                if(!ptr)continue;
                auto key=frozen?"frozen":"recorded";
                const auto entry=sampleEntry(*ptr);
                if(!frozen)writeSampleEdit(*lane,*ptr);
                lane->setAttribute(key,entry);
                lane->setAttribute(String(key)+"Name",ptr->name);
            }
            for(size_t t=0;t<pattern.audioTakes[i].size();++t){
                const auto& take=pattern.audioTakes[i][t];
                if(!take)continue;
                auto* item=lane->createNewChildElement("audioTake");
                item->setAttribute("name",take->name);
                if(take==pattern.recordings[i]){
                    item->setAttribute("usesComp",true);
                }else{
                    const auto entry=sampleEntry(*take);
                    item->setAttribute("asset",entry);
                    writeSampleEdit(*item,*take);
                }
            }
        }
    }
    auto* chain = root.createNewChildElement("chain");
    for (int index : p.chain) chain->createNewChildElement("slot")->setAttribute("p",index);
    const auto xmlString = root.toString();
    if (xmlString.getNumBytesAsUTF8() > 32*1024*1024) return false;
    const auto* xml = xmlString.toRawUTF8();
    zip.addEntry(new MemoryInputStream(xml, strlen(xml), true), 5, "project.xml", Time::getCurrentTime());
    TemporaryFile temp(file);
    {
        FileOutputStream stream(temp.getFile());
        if (!stream.openedOk() || !zip.writeToStream(stream, nullptr)) return false;
        stream.flush();
        if (stream.getStatus().failed()) return false;
    }
    return temp.overwriteTargetFileWithTemporary();
}

std::unique_ptr<Project> readProject(const File& file, String& warnings) {
    ZipFile zip(file);
    auto openEntry = [&](const String& name, int64 maxSize) -> std::unique_ptr<InputStream> {
        const auto index = zip.getIndexOfFileName(name);
        const auto* entry = zip.getEntry(index);
        if (!entry || entry->uncompressedSize <= 0 || entry->uncompressedSize > maxSize) return {};
        return std::unique_ptr<InputStream>(zip.createStreamForEntry(index));
    };
    std::map<String,std::weak_ptr<Sample>> sampleCache;
    const auto loadSample=[&](const String& entry,const String& title)->std::shared_ptr<Sample>{
        if(entry.isEmpty())return {};
        if(const auto it=sampleCache.find(entry);it!=sampleCache.end())if(auto cached=it->second.lock()){
            auto clone=cached->edited({});clone->name=title;
            return clone;
        }
        auto stream=openEntry(entry,maxSampleBytes);
        auto sample=stream?decodeSample(*stream,title):nullptr;
        if(sample)sampleCache[entry]=sample;
        return sample;
    };
    auto input = openEntry("project.xml", 32 * 1024 * 1024);
    if (!input) return {};
    auto root = parseXML(input->readEntireStreamAsString());
    if (!root || !root->hasTagName("PocketPattern")) return {};
    const int version=root->getIntAttribute("version");
    if(version<1 || version>9)return {};
    auto result = std::make_unique<Project>();
    auto& p = *result;
    p.count=jlimit(1,tracks,root->getIntAttribute("count",20));
    const double tempo = root->getDoubleAttribute("bpm",118);
    p.playlistLoop={std::max(0,root->getIntAttribute("loopFrom")),std::max(0,root->getIntAttribute("loopTo"))};
    p.bpm = std::isfinite(tempo) ? jlimit(40., 240., tempo) : 118.;
    p.root = jlimit(0,11,root->getIntAttribute("root")); p.scale = jlimit(0,5,root->getIntAttribute("scale"));
    p.genre = jlimit(0,5,root->getIntAttribute("genre"));
    if (auto* master = root->getChildByName("master")) loadMix(*master, p.master);
    for(auto* item:root->getChildWithTagNameIterator("trackGroup")){
        if(p.groups.size()>=tracks)break;
        const int id=item->getIntAttribute("id");
        if(id<1 || id>1000000 || std::any_of(p.groups.begin(),p.groups.end(),[id](auto& g){return g.id==id;}))continue;
        p.groups.push_back({id,item->getStringAttribute("name","Group").substring(0,80),item->getBoolAttribute("collapsed")});
        auto& group=p.groups.back();
        group.mix.gain=0;
        group.parent=item->getIntAttribute("parent");group.mute=item->getBoolAttribute("mute");group.solo=item->getBoolAttribute("solo");
        loadMix(*item,group.mix);
    }
    for(auto& group:p.groups)if(!p.groupById(group.parent) || p.insideGroup(group.parent,group.id))group.parent=0;
    if(version>=7){
        p.returns.clear();
        for(auto* item:root->getChildWithTagNameIterator("return")){
            if(p.returns.size()>=maxSends)break;
            auto channel=makeReturn(int(p.returns.size()));
            channel.name=item->getStringAttribute("name",channel.name).substring(0,80);
            channel.mute=item->getBoolAttribute("mute");loadMix(*item,channel.mix);
            p.returns.push_back(std::move(channel));
        }
        while(p.returns.size()<2)p.returns.push_back(makeReturn(int(p.returns.size())));
    }
    const auto readTrack=[&](const XmlElement* c,Track& t){
        t.name = c->getStringAttribute("name", t.name).substring(0, 80);
        t.sound = (Sound)jlimit(0, (int)Sound::drumRack, c->getIntAttribute("sound"));
        const int group=c->getIntAttribute("group");
        if(std::any_of(p.groups.begin(),p.groups.end(),[group](auto& g){return g.id==group;}))t.group=group;
        t.rowHeight=jlimit(36,176,c->getIntAttribute("rowHeight",48));
        t.compact=c->getBoolAttribute("compact");
        t.instrumentAutomationId=c->getStringAttribute("instrumentAutomationId").substring(0,120);
        t.instrumentBypassed=c->getBoolAttribute("instrumentBypassed");
        t.midiInputId=c->getStringAttribute("midiInput").substring(0,1024);
        t.midiMonitor=c->getBoolAttribute("midiMonitor",true);
        t.audioMonitor=c->getBoolAttribute("audioMonitor");
        t.recordLane=c->getBoolAttribute("recordLane");t.recordAudio=c->getBoolAttribute("recordAudio");
        t.locked=c->getBoolAttribute("locked");t.outputEnabled=c->getBoolAttribute("outputEnabled",true);t.deactivated=c->getBoolAttribute("deactivated");
        t.memo=c->getStringAttribute("memo").substring(0,12000);t.tint=(uint32)c->getStringAttribute("tint").getHexValue64();
        t.sampleLane=c->getBoolAttribute("sampleLane",t.sound==Sound::sample);
        t.mute = c->getBoolAttribute("mute"); t.solo = c->getBoolAttribute("solo"); t.gate = c->getBoolAttribute("gate");
        const auto control=[&](const String& name,float low,float high,float fallback){
            const auto value=float(c->getDoubleAttribute(name,fallback));
            return std::isfinite(value)?jlimit(low,high,value):fallback;
        };
        for(int i=0;i<maxSends;++i)t.sends[i]=control("send"+String(i),0.f,1.f,0.f);
        t.synth={control("synthAttack",1,500,5),control("synthRelease",8,2500,67),control("synthTone",0,200,100)};
        for(auto* gen:c->getChildWithTagNameIterator("generator")){int g=gen->getIntAttribute("id");if(g==2 && std::find(t.generators.begin(),t.generators.end(),g)==t.generators.end())t.generators.push_back(g);}
        loadMix(*c, t.mix);
        for(auto* item:c->getChildWithTagNameIterator("insertOrder")){
            if(t.insertOrder.size()>=fxCount+maxExternalEffects)break;
            const int id=item->getIntAttribute("slot",-1);
            if(isPositiveAndBelow(id,fxCount+maxExternalEffects))t.insertOrder.push_back(id);
        }
        if (auto* desc = c->getChildByName("PLUGIN")) t.plugin.loadFromXml(*desc);
        if (auto data = openEntry(c->getStringAttribute("state"), maxSampleBytes)) data->readIntoMemoryBlock(t.state);
        for(auto* node:c->getChildWithTagNameIterator("externalEffect")){
            if(t.externalEffects.size()>=maxExternalEffects)break;
            ExternalEffect effect;
            if(auto* desc=node->getChildByName("PLUGIN"))effect.description.loadFromXml(*desc);
            if(!isAudioEffect(effect.description) || effect.description.name.isEmpty())continue;
            effect.bypassed=node->getBoolAttribute("bypassed");
            effect.automationId=node->getStringAttribute("automationId").substring(0,120);
            effect.name=node->getStringAttribute("name").substring(0,80);
            if(auto data=openEntry(node->getStringAttribute("state"),maxSampleBytes))data->readIntoMemoryBlock(effect.state);
            t.externalEffects.push_back(std::move(effect));
        }
        // Version 1 allowed effects to be saved in the instrument slot.
        if(t.sound==Sound::plug && isAudioEffect(t.plugin)){
            if(t.externalEffects.size()<maxExternalEffects)
                t.externalEffects.insert(t.externalEffects.begin(),{t.plugin,t.state,false});
            t.sound=t.sampleLane?Sound::sample:t.recordAudio?Sound::empty:Sound::piano;
            if(!t.sampleLane && !t.recordLane)t.sound=Sound::empty;
            t.plugin={};t.state.reset();
        }
        if(t.sampleLane && t.sound!=Sound::sample)t.sound=Sound::sample;
        t.sample=loadSample(c->getStringAttribute("sample"),c->getStringAttribute("sampleName"));
        readSampleEdit(*c,t.sample);
        for(auto* pad:c->getChildWithTagNameIterator("pad")){
            const int key=pad->getIntAttribute("key",-1);
            if(!isPositiveAndBelow(key,128) || t.drumPads.contains(key))continue;
            if(auto asset=loadSample(pad->getStringAttribute("sample"),pad->getStringAttribute("name"))){
                readSampleEdit(*pad,asset);t.drumPads.emplace(key,std::move(asset));
            }
        }
        if(c->hasAttribute("sample") && !t.sample)warnings << t.name << ": sample unavailable.\n";
    };
    int index=0;
    for(auto* c:root->getChildWithTagNameIterator("track")){
        if(index==tracks)break;
        readTrack(c,p.channels[size_t(index++)]);
    }
    p.patterns.clear();
    for (auto* element : root->getChildWithTagNameIterator("pattern")) {
        if (p.patterns.size() == 64) break;
        Pattern pattern{element->getStringAttribute("name","Pattern").substring(0,80),
                        jlimit(1,maxPatternBars,element->getIntAttribute("bars",2)), {}};
        for(auto* node:element->getChildWithTagNameIterator("rack")){
            const int lane=node->getIntAttribute("i",-1);
            if(isPositiveAndBelow(lane,p.count) && !pattern.racks.contains(lane))readTrack(node,pattern.racks[lane]);
        }
        pattern.tint=uint32(element->getStringAttribute("tint").getHexValue64());
        pattern.tonic=jlimit(0,11,element->getIntAttribute("tonic",p.root));
        pattern.mode=jlimit(0,5,element->getIntAttribute("mode",p.scale));
        pattern.numerator=jlimit(1,16,element->getIntAttribute("num",4));
        const auto denominator=element->getIntAttribute("den",4);
        pattern.denominator=(denominator==2 || denominator==8 || denominator==16)?denominator:4;
        const double localTempo=element->getDoubleAttribute("bpm",p.bpm);
        pattern.bpm=std::isfinite(localTempo)?jlimit(40.,240.,localTempo):p.bpm;
        pattern.deactivated=element->getBoolAttribute("deactivated");
        for(auto* item:element->getChildWithTagNameIterator("meterAtBar")){
            const int bar=item->getIntAttribute("bar",-1),div=item->getIntAttribute("den",4);
            if(bar>0 && bar<pattern.bars && (div==2 || div==4 || div==8 || div==16))
                pattern.timeSignatures[bar]={jlimit(1,16,item->getIntAttribute("num",4)),div};
        }
        const int end=pattern.length();
        for(auto* item:element->getChildWithTagNameIterator("scaleAt")){
            const int tick=item->getIntAttribute("t",-1);
            if(isPositiveAndBelow(tick,end))
                pattern.scaleChanges[tick]={jlimit(0,11,item->getIntAttribute("tonic")),jlimit(0,5,item->getIntAttribute("mode"))};
        }
        for (auto* lane : element->getChildWithTagNameIterator("lane")) {
            int i = lane->getIntAttribute("i",-1);
            if (i < 0 || i >= tracks) continue;
            pattern.clipTints[size_t(i)]=uint32(lane->getStringAttribute("tint").getHexValue64());
            readNotes(*lane,pattern.lanes[i],pattern.bends[i],end);
            auto& timeline=pattern.editorTimelines[size_t(i)];
            for(auto* m:lane->getChildWithTagNameIterator("localMarker")){
                const int t=m->getIntAttribute("t",-1);
                if(isPositiveAndBelow(t,end))timeline.markers[t]=m->getStringAttribute("name","Marker").substring(0,80);
            }
            for(auto* m:lane->getChildWithTagNameIterator("localMeter")){
                const int t=m->getIntAttribute("t",-1),d=m->getIntAttribute("den",4);
                if(isPositiveAndBelow(t,end) && (d==2 || d==4 || d==8 || d==16))
                    timeline.meters[t]={jlimit(1,16,m->getIntAttribute("num",4)),d};
            }
            for(auto* m:lane->getChildWithTagNameIterator("localScale")){
                const int t=m->getIntAttribute("t",-1);
                if(isPositiveAndBelow(t,end))timeline.scales[t]={jlimit(0,11,m->getIntAttribute("tonic")),jlimit(0,5,m->getIntAttribute("mode"))};
            }
            loadEnvelope(*lane,"pan",pattern.pans[i],end);loadEnvelope(*lane,"gain",pattern.gains[i],end);
            readAutomation(*lane,pattern.automation[i],end);
            auto& takes=pattern.takes[i];
            takes.name=lane->getStringAttribute("takeName","Idea 1");
            for(auto* e:lane->getChildWithTagNameIterator("take")){
                if(takes.alternatives.size()>=31)break;
                auto& take=takes.alternatives.emplace_back();
                take.name=e->getStringAttribute("name","Idea");
                readNotes(*e,take.notes,take.bends,end);
                loadEnvelope(*e,"pan",take.pan,end);loadEnvelope(*e,"gain",take.gain,end);
                readAutomation(*e,take.automation,end);
            }
            takes.selected=jlimit(0,(int)takes.alternatives.size(),lane->getIntAttribute("selectedTake"));
            for(bool frozen:{false,true}){
                auto key=frozen?"frozen":"recorded";
                auto& destination=frozen?pattern.frozenAudio[i]:pattern.recordings[i];
                destination=loadSample(lane->getStringAttribute(key),lane->getStringAttribute(String(key)+"Name",key));
                if(!frozen)readSampleEdit(*lane,destination);
            }
            for(auto* item:lane->getChildWithTagNameIterator("audioTake")){
                auto& takes=pattern.audioTakes[i];
                if(takes.size()>=Pattern::maxAudioTakes)break;
                if(item->getBoolAttribute("usesComp")){
                    if(pattern.recordings[i])takes.push_back(pattern.recordings[i]);
                }else if(auto take=loadSample(item->getStringAttribute("asset"),item->getStringAttribute("name","Audio take"))){
                    readSampleEdit(*item,take);
                    takes.push_back(std::move(take));
                }
            }
            if(pattern.audioTakes[i].empty() && pattern.recordings[i])
                pattern.audioTakes[i].push_back(pattern.recordings[i]);
        }
        pattern.loop={jlimit(0,end,element->getIntAttribute("loopFrom")),jlimit(0,end,element->getIntAttribute("loopTo"))};
        pattern.overviewLoop={jlimit(0,end,element->getIntAttribute("overviewFrom")),jlimit(0,end,element->getIntAttribute("overviewTo"))};
        if(version<7 && !pattern.overviewLoop.valid() && pattern.loop.valid())pattern.overviewLoop=pattern.loop;
        if(p.patterns.empty() && !element->hasAttribute("overviewTo") && p.playlistLoop.valid())
            pattern.overviewLoop={jlimit(0,end,p.playlistLoop.start),jlimit(0,end,p.playlistLoop.end)};
        pattern.rollLoopEnabled=element->getBoolAttribute("rollLoopEnabled",pattern.loop.valid());
        pattern.overviewLoopEnabled=element->getBoolAttribute("overviewLoopEnabled",pattern.overviewLoop.valid());
        for(auto* m:element->getChildWithTagNameIterator("marker"))
            pattern.markers[jlimit(0,end,m->getIntAttribute("t"))]=m->getStringAttribute("name","Marker").substring(0,80);
        p.patterns.push_back(std::move(pattern));
    }
    const int savedRack=root->getIntAttribute("rackPattern",-1);
    if(isPositiveAndBelow(savedRack,int(p.patterns.size()))){p.rackPattern=savedRack;p.patterns[savedRack].racks.clear();}
    if (p.patterns.empty()) return {};
    p.chain.clear();
    if (auto* chain = root->getChildByName("chain")) {
        for (auto* slot : chain->getChildWithTagNameIterator("slot")) {
            if (p.chain.size() == 128) break;
            const auto i = slot->getIntAttribute("p",-1);
            if (i >= 0 && i < (int)p.patterns.size()) p.chain.push_back(i);
        }
    }
    return result;
}

static MidiMessageSequence midiConductor(const Plan& plan) {
    MidiMessageSequence conductor;
    for(size_t i=0;i<plan.spans.size();++i){
        const auto& span=plan.spans[i];
        if(i==0 || plan.spans[i-1].bpm!=span.bpm)
            conductor.addEvent(MidiMessage::tempoMetaEvent(roundToInt(60000000./span.bpm)),span.start);
    }
    for(auto [tick,m]:plan.meters)
        conductor.addEvent(MidiMessage::timeSignatureMetaEvent(m.numerator,m.denominator),tick);
    conductor.addEvent(MidiMessage::endOfTrack(),plan.length);
    return conductor;
}

static std::array<MidiMessageSequence,tracks> midiTracks(const Project& project,const Plan& plan) {
    std::array<MidiMessageSequence,tracks> sequences;
    std::array<int,tracks> channels{};
    for(int i=0;i<project.count;++i){
        const auto sound=project.channels[size_t(i)].sound;
        channels[size_t(i)]=plan.mpe[i]?1:(sound==Sound::drums || sound==Sound::drumRack)?10:1+(i%15)+(i%15>=9);
    }
    for(const auto& e:plan.events)
        if(isPositiveAndBelow(e.track,project.count))sequences[size_t(e.track)].addEvent(e.message(channels[size_t(e.track)]),e.tick);
    return sequences;
}

static void addMidiTrack(MidiFile& midi,MidiMessageSequence& notes,const Track& track,int length) {
    notes.addEvent(MidiMessage::textMetaEvent(3,track.name));
    notes.addEvent(MidiMessage::endOfTrack(),length);
    midi.addTrack(notes);
}

static bool saveMidi(const MidiFile& midi,const File& path) {
    TemporaryFile temp(path);
    {
        FileOutputStream output(temp.getFile());
        if(!output.openedOk() || !midi.writeTo(output,1))return false;
    }
    return temp.overwriteTargetFileWithTemporary();
}

bool writeMidi(const Project& project,const Plan& plan,const File& path) {
    MidiFile midi;midi.setTicksPerQuarterNote(ppq);
    midi.addTrack(midiConductor(plan));
    auto sequences=midiTracks(project,plan);
    for(int i=0;i<project.count;++i)
        if(sequences[size_t(i)].getNumEvents()>0)addMidiTrack(midi,sequences[size_t(i)],project.channels[size_t(i)],plan.length);
    return saveMidi(midi,path);
}

int writeMidiTracks(const Project& project,const Plan& plan,const File& folder,TrackMask mask,
                    const std::function<void(int)>& trackFinished) {
    if(!folder.isDirectory())return 0;
    const auto conductor=midiConductor(plan);
    auto sequences=midiTracks(project,plan);
    int written=0;
    for(int i=0;i<project.count;++i){
        if(!(mask&(TrackMask{1}<<i)))continue;
        const auto& track=project.channels[size_t(i)];
        auto name=File::createLegalFileName(track.name.removeCharacters("\r\n\t"))
                      .trim().trimCharactersAtEnd(". ");
        while(name.getNumBytesAsUTF8()>180)name=name.dropLastCharacters(1);
        const auto device=name.upToFirstOccurrenceOf(".",false,false).trimEnd().toUpperCase();
        const bool serial=(device.startsWith("COM") || device.startsWith("LPT")) &&
                          device.length()==4 && String("0123456789¹²³").containsChar(device[3]);
        if(serial || StringArray{"CON","PRN","AUX","NUL","CONIN$","CONOUT$"}.contains(device))name="_"+name;
        if(name.isEmpty())name="Track "+String(i+1);
        const auto target=folder.getNonexistentChildFile(name,".mid",true);
        MidiFile midi;midi.setTicksPerQuarterNote(ppq);midi.addTrack(conductor);
        addMidiTrack(midi,sequences[size_t(i)],track,plan.length);
        if(saveMidi(midi,target))++written;
        if(trackFinished)trackFinished(i);
    }
    return written;
}

Project demoProject() {
    Project p; p.count=5; p.channels[0].name="Keys"; p.channels[0].sound=Sound::piano; p.channels[1].name="Synth"; p.channels[1].sound=Sound::synth; p.channels[1].sampleLane=false; p.patterns[0].tonic=9;p.patterns[0].mode=1;
    p.patterns[0].name = "First light"; p.patterns[0].bars = 4;
    p.root = 9; p.scale = 1; p.bpm = 112;
    Random random(29);
    p.patterns[0].lanes[0] = generateNotes(4,p.root,p.scale,0,true,random);
    p.patterns[0].lanes[1] = generateNotes(4,p.root,p.scale,0,false,random);
    for (int bar = 0; bar < 4; ++bar) {
        const auto at = bar * barTicks;
        const int bass = (std::array<int,4>{45,43,41,40})[size_t(bar)];
        p.patterns[0].lanes[2].push_back({at,140,bass,88});
        p.patterns[0].lanes[2].push_back({at+192,140,bass,79});
        for (int step = 0; step < 8; ++step) {
            auto& drums = p.patterns[0].lanes[3];
            drums.push_back({at+step*48,22,42,step%2 ? 48 : 69});
            if (step==0 || step==4) drums.push_back({at+step*48,24,36,104});
            if (step==2 || step==6) drums.push_back({at+step*48,24,38,88});
        }
    }
    auto second = p.patterns[0]; second.name = "Afterglow";
    second.lanes[1] = generateNotes(4,p.root,p.scale,5,false,random);
    p.patterns.push_back(std::move(second));
    p.chain = {0,1};
    p.channels[0].mix.fx[verb] = true; p.channels[0].mix.reverbWet = 14;
    p.channels[1].mix.gain = -14; p.channels[1].mix.fx[echo] = true;
    p.channels[2].mix.gain = -10;
    return p;
}
}
