#include "Engine.h"
#include "Timing.h"
#include <algorithm>
#include <cmath>

namespace pp {
namespace {
constexpr double twoPi = MathConstants<double>::twoPi;
constexpr int exportBlock = 512;
constexpr double exportRate = 48000.;
constexpr float silence = .00001f;

class Effects {
public:
    void prepare(double rate, int block) {
        sampleRate = rate;
        compDsp.prepare({rate, (uint32)block, 2});
        compDsp.setAttack(12); compDsp.setRelease(105);
        roomFx.setSampleRate(rate);
        update(mix,true);
        reset();
    }
    void reset() {
        if(ring.getNumSamples()>0)ring.clear();
        write = 0; compDsp.reset(); roomFx.reset(); limiterGain = 1;
        for (auto& band : filters) for (auto& f : band) f.reset();
    }
    void update(const Mix& next,bool force=false) {
        if(!force && next==mix)return;
        const auto before = mix;
        mix = next;
        compDsp.setThreshold(mix.threshold); compDsp.setRatio(mix.ratio);
        Reverb::Parameters params;
        params.roomSize = mix.room * .01f; params.damping = .52f;
        params.wetLevel = mix.reverbWet * .01f; params.dryLevel = 1 - params.wetLevel;
        params.width = .83f;
        roomFx.setParameters(params);
        for (size_t i = 0; i < filters.size(); ++i) {
            const auto& b = mix.eq[i];
            auto coefficients = dsp::IIR::ArrayCoefficients<float>::makePeakFilter(sampleRate,
                std::min(b.freq, (float)(sampleRate * .46)), b.q, Decibels::decibelsToGain(b.gain));
            for (auto& f : filters[i]) *f.coefficients = coefficients;
        }
        const int delayFrames=mix.fx[echo]?int(sampleRate*1.55)+2:0;
        if(ring.getNumSamples()!=delayFrames){
            ring.setSize(delayFrames>0?2:0,delayFrames);
            ring.clear();write=0;
        }
        if (before.fx[verb] && !mix.fx[verb]) roomFx.reset();
        if (before.fx[limit] && !mix.fx[limit]) limiterGain = 1;
    }
    void applyFader(AudioBuffer<float>& b,int count) const noexcept {
        auto* l = b.getWritePointer(0);
        auto* r = b.getWritePointer(1);
        const float gain = Decibels::decibelsToGain(mix.gain);
        const float gl = gain * (1 - std::max(0.f, mix.pan * .01f));
        const float gr = gain * (1 + std::min(0.f, mix.pan * .01f));
        const float width = mix.width * .01f;
        for (int n = 0; n < count; ++n) {
            const auto mid = (l[n] + r[n]) * .5f, side = (l[n] - r[n]) * .5f * width;
            auto left = (mid + side) * gl, right = (mid - side) * gr;
            l[n] = std::isfinite(left) ? left : 0.f;
            r[n] = std::isfinite(right) ? right : 0.f;
        }
    }
    void processStage(int stage,AudioBuffer<float>& b,int count,bool returnBus=false) noexcept {
        if(!mix.fx[size_t(stage)])return;
        auto* l=b.getWritePointer(0);
        auto* r=b.getWritePointer(1);
        if(stage==equalizer) {
            for (size_t i = 0; i < filters.size(); ++i) {
                if (std::abs(mix.eq[i].gain) < .005f) continue;
                auto& pair = filters[i];
                for (int n = 0; n < count; ++n) {
                    l[n] = pair[0].processSample(l[n]); r[n] = pair[1].processSample(r[n]);
                }
                pair[0].snapToZero(); pair[1].snapToZero();
            }
        }
        if(stage==comp) {
            for (int n = 0; n < count; ++n) {
                l[n] = compDsp.processSample(0,l[n]); r[n] = compDsp.processSample(1,r[n]);
            }
        }
        if(stage==echo && ring.getNumSamples() > 2) {
            const int delay = jlimit(1,ring.getNumSamples()-1,(int)(sampleRate * mix.time * .001));
            const float feedback = mix.feedback * .01f, wet = mix.delayWet * .01f;
            auto* dl = ring.getWritePointer(0); auto* dr = ring.getWritePointer(1);
            for (int n = 0; n < count; ++n) {
                const int read = (write - delay + ring.getNumSamples()) % ring.getNumSamples();
                const auto x = dl[read], y = dr[read];
                dl[write] = l[n] + y * feedback; dr[write] = r[n] + x * feedback;
                l[n] = (returnBus?0.f:l[n])+wet*x;
                r[n] = (returnBus?0.f:r[n])+wet*y;
                if (++write == ring.getNumSamples()) write = 0;
            }
        }
        if(stage==verb) roomFx.processStereo(l, r, count);
        if(stage==limit){
            const float ceiling=Decibels::decibelsToGain(mix.ceiling);
            const float recover=float(1.-std::exp(-1./(sampleRate*.08)));
            for(int n=0;n<count;++n){auto& left=l[n];auto& right=r[n];
                const float peak = std::max(std::abs(left),std::abs(right));
                const float need = peak > ceiling ? ceiling / peak : 1.f;
                limiterGain = std::min(need, limiterGain + (1.f - limiterGain) * recover);
                left *= limiterGain; right *= limiterGain;
            }
        }
    }
    void process(AudioBuffer<float>& b,int count,bool returnBus=false) noexcept {
        applyFader(b,count);
        for(int stage:mix.order)processStage(stage,b,count,returnBus);
    }
private:
    double sampleRate = 48000.;
    Mix mix;
    dsp::Compressor<float> compDsp;
    std::array<std::array<dsp::IIR::Filter<float>, 2>,8> filters;
    Reverb roomFx;
    AudioBuffer<float> ring;
    int write = 0;
    float limiterGain = 1;
};

struct Voice {
    std::array<double,7> unison{.13,.49,.72,.0,.21,.86,.57};
    int pitch = -1;
    int channel=1;
    double age = 0, phase = 0, increment = 0, cursor = 0, step = 0;
    float level = 0, velocity = 0, pluck = 1;
    bool released = false, pedalHeld = false, editorPreview = false;
    uint32 seed = 1;
};

thread_local bool rendering=false;

class ParameterWatch final : private AudioProcessorParameter::Listener {
public:
    ParameterWatch(AudioPluginInstance& plugin,const String& automationId,std::atomic<uint32_t>& counter)
        : id(automationId), name(plugin.getName()), serial(counter) {
        const auto& parameters=plugin.getParameters();
        byIndex.resize(size_t(parameters.size()),nullptr);
        for(auto* parameter:parameters) {
            if(!parameter->isAutomatable())continue;
            const int index=parameter->getParameterIndex();
            if(!isPositiveAndBelow(index,int(byIndex.size())))continue;
            String key="#"+String(index);
            if(auto* hosted=dynamic_cast<HostedAudioProcessorParameter*>(parameter))
                if(auto stable=hosted->getParameterID();stable.isNotEmpty())key=std::move(stable);
            auto entry=std::make_unique<Entry>();
            entry->parameter=parameter;
            entry->id=key;
            entry->name=parameter->getName(100);
            entry->steps=entry->name.containsIgnoreCase("bypass")?2:parameter->isDiscrete()?parameter->getNumSteps():0;
            auto* stored=entry.get();
            if(!entries.emplace(key,std::move(entry)).second)continue;
            byIndex[size_t(index)]=stored;
            parameter->addListener(this);
        }
        active.reserve(entries.size());
    }
    ~ParameterWatch() override {
        for(auto& [key,e]:entries)e->parameter->removeListener(this);
    }
    void list(std::vector<PluginParameterInfo>& result) const {
        for(auto* e:byIndex)if(e)result.push_back(info(*e));
    }
    uint64_t latest() const {return last.load(std::memory_order_acquire);}
    PluginParameterInfo describe(uint64_t notification) const {
        const auto index=uint32_t(notification);
        auto& entry=*byIndex[size_t(index)];
        auto result=info(entry);
        if(entry.changed.load())result.value=jlimit(0,envelopeValueMax,roundToInt(entry.manual.load()*envelopeValueMax));
        return result;
    }
    AudioProcessorParameter* find(const FxParameterKey& key) const {
        if(key.plugin!=id)return nullptr;
        const auto match=entries.find(key.parameter);
        return match==entries.end()?nullptr:match->second->parameter;
    }
    void advance(const ControlCurve* control,double tick) {
        if(!control && active.empty())return;
        ++segment;
        if(control){
            auto it=control->fx.lower_bound({id,{}});
            for(;it!=control->fx.end() && it->first.plugin==id;++it){
                const auto& curve=it->second;
                if(curve.points.empty() || tick<curve.points.begin()->first)continue;
                const auto found=entries.find(it->first.parameter);
                if(found==entries.end())continue;
                auto& e=*found->second;
                if(e.applied==0){
                    e.baseline=e.parameter->getValue();
                    e.changed.exchange(false);
                    active.push_back(&e);
                }
                e.applied=segment;
                auto value=float(envelopeValue(curve.points,curve.shapes,tick,e.baseline*envelopeValueMax)/envelopeValueMax);
                if(e.steps>1 && e.steps<100000)
                    value=std::round(value*(e.steps-1))/(e.steps-1);
                apply(e,value);
            }
        }
        for(size_t i=0;i<active.size();){
            auto& e=*active[i];
            if(e.applied==segment){++i;continue;}
            const auto value=e.changed.exchange(false)?e.manual.load():e.baseline;
            apply(e,value);
            e.applied=0;
            active[i]=active.back();
            active.pop_back();
        }
    }
    void reset() {advance(nullptr,0.);}
private:
    struct Entry {
        AudioProcessorParameter* parameter=nullptr;
        String id,name;
        int steps=0;
        uint64_t applied=0;
        float baseline=0;
        std::atomic<float> host{-1},manual{0};
        std::atomic<bool> changed{false},gesture{false};
    };
    String id,name;
    std::atomic<uint32_t>& serial;
    std::vector<Entry*> byIndex,active;
    std::map<String,std::unique_ptr<Entry>> entries;
    std::atomic<uint64_t> last{0};
    uint64_t segment=0;
    PluginParameterInfo info(const Entry& entry) const {
        return {{id,entry.id},name,entry.name,jlimit(0,envelopeValueMax,roundToInt(entry.parameter->getValue()*envelopeValueMax)),entry.steps};
    }
    static void apply(Entry& e,float value){
        e.host.store(value);
        if(std::abs(e.parameter->getValue()-value)>1.e-6f)e.parameter->setValue(value);
    }
    void remember(int index) {
        const auto notification=(uint64_t(serial.fetch_add(1)+1)<<32) | uint32_t(index);
        auto lastValue=last.load(std::memory_order_relaxed);
        while(notification>lastValue && !last.compare_exchange_weak(lastValue,notification)) {}
    }
    void parameterValueChanged(int index,float value) override {
        if(rendering || !isPositiveAndBelow(index,int(byIndex.size())))return;
        if(auto* e=byIndex[size_t(index)]){
            if(!e->gesture.load() && std::abs(e->host.load()-value)<1.e-6f)return;
            e->manual.store(value);
            e->changed.store(true);
            remember(index);
        }
    }
    void parameterGestureChanged(int index,bool starting) override {
        if(rendering || !isPositiveAndBelow(index,int(byIndex.size())))return;
        if(auto* e=byIndex[size_t(index)]){
            e->gesture.store(starting);
            if(starting)remember(index);
        }
    }
};

struct AudioInsert {
    std::unique_ptr<AudioPluginInstance> plugin;
    std::unique_ptr<ParameterWatch> watch;
    AudioBuffer<float> audio;
    MidiBuffer midi;
    bool bypassed=false,prepared=false;

    void prepare(double rate,int block,bool offline,AudioPlayHead* playhead) {
        if(!plugin)return;
        release();
        plugin->setPlayHead(playhead);
        plugin->setNonRealtime(offline);
        plugin->setRateAndBufferSizeDetails(rate,block);
        plugin->prepareToPlay(rate,block);
        prepared=true;
        audio.setSize(std::max(plugin->getTotalNumInputChannels(),plugin->getTotalNumOutputChannels()),block);
    }
    void process(AudioBuffer<float>& buffer,int frames) {
        if(!plugin || bypassed)return;
        const int inputs=plugin->getTotalNumInputChannels();
        const int outputs=plugin->getTotalNumOutputChannels();
        audio.setSize(std::max(inputs,outputs),frames,false,false,true);
        if(inputs==1){
            audio.copyFrom(0,0,buffer,0,0,frames);
            audio.addFrom(0,0,buffer,1,0,frames);
            audio.applyGain(0,0,frames,.5f);
        }else{
            for(int c=0;c<2;++c)audio.copyFrom(c,0,buffer,c,0,frames);
        }
        if(outputs>inputs)audio.clear(inputs,0,frames);
        midi.clear();
        plugin->processBlock(audio,midi);
        for(int c=0;c<2;++c)buffer.copyFrom(c,0,audio,std::min(c,outputs-1),0,frames);
    }
    void release() {if(plugin && std::exchange(prepared,false))plugin->releaseResources();}
};

struct Slot {
    Sound sound = Sound::piano;
    bool audible = true, gate = false, panic = false, deactivated=false, instrumentBypassed=false;
    bool midiMonitor=true,audioMonitor=false;
    int64 midiInput=0;
    int auditionFrames=0,previewDuckFrames=0;
    float previewDuckGain=1.f,duckStart=1.f,duckStep=0.f;
    int bus=-1;
    bool mpe=false,clearMpeZone=false;
    std::array<float,maxSends> sends{};
    SynthPatch patch;
    std::shared_ptr<Sample> sample;
    std::map<int,std::shared_ptr<Sample>> drumPads;
    SamplePlayback sampler;
    std::unique_ptr<AudioPluginInstance> plugin;
    std::unique_ptr<ParameterWatch> watch;
    AudioBuffer<float> buffer;
    MidiBuffer events,live,editorNotes;
    Effects fx;
    std::array<AudioInsert,maxExternalEffects> inserts;
    std::vector<int> insertOrder;
    static constexpr int maxCompensation=131072;
    dsp::DelayLine<float,dsp::DelayLineInterpolationTypes::None> compensation{maxCompensation};
    bool delayActive=false;
    std::array<Voice,24> voices;
    double rate = 48000;
    float attack = .01f, fade = .001f, decay = .999f;
    void prepare(double r, int block, bool offline, AudioPlayHead& playhead) {
        rate = r;
        setPatch(patch);
        decay = (float)std::exp(-1. / (r * .62));
        if (plugin) {
            plugin->setPlayHead(&playhead);
            plugin->setNonRealtime(offline);
            plugin->setRateAndBufferSizeDetails(rate,block);
            plugin->prepareToPlay(rate,block);
        }
        buffer.setSize(plugin ? std::max({2,plugin->getTotalNumInputChannels(),plugin->getTotalNumOutputChannels()}) : 2,block);
        events.ensureSize(4096); live.ensureSize(1024);editorNotes.ensureSize(512);
        fx.prepare(rate,block);
        compensation.prepare({rate,(uint32)block,2});
        reset();
    }
    void setPatch(SynthPatch next) {
        patch=next;
        attack=float(1.-std::exp(-1000./(rate*patch.attack)));
        fade=float(std::exp(-1000./(rate*patch.release)));
    }
    void resetAutomation() {
        if(watch)watch->reset();
        for(auto& effect:inserts)if(effect.watch)effect.watch->reset();
    }
    void reset() {
        resetAutomation();
        bendRatio.fill(1.);sustain=false;auditionFrames=previewDuckFrames=0;previewDuckGain=duckStart=1.f;duckStep=0.f;for(auto& v:voices)v={};
        live.clear();events.clear();editorNotes.clear();fx.reset();
        if(delayActive){compensation.reset();delayActive=false;}
        panic=true;
    }
    std::array<double,16> bendRatio{};
    bool sustain=false;
    void note(const MidiMessage& message,bool isEditor=false) {
        if(message.isPitchWheel()){
            const int channel=message.getChannel();
            bendRatio[size_t(channel-1)]=std::exp2((message.getPitchWheelValue()-8192)/8192.*(channel>1 && mpe?48.:2.)/12.);
            return;
        }
        if(message.isSustainPedalOn()){sustain=true;return;}
        if(message.isSustainPedalOff()){
            sustain=false;
            for(auto& voice:voices)if(voice.pedalHeld){voice.released=true;voice.pedalHeld=false;}
            return;
        }
        if(message.isAllSoundOff()){
            for(auto& voice:voices)if(message.getChannel()==1 || voice.channel==message.getChannel())voice={};
            sustain=false;return;
        }
        if (message.isNoteOn()) {
            Voice* next = &voices.front();
            for (auto& v : voices) {
                if (v.pitch < 0) { next = &v; break; }
                if (v.age > next->age) next = &v;
            }
            if(sound==Sound::drumRack && !drumPads.contains(message.getNoteNumber()))return;
            *next = {};
            next->pitch = message.getNoteNumber();
            next->editorPreview=isEditor;
            next->channel=message.getChannel();
            next->velocity = message.getFloatVelocity();
            next->increment = twoPi * MidiMessage::getMidiNoteInHertz(next->pitch) / rate;
            next->seed = 13571u + (uint32)next->pitch * 97u;
            if(sound==Sound::drumRack){
                const auto& asset=*drumPads.at(next->pitch);
                next->step=asset.rate/rate*std::exp2(asset.edit.tune/12.);
            }else if(sample)next->step=sample->rate/rate*sampler.ratio*std::exp2((next->pitch-sample->edit.rootNote)/12.);
        } else if (message.isNoteOff() || message.isAllNotesOff()) {
            for (auto& v : voices) {
                if((message.isAllNotesOff() && (message.getChannel()==1 || v.channel==message.getChannel()))
                    || (message.isNoteOff() && v.editorPreview==isEditor && v.channel==message.getChannel() && v.pitch==message.getNoteNumber())){
                    v.pedalHeld=sustain && !isEditor && !message.isAllNotesOff();
                    if(!v.pedalHeld)v.released=true;
                }
            }
        }
    }
    int latency() const {
        int total=sound==Sound::plug && plugin && !instrumentBypassed?plugin->getLatencySamples():0;
        for(const auto& effect:inserts)if(effect.plugin && !effect.bypassed)
            total+=jlimit(0,maxCompensation,effect.plugin->getLatencySamples());
        return jlimit(0,maxCompensation,total);
    }
    void processMix(int count) {
        bool fader=false;
        for(int id:insertOrder){
            if(id>=fxCount)inserts[size_t(id-fxCount)].process(buffer,count);
            else{
                if(!fader){fx.applyFader(buffer,count);fader=true;}
                fx.processStage(id,buffer,count);
            }
        }
        if(!fader)fx.applyFader(buffer,count);
    }
    void process(int count) {
        buffer.setSize(buffer.getNumChannels(),count,false,false,true);
        buffer.clear();
        if (sound == Sound::plug && plugin && !instrumentBypassed) {
            plugin->processBlock(buffer, events);
            if (plugin->getTotalNumOutputChannels() == 1) buffer.copyFrom(1,0,buffer,0,0,count);
        } else if (sound != Sound::plug && sound!=Sound::empty) {
            int cursor = 0;
            // Apply the transport's initial reset before injecting the preview voice.
            const auto applyEditorNotes=[this]{
                for(const auto event:editorNotes)note(event.getMessage(),true);
                editorNotes.clear();
            };
            for(const auto event:events){
                const auto message=event.getMessage();
                const bool reset=event.samplePosition==0 &&
                    (message.isAllSoundOff() || message.isAllNotesOff() || message.isPitchWheel());
                if(!editorNotes.isEmpty() && !reset)applyEditorNotes();
                run(cursor,event.samplePosition);
                note(message);
                cursor=event.samplePosition;
            }
            if(!editorNotes.isEmpty())applyEditorNotes();
            run(cursor,count);
        }
    }
    void run(int start, int end) noexcept {
        const auto type = sound;
        auto* l = buffer.getWritePointer(0); auto* r = buffer.getWritePointer(1);
        for (auto& v : voices) {
            if (v.pitch < 0) continue;
            const double bend=bendRatio[0]*(v.channel==1?1.:bendRatio[size_t(v.channel-1)]);
            const float tone=patch.tone*.01f;
            const auto pad=type==Sound::drumRack?drumPads.find(v.pitch):drumPads.end();
            const Sample* asset=pad==drumPads.end()?sample.get():pad->second.get();
            const SamplePlayback player=pad==drumPads.end()?sampler:SamplePlayback(*asset);
            const bool gated=type==Sound::sample && gate;
            const bool drum=type==Sound::drumRack && asset;
            const float pan=drum?asset->edit.pan*.01f:0.f;
            const float panL=1.f-std::max(0.f,pan),panR=1.f+std::min(0.f,pan);
            const bool mono=drum && asset->edit.mono;
            const double drumStep=drum?asset->rate/rate*player.ratio:0.;
            for (int i = start; i < end; ++i) {
                float left = 0, right = 0;
                if(type==Sound::sample || type==Sound::drumRack){
                    if (!asset || (type==Sound::drumRack && pad==drumPads.end()) || player.length<=0) {v.pitch=-1;break;}
                    if (v.cursor>=player.length) {
                        if(!player.loop || type==Sound::drumRack){v.pitch=-1;break;}
                        v.cursor=player.wrap(v.cursor);
                    }
                    if (!gated || !v.released) v.level += (.999f - v.level) * std::min(1.f,attack*7);
                    else v.level *= fade;
                    left=player.read(*asset,0,v.cursor);right=player.read(*asset,1,v.cursor);
                    if(type==Sound::drumRack){
                        const float edge=float(jlimit(0.,1.,(player.length-v.cursor)/std::max(1.,asset->rate*.002)));
                        if(mono)left=right=.5f*(left+right);
                        left*=edge*panL;right*=edge*panR;
                    }
                    v.cursor += (drum?drumStep:v.step)*bend;
                } else if (type == Sound::drums) {
                    v.level=patch.attack==5.f?1.f:float(std::min(1.,v.age/(rate*patch.attack*.001)));
                    const auto age = v.age / rate;
                    const double decayAge=age*67./patch.release;
                    v.seed = v.seed * 1664525u + 1013904223u;
                    const auto noise = (float)(v.seed >> 8) / 8388608.f - 1.f;
                    if (v.pitch==36 || v.pitch==35) {
                        v.phase += twoPi * (46. + 103. * std::exp(-age*37.)) * bend / rate;
                        left = .90f * (float)std::sin(v.phase) * (float)std::exp(-decayAge*14.);
                    } else if (v.pitch == 38 || v.pitch == 40 || v.pitch == 39) {
                        v.phase += twoPi * 177. * bend / rate;
                        left = (noise*.60f*tone + (float)std::sin(v.phase)*.27f) * (float)std::exp(-decayAge*25.);
                    } else {
                        const double duration = v.pitch == 46 ? .45 : .12;
                        if (decayAge > duration) { v.pitch = -1; break; }
                        left = .40f * (noise*tone) * (float)std::exp(-decayAge*(v.pitch==46?11.:45.));
                    }
                    if (decayAge > .68) { v.pitch = -1; break; }
                    right = left;
                } else {
                    if (v.released) v.level *= fade;
                    else v.level += (1.f-v.level) * attack;
                    const auto p = v.phase;
                    const auto s = (float)std::sin(p);
                    if (type == Sound::piano) {
                        left = .31f * (s + tone*v.pluck*(.28f*(float)std::sin(p*2.) + .12f*(float)std::sin(p*3.)));
                        left *= .17f + .83f*v.pluck;
                        v.pluck *= decay; right = left;
                    } else if(type==Sound::supersaw){
                        constexpr std::array<double,7> spread{.981,.989,.995,1.,1.005,1.011,1.019};
                        constexpr double cycle=MathConstants<double>::twoPi;
                        for(size_t i=0;i<spread.size();++i){
                            auto& phase=v.unison[i];
                            const double step=v.increment*bend*spread[i]/cycle;
                            phase+=step;
                            phase-=std::floor(phase);
                            float sample=float(phase+phase-1.);
                            if(phase<step){
                                const double t=phase/step;
                                sample-=float(t+t-t*t-1.);
                            }else if(phase>1.-step){
                                const double t=(phase-1.)/step;
                                sample-=float(t*t+t+t+1.);
                            }
                            const float pan=float(i)/float(spread.size()-1);
                            const float width=jlimit(0.f,1.f,tone*.65f);
                            left+=sample*.11f*(.5f+(.5f-pan)*width);
                            right+=sample*.11f*(.5f+(pan-.5f)*width);
                        }
                    } else if (type == Sound::bass) {
                        left = right = .44f*s + tone*.06f*(float)std::sin(p*2.);
                    } else {
                        left = .29f*(s + tone*(.20f*(float)std::sin(p*2.) + .11f*(float)std::sin(3.*p)));
                        right = left + tone*.052f*(float)std::sin(p*2. + .8);
                    }
                    v.phase += v.increment*bend;
                    if (v.phase > twoPi) v.phase=std::fmod(v.phase,twoPi);
                }
                const float gain = v.level * v.velocity * (v.editorPreview?1.f:duckStart+duckStep*i);
                l[i] += left * gain; r[i] += right * gain;
                ++v.age;
                if (v.released && type != Sound::drums && ((type!=Sound::sample && type!=Sound::drumRack) || gated) && v.level < silence) {
                    v.pitch = -1;
                    break;
                }
            }
        }
    }
};
}

struct Engine::Runtime : AudioPlayHead {
    std::atomic<uint32_t> touchSerial{0};
    std::array<Slot,tracks> slots;
    std::array<std::array<float,2>,tracks> meterPeaks{};
    Effects master;
    struct Bus {
        int id=0,parent=-1;
        bool mute=false,prepared=false;
        Effects fx;
        AudioBuffer<float> buffer;
        std::array<float,2> peaks{};
        void prepare(double rate,int block) {
            buffer.setSize(2,block);
            fx.prepare(rate,block);
            prepared=true;
        }
    };
    std::array<Bus,tracks> groups;
    std::array<Bus,maxSends> returns;
    std::vector<int> busOrder;
    int groupCount=0,returnCount=0;
    AudioBuffer<float> sum;
    Plan plan;
    std::vector<Span> timing;
    double rate = exportRate, bpm = 118;
    int activeCount=2;
    TrackMask frozenIdle=0;
    double clickPhase=0;
    int clickBeat=0,clickRhythmLast=-1;
    Meter clickMeterLast;
    bool clickWasOn=false;
    int block = exportBlock, renderPosition = 0, timelineFrames = 0;
    size_t nextEvent = 0;
    LoopRegion loop;
    bool reduceLatency=false;
    int loopStart() const {return loop.valid()?frameAt(jlimit(0,std::max(0,plan.length-1),loop.start)):0;}
    int loopEnd() const {return loop.valid()?frameAt(jlimit(1,std::max(1,plan.length),loop.end)):timelineFrames;}
    void jumpTo(int frame) {
        renderPosition=frame;
        nextEvent=(size_t)std::distance(plan.events.begin(),std::lower_bound(plan.events.begin(),plan.events.end(),frame,
                                        [this](const Event& e,int sampleFrame){return frameAt(e.tick)<sampleFrame;}));
    }
    std::array<HeldMidi,tracks> plannedHeld,loopHeld,desiredHeld;
    std::array<float,2> lastOutput{},joinOutput{};
    int joinRemaining=0;
    void readHeld(std::array<HeldMidi,tracks>& result,int frame) const {
        for(auto& lane:result)lane=HeldMidi{};
        if(frame<=0)return;
        for(const auto& event:plan.events){
            if(frameAt(event.tick)>=frame)break;
            result[size_t(event.track)].apply(event);
        }
    }
    void cacheLoopNotes(){readHeld(loopHeld,loopStart());}
    void reconcileNotes(const std::array<HeldMidi,tracks>& desired,bool resumeSamples=false,bool restart=false) {
        for(int i=0;i<activeCount;++i){
            auto& slot=slots[size_t(i)];
            const auto& old=plannedHeld[size_t(i)];
            const auto& next=desired[size_t(i)];
            const bool oneShot=slot.sound==Sound::sample || slot.sound==Sound::drums || slot.sound==Sound::drumRack;
            const bool retrigger=resumeSamples || !oneShot || (restart && slot.sound==Sound::sample && slot.sampler.loop);
            if(restart && oneShot){
                for(auto& voice:slot.voices)voice={};
                slot.sustain=false;
            }
            for(int c=0;c<((slot.mpe || slot.clearMpeZone)?16:1);++c){
                if(old.bend[c]!=next.bend[c])slot.live.addEvent(MidiMessage::pitchWheel(c+1,next.bend[c]),0);
                for(int key=0;key<128;++key){
                    const auto before=old.velocity[c][key],after=next.velocity[c][key];
                    if(before && (!after || restart))slot.live.addEvent(MidiMessage::noteOff(c+1,key),0);
                    if((!before || restart) && after && retrigger && !slot.deactivated)
                        slot.live.addEvent(MidiMessage::noteOn(c+1,key,after),0);
                }
            }
        }
        plannedHeld=desired;
    }
    void chaseNotes(bool resumeSamples=false){
        readHeld(desiredHeld,renderPosition);
        reconcileNotes(desiredHeld,resumeSamples);
    }
    void wrapLoop(){
        reconcileNotes(loopHeld,false,true);
        jumpTo(loopStart());
        joinOutput=lastOutput;
        joinRemaining=std::max(1,roundToInt(rate*.0015));
    }
    bool isPlaying = false, looping = true, offline = false;
    PositionInfo currentPos;
    Optional<PositionInfo> getPosition() const override { return currentPos; }
    int frameAt(double tick) const {return roundToInt(std::min(plan.secondsAt(tick)*rate,double(std::numeric_limits<int>::max()-block)));}
    double fractionTick() const {return plan.tickAt(double(renderPosition)/rate);}
    void prepare(double r, int b, bool nonRealtime = false) {
        rate = r; block = b; offline = nonRealtime;
        sum.setSize(2,block);
        for(auto& slot:slots){
            slot.prepare(rate,block,offline,*this);
            for(auto& effect:slot.inserts)effect.prepare(rate,block,offline,this);
        }
        master.prepare(rate,block);
        for(auto& bus:groups)if(bus.prepared)bus.prepare(rate,block);
        for(auto& bus:returns)if(bus.prepared)bus.prepare(rate,block);
        timelineFrames = frameAt(plan.length);
        reset();
    }
    void configure(const Project& p) {
        const bool anySolo = std::any_of(p.channels.begin(),p.channels.begin()+p.count,[](const auto& t){return t.solo && !t.deactivated;})
            || std::any_of(p.groups.begin(),p.groups.end(),[](const auto& g){return g.solo;});
        groupCount=int(p.groups.size());returnCount=int(p.returns.size());
        const auto groupSlot=[&](int id){
            const auto* group=p.groupById(id);
            return group?int(group-p.groups.data()):-1;
        };
        const auto prepareBus=[&](Bus& bus,int id,const Mix& mix,bool mute) {
            if(!bus.prepared)bus.prepare(rate,block);
            if(bus.id!=id || bus.mute!=mute)bus.fx.reset();
            bus.id=id;bus.mute=mute;bus.fx.update(mix);
        };
        busOrder.clear();
        for(int i=0;i<groupCount;++i){
            auto& bus=groups[size_t(i)];
            const auto& group=p.groups[size_t(i)];
            prepareBus(bus,group.id,group.mix,group.mute);
            bus.parent=groupSlot(group.parent);
            busOrder.push_back(i);
        }
        for(int i=0;i<returnCount;++i)prepareBus(returns[size_t(i)],i+1,p.returns[size_t(i)].mix,p.returns[size_t(i)].mute);
        const auto depth=[&](int index){
            int value=0;
            for(int i=groups[size_t(index)].parent;i>=0 && value<groupCount;i=groups[size_t(i)].parent)++value;
            return value;
        };
        std::stable_sort(busOrder.begin(),busOrder.end(),[&](int a,int b){return depth(a)>depth(b);});
        activeCount=p.count; bpm = p.bpm;
        for (int i = 0; i < activeCount; ++i) {
            const auto& t = p.channels[i]; auto& s = slots[i];
            const auto input=t.midiInputId.hashCode64();
            const bool listenMidi=t.midiMonitor && !t.recordAudio;
            if(t.sound!=s.sound || t.sample!=s.sample || s.deactivated!=t.deactivated
                || s.midiMonitor!=listenMidi || s.midiInput!=input || s.instrumentBypassed!=t.instrumentBypassed)s.reset();
            s.midiInput=input;s.midiMonitor=listenMidi;
            s.audioMonitor=t.recordAudio && t.audioMonitor;
            s.sound = t.sound; s.sample = t.sample;s.drumPads=t.drumPads; s.sampler=t.sample?SamplePlayback(*t.sample):SamplePlayback{};s.gate = t.gate || s.sampler.loop;
            s.deactivated=t.deactivated;
            s.instrumentBypassed=t.instrumentBypassed;
            s.bus=groupSlot(t.group);s.sends=t.sends;
            bool muted=t.mute,solo=t.solo;
            for(int group=s.bus,depth=0;group>=0 && depth<groupCount;group=groups[size_t(group)].parent,++depth){
                muted|=p.groups[size_t(group)].mute;
                solo|=p.groups[size_t(group)].solo;
            }
            s.audible = !s.deactivated && t.outputEnabled && !muted && (!anySolo || solo);
            if(s.patch!=t.synth)s.setPatch(t.synth);
            s.fx.update(t.mix);
            s.insertOrder=orderedInserts(t);
            for(int j=0;j<maxExternalEffects;++j)
                s.inserts[size_t(j)].bypassed=!isPositiveAndBelow(j,int(t.externalEffects.size())) || t.externalEffects[size_t(j)].bypassed;
        }
        master.update(p.master);
    }
    void setPlan(Plan next, double tick, bool restart, bool differentNotes=true) {
        plan = std::move(next);
        for(int lane=0;lane<activeCount;++lane){
            auto& s=slots[size_t(lane)];
            if(s.mpe && !plan.mpe[size_t(lane)]){s.clearMpeZone=true;s.panic=true;}
            s.mpe=plan.mpe[size_t(lane)];
        }
        timing=plan.spans;
        for(auto& s:timing){
            if(const auto at=plan.meters.find(s.start);at!=plan.meters.end()){s.num=at->second.numerator;s.den=at->second.denominator;}
        }
        for(auto [at,m]:plan.meters){
            auto found=std::lower_bound(timing.begin(),timing.end(),at,[](const Span& s,int t){return s.start<t;});
            if(found!=timing.end() && found->start==at)continue;
            if(found==timing.begin())continue;
            auto entry=*std::prev(found);entry.start=at;entry.num=m.numerator;entry.den=m.denominator;
            timing.insert(found,entry);
        }
        timelineFrames = frameAt(plan.length);
        cacheLoopNotes();
        if (restart || timelineFrames <= 0 || tick >= plan.length) {
            reset();
        } else {
            renderPosition=frameAt(tick);
            nextEvent = (size_t)std::distance(plan.events.begin(),
                std::lower_bound(plan.events.begin(),plan.events.end(),renderPosition,
                    [this](const Event& e, int frame){return frameAt(e.tick)<frame;}));
            if(differentNotes && isPlaying)chaseNotes();
        }
    }
    void reset() {
        renderPosition = 0; nextEvent = 0;
        for(auto& lane:plannedHeld)lane=HeldMidi{};
        joinRemaining=0;lastOutput={};
        for(int lane=0;lane<activeCount;++lane)slots[size_t(lane)].reset();
        master.reset();
        for(auto& bus:groups)if(bus.prepared)bus.fx.reset();
        for(auto& bus:returns)if(bus.prepared)bus.fx.reset();
    }
    void segment(int n, bool sequence, int offset, AudioBuffer<float>& out,
                 std::array<AudioBuffer<float>*, tracks>* stems,const float* input,int monitorTake) {
        const double tick=fractionTick();
        const auto span=std::upper_bound(plan.spans.begin(),plan.spans.end(),renderPosition,
            [this](int frame,const Span& s){return frame<frameAt(s.start);});
        currentPos.setBpm(span==plan.spans.begin()?bpm:std::prev(span)->bpm);
        currentPos.setIsPlaying(sequence);
        const auto change=plan.meters.upper_bound(int(tick+.005));
        const auto [meterStart,meter]=change==plan.meters.begin()?std::pair{0,Meter{}}:
            std::pair{std::prev(change)->first,std::prev(change)->second};
        currentPos.setTimeSignature(TimeSignature{meter.numerator,meter.denominator});
        const auto time = double(renderPosition) / rate;
        const auto quarters=tick/ppq;
        currentPos.setTimeInSamples(renderPosition);
        currentPos.setTimeInSeconds(time);
        currentPos.setPpqPosition(quarters);
        currentPos.setPpqPositionOfLastBarStart((meterStart+std::floor(std::max(0.,tick-meterStart)/meter.measure())*meter.measure())/ppq);
        const int clipFrom=renderPosition,clipTo=renderPosition+n;
        std::array<const ClipEvent*,tracks> audio{};
        if(sequence) {
            auto start=std::lower_bound(plan.clips.begin(),plan.clips.end(),clipFrom,
                                       [this](const ClipEvent& clip,int frame){return frameAt(clip.end)<=frame;});
            for(auto it=start;it!=plan.clips.end() && frameAt(it->start)<clipTo;++it) audio[it->track]=&*it;
        }
        auto isFrozen=[&](int lane){
            return sequence?audio[size_t(lane)] && audio[size_t(lane)]->frozen:
                !offline && (frozenIdle&(TrackMask{1}<<lane))!=0;
        };
        for (int lane=0;lane<activeCount;++lane) {
            auto& s=slots[size_t(lane)];
            s.events.clear();
            if(isFrozen(lane) && (offline || s.auditionFrames<=0)){s.live.clear();continue;}
            if (s.panic) {
                for(int channel=1;channel<=((s.mpe || s.clearMpeZone)?16:1);++channel){
                    s.events.addEvent(MidiMessage::allSoundOff(channel),0);
                    s.events.addEvent(MidiMessage::allNotesOff(channel),0);
                    if(channel>1)s.events.addEvent(MidiMessage::pitchWheel(channel,8192),0);
                }
                if(s.clearMpeZone){
                    for(const auto [cc,value]:{std::pair{101,0},{100,6},{6,0},{101,127},{100,127}})
                        s.events.addEvent(MidiMessage::controllerEvent(1,cc,value),0);
                    s.clearMpeZone=false;
                }
                s.panic = false;
                // Deliver the reset before the first musical block so a VST cannot
                // process All Sound Off and the downbeat Note On in the same block.
                if(sequence && s.sound==Sound::plug && s.plugin && !s.instrumentBypassed){
                    s.process(1);
                    s.events.clear();
                }
            }
            s.events.addEvents(s.live,0,-1,0);
            s.live.clear();
        }
        if (sequence) {
            const auto end = renderPosition + n;
            while (nextEvent < plan.events.size()) {
                const auto& e = plan.events[nextEvent];
                const auto frame = frameAt(e.tick);
                if (frame >= end) break;
                auto& slot=slots[size_t(e.track)];
                auto message=e.message();
                if(slot.sound==Sound::plug && slot.previewDuckFrames>0 && message.isNoteOn())
                    message.setVelocity(std::max(1.f/127.f,message.getFloatVelocity()*.55f));
                slot.events.addEvent(message,std::max(0,frame-renderPosition));
                plannedHeld[size_t(e.track)].apply(e);
                ++nextEvent;
            }
        }
        std::array<const ControlCurve*,tracks> envelopes{};
        const int envelopeFrame=offline?std::min(clipFrom,timelineFrames-1):clipFrom;
        const double automationTick=sequence && !plan.controls.empty()?plan.tickAt(double(envelopeFrame)/rate):0.;
        if(sequence) {
            auto start=std::lower_bound(plan.controls.begin(),plan.controls.end(),envelopeFrame,
                                       [this](const ControlCurve& c,int frame){return frameAt(c.end)<=frame;});
            for(auto it=start;it!=plan.controls.end() && frameAt(it->start)<=envelopeFrame;++it)
                envelopes[it->track]=&*it;
        }
        std::array<int,tracks> latency{};
        int longest=0;
        if(!reduceLatency || offline)for(int i=0;i<activeCount;++i){
            if(slots[i].audible && !slots[i].deactivated && !isFrozen(i))
                latency[size_t(i)]=slots[i].latency();
            longest=std::max(longest,latency[size_t(i)]);
        }
        sum.clear();
        for(int i=0;i<groupCount;++i)groups[size_t(i)].buffer.clear();
        for(int i=0;i<returnCount;++i)returns[size_t(i)].buffer.clear();
        for (size_t i = 0; i < slots.size(); ++i) {
            auto& s = slots[i];
            if(i>=(size_t)activeCount)break;
            if(s.deactivated) continue;
            const auto* clip=audio[i];
            const bool frozen=isFrozen(int(i));
            const auto* curve=frozen?nullptr:envelopes[i];
            const auto localTick=curve?std::max(0.,automationTick-curve->start):0.;
            const float duck=sequence && s.previewDuckFrames>0?(s.sound==Sound::plug?.64f:.40f):1.f;
            s.duckStart=s.previewDuckGain;
            const float mixStep=std::min(1.f,float(n)/(float(rate)*.008f));
            const float changedGain=s.previewDuckGain+(duck-s.previewDuckGain)*mixStep;
            s.previewDuckGain=std::abs(changedGain-duck)<.001f?duck:changedGain;
            s.duckStep=(s.previewDuckGain-s.duckStart)/std::max(1,n);
            const bool previewFrozen=frozen && !offline && s.auditionFrames>0;
            if(!frozen || previewFrozen){
                if(s.watch)s.watch->advance(s.instrumentBypassed?nullptr:curve,localTick);
                for(auto& effect:s.inserts)if(effect.watch)effect.watch->advance(effect.bypassed?nullptr:curve,localTick);
            }
            if(frozen) {
                if(previewFrozen) {
                    s.process(n);
                    s.processMix(n);
                } else {
                    s.buffer.setSize(s.buffer.getNumChannels(),n,false,false,true);
                    s.buffer.clear();
                }
            } else s.process(n);
            s.auditionFrames=std::max(0,s.auditionFrames-n);
            if(s.sound==Sound::plug && (s.duckStart<1.f || s.previewDuckGain<1.f))
                s.buffer.applyGainRamp(0,n,s.duckStart,s.previewDuckGain);
            if(clip) {
                const auto& sample=*clip->audio;
                const auto start=frameAt(clip->start);
                const int end=std::min(n,frameAt(clip->end)-clipFrom);
                const SamplePlayback reader(sample);
                for(int frame=std::max(0,start-clipFrom);frame<end && reader.length>0;++frame){
                    double pos=(clipFrom+frame-start)*sample.rate/rate*reader.ratio;
                    if(pos>=reader.length){
                        if(!reader.loop)break;
                        pos=reader.wrap(pos);
                    }
                    for(int c=0;c<2;++c)s.buffer.addSample(c,frame,reader.read(sample,c,pos)*(s.duckStart+s.duckStep*frame));
                }
            }
            if(input && !frozen && s.audible && (s.audioMonitor || int(i)==monitorTake)){
                for(int c=0;c<2;++c)s.buffer.addFrom(c,0,input,n,.5f);
            }
            if(curve) {
                if(!curve->gain.empty()){
                    const auto gain=envelopeValue(curve->gain,curve->gainShapes,localTick,8192);
                    s.buffer.applyGain(Decibels::decibelsToGain(float((gain-8192.)/8192.*24.)));
                }
                if(!curve->pan.empty()){
                    const float pan=float((envelopeValue(curve->pan,curve->panShapes,localTick,8192)-8192.)/8192.);
                    s.buffer.applyGain(0,0,n,1.f-std::max(0.f,pan));
                    s.buffer.applyGain(1,0,n,1.f+std::min(0.f,pan));
                }
            }
            if(!frozen)s.processMix(n);
            s.previewDuckFrames=std::max(0,s.previewDuckFrames-n);
            const int delay=std::max(0,longest-latency[i]);
            if(longest>0){
                s.delayActive=true;
                s.compensation.setDelay((float)delay);
                for(int c=0;c<2;++c){
                    auto* data=s.buffer.getWritePointer(c);
                    for(int frame=0;frame<n;++frame){
                        s.compensation.pushSample(c,data[frame]);
                        data[frame]=s.compensation.popSample(c);
                    }
                }
            }else if(s.delayActive){s.compensation.reset();s.delayActive=false;}
            if (s.audible) {
                auto& destination=s.bus>=0?groups[size_t(s.bus)].buffer:sum;
                for (int c = 0; c < 2; ++c) {
                    destination.addFrom(c,0,s.buffer,c,0,n);
                    for(int send=0;send<returnCount;++send)if(s.sends[size_t(send)]>0)
                        returns[size_t(send)].buffer.addFrom(c,0,s.buffer,c,0,n,s.sends[size_t(send)]);
                    if(!offline)meterPeaks[i][size_t(c)]=std::max(meterPeaks[i][size_t(c)],s.buffer.getMagnitude(c,0,n));
                    if (stems && (*stems)[i]) (*stems)[i]->copyFrom(c,offset,s.buffer,c,0,n);
                }
            }
        }
        for(int i:busOrder){
            auto& bus=groups[size_t(i)];
            if(bus.mute)continue;
            bus.fx.process(bus.buffer,n);
            auto& destination=bus.parent>=0?groups[size_t(bus.parent)].buffer:sum;
            for(int c=0;c<2;++c){
                destination.addFrom(c,0,bus.buffer,c,0,n);
                if(!offline)bus.peaks[c]=std::max(bus.peaks[c],bus.buffer.getMagnitude(c,0,n));
            }
        }
        for(int i=0;i<returnCount;++i){
            auto& bus=returns[size_t(i)];
            if(bus.mute)continue;
            bus.fx.process(bus.buffer,n,true);
            for(int c=0;c<2;++c){
                sum.addFrom(c,0,bus.buffer,c,0,n);
                if(!offline)bus.peaks[c]=std::max(bus.peaks[c],bus.buffer.getMagnitude(c,0,n));
            }
        }
        master.process(sum,n);
        if(joinRemaining>0){
            const int duration=std::max(1,roundToInt(rate*.0015));
            for(int frame=0;frame<n && joinRemaining>0;++frame,--joinRemaining){
                const auto gain=float(joinRemaining)/duration;
                for(int c=0;c<2;++c)sum.setSample(c,frame,joinOutput[c]*gain+sum.getSample(c,frame)*(1.f-gain));
            }
        }
        if(n>0)for(int c=0;c<2;++c)lastOutput[c]=sum.getSample(c,n-1);
        for (int c = 0; c < 2; ++c) out.copyFrom(c,offset,sum,c,0,n);
        if (sequence) renderPosition += n;
    }
    void render(int n,AudioBuffer<float>& out,std::array<AudioBuffer<float>*,tracks>* stems=nullptr,
                const float* input=nullptr,int monitorTake=-1) {
        const ScopedValueSetter<bool> inAudio(rendering,true);
        out.clear();
        int offset = 0;
        while (offset < n) {
            if(looping && isPlaying && timelineFrames>0 && renderPosition>=loopEnd())wrapLoop();
            int size = looping && isPlaying && timelineFrames > 0
                ? std::min(n-offset,loopEnd()-renderPosition) : n-offset;
            if(isPlaying){
                if(!plan.controls.empty() && renderPosition<timelineFrames)size=std::min(size,128);
                auto next=std::upper_bound(plan.spans.begin(),plan.spans.end(),renderPosition,
                    [this](int pos,const Span& span){return pos<frameAt(span.start);});
                if(next!=plan.spans.end())size=std::min(size,frameAt(next->start)-renderPosition);
                auto meter=plan.meters.upper_bound(int(fractionTick()+.02));
                if(meter!=plan.meters.end() && frameAt(meter->first)>renderPosition)
                    size=std::min(size,frameAt(meter->first)-renderPosition);
            }
            segment(size,isPlaying && (timelineFrames > 0),offset,out,stems,input?input+offset:nullptr,monitorTake);
            offset += size;
        }
    }
    void renderClick(AudioBuffer<float>& output,int frames,bool enabled,int start,bool transportPlaying,int sound,int rhythm) {
        if (!enabled) { clickWasOn=false;return; }
        if (!clickWasOn) { clickPhase=0;clickBeat=0; }
        clickWasOn=true;

        auto* left=output.getWritePointer(0);
        auto* right=output.getWritePointer(1);
        const auto spanAt=[&](int frame) {
            const auto found=std::upper_bound(timing.begin(),timing.end(),frame,
                [this](int value,const Span& span){return value<frameAt(span.start);});
            return found==timing.begin()?size_t(0):size_t(std::prev(found)-timing.begin());
        };
        const auto span=[&](size_t index){return timing.empty()?Span{0,0,0,4,4,bpm}:timing[index];};
        auto index=spanAt(start);
        auto meter=span(index);
        const auto divisions=[rhythm](const Span& sig) {
            const Meter meter{sig.num,sig.den};
            return meter.measure()/clickDivision(rhythm,meter);
        };
        const auto beatFrames=[this,rhythm](const Span& sig){
            return rate*60.0/sig.bpm*clickDivision(rhythm,{sig.num,sig.den})/ppq;
        };
        double beatLength=beatFrames(meter);
        const Meter signature{meter.num,meter.den};
        if(clickRhythmLast!=rhythm || clickMeterLast!=signature){
            clickRhythmLast=rhythm;clickMeterLast=signature;clickPhase=0;clickBeat=0;
        }
        auto syncPhase=[&] {
            const auto position=(start-frameAt(meter.start))/beatLength;
            const double beat=std::floor(position);
            clickPhase=(position-beat)*beatLength;
            clickBeat=int(beat)%divisions(meter);
        };
        if (transportPlaying) syncPhase();
        for (int i=0;i<frames;++i) {
            if (transportPlaying && timelineFrames>0 && start==loopEnd() && looping) {
                start=loopStart(); index=spanAt(start); meter=span(index); beatLength=beatFrames(meter); syncPhase();
            } else if (transportPlaying && index+1<timing.size() && start>=frameAt(timing[index+1].start)) {
                meter=span(++index);beatLength=beatFrames(meter);syncPhase();
            }
            const double time=clickPhase/rate;
            if (time < .027) {
                const double hz = (clickBeat==0 ? 1660.0 : 1050.0) * (sound==1 ? .55 : sound==2 ? 1.45 : 1.);
                const double sine=std::sin(twoPi*hz*time);
                const double tone=sound==2 ? (sine>0?1.:-1.)*.65+sine*.35 : sine;
                const auto value=(float)(.22*tone*std::exp(-time*(sound==1?245.:185.)));
                left[i]+=value;right[i]+=value;
            }
            ++start;clickPhase+=1;
            if (clickPhase>=beatLength) {
                clickPhase-=beatLength;
                clickBeat=(clickBeat+1)%divisions(meter);
            }
        }
    }
    AudioBuffer<float> device;
};

Engine::Engine() : runtime(std::make_unique<Runtime>()) {
    formats.addDefaultFormats();
    runtime->prepare(exportRate,exportBlock);
}
Engine::~Engine() {
    midiDeviceConnection.reset();devices.removeMidiInputDeviceCallback({},this);
    devices.removeAudioCallback(this);devices.closeAudioDevice();
    for(auto& slot:runtime->slots){
        if(slot.plugin)slot.plugin->releaseResources();
        for(auto& effect:slot.inserts)effect.release();
    }
}
String Engine::init() {
    const auto stateFile = File::getSpecialLocation(File::userApplicationDataDirectory)
                               .getChildFile("PocketPattern").getChildFile("audio.xml");
    auto settings = parseXML(stateFile);
    auto issue = devices.initialise(0,2,settings.get(),true);
    devices.addAudioCallback(this);
    devices.addMidiInputDeviceCallback({},this);
    refreshMidiDevices();
    midiDeviceConnection=MidiDeviceListConnection::make([this]{refreshMidiDevices();});
    return issue;
}
void Engine::sync(const Project& p, int pattern, bool song, bool restart) {
    auto plan = makePlan(p,pattern,song);
    // Event lists are only replaced on the message thread. The renderer reads them.
    const bool differentNotes=plan.events!=runtime->plan.events;
    const ScopedLock hold(lock);
    if(recordLane>=0 && micTake){
        std::erase_if(plan.clips,[this](const auto& c){return c.track==recordLane && !c.frozen;});
    }
    const auto tick = runtime->fractionTick();
    runtime->configure(p);
    runtime->frozenIdle=0;
    if(isPositiveAndBelow(pattern,int(p.patterns.size())))for(int lane=0;lane<p.count;++lane)
        if(p.patterns[size_t(pattern)].frozenAudio[size_t(lane)])runtime->frozenIdle|=TrackMask{1}<<lane;
    runtime->setPlan(std::move(plan),tick,restart,differentNotes);
    if(!runtime->plan.spans.empty())runtime->bpm=runtime->plan.spans.front().bpm;
}
void Engine::syncNotes(const Project& project,int pattern,bool song){
    auto plan=makePlan(project,pattern,song);
    const ScopedLock hold(lock);
    if(recordLane>=0 && micTake)
        std::erase_if(plan.clips,[this](const auto& c){return c.track==recordLane && !c.frozen;});
    const bool different=plan.events!=runtime->plan.events;
    runtime->setPlan(std::move(plan),runtime->fractionTick(),false,different);
}
void Engine::updateMix(int track, const Mix& mix) {
    const ScopedLock hold(lock);
    (track < 0 ? runtime->master : runtime->slots[size_t(track)].fx).update(mix,true);
}
void Engine::updateBusMix(int group,int returnIndex,const Mix& mix) {
    const ScopedLock hold(lock);
    if(isPositiveAndBelow(returnIndex,runtime->returnCount)){
        runtime->returns[size_t(returnIndex)].fx.update(mix);
        return;
    }
    for(int i=0;i<runtime->groupCount;++i)if(runtime->groups[size_t(i)].id==group)
        runtime->groups[size_t(i)].fx.update(mix);
}
std::optional<std::array<float,2>> Engine::busMeter(int group,int returnIndex) const {
    const ScopedTryLock hold(lock);
    if(!hold.isLocked())return {};
    if(isPositiveAndBelow(returnIndex,runtime->returnCount))return runtime->returns[size_t(returnIndex)].peaks;
    for(int i=0;i<runtime->groupCount;++i)if(runtime->groups[size_t(i)].id==group)return runtime->groups[size_t(i)].peaks;
    return std::array<float,2>{};
}
void Engine::updateSend(int track,int send,float amount) {
    if(!isPositiveAndBelow(track,tracks) || !isPositiveAndBelow(send,maxSends))return;
    const ScopedLock hold(lock);
    runtime->slots[size_t(track)].sends[size_t(send)]=jlimit(0.f,1.f,amount);
}
void Engine::updatePatch(int track,SynthPatch patch) {
    if(!isPositiveAndBelow(track,tracks))return;
    const ScopedLock hold(lock);
    runtime->slots[size_t(track)].setPatch(patch);
}
void Engine::play() {
    const ScopedLock hold(lock);
    if(runtime->renderPosition>=runtime->timelineFrames)runtime->reset();
    if(loopEnabled && (runtime->renderPosition<runtime->loopStart() || runtime->renderPosition>=runtime->loopEnd()))
        runtime->jumpTo(runtime->loopStart());
    if(!runtime->isPlaying && runtime->nextEvent>0)runtime->chaseNotes(true);
    runtime->isPlaying = true;
    running.store(true);
}
void Engine::stop() {
    const ScopedLock hold(lock);
    runtime->isPlaying = false; countInRemaining=0; runtime->reset();
    running.store(false); shownTick.store(-1); shownPattern.store(-1); shownTimeline.store(0);
}
void Engine::seek(int tick){
    const ScopedLock hold(lock);
    runtime->reset();int target=jlimit(0,std::max(0,runtime->plan.length-1),tick);
    runtime->jumpTo(runtime->frameAt(target));
    if(runtime->isPlaying && runtime->nextEvent>0)runtime->chaseNotes(true);
    shownTimeline=target;
    shownTick=target;
    for(const auto& span:runtime->plan.spans) if(target>=span.start && target<span.start+span.length){
        shownTick=target-span.start;shownPattern=span.pattern;break;
    }
}
void Engine::setLoopRegion(LoopRegion region) {
    const ScopedLock hold(lock);
    if(runtime->loop==region)return;
    runtime->loop=region;runtime->cacheLoopNotes();
    if(runtime->isPlaying && recordLane<0 && loopEnabled && region.valid() &&
        (runtime->renderPosition<runtime->loopStart() || runtime->renderPosition>=runtime->loopEnd())){
        runtime->jumpTo(runtime->loopStart());
        for(auto& slot:runtime->slots)slot.reset();
    }
}
void Engine::pause(){
    const ScopedLock hold(lock);
    runtime->isPlaying=false;running=false;countInRemaining=0;
    for(auto& slot:runtime->slots)slot.reset();
    for(auto& lane:runtime->plannedHeld)lane=HeldMidi{};
}
String Engine::ensureAudioInput() {
    auto* type=devices.getCurrentDeviceTypeObject();
    if(!type)return "Select an audio driver first.";
    type->scanForDevices();
    const auto names=type->getDeviceNames(true);
    if(names.isEmpty())return "No audio input found on this driver.";
    auto setup=devices.getAudioDeviceSetup();
    const bool shared=!type->hasSeparateInputsAndOutputs();
    if(!shared && micPort.isNotEmpty() && !names.contains(micPort))
        return "Selected audio input unavailable. Check Settings > Audio.";
    const auto input=shared?setup.outputDeviceName:micPort.isNotEmpty()?micPort:names[jlimit(0,names.size()-1,type->getDefaultDeviceIndex(true))];
    const int channel=inputChannel.load();
    BigInteger channels;
    channels.setBit(channel);
    if(setup.inputDeviceName==input && setup.inputChannels==channels
        && devices.getCurrentAudioDevice() && devices.getCurrentAudioDevice()->getActiveInputChannels()[channel])return {};
    const auto previous=setup;
    setup.inputDeviceName=input;setup.useDefaultInputChannels=false;setup.inputChannels=channels;
    auto error=devices.setAudioDeviceSetup(setup,true);
    const auto* device=devices.getCurrentAudioDevice();
    if(error.isEmpty() && (!device || !device->getActiveInputChannels()[channel]))
        error="The selected audio input channel could not be opened.";
    if(error.isNotEmpty())devices.setAudioDeviceSetup(previous,true);
    return error;
}
String Engine::startTake(int lane,bool mic,bool computerKeys,int startTick){
    if(!isPositiveAndBelow(lane,tracks) || recordLane>=0)return "Choose an available recording track.";
    stop();
    if(mic){
        if(auto error=ensureAudioInput();error.isNotEmpty())return error;
    }else if(!computerKeys){
        refreshMidiDevices();
        if(openMidi.isEmpty())return "Enable a controller in Settings > MIDI.";
        const ScopedLock hold(lock);
        const int64 wanted=runtime->slots[size_t(lane)].midiInput;
        if(wanted!=0 && std::none_of(openMidi.begin(),openMidi.end(),[wanted](const auto& port){return port.hashCode64()==wanted;}))
            return "Enable this track's MIDI input in Settings > MIDI.";
    }
    if(!devices.getCurrentAudioDevice())return "Select an audio output first.";
    int first=0,limit=0;
    {
        const ScopedLock hold(lock);
        takeRate=runtime->rate;
        first=runtime->frameAt(jlimit(0,std::max(0,runtime->plan.length-1),startTick));
        limit=runtime->timelineFrames;
    }
    if(limit<=first)return "Select a pattern to record.";
    if(mic && limit>LiveCapture::capacity)
        return "Audio take exceeds "+String(int(LiveCapture::capacity/takeRate))+" s. Shorten the pattern or lower the sample rate.";
    AudioBuffer<float> ready;
    if(mic){ready.setSize(1,limit);ready.clear();}
    Notes staging;if(!mic)staging.reserve(8000);
    const ScopedLock hold(lock);
    if(runtime->rate!=takeRate || limit!=runtime->timelineFrames)return "Device changed. Start recording again.";
    micTake=mic;written=first;takeStartFrame=first;captureFrames=limit;
    takeShift=mic?(compensateRecording?inputLatency.load()+outputLatency.load():0)+roundToInt(audioOffsetMs.load()*takeRate/1000.):0;
    held.fill(-1);midiTake=std::move(staging);recordLane=lane;
    runtime->reset();runtime->jumpTo(first);
    if(first)runtime->chaseNotes();
    const auto meter = runtime->plan.spans.empty() ? Span{0,0,0} : runtime->plan.spans.front();
    const int bars=countInBars.load();
    countInTotal=countInRemaining=roundToInt(takeRate*60./std::max(1.,double(meter.bpm))*4*meter.num/meter.den*bars);
    if(mic){
        // Keep the old take in the project for undo, but exclude it from monitoring.
        std::erase_if(runtime->plan.clips,[lane](const auto& c){return c.track==lane && !c.frozen;});
        capture.begin(std::move(ready),first,countInTotal,takeRate,takeShift);
    }
    runtime->isPlaying=true;
    running=true;
    return {};
}
void Engine::refreshMidiDevices() {
    const auto available=MidiInput::getAvailableDevices();
    auto wanted=enabledMidi;
    if(!explicitMidiDevices && wanted.isEmpty()){
        if(midiPort.isNotEmpty())wanted.add(midiPort);
        else if(!available.isEmpty()){
            midiPort=available[0].identifier;wanted.add(midiPort);
        }
    }
    StringArray active;
    for(const auto& device:available){
        const bool enable=wanted.contains(device.identifier);
        if(enable)active.add(device.identifier);
        devices.setMidiInputDeviceEnabled(device.identifier,enable);
        if(enable && !devices.isMidiInputDeviceEnabled(device.identifier))active.removeString(device.identifier);
    }
    if(active!=openMidi)midiPanic=true;
    openMidi=std::move(active);
}
String Engine::enableMidiControl(){
    refreshMidiDevices();
    return openMidi.isEmpty()?"Enable a controller in Settings > MIDI.":String{};
}
void Engine::handleIncomingMidiMessage(MidiInput* source,const MidiMessage& message) {
    if(!source)return;
    const int channel=message.getChannel(),filter=midiChannelFilter.load();
    const int bytes=message.getRawDataSize();
    if(channel<1 || (filter>0 && channel!=filter) || bytes<1 || bytes>3)return;
    ++midiActivity;
    // AudioDeviceManager serializes its MIDI callbacks before calling this listener.
    auto write=midiQueue.write(1);
    if(write.blockSize1==0){midiPanic=true;return;}
    auto& packet=midiPackets[size_t(write.startIndex1)];
    packet.size=bytes;packet.time=message.getTimeStamp();packet.source=source->getIdentifier().hashCode64();
    std::copy_n(message.getRawData(),bytes,packet.bytes.begin());
}
void Engine::drainMidi() {
    const bool panic=midiPanic.exchange(false);
    const bool recording=recordLane>=0 && !micTake && runtime->isPlaying;
    const int selected=recording?recordLane:monitorMidiTrack.load();
    const int target=playSelectedLive && isPositiveAndBelow(selected,runtime->activeCount)
        && runtime->slots[size_t(selected)].midiMonitor?selected:-1;
    if(panic || target!=lastLiveTrack){
        if(lastLiveTrack>=0 && lastLiveTrack<tracks){
            auto& old=runtime->slots[size_t(lastLiveTrack)];
            for(int key=0;key<128;++key)if(liveMidiKeys[size_t(key)])old.live.addEvent(MidiMessage::noteOff(1,key),0);
            old.live.addEvent(MidiMessage::controllerEvent(1,64,0),0);
            old.live.addEvent(MidiMessage::pitchWheel(1,8192),0);
        }
        liveMidiKeys.fill(false);
        lastLiveTrack=target;
        if(panic)for(auto& slot:runtime->slots)slot.panic=true;
    }
    const int available=midiQueue.getNumReady();
    auto read=midiQueue.read(available);
    const auto consume=[&](int start,int count){
        for(int i=start;i<start+count;++i) {
            if(panic)continue;
            const auto& packet=midiPackets[size_t(i)];
            MidiMessage m(packet.bytes.data(),packet.size,packet.time);
            if(m.isController()){
                const auto metadata=((m.getChannel()-1)<<7)|m.getControllerNumber();
                midiControl=int(((++midiCounter&0x1fff)<<18)|(metadata<<7)|m.getControllerValue());
            }
            if(m.isNoteOn()){
                const int curve=velocityCurve.load();
                const float v=m.getFloatVelocity();
                if(curve!=1)m.setVelocity(curve==3?.76f:curve==0?std::sqrt(v):v*v);
            }
            const auto matches=[&](int lane){
                const auto source=runtime->slots[size_t(lane)].midiInput;
                return source==0 || source==packet.source;
            };
            if(recording && m.isNoteOnOrOff() && matches(recordLane))captureMidi(m);
            const int lane=target;
            if(lane<0 || !matches(lane))continue;
            const bool expression=m.isPitchWheel() || (m.isController() && (m.getControllerNumber()==1 || m.getControllerNumber()==64));
            if(!m.isNoteOnOrOff() && (!forwardPerformance || !expression))continue;
            if(m.isNoteOnOrOff())liveMidiKeys[size_t(m.getNoteNumber())]=m.isNoteOn();
            m.setChannel(1);
            auto& slot=runtime->slots[size_t(lane)];
            slot.live.addEvent(m,0);
            if(m.isNoteOnOrOff())slot.auditionFrames=std::max(slot.auditionFrames,roundToInt(runtime->rate*(m.isNoteOn()?2.:.35)));
        }
    };
    consume(read.startIndex1,read.blockSize1);consume(read.startIndex2,read.blockSize2);
}
void Engine::captureMidi(const MidiMessage& message) {
    if (countInRemaining>0) return;
    const auto age=Time::getMillisecondCounterHiRes()*.001-message.getTimeStamp();
    const double lag=message.getTimeStamp()>0 && age>0 && age<.25?age:0.;
    const double earliest=takeStartFrame/takeRate;
    const auto at=std::max(earliest,(runtime->renderPosition-(compensateRecording?outputLatency.load():0))/takeRate-lag);
    int key=message.getNoteNumber(),tick=jlimit(0,std::max(0,runtime->plan.length-1),roundToInt(runtime->plan.tickAt(at)));
    auto& index=held[size_t(key)];
    if(index>=0){
        auto& n=midiTake[size_t(index)];
        n.length=std::max(1,tick-n.tick);
        if(message.isNoteOff())n.releaseVelocity=int(message.getVelocity());
        index=-1;
    }
    if(message.isNoteOn() && midiTake.size()<8000){index=(int)midiTake.size();midiTake.push_back({tick,1,key,(int)message.getVelocity()});}
}
void Engine::computerNote(int track,int key,int velocity,bool on) {
    const ScopedLock hold(lock);
    auto message=on ? MidiMessage::noteOn(1,key,(uint8)velocity) : MidiMessage::noteOff(1,key);
    if(track==recordLane && !micTake && runtime->isPlaying) captureMidi(message);
    auto& slot=runtime->slots[size_t(track)];
    if(!on || slot.midiMonitor)slot.live.addEvent(message,0);
}
std::optional<Notes> Engine::liveMidi(){
    const ScopedTryLock hold(lock);
    if(!hold.isLocked())return std::nullopt;
    if(recordLane<0 || micTake)return Notes{};
    auto result=midiTake;
    const int end=shownTick.load();
    for(const auto index:held)if(index>=0){
        auto& note=result[size_t(index)];
        note.length=std::max(1,end-note.tick);
    }
    return result;
}
bool Engine::pauseSamplePreview(bool pause){
    const ScopedLock hold(lock);
    if(!browserPreview || previewCursor<0)return false;
    previewPaused=pause;
    return true;
}
bool Engine::toggleSamplePreview(bool resumeOnly,bool fromEditor){
    const ScopedLock hold(lock);
    if(!browserPreview || editorPreview!=fromEditor)return false;
    const bool ended=previewCursor<0 || ((fromEditor || !browserRepeat.load()) && previewCursor>=browserLast);
    if(!resumeOnly && !previewPaused && !ended){
        previewPaused=true;
        return true;
    }
    if(!resumeOnly || ended){
        previewCursor=browserFirst;
        browserRepeatPhase=0;
    }
    previewPaused=false;
    return true;
}
bool Engine::loadPreset(int lane,int insert,const String& extension,const MemoryBlock& bytes){
    const ScopedLock hold(lock);
    auto* plugin=insert<0?instance(lane):effectInstance(lane,insert);
    if(!plugin)return false;
   #if JUCE_PLUGINHOST_VST3
    if(extension.equalsIgnoreCase(".vstpreset")){
        struct PresetVisitor final : ExtensionsVisitor {
            explicit PresetVisitor(const MemoryBlock& data):bytes(data){}
            const MemoryBlock& bytes;
            bool applied=false;
            void visitVST3Client(const VST3Client& client) override {applied=client.setPreset(bytes);}
        } visitor(bytes);
        plugin->getExtensions(visitor);
        return visitor.applied;
    }
   #endif
   #if JUCE_PLUGINHOST_VST
    if(extension.equalsIgnoreCase(".fxp") || extension.equalsIgnoreCase(".fxb"))
        return VSTPluginFormat::loadFromFXBFile(plugin,bytes.getData(),bytes.getSize());
   #endif
    return false;
}
bool Engine::takeComplete(){return recordLane>=0 && !running.load();}
void Engine::finishTake(Notes& notes,std::shared_ptr<Sample>& audio){
    AudioBuffer<float> take;int frames=0;double rate=0;
    {const ScopedLock hold(lock);if(recordLane<0)return;
        int end=jlimit(1,runtime->plan.length,roundToInt(runtime->plan.tickAt(double(written)/takeRate)));
        for(int index:held)if(index>=0)midiTake[size_t(index)].length=std::max(1,end-midiTake[size_t(index)].tick);
        notes=std::move(midiTake);if(micTake){take=capture.finish(frames);rate=takeRate;}
        recordLane=-1;stop();
    }
    if(frames>0){
        const int shift=takeShift<0 && takeShift>-frames?takeShift:0;
        if(shift!=0) {
            AudioBuffer<float> aligned(1,frames);aligned.clear();
            const int span=frames-std::abs(shift);
            if(span>0)aligned.copyFrom(0,std::max(0,-shift),take,0,std::max(0,shift),span);
            take=std::move(aligned);
        }
        MemoryBlock bytes;WavAudioFormat wav;
        std::unique_ptr<AudioFormatWriter> writer(wav.createWriterFor(new MemoryOutputStream(bytes,false),rate,1,24,{},0));
        if(writer && writer->writeFromAudioSampleBuffer(take,0,frames)){writer.reset();MemoryInputStream in(bytes,false);audio=decodeSample(in,"Microphone take.wav");}
    }
}
void Engine::previewSample(std::shared_ptr<Sample> sample,int first,int last,int seek,bool editor) {
    const ScopedLock hold(lock);
    browserPreview=std::move(sample);
    previewPaused=false;browserRepeatPhase=0;
    const int frames=browserPreview?browserPreview->audio.getNumSamples():0;
    editorPreview=editor;
    previewPlayback=browserPreview?SamplePlayback(*browserPreview):SamplePlayback{};
    if(editor){first=0;last=previewPlayback.length;}
    const bool range=last>first && frames>0;
    browserFirst=range?jlimit(0,frames-1,first):0;
    browserLast=range?jlimit(browserFirst+1,frames,last):frames;
    previewCursor=jlimit(browserFirst,std::max(browserFirst,browserLast-1),seek);
    browserProgress=frames>0?float(previewPlayback.position(previewCursor))/frames:-1.f;
}
void Engine::preview(int track, int pitch, int velocity, bool on) {
    const ScopedLock hold(lock);
    if(!isPositiveAndBelow(track,runtime->activeCount) || !isPositiveAndBelow(pitch,128))return;
    auto& slot=runtime->slots[size_t(track)];
    if(slot.sound==Sound::empty || slot.deactivated)return;
    const bool playing=runtime->isPlaying;
    if(playing)slot.previewDuckFrames=roundToInt(runtime->rate*(on?.9:.12));
    if(playing && slot.sound==Sound::plug){
        const auto& channels=runtime->plannedHeld[size_t(track)].velocity;
        if(std::any_of(channels.begin(),channels.end(),[pitch](const auto& notes){return notes[size_t(pitch)]!=0;}))return;
    }
    const auto level=uint8(jlimit(1,127,playing?std::max(velocity,118):velocity));
    auto& queued=slot.sound==Sound::plug?slot.live:slot.editorNotes;
    queued.addEvent(on?MidiMessage::noteOn(1,pitch,level):MidiMessage::noteOff(1,pitch),0);
    slot.auditionFrames=std::max(slot.auditionFrames,roundToInt(runtime->rate*(on?2.0:.35)));
}
bool Engine::loadPlugin(int track,const PluginDescription& d,const MemoryBlock& state,String& error,const String& automationId) {
    if(!d.isInstrument){error="Select a VST3 instrument for the instrument slot.";return false;}
    if(!isPositiveAndBelow(track,tracks)){error="Invalid instrument track.";return false;}
    double rate;int block;
    {const ScopedLock hold(lock);rate=runtime->rate;block=runtime->block;}
    auto instance = formats.createPluginInstance(d, rate, block, error);
    if (!instance) return false;
    instance->disableNonMainBuses();
    if (const auto layout = instance->getBusesLayout(); layout.inputBuses.size() > 0
        || layout.getMainOutputChannelSet() != AudioChannelSet::stereo()) {
        auto next = layout;
        if (next.inputBuses.size() > 0) next.inputBuses.getReference(0) = AudioChannelSet::disabled();
        if (next.outputBuses.size() > 0) next.outputBuses.getReference(0) = AudioChannelSet::stereo();
        instance->setBusesLayout(next);
    }
    if (state.getSize() > 0) instance->setStateInformation(state.getData(), (int)state.getSize());
    instance->setNonRealtime(false);
    instance->setRateAndBufferSizeDetails(rate,block);
    instance->prepareToPlay(rate,block);
    AudioBuffer<float> buffer(std::max({2,instance->getTotalNumInputChannels(),instance->getTotalNumOutputChannels()}),block);
    auto watch=automationId.isNotEmpty()?std::make_unique<ParameterWatch>(*instance,automationId,runtime->touchSerial):nullptr;
    bool installed=false;
    {
        const ScopedLock hold(lock);
        if(rate==runtime->rate && block==runtime->block){
            auto& slot=runtime->slots[size_t(track)];
            instance->setPlayHead(runtime.get());
            slot.plugin.swap(instance);slot.watch.swap(watch);
            std::swap(slot.buffer,buffer);
            slot.reset();installed=true;
        }
    }
    watch.reset();
    if(instance){instance->setPlayHead(nullptr);instance->releaseResources();}
    if(!installed)error="Audio device changed. Load the instrument again.";
    return installed;
}
AudioPluginInstance* Engine::instance(int track) const { return runtime->slots[size_t(track)].plugin.get(); }
void Engine::removePlugin(int track) {
    if(!isPositiveAndBelow(track,tracks))return;
    std::unique_ptr<AudioPluginInstance> old;
    std::unique_ptr<ParameterWatch> watch;
    {
        const ScopedLock hold(lock);
        auto& slot=runtime->slots[size_t(track)];
        if(!slot.plugin)return;
        old=std::move(slot.plugin);watch=std::move(slot.watch);
        slot.reset();
    }
    watch.reset();old->setPlayHead(nullptr);old->releaseResources();
}
bool Engine::loadEffect(int track,int index,const ExternalEffect& effect,String& error) {
    if(!isPositiveAndBelow(track,tracks) || !isPositiveAndBelow(index,maxExternalEffects)
       || !isAudioEffect(effect.description)){
        error="Select a VST3 audio effect with input and output.";return false;
    }
    double rate;
    int block;
    {
        const ScopedLock hold(lock);
        rate=runtime->rate;block=runtime->block;
    }
    AudioInsert next;
    next.plugin=formats.createPluginInstance(effect.description,rate,block,error);
    if(!next.plugin)return false;
    next.bypassed=effect.bypassed;
    auto& plug=*next.plugin;
    plug.disableNonMainBuses();
    if(plug.getBusCount(true)==0 || plug.getBusCount(false)==0){
        error="This plug-in has no audio input or output.";return false;
    }
    bool configured=false;
    for(const auto channels:{AudioChannelSet::stereo(),AudioChannelSet::mono()}){
        auto layout=plug.getBusesLayout();
        layout.inputBuses.set(0,channels);layout.outputBuses.set(0,channels);
        if(plug.setBusesLayout(layout)){configured=true;break;}
    }
    if(!configured){error="This effect requires a bus layout beyond mono or stereo.";return false;}
    if(!effect.state.isEmpty())plug.setStateInformation(effect.state.getData(),(int)effect.state.getSize());
    next.prepare(rate,block,false,nullptr);
    if(effect.automationId.isNotEmpty())next.watch=std::make_unique<ParameterWatch>(plug,effect.automationId,runtime->touchSerial);
    {
        const ScopedLock hold(lock);
        if(rate!=runtime->rate || block!=runtime->block){
            next.release();next.prepare(runtime->rate,runtime->block,false,nullptr);
        }
        next.plugin->setPlayHead(runtime.get());
        std::swap(next,runtime->slots[size_t(track)].inserts[size_t(index)]);
    }
    next.release();
    return true;
}
AudioPluginInstance* Engine::effectInstance(int track,int index) const {
    return runtime->slots[size_t(track)].inserts[size_t(index)].plugin.get();
}
void Engine::removeEffect(int track,int index) {
    AudioInsert removed;
    {
        const ScopedLock hold(lock);
        auto& chain=runtime->slots[size_t(track)].inserts;
        std::swap(removed,chain[size_t(index)]);
        std::rotate(chain.begin()+index,chain.begin()+index+1,chain.end());
    }
    removed.release();
}
void Engine::moveEffect(int track,int from,int to) {
    const ScopedLock hold(lock);
    auto& chain=runtime->slots[size_t(track)].inserts;
    std::swap(chain[size_t(from)],chain[size_t(to)]);
}
void Engine::clearEffects(int track) {
    std::array<AudioInsert,maxExternalEffects> removed;
    {
        const ScopedLock hold(lock);
        removed.swap(runtime->slots[size_t(track)].inserts);
    }
    for(auto& effect:removed)effect.release();
}
void Engine::removeTrack(int track,int count) {
    const ScopedLock hold(lock);
    auto& slots = runtime->slots;
    slots[track].watch.reset();
    if (auto& removed = slots[track].plugin) removed->releaseResources();
    slots[track].plugin.reset();
    for(auto& effect:slots[track].inserts){effect.watch.reset();effect.release();effect=AudioInsert{};}
    for (int i=track; i+1<count; ++i) {
        slots[i].inserts=std::move(slots[i+1].inserts);
        slots[i].plugin=std::move(slots[i+1].plugin);
        slots[i].watch=std::move(slots[i+1].watch);
        if (auto& plugin=slots[i].plugin) plugin->releaseResources();
    }
    for (int i=track; i<count; ++i) {
        auto& slot = slots[i];
        slot.prepare(runtime->rate,runtime->block,false,*runtime);
        slot.sound = Sound::empty;
        slot.sample.reset();
        peaks[i]=0;
        for(auto& channel:trackPeaks[size_t(i)])channel=0.f;
    }
}
void Engine::moveTrack(int from,int to) {
    if(from==to || !isPositiveAndBelow(from,tracks) || !isPositiveAndBelow(to,tracks))return;
    const ScopedLock hold(lock);
    const int step=to>from?1:-1;
    for(int i=from;i!=to;i+=step){
        auto& a=runtime->slots[size_t(i)];
        auto& b=runtime->slots[size_t(i+step)];
        using std::swap;
        swap(a.plugin,b.plugin);swap(a.watch,b.watch);swap(a.inserts,b.inserts);
    }
    for(int i=std::min(from,to);i<=std::max(from,to);++i){
        auto& slot=runtime->slots[size_t(i)];
        const auto* plugin=slot.plugin.get();
        slot.buffer.setSize(plugin?std::max({2,plugin->getTotalNumInputChannels(),plugin->getTotalNumOutputChannels()}):2,runtime->block);
        slot.reset();
    }
}
std::vector<PluginParameterInfo> Engine::automationParameters(int track) {
    std::vector<PluginParameterInfo> result;
    if(!isPositiveAndBelow(track,tracks))return result;
    const ScopedLock hold(lock);
    const auto& slot=runtime->slots[size_t(track)];
    if(slot.watch)slot.watch->list(result);
    for(const auto& effect:slot.inserts)if(effect.watch)effect.watch->list(result);
    return result;
}
uint32_t Engine::automationRevision() const {return runtime->touchSerial.load(std::memory_order_acquire);}

ParameterDisplay Engine::formatParameter(int track,const PluginParameterInfo& info,bool axis) {
    if(!isPositiveAndBelow(track,tracks))return {};
    AudioProcessorParameter* parameter=nullptr;
    {
        const ScopedLock hold(lock);
        const auto& slot=runtime->slots[size_t(track)];
        if(slot.watch)parameter=slot.watch->find(info.key);
        for(const auto& effect:slot.inserts)
            if(!parameter && effect.watch)parameter=effect.watch->find(info.key);
    }
    // Hosted instances are installed and removed on the message thread.
    const auto unit=parameter?parameter->getLabel().trim():String{};
    const bool bypass=info.steps==2 && info.name.containsIgnoreCase("bypass");
    const auto format=[&](float value){
        if(bypass)return String(value>=.5f?"On":"Off");
        if(!parameter)return String(roundToInt(value*100.f))+"%";
        auto label=parameter->getText(value,40).trim();
        if(label.isEmpty())return String(roundToInt(value*100.f))+"%";
        if(unit.isNotEmpty() && !label.endsWithIgnoreCase(unit))label+=" "+unit;
        return label;
    };
    ParameterDisplay result;
    if(axis){
        const int count=info.steps>=2 && info.steps<=5?info.steps:3;
        for(int i=0;i<count;++i)result.ticks.add(format(float(i)/float(count-1)));
    }
    result.value=format(float(info.value)/envelopeValueMax);
    return result;
}
std::optional<int> Engine::parameterValueForText(int track,const PluginParameterInfo& info,String text) {
    text=text.trim();
    if(text.endsWithChar('%')){
        const auto amount=text.dropLastCharacters(1).trim();
        if(amount.isEmpty() || !amount.containsAnyOf("0123456789") || !amount.containsOnly("0123456789.-+"))return {};
        return jlimit(0,envelopeValueMax,roundToInt(amount.getDoubleValue()*envelopeValueMax/100.));
    }
    if(info.steps==2){
        if(text.equalsIgnoreCase("On"))return envelopeValueMax;
        if(text.equalsIgnoreCase("Off"))return 0;
    }
    if(!isPositiveAndBelow(track,tracks) || text.isEmpty())return {};
    AudioProcessorParameter* parameter=nullptr;
    {
        const ScopedLock hold(lock);
        const auto& slot=runtime->slots[size_t(track)];
        if(slot.watch)parameter=slot.watch->find(info.key);
        for(const auto& effect:slot.inserts)if(!parameter && effect.watch)parameter=effect.watch->find(info.key);
    }
    if(!parameter)return {};
    if(!text.containsAnyOf("0123456789") && info.steps>1 && info.steps<1000){
        for(int step=0;step<info.steps;++step){
            const float value=float(step)/float(info.steps-1);
            if(parameter->getText(value,100).trim().equalsIgnoreCase(text))return roundToInt(value*envelopeValueMax);
        }
        return {};
    }
    if(!text.containsAnyOf("0123456789"))return {};
    const float value=parameter->getValueForText(text);
    if(!std::isfinite(value))return {};
    return jlimit(0,envelopeValueMax,roundToInt(value*envelopeValueMax));
}
std::optional<AutomationTouch> Engine::lastAutomationTouch() {
    const ScopedLock hold(lock);
    uint32_t latest=0;
    uint64_t notification=0;
    const ParameterWatch* found=nullptr;
    int lane=-1;
    for(int i=0;i<runtime->activeCount;++i){
        const auto consider=[&](const ParameterWatch* watch){
            if(!watch)return;
            const auto event=watch->latest();
            const auto serial=uint32_t(event>>32);
            if(serial<=latest)return;
            latest=serial;notification=event;found=watch;lane=i;
        };
        consider(runtime->slots[size_t(i)].watch.get());
        for(const auto& insert:runtime->slots[size_t(i)].inserts)consider(insert.watch.get());
    }
    if(!found)return std::nullopt;
    return AutomationTouch{lane,found->describe(notification)};
}
void Engine::snapshotPlugins(Project& p) {
    const ScopedLock hold(lock);
    for(int i=0;i<p.count;++i){
        auto& channel=p.channels[size_t(i)];
        runtime->slots[size_t(i)].resetAutomation();
        if(auto* plug=instance(i))plug->getStateInformation(channel.state);
        for(int j=0;j<int(channel.externalEffects.size());++j)
            if(auto* plug=effectInstance(i,j))plug->getStateInformation(channel.externalEffects[size_t(j)].state);
    }
}
void Engine::audioDeviceAboutToStart(AudioIODevice* dev) {
    const ScopedLock hold(lock);
    inputLatency=dev->getInputLatencyInSamples();
    outputLatency=dev->getOutputLatencyInSamples();
    deviceRate=dev->getCurrentSampleRate();
    runtime->prepare(dev->getCurrentSampleRate(),std::max(64,dev->getCurrentBufferSizeSamples()));
    runtime->device.setSize(2,runtime->block);
}
void Engine::audioDeviceStopped() {
    const ScopedLock hold(lock);deviceRate=0;inputPeak=0;toneFrames=0;capture.close();
    runtime->reset();
    runtime->isPlaying = false; running.store(false);
    shownTick.store(-1); shownPattern.store(-1); shownTimeline.store(0);
}
void Engine::audioDeviceIOCallbackWithContext(const float* const* inputs, int inputCount, float* const* outputs, int outCount,
                                              int count, const AudioIODeviceCallbackContext&) {
    const int channel=inputChannel.load();
    // Some backends pass just the enabled channel, others pass a sparse array.
    const float* mono=inputCount==1?inputs[0]:isPositiveAndBelow(channel,inputCount)?inputs[channel]:nullptr;
    if(mono && count>0){
        const auto extent=FloatVectorOperations::findMinAndMax(mono,count);
        inputPeak=std::max({std::abs(extent.getStart()),std::abs(extent.getEnd()),inputPeak.load()*.93f});
    }else inputPeak=0;
    const int priorLead=capture.countIn();
    const int priorPosition=capture.playPosition();
    capture.push(mono,count);
    const ScopedTryLock hold(lock);
    if (!hold.isLocked() || count > runtime->block || count <= 0) {
        if(count>0)for(int c=0;c<outCount;++c)if(outputs[c])FloatVectorOperations::clear(outputs[c],count);
        if(running.load())++missedBlocks;return;
    }
    ScopedNoDenormals noDenormals;
    auto& r = *runtime;
    r.meterPeaks={};
    for(int i=0;i<r.groupCount;++i)r.groups[size_t(i)].peaks={};
    for(int i=0;i<r.returnCount;++i)r.returns[size_t(i)].peaks={};
    if(recordLane>=0 && micTake && r.isPlaying) {
        if(priorPosition>written){r.jumpTo(priorPosition);written=priorPosition;}
        countInRemaining=std::min(countInRemaining,priorLead);
    }
    drainMidi();
    r.looping=loopEnabled.load() && recordLane<0;
    r.reduceLatency=reduceLatency.load();
    const int lead=std::min(count,countInRemaining);
    r.device.clear();
    auto* channels=r.device.getArrayOfWritePointers();
    if (lead>0) {
        r.renderClick(r.device,lead,true,countInTotal-countInRemaining,true,clickSound.load(),clickRhythm.load());
        countInRemaining-=lead;
    }
    if (const int frames=count-lead; frames>0) {
        if (recordLane>=0 && r.isPlaying) {
            const int copy=std::min(frames,captureFrames-written);
            written=micTake?capture.playPosition():written+std::max(0,copy);
        }
        AudioBuffer<float> block(channels,2,lead,frames);
        const int blockStart=r.renderPosition;
        r.render(frames,block,nullptr,mono?mono+lead:nullptr,inputMonitoring && micTake?recordLane:-1);
        r.renderClick(block,frames,clickEnabled.load() && (!clickRecordingOnly.load() || recordLane>=0),blockStart,r.isPlaying,clickSound.load(),clickRhythm.load());
    }
    if(!r.looping && r.isPlaying && (r.renderPosition>=r.timelineFrames || (recordLane>=0 && written>=captureFrames))){
        r.isPlaying=false;
        if(recordLane<0 || !micTake)running=false;
        for(auto& slot:r.slots)slot.reset();
    }
    if(recordLane>=0 && micTake && !r.isPlaying && capture.current()>=captureFrames)running=false;
    if(browserPreview && !previewPaused){
        const auto& preview=*browserPreview;
        const auto step=preview.rate/r.rate*previewPlayback.ratio;
        const auto frames=preview.audio.getNumSamples();
        const auto level=browserLevel.load();
        const bool repeating=!editorPreview && browserRepeat.load();
        const bool looping=editorPreview?previewPlayback.loop:browserLoop.load();
        const double barStep=1./std::max(1.,browserBarSeconds.load()*r.rate);
        for(int i=0;previewCursor>=0 && i<count;++i){
            if(repeating && browserRepeatPhase>=1.){
                browserRepeatPhase-=1.;
                if(previewCursor>=browserLast)previewCursor=browserFirst;
            }
            if(repeating)browserRepeatPhase+=barStep;
            if(previewCursor>=browserLast){
                if(repeating)continue;
                if(!looping || browserLast<=browserFirst){previewPaused=true;break;}
                previewCursor=editorPreview?previewPlayback.wrap(previewCursor):
                    browserFirst+std::fmod(previewCursor-browserFirst,browserLast-browserFirst);
            }
            for(int c=0;c<2;++c)
                r.device.addSample(c,i,previewPlayback.read(preview,c,previewCursor)*level);
            previewCursor+=step;
        }
        if(previewCursor>=0 && frames>0)
            browserProgress=float(previewPlayback.position(std::min(previewCursor,double(browserLast))))/frames;
    }
    const int toneLength=std::max(1,roundToInt(r.rate*.45));
    if(toneRequest.exchange(false))toneFrames=toneLength;
    for(int i=0;i<count && toneFrames>0;++i,--toneFrames) {
        const int time=toneLength-toneFrames;
        const float envelope=std::min(1.f,std::min(time,toneFrames)/float(std::max(1,roundToInt(r.rate*.025))));
        const float value=.13f*envelope*float(std::sin(MathConstants<double>::twoPi*440.*time/r.rate));
        r.device.addSample(0,i,value);r.device.addSample(1,i,value);
    }
    for (int c = 0; c < outCount; ++c) if (outputs[c])
        FloatVectorOperations::copy(outputs[c],r.device.getReadPointer(std::min(c,1)),count);
    if (r.isPlaying && countInRemaining==0) {
        const int tick = r.plan.length > 0 ? int(r.fractionTick()) % r.plan.length : 0;
        shownTimeline.store(tick);
        for (const auto& span : r.plan.spans) {
            if (tick >= span.start + span.length) continue;
            shownTick.store(tick-span.start); shownPattern.store(span.pattern);
            break;
        }
    }
    const auto peak = [count](const AudioBuffer<float>& b) {
        const auto n = std::min(count,b.getNumSamples());
        return std::max(b.getMagnitude(0,0,n),b.getMagnitude(1,0,n));
    };
    for(int i=0;i<r.activeCount;++i){
        float maximum=0.f;
        for(size_t c=0;c<2;++c){
            auto& peak=trackPeaks[size_t(i)][c];
            const float value=std::max(r.meterPeaks[size_t(i)][c],peak.load()*.96f);
            peak.store(value);maximum=std::max(maximum,value);
        }
        peaks[size_t(i)].store(maximum);
    }
    peaks[tracks].store(std::max(peak(r.device),peaks[tracks].load()*.96f));
    for(int c=0;c<2;++c) outputPeaks[c].store(std::max(r.device.getMagnitude(c,0,count),outputPeaks[c].load()*.96f));
}

bool Engine::exportAudio(const Project& p, const Plan& plan, const File& target, bool stems, String& error, TrackMask included,
                         const std::function<void(double)>& progress) {
    const ScopedLock hold(lock);
    ScopedNoDenormals noDenormals;
    auto& r = *runtime;
    if(recordLane>=0){error="Stop recording before exporting.";return false;}
    const double timeline=plan.secondsAt(plan.length)*exportRate;
    if (timeline <= 0) { error = "Select a pattern with a valid length."; return false; }
    double sampleEnd = timeline / exportRate;
    for (const auto& e : plan.events) {
        if (!e.on) continue;
        const auto& channel=p.channels[size_t(e.track)];
        if (channel.sound!=Sound::sample || channel.gate || !channel.sample || channel.sample->edit.loop) continue;
        const auto& sample=*channel.sample;
        const SamplePlayback reader(sample);
        const auto length=reader.length / (sample.rate * reader.ratio * std::exp2((e.pitch-60)/12.));
        sampleEnd=std::max(sampleEnd,plan.secondsAt(e.tick)+length);
    }
    auto echoTail = [](const Mix& m) {
        if (!m.fx[echo] || m.delayWet<=0.f) return 0.;
        return m.time * .001 * (m.feedback<1.f ? 1. : 1. + std::ceil(std::log(.001) / std::log(m.feedback*.01)));
    };
    double trackTail=0.;
    for (const auto& channel:p.channels) trackTail=std::max(trackTail,echoTail(channel.mix));
    for(const auto& bus:p.groups)trackTail=std::max(trackTail,echoTail(bus.mix));
    for(const auto& bus:p.returns)trackTail=std::max(trackTail,echoTail(bus.mix));
    double pluginTail=0.;
    for(int i=0;i<p.count;++i){
        double tail=0.;
        for(const auto& effect:r.slots[size_t(i)].inserts)
            if(effect.plugin && !effect.bypassed)tail+=jlimit(0.,20.,effect.plugin->getTailLengthSeconds());
        pluginTail=std::max(pluginTail,tail);
    }
    const auto frames=std::ceil((sampleEnd + std::max(2.5,trackTail+pluginTail+echoTail(p.master)+.5)) * exportRate);
    const double capacity=(4294967295. - 1024.) / (stems ? 8. : 6.);
    if (frames>capacity) {error="The export exceeds the WAV size limit. Export shorter patterns or a shorter song chain."; return false;}
    const int fullLength=static_cast<int>(frames);
    std::array<std::unique_ptr<TemporaryFile>,tracks+1> temp;
    std::array<std::unique_ptr<AudioFormatWriter>,tracks+1> writers;
    std::array<AudioBuffer<float>,tracks> stemBuffers;
    std::array<AudioBuffer<float>*,tracks> requests {};
    WavAudioFormat wav;
    const auto root = stems ? target : target.getParentDirectory();
    if (stems && root.createDirectory().failed()) { error = "Unable to create the stems folder."; return false; }
    auto open = [&](int index, File file) {
        temp[size_t(index)] = std::make_unique<TemporaryFile>(file);
        auto stream = temp[size_t(index)]->getFile().createOutputStream();
        if (!stream) return false;
        auto* writer = wav.createWriterFor(stream.get(),exportRate,2,index==tracks?24:32,{},0);
        if (!writer) return false;
        stream.release();
        writers[size_t(index)].reset(writer);
        return true;
    };
    if (!open(tracks,stems ? root.getChildFile("00 Master.wav") : target)) {
        error = "Unable to create the master WAV."; return false;
    }
    if (stems) {
        for (int i = 0; i < p.count; ++i) {
            if (!(included&(TrackMask{1}<<i))) continue;
            const auto name = File::createLegalFileName(p.channels[size_t(i)].name);
            const auto file = root.getChildFile(String(i + 1).paddedLeft('0',2) + " " + name + ".wav");
            if (!open(i,file)) { error = "Unable to create " + file.getFileName(); return false; }
            stemBuffers[size_t(i)].setSize(2,exportBlock);
            requests[size_t(i)] = &stemBuffers[size_t(i)];
        }
    }
    const auto oldRate = r.rate;
    const auto oldBlock = r.block;
    auto oldPlan = r.plan;
    r.isPlaying = true; r.looping = false;
    // Offline export uses its own Engine. JUCE and VST3 require host setup and
    // resource activation on the message thread, even when rendering on a worker.
    if(!MessageManager::callSync([&]{
        r.configure(p);
        r.setPlan(plan,0,true);
        for(auto& s:r.slots){
            if(s.plugin)s.plugin->releaseResources();
            for(auto& effect:s.inserts)effect.release();
        }
        r.prepare(exportRate,exportBlock,true);
    })){
        error="Unable to prepare the audio render.";return false;
    }
    AudioBuffer<float> mix(2,exportBlock);
    bool ok = true;
    for (int at = 0; at < fullLength && ok; at += exportBlock) {
        const int count = std::min(exportBlock,fullLength-at);
        for (auto* b : requests) if (b) b->clear();
        r.render(count,mix,stems ? &requests : nullptr);
        ok = writers[tracks]->writeFromAudioSampleBuffer(mix,0,count);
        for (int i = 0; i < tracks && ok; ++i) if (writers[size_t(i)])
            ok = writers[size_t(i)]->writeFromAudioSampleBuffer(stemBuffers[size_t(i)],0,count);
        if(progress && (at/exportBlock%16==0 || at+count==fullLength))
            progress(double(at+count)/fullLength);
    }
    for (auto& w : writers) w.reset();
    if(!MessageManager::callSync([&]{
        for(auto& s:r.slots){
            if(s.plugin)s.plugin->releaseResources();
            for(auto& effect:s.inserts)effect.release();
        }
        r.looping=true;r.isPlaying=false;
        r.setPlan(std::move(oldPlan),0,true);
        r.prepare(oldRate,oldBlock,false);
    })){
        error="Unable to finish the audio render.";return false;
    }
    running.store(false); shownTick.store(-1); shownPattern.store(-1); shownTimeline.store(0);
    if (!ok) { error = "WAV rendering could not write all frames."; return false; }
    for (auto& f : temp) if (f && !f->overwriteTargetFileWithTemporary()) {
        error = "Could not finish writing " + f->getTargetFile().getFileName(); return false;
    }
    return true;
}
}
