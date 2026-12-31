#pragma once
// Included inside namespace pp. Published audio is immutable. A new edit shares the
// decoded PCM and encoded project asset, including across undo and pattern copies.
enum class SampleFade { custom, none, noBleeding, transient, smooth };
struct SampleEdit {
    int start=0,end=0;
    float gain=0,tune=0,fade=0;
    bool reverse=false,loop=false;
    int rootNote=60;
    float pan=0;
    bool mono=false;
    SampleFade fadeMode=SampleFade::custom;
    bool operator==(const SampleEdit&) const=default;
    void clamp(int frames) {
        start=jlimit(0,std::max(0,frames-1),start);
        end=end>0?jlimit(start+1,std::max(start+1,frames),end):frames;
        rootNote=jlimit(0,127,rootNote);
        pan=std::isfinite(pan)?jlimit(-100.f,100.f,pan):0.f;
        gain=std::isfinite(gain)?jlimit(-60.f,12.f,gain):0;
        tune=std::isfinite(tune)?jlimit(-24.f,24.f,tune):0;
        fade=std::isfinite(fade)?jlimit(0.f,500.f,fade):0;
    }
};
struct Sample {
    struct Data {
        MemoryBlock source;
        AudioBuffer<float> audio;
        std::array<float,2048> waveform{};
    };
    const std::shared_ptr<Data> data;
    MemoryBlock& source;
    AudioBuffer<float>& audio;
    std::array<float,2048>& waveform;
    String name;
    double rate=44100;
    SampleEdit edit;
    explicit Sample(std::shared_ptr<Data> storage=std::make_shared<Data>())
        : data(std::move(storage)),source(data->source),audio(data->audio),waveform(data->waveform) {}
    auto edited(SampleEdit next) const {
        auto result=std::make_shared<Sample>(data);
        next.clamp(audio.getNumSamples());
        result->edit=next;result->name=name;result->rate=rate;
        return result;
    }
    void cachePeaks(){
        const int64 count=audio.getNumSamples();
        if(!count)return;
        for(int i=0;i<int(waveform.size());++i){
            const int a=int(count*i/waveform.size()),b=int(count*(i+1)/waveform.size());
            waveform[size_t(i)]=audio.getMagnitude(a,std::max(1,b-a));
        }
    }
};
struct SamplePlayback {
    int start=0,length=0;
    double ratio=1;
    float level=1,fadeIn=0,fadeOut=0;
    bool reverse=false,loop=false;
    SamplePlayback()=default;
    explicit SamplePlayback(const Sample& sample) {
        auto edit=sample.edit;edit.clamp(sample.audio.getNumSamples());
        start=edit.start;length=edit.end-start;
        ratio=std::exp2(edit.tune/12.);
        level=Decibels::decibelsToGain(edit.gain);
        reverse=edit.reverse;loop=edit.loop;
        float in=edit.fade,out=edit.fade;
        switch(edit.fadeMode){
            case SampleFade::none: in=out=0;break;
            case SampleFade::noBleeding: in=out=2;break;
            case SampleFade::transient: in=0;out=4;break;
            case SampleFade::smooth: in=out=12;break;
            default: break;
        }
        fadeIn=std::min(float(in*sample.rate*.001),length*.5f);
        fadeOut=std::min(float(out*sample.rate*.001),length*.5f);
    }
    double position(double cursor) const {
        return start+(reverse?std::max(0.,length-1.-cursor):cursor);
    }
    float read(const Sample& s,int channel,double cursor) const noexcept {
        if(cursor<0 || cursor>=length)return 0;
        const auto pos=position(cursor);
        const auto a=int(pos),b=std::min(a+1,start+length-1);
        auto* input=s.audio.getReadPointer(std::min(channel,s.audio.getNumChannels()-1));
        float amp=level;
        if(fadeIn>0)amp*=jlimit(0.f,1.f,float(cursor)/fadeIn);
        if(fadeOut>0)amp*=jlimit(0.f,1.f,float(length-1.-cursor)/fadeOut);
        return (input[a]+float(pos-a)*(input[b]-input[a]))*amp;
    }
};
