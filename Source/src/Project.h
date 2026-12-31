#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <map>
#include <vector>
#include <memory>
#include <tuple>

namespace pp {
using namespace juce;
constexpr int maxPatternBars=128;
constexpr int tracks = 60, maxSends=4, ppq = 96, barTicks = ppq * 4;
using TrackMask=uint64_t;
constexpr size_t maxSampleBytes = 96 * 1024 * 1024;
constexpr int notePitchRange=4800, maxNotePitchPoints=64;
struct PitchPoint {
    int offset=0,cents=0;
    bool operator==(const PitchPoint&) const=default;
};
struct Note {
    int tick = 0, length = ppq / 2, key = 60, velocity = 96;
    bool muted = false;
    int releaseVelocity = 0;
    std::vector<PitchPoint> pitchCurve;
    bool operator==(const Note&) const = default;
};
using Notes = std::vector<Note>;
inline int notePitchAt(const Note& note,int offset) {
    auto next=std::upper_bound(note.pitchCurve.begin(),note.pitchCurve.end(),offset,
        [](int at,const PitchPoint& p){return at<p.offset;});
    const PitchPoint before=next==note.pitchCurve.begin()?PitchPoint{}:*std::prev(next);
    if(next==note.pitchCurve.end() || before.offset==offset)return before.cents;
    return before.cents+roundToInt((next->cents-before.cents)*double(offset-before.offset)/(next->offset-before.offset));
}
inline Note sliceNote(Note note,int start,int end) {
    if(!note.pitchCurve.empty()){
        const int first=start-note.tick,last=end-note.tick-1;
        const int opening=notePitchAt(note,first),closing=notePitchAt(note,last);
        std::erase_if(note.pitchCurve,[&](auto p){return p.offset<first || p.offset>last;});
        for(auto& point:note.pitchCurve)point.offset-=first;
        if(first>0 && (note.pitchCurve.empty() || note.pitchCurve.front().offset>0))
            note.pitchCurve.insert(note.pitchCurve.begin(),{0,opening});
        if(last<note.length-1 && last>first && (note.pitchCurve.empty() || note.pitchCurve.back().offset<last-first)
            && note.pitchCurve.size()<maxNotePitchPoints)
            note.pitchCurve.push_back({last-first,closing});
    }
    note.tick=start;note.length=end-start;
    return note;
}
#include "Sample.h"
enum class Sound { piano, synth, bass, drums, sample, plug, empty, supersaw, drumRack };
enum Effect { comp, equalizer, echo, verb, limit, fxCount };
inline bool isPocketSynth(Sound type) {return (type>=Sound::piano && type<=Sound::bass) || type==Sound::supersaw;}
struct SynthPatch {
    float attack=5,release=67,tone=100;
    bool operator==(const SynthPatch&) const=default;
};
struct EQBand { float freq, gain, q; bool operator==(const EQBand&) const=default; };
struct Mix {
    bool operator==(const Mix&) const=default;
    float gain = -6, pan = 0, width = 100, threshold = -18, ratio = 3;
    float time = 280, feedback = 28, delayWet = 20, room = 43, reverbWet = 22, ceiling = -1;
    std::array<bool, fxCount> fx {}, presentFx {};
    bool hasEffect(int index) const {return fx[size_t(index)] || presentFx[size_t(index)];}
    std::array<int,fxCount> order{equalizer,comp,echo,verb,limit};
    std::array<String,fxCount> names;
    std::array<EQBand, 8> eq {{{63,0,.8f},{125,0,.9f},{250,0,1},{500,0,1},
                                {1000,0,1},{2000,0,1},{4000,0,1},{8000,0,.8f}}};
};
inline constexpr int maxExternalEffects=8;
struct ExternalEffect {
    PluginDescription description;
    MemoryBlock state;
    bool bypassed=false;
    String automationId;
    String name;
};
inline bool isAudioEffect(const PluginDescription& description) {
    if(description.isInstrument)return false;
    if(description.numInputChannels>0 && description.numOutputChannels>0)return true;
    // VST3 bundle metadata may omit bus counts until instantiation.
    return description.numInputChannels==0 && description.numOutputChannels==0
        && StringArray::fromTokens(description.category,"|","").contains("Fx",true);
}
struct Track {
    std::vector<int> generators;
    bool sampleLane=false, recordLane=false, recordAudio=false, locked=false;
    bool outputEnabled=true, deactivated=false;
    String memo;
    uint32 tint=0;
    String name;
    Sound sound = Sound::piano;
    Mix mix;
    bool mute = false, solo = false, gate = false;
    std::shared_ptr<Sample> sample;
    std::map<int,std::shared_ptr<Sample>> drumPads;
    PluginDescription plugin;
    MemoryBlock state;
    std::vector<ExternalEffect> externalEffects;
    std::vector<int> insertOrder;
    String instrumentAutomationId, midiInputId;
    bool instrumentBypassed=false;
    bool midiMonitor=true, audioMonitor=false;
    int group=0, rowHeight=48;
    bool compact=false;
    std::array<float,maxSends> sends{};
    SynthPatch synth;
};
inline void copyRack(Track& to,const Track& from){
    to.sound=from.sound;to.sampleLane=from.sampleLane;to.sample=from.sample;
    to.drumPads=from.drumPads;to.gate=from.gate;to.synth=from.synth;to.mix=from.mix;
    to.plugin=from.plugin;to.state=from.state;to.externalEffects=from.externalEffects;to.insertOrder=from.insertOrder;
    to.instrumentAutomationId=from.instrumentAutomationId;to.instrumentBypassed=from.instrumentBypassed;
    to.sends=from.sends;to.generators=from.generators;
}
inline void swapRack(Track& a,Track& b){
    using std::swap;
    swap(a.sound,b.sound);swap(a.sampleLane,b.sampleLane);swap(a.sample,b.sample);
    swap(a.drumPads,b.drumPads);swap(a.gate,b.gate);swap(a.synth,b.synth);swap(a.mix,b.mix);
    swap(a.plugin,b.plugin);swap(a.state,b.state);swap(a.externalEffects,b.externalEffects);swap(a.insertOrder,b.insertOrder);
    swap(a.instrumentAutomationId,b.instrumentAutomationId);swap(a.instrumentBypassed,b.instrumentBypassed);
    swap(a.sends,b.sends);swap(a.generators,b.generators);
}
inline bool sameHostedPlugins(const Track& a,const Track& b){
    if((a.sound==Sound::plug)!=(b.sound==Sound::plug))return false;
    if(a.sound==Sound::plug && (a.plugin.createIdentifierString()!=b.plugin.createIdentifierString() ||
       a.instrumentAutomationId!=b.instrumentAutomationId || a.state!=b.state))return false;
    if(a.externalEffects.size()!=b.externalEffects.size())return false;
    for(size_t i=0;i<a.externalEffects.size();++i){
        const auto& x=a.externalEffects[i];const auto& y=b.externalEffects[i];
        if(x.description.createIdentifierString()!=y.description.createIdentifierString() ||
           x.automationId!=y.automationId || x.state!=y.state)return false;
    }
    return true;
}
inline bool sameRack(const Track& a,const Track& b){
    const auto sameSample=[](const auto& x,const auto& y){
        return x==y || (x && y && x->edit==y->edit && x->source==y->source);
    };
    if(a.sound!=b.sound || !sameSample(a.sample,b.sample) || a.drumPads.size()!=b.drumPads.size() || a.gate!=b.gate ||
       a.synth!=b.synth || a.mix!=b.mix || a.sends!=b.sends || a.generators!=b.generators ||
       a.instrumentBypassed!=b.instrumentBypassed || a.instrumentAutomationId!=b.instrumentAutomationId ||
       a.plugin.createIdentifierString()!=b.plugin.createIdentifierString() || a.state!=b.state ||
       a.insertOrder!=b.insertOrder || a.externalEffects.size()!=b.externalEffects.size())return false;
    for(const auto& [key,asset]:a.drumPads){
        const auto it=b.drumPads.find(key);
        if(it==b.drumPads.end() || !sameSample(asset,it->second))return false;
    }
    for(size_t i=0;i<a.externalEffects.size();++i){
        const auto& x=a.externalEffects[i];const auto& y=b.externalEffects[i];
        if(x.description.createIdentifierString()!=y.description.createIdentifierString() ||
           x.automationId!=y.automationId || x.state!=y.state || x.bypassed!=y.bypassed)return false;
    }
    return true;
}
inline std::vector<int> orderedInserts(const Track& track) {
    std::vector<int> result;
    result.reserve(fxCount+track.externalEffects.size());
    const auto add=[&](int id){
        const bool exists=id>=0 && (id<fxCount?track.mix.hasEffect(id):isPositiveAndBelow(id-fxCount,int(track.externalEffects.size())));
        if(exists && std::find(result.begin(),result.end(),id)==result.end())result.push_back(id);
    };
    for(int id:track.insertOrder)add(id);
    for(int index=0;index<int(track.externalEffects.size());++index)add(fxCount+index);
    for(int id:track.mix.order)add(id);
    return result;
}
inline bool hasAutomationPlugin(const Track& track,const String& id) {
    return id.isNotEmpty() && ((track.sound==Sound::plug && track.instrumentAutomationId==id)
        || std::any_of(track.externalEffects.begin(),track.externalEffects.end(),
                        [&](const auto& fx){return fx.automationId==id;}));
}
struct TrackGroup {
    int id=0;
    String name;
    bool collapsed=false;
    int parent=0;
    Mix mix{0.f};
    bool mute=false,solo=false;
};
struct ReturnChannel {
    String name;
    Mix mix;
    bool mute=false;
};
inline ReturnChannel makeReturn(int index) {
    ReturnChannel result;
    result.mix.gain=0;
    if(index==0){
        result.name="A  Reverb";
        result.mix.fx[verb]=true;
        result.mix.reverbWet=100;
    }else if(index==1){
        result.name="B  Delay";
        result.mix.fx[echo]=true;
        result.mix.delayWet=100;
    }else result.name=String::charToString(juce_wchar('A'+index))+"  Send";
    return result;
}

enum class EnvelopeShape { hold, linear, smooth, easeIn, easeOut, spline };
struct EnvelopeSegment {
    EnvelopeShape shape=EnvelopeShape::hold;
    int bend=0; // A signed percentage. Positive bend favours the end value.
    EnvelopeSegment()=default;
    EnvelopeSegment(EnvelopeShape profile,int amount=0) : shape(profile),bend(amount) {}
    bool operator==(const EnvelopeSegment&) const=default;
};
using PointShapes=std::map<int,EnvelopeSegment>;
inline constexpr int envelopeValueMax=16383;
inline constexpr size_t maxAutomationPoints=8000,maxPluginCurves=128;

struct FxParameterKey {
    String plugin, parameter;
    bool operator==(const FxParameterKey&) const=default;
    bool operator<(const FxParameterKey& b) const {
        return std::tie(plugin,parameter)<std::tie(b.plugin,b.parameter);
    }
};
struct EnvelopeTarget {
    int builtin=0; // 0 velocity, 1 pitch, 2 pan, 3 gain, 4 plug-in, 5 release velocity.
    FxParameterKey fx;
    bool operator==(const EnvelopeTarget&) const=default;
    bool operator<(const EnvelopeTarget& other) const {
        return std::tie(builtin,fx)<std::tie(other.builtin,other.fx);
    }
};
struct EnvelopeView {
    const std::map<int,int>& points;
    const PointShapes& shapes;
    bool enabled=true;
};
struct AutomationCurve {
    std::map<int,int> points;
    PointShapes shapes;
    bool enabled=true;
    EnvelopeView view() const {return {points,shapes,enabled};}
    bool operator==(const AutomationCurve&) const=default;
};
struct ParameterIdea {
    EnvelopeTarget target;
    String name;
    AutomationCurve curve;
};
inline constexpr size_t maxParameterIdeas=32;

struct ParameterTakeBank {
    int selected=0;
    // The active curve lives in the ordinary playback envelope.
    std::vector<AutomationCurve> takes{1};
    std::vector<String> names{String{}};

    String nameAt(int index) const {
        if(isPositiveAndBelow(index,int(names.size())) && names[size_t(index)].isNotEmpty())return names[size_t(index)];
        return "Take "+String(index+1);
    }
};

struct TakeAutomation {
    std::array<PointShapes,3> shapes;
    std::map<FxParameterKey,AutomationCurve> fx;
    std::array<bool,3> disabled{};
    std::vector<ParameterIdea> ideas;
    std::map<EnvelopeTarget,ParameterTakeBank> parameterTakes;
    bool empty() const {
        return parameterTakes.empty() && ideas.empty() && fx.empty() && std::none_of(disabled.begin(),disabled.end(),[](bool off){return off;})
            && std::all_of(shapes.begin(),shapes.end(),[](const auto& s){return s.empty();});
    }
};
inline EnvelopeSegment pointSegment(const PointShapes& shapes,int tick) {
    const auto it=shapes.find(tick);
    return it==shapes.end()?EnvelopeSegment{}:it->second;
}
inline EnvelopeShape pointShape(const PointShapes& shapes,int tick) {return pointSegment(shapes,tick).shape;}
inline void setSegment(PointShapes& shapes,int tick,EnvelopeSegment segment) {
    if(segment.shape==EnvelopeShape::hold)shapes.erase(tick);
    else shapes[tick]=segment;
}
inline double envelopeValue(const std::map<int,int>& points,const PointShapes& shapes,double tick,double fallback) {
    const auto next=points.upper_bound(int(std::floor(tick+1.e-8)));
    if(next==points.begin())return fallback;
    const auto previous=std::prev(next);
    const auto v0=previous->second;
    if(next==points.end())return v0;
    const auto segment=pointSegment(shapes,previous->first);
    if(segment.shape==EnvelopeShape::hold)return v0;
    const auto v1=next->second;
    const auto duration=next->first-previous->first;
    double fraction=jlimit(0.,1.,(tick-previous->first)/duration);
    if(segment.bend!=0){
        const double strength=1.+4.*std::abs(segment.bend)/100.;
        return v0+(v1-v0)*(segment.bend>0?1.-std::pow(1.-fraction,strength):std::pow(fraction,strength));
    }
    if(segment.shape==EnvelopeShape::spline){
        // A monotone cubic stays within the values on either side of the segment.
        const auto slope=[](auto a,auto b){return double(b->second-a->second)/(b->first-a->first);};
        const auto tangent=[](double a,double b){return a*b>0.?2.*a*b/(a+b):0.;};
        const double secant=slope(previous,next);
        const auto after=std::next(next);
        const double m0=previous==points.begin()?secant:tangent(slope(std::prev(previous),previous),secant);
        const double m1=after==points.end()?secant:tangent(secant,slope(next,after));
        const double u2=fraction*fraction,u3=u2*fraction;
        return jlimit(double(std::min(v0,v1)),double(std::max(v0,v1)),
                       (2.*u3-3.*u2+1.)*v0+(u3-2.*u2+fraction)*duration*m0
                      +(-2.*u3+3.*u2)*v1+(u3-u2)*duration*m1);
    }
    if(segment.shape==EnvelopeShape::smooth)fraction=fraction*fraction*(3.-2.*fraction);
    else if(segment.shape==EnvelopeShape::easeIn)fraction*=fraction;
    else if(segment.shape==EnvelopeShape::easeOut)fraction=1.-(1.-fraction)*(1.-fraction);
    return v0+fraction*(v1-v0);
}
inline bool insertValuePoint(AutomationCurve& curve,int tick,int fallback) {
    if(curve.points.size()>=maxAutomationPoints || curve.points.contains(tick))return false;
    const auto next=curve.points.upper_bound(tick);
    const auto segment=next!=curve.points.begin() && next!=curve.points.end()
        ?pointSegment(curve.shapes,std::prev(next)->first):EnvelopeSegment{};
    const int value=jlimit(0,envelopeValueMax,roundToInt(envelopeValue(curve.points,curve.shapes,tick,fallback)));
    curve.points.emplace_hint(next,tick,value);
    setSegment(curve.shapes,tick,segment);
    return true;
}
struct Take {
    String name;
    Notes notes;
    std::map<int,int> bends,pan,gain;
    TakeAutomation automation;
};
struct LaneTakes {
    String name="Idea 1";
    std::vector<Take> alternatives;
    int selected=0;
};
struct LoopRegion {
    int start=0,end=0;
    bool valid() const {return end>start;}
    bool operator==(const LoopRegion&)const=default;
};
struct Meter {
    int numerator=4, denominator=4;
    constexpr int beat() const { return ppq*4/denominator; }
    constexpr int measure() const { return numerator*beat(); }
    bool operator==(const Meter&) const = default;
};
struct MusicalScale {
    int tonic=0, mode=0;
    bool operator==(const MusicalScale&) const = default;
};
struct LaneTimeline {
    std::map<int,String> markers;
    std::map<int,Meter> meters;
    std::map<int,MusicalScale> scales;
    bool empty() const { return markers.empty() && meters.empty() && scales.empty(); }
    bool operator==(const LaneTimeline&) const = default;
};
struct Pattern {
    String name; int bars = 2;
    std::array<Notes, tracks> lanes;
    int tonic=0, mode=0, numerator=4, denominator=4;
    Meter meter() const { return {numerator,denominator}; }
    int measure() const { return meter().measure(); }
    double bpm=0;
    bool deactivated=false;
    std::map<int,Meter> timeSignatures;
    std::map<int,MusicalScale> scaleChanges;
    double tempo(double fallback) const {return bpm>0?bpm:fallback;}
    int barTick(int bar) const {
        int ticks=0,origin=0;
        auto current=meter();
        for(auto [at,next]:timeSignatures){
            if(at>=bar)break;
            ticks+=(at-origin)*current.measure();origin=at;current=next;
        }
        return ticks+(bar-origin)*current.measure();
    }
    int length() const {return barTick(bars);}
    int barAt(int tick) const {
        int lo=0,hi=bars;
        while(lo+1<hi){const int mid=(lo+hi)/2;if(barTick(mid)<=tick)lo=mid;else hi=mid;}
        return lo;
    }
    Meter meterForBar(int bar) const {
        const auto next=timeSignatures.upper_bound(bar);
        return next==timeSignatures.begin()?meter():std::prev(next)->second;
    }
    std::map<int,Meter> meterChanges(int lane) const {
        std::map<int,Meter> changes;
        for(auto [bar,m]:timeSignatures)if(bar<bars)changes[barTick(bar)]=m;
        if(lane>=0)for(auto [tick,m]:editorTimelines[size_t(lane)].meters)changes[tick]=m;
        return changes;
    }
    std::array<std::map<int,int>, tracks> bends,pans,gains;
    std::array<LaneTakes,tracks> takes;
    std::array<TakeAutomation,tracks> automation;
    std::array<std::shared_ptr<Sample>,tracks> recordings, frozenAudio;
    static constexpr size_t maxAudioTakes=16;
    std::array<std::vector<std::shared_ptr<Sample>>,tracks> audioTakes;
    LoopRegion loop, overviewLoop;
    bool rollLoopEnabled=false,overviewLoopEnabled=false;
    std::array<LaneTimeline,tracks> editorTimelines;
    std::map<int,Track> racks;
    std::pair<int,Meter> meterAt(int lane,int tick) const {
        int origin=0;
        auto current=meter();
        const auto bar=timeSignatures.upper_bound(barAt(tick));
        if(bar!=timeSignatures.begin()){const auto [b,m]=*std::prev(bar);origin=barTick(b);current=m;}
        const auto& local=editorTimelines[size_t(lane)].meters;
        const auto at=local.upper_bound(tick);
        if(at!=local.begin() && std::prev(at)->first>=origin){origin=std::prev(at)->first;current=std::prev(at)->second;}
        return {origin,current};
    }
    MusicalScale scaleAt(int lane,int tick,MusicalScale fallback) const {
        const auto& scales=editorTimelines[size_t(lane)].scales;
        const auto next=scales.upper_bound(tick);
        const auto global=scaleChanges.upper_bound(tick);
        if(global!=scaleChanges.begin()){
            const auto latest=std::prev(global);
            if(next==scales.begin() || latest->first>std::prev(next)->first)return latest->second;
        }
        return next==scales.begin()?fallback:std::prev(next)->second;
    }
    std::map<int,String> markers;
    uint32 tint=0;
    std::array<uint32,tracks> clipTints{};
    Take currentTake(int lane) const;
    std::map<int,int>& envelope(int lane,int parameter) {return parameter==2?pans[lane]:parameter==3?gains[lane]:bends[lane];}
    const std::map<int,int>& envelope(int lane,int parameter) const {return parameter==2?pans[lane]:parameter==3?gains[lane]:bends[lane];}
    EnvelopeView viewEnvelope(int lane,const EnvelopeTarget& target) const {
        static const AutomationCurve blank;
        const auto& set=automation[size_t(lane)];
        if(target.builtin==4){
            const auto it=set.fx.find(target.fx);
            return it!=set.fx.end()?it->second.view():blank.view();
        }
        if(target.builtin<1 || target.builtin>3)return blank.view();
        const auto index=size_t(target.builtin-1);
        return {envelope(lane,target.builtin),set.shapes[index],!set.disabled[index]};
    }
    AutomationCurve envelopeSnapshot(int lane,const EnvelopeTarget& target) const {
        const auto curve=viewEnvelope(lane,target);
        return {curve.points,curve.shapes,curve.enabled};
    }
    bool setEnvelope(int lane,const EnvelopeTarget& target,AutomationCurve data) {
        auto& set=automation[size_t(lane)];
        if(target.builtin==4){
            if(data.points.empty()){set.fx.erase(target.fx);return true;}
            if(set.fx.size()>=maxPluginCurves && !set.fx.contains(target.fx))return false;
            set.fx[target.fx]=std::move(data);
        }else if(target.builtin>=1 && target.builtin<=3){
            envelope(lane,target.builtin)=std::move(data.points);
            set.shapes[size_t(target.builtin-1)]=std::move(data.shapes);
            set.disabled[size_t(target.builtin-1)]=!data.enabled;
        }
        return true;
    }
    bool selectParameterTake(int lane,const EnvelopeTarget& target,int index) {
        auto& banks=automation[size_t(lane)].parameterTakes;
        const auto found=banks.find(target);
        if(found==banks.end())return false;
        auto& bank=found->second;
        if(!isPositiveAndBelow(index,int(bank.takes.size())) || index==bank.selected)return false;
        auto outgoing=envelopeSnapshot(lane,target);
        if(!setEnvelope(lane,target,bank.takes[size_t(index)]))return false;
        bank.takes[size_t(bank.selected)]=std::move(outgoing);
        bank.takes[size_t(index)]={};
        bank.selected=index;
        return true;
    }
    bool addParameterTake(int lane,const EnvelopeTarget& target,String name,bool copy) {
        auto& banks=automation[size_t(lane)].parameterTakes;
        if(banks.size()>=maxPluginCurves && !banks.contains(target))return false;
        auto& bank=banks[target];
        if(bank.takes.size()>=maxParameterIdeas)return false;
        bank.takes.push_back(copy?envelopeSnapshot(lane,target):AutomationCurve{});
        bank.names.push_back(std::move(name));
        if(selectParameterTake(lane,target,int(bank.takes.size())-1))return true;
        bank.takes.pop_back();bank.names.pop_back();
        return false;
    }
    bool deleteParameterTake(int lane,const EnvelopeTarget& target) {
        auto& banks=automation[size_t(lane)].parameterTakes;
        const auto found=banks.find(target);
        if(found==banks.end() || found->second.takes.size()<2)return false;
        auto& bank=found->second;
        const int removed=bank.selected;
        const int next=removed==0?1:removed-1;
        if(!selectParameterTake(lane,target,next))return false;
        bank.takes.erase(bank.takes.begin()+removed);
        bank.names.erase(bank.names.begin()+removed);
        if(bank.selected>removed)--bank.selected;
        return true;
    }
    bool switchTake(int lane,int index);
    bool addTake(int lane,bool copy);
    bool eraseTake(int lane);

};
struct Project {
    Project();
    int count=2;
    double bpm = 120;
    int root = 0, scale = 0, genre = 0;
    std::array<Track, tracks> channels;
    std::vector<Pattern> patterns;
    std::vector<TrackGroup> groups;
    std::vector<ReturnChannel> returns{makeReturn(0),makeReturn(1)};
    std::vector<int> chain;
    Mix master;
    LoopRegion playlistLoop;
    int rackPattern=-1;
    static const Track& emptyRack(){
        static const Track empty=[] {Track t;t.sound=Sound::empty;return t;}();
        return empty;
    }
    const Track& rackAt(int pattern,int lane) const {
        if(rackPattern<0 || pattern==rackPattern)return channels[size_t(lane)];
        return storedRack(pattern,lane);
    }
    const Track& storedRack(int pattern,int lane) const {
        const auto& racks=patterns[size_t(pattern)].racks;
        const auto it=racks.find(lane);
        return it==racks.end()?emptyRack():it->second;
    }
    void enablePatternRacks(int active){
        if(rackPattern>=0)return;
        rackPattern=active;
        for(int p=0;p<int(patterns.size());++p)if(p!=active)
            for(int lane=0;lane<count;++lane)copyRack(patterns[p].racks[lane],channels[lane]);
    }
    void activatePatternRack(int active){
        if(rackPattern==active)return;
        if(rackPattern>=0){
            for(int lane=0;lane<count;++lane){
                Track& outgoing=patterns[rackPattern].racks[lane];
                swapRack(outgoing,channels[lane]);
            }
        }
        auto& incoming=patterns[active].racks;
        for(int lane=0;lane<count;++lane){
            if(auto it=incoming.find(lane);it!=incoming.end())swapRack(channels[lane],it->second);
            else{
                Track empty;empty.sound=Sound::empty;
                swapRack(channels[lane],empty);
            }
        }
        patterns[active].racks.clear();
        rackPattern=active;
    }
    bool chainRackCompatible() const {
        if(rackPattern<0)return true;
        for(int p:chain)if(!patterns[p].deactivated)
            for(int lane=0;lane<count;++lane)
                if(!patterns[p].frozenAudio[lane] && (!patterns[p].lanes[lane].empty() || patterns[p].recordings[lane]) &&
                   !sameRack(channels[lane],rackAt(p,lane)))return false;
        return true;
    }
    TrackGroup* groupById(int id) {
        return const_cast<TrackGroup*>(std::as_const(*this).groupById(id));
    }
    const TrackGroup* groupById(int id) const {
        if(id<=0)return nullptr;
        const auto it=std::find_if(groups.begin(),groups.end(),[id](const auto& g){return id==g.id;});
        return it==groups.end()?nullptr:&*it;
    }
    bool insideGroup(int group,int ancestor) const {
        for(size_t depth=0;group>0 && depth<groups.size();++depth){
            if(group==ancestor)return true;
            const auto* found=groupById(group);
            group=found?found->parent:0;
        }
        return false;
    }
    TrackMask groupMembers(int group) const {
        TrackMask mask=0;
        for(int i=0;i<count;++i)if(insideGroup(channels[size_t(i)].group,group))mask|=TrackMask{1}<<i;
        return mask;
    }
};
struct Event {
    int tick, track, pitch, velocity; bool on; int bend=-1;
    int channel=1,controller=-1;
    bool operator==(const Event&) const = default;
    MidiMessage message(int regularChannel=1) const {
        const int output=channel==1?regularChannel:channel;
        if(controller>=0)return MidiMessage::controllerEvent(output,controller,velocity);
        if(bend>=0)return MidiMessage::pitchWheel(output,bend);
        return on?MidiMessage::noteOn(output,pitch,uint8(velocity)):MidiMessage::noteOff(output,pitch,uint8(velocity));
    }
};
struct HeldMidi {
    std::array<std::array<uint8,128>,16> velocity{};
    std::array<int,16> bend;
    HeldMidi() {bend.fill(8192);}
    void apply(const Event& e) {
        if(e.controller>=0)return;
        if(e.bend>=0)bend[size_t(e.channel-1)]=e.bend;
        else velocity[size_t(e.channel-1)][size_t(e.pitch)]=e.on?uint8(e.velocity):0;
    }
};
struct Span { int pattern, start, length; int num=4,den=4; double bpm=120,seconds=0; };
struct ClipEvent { int start,end,track; std::shared_ptr<Sample> audio; bool frozen; };
struct ControlCurve {
    int start,end,track;
    std::map<int,int> pan,gain;
    PointShapes panShapes,gainShapes;
    std::map<FxParameterKey,AutomationCurve> fx;
};
struct Plan {
    std::vector<ControlCurve> controls;
    std::vector<ClipEvent> clips;
    std::vector<Event> events;
    std::vector<Span> spans;
    std::map<int,Meter> meters;
    std::array<bool,tracks> mpe{};
    int length = 0;
    void updateTimes() {
        double next=0;
        for(auto& span:spans){span.seconds=next;next+=span.length*60./(span.bpm*ppq);}
    }
    double secondsAt(double tick) const {
        const auto it=std::upper_bound(spans.begin(),spans.end(),tick,[](double t,const Span& s){return t<s.start;});
        if(spans.empty())return tick*.5/ppq;
        const auto& s=it==spans.begin()?spans.front():*std::prev(it);
        return s.seconds+(tick-s.start)*60./(s.bpm*ppq);
    }
    double tickAt(double seconds) const {
        const auto it=std::upper_bound(spans.begin(),spans.end(),seconds,[](double t,const Span& s){return t<s.seconds;});
        if(spans.empty())return seconds*2*ppq;
        const auto& s=it==spans.begin()?spans.front():*std::prev(it);
        return s.start+(seconds-s.seconds)*s.bpm*ppq/60.;
    }
};
Plan makePlan(const Project&, int pattern, bool song,bool renderFrozen=true);
const StringArray& pitchNames();
const StringArray& scaleNames();
const StringArray& genres();
String noteName(int);
bool inScale(int pitch, int root, int scale);
Notes generateNotes(int bars, int root, int scale, int genre, bool chords, Random&);
void randomiseNoteVelocity(Notes&,Random&);
std::shared_ptr<Sample> decodeSample(InputStream&, const String& name);
bool writeProject(const Project&, const File&);
std::unique_ptr<Project> readProject(const File&, String& warnings);
bool writeMidi(const Project&, const Plan&, const File&);
int writeMidiTracks(const Project&,const Plan&,const File&,TrackMask,const std::function<void(int)>& trackFinished={});
Project demoProject();
}
