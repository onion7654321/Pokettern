#pragma once
#include "Project.h"
#include <juce_dsp/juce_dsp.h>
#include <cmath>
#include <regex>
#include <numeric>

namespace pp {
inline int nearestScaleNote(int note,int root,int mode) {
    note=jlimit(0,127,note);
    for (int distance=0;distance<12;++distance) {
        if(note-distance>=0 && inScale(note-distance,root,mode)) return note-distance;
        if(note+distance<=127 && inScale(note+distance,root,mode)) return note+distance;
    }
    return note;
}

struct ImportedMidi {
    Notes notes;
    int tonic=-1;
    String error;
};

inline ImportedMidi readMidiNotes(const File& file) {
    ImportedMidi result;
    auto stream=file.createInputStream();
    MidiFile midi;
    if (!stream || stream->getTotalLength()>16*1024*1024 || !midi.readFrom(*stream) || midi.getTimeFormat()<=0) {
        result.error="Choose a standard beat-based MIDI file (.mid or .midi).";
        return result;
    }
    const double clock=double(ppq)/midi.getTimeFormat();
    MidiMessageSequence keys;
    midi.findAllKeySigEvents(keys);
    if(keys.getNumEvents()) {
        const auto& key=keys.getEventPointer(0)->message;
        result.tonic=(key.getKeySignatureNumberOfSharpsOrFlats()*7+(key.isKeySignatureMajorKey()?0:9)+60)%12;
    }
    for (int lane=0;lane<midi.getNumTracks();++lane) {
        const auto* sequence=midi.getTrack(lane);
        struct PitchInput {
            int msb=127,lsb=127,range=200;
            std::map<int,int> cents;
        };
        std::array<PitchInput,16> wheel;
        for(int i=0;i<sequence->getNumEvents();++i){
            const auto& msg=sequence->getEventPointer(i)->message;
            if(msg.getChannel()<1)continue;
            auto& pitch=wheel[size_t(msg.getChannel()-1)];
            if(msg.isController()){
                const int id=msg.getControllerNumber(),value=msg.getControllerValue();
                if(id==101)pitch.msb=value;
                if(id==100)pitch.lsb=value;
                if(pitch.msb!=0 || pitch.lsb!=0)continue;
                if(id==6)pitch.range=std::min(48,value)*100;
                if(id==38)pitch.range=(pitch.range/100)*100+std::min(99,value);
            }
            if(msg.isPitchWheel()){
                const int tick=roundToInt(msg.getTimeStamp()*clock);
                pitch.cents[tick]=jlimit(-notePitchRange,notePitchRange,
                    roundToInt((msg.getPitchWheelValue()-8192)*pitch.range/8192.));
            }
        }
        for (int i=0;i<sequence->getNumEvents();++i) {
            const auto* e=sequence->getEventPointer(i);
            if(!e->message.isNoteOn()) continue;
            const double start=e->message.getTimeStamp()*clock;
            const double end=e->noteOffObject ? e->noteOffObject->message.getTimeStamp()*clock : start+ppq/4;
            constexpr int maxMidiTicks=maxPatternBars*Meter{16,2}.measure();
            if(result.notes.size()>=8000 || start>=maxMidiTicks || end>maxMidiTicks) {
                result.error="MIDI is too long for one pattern.";
                return result;
            }
            const int tick=roundToInt(start);
            const int release=e->noteOffObject?e->noteOffObject->message.getVelocity():0;
            auto& note=result.notes.emplace_back(Note{tick,std::max(1,roundToInt(end)-tick),e->message.getNoteNumber(),e->message.getVelocity(),false,release});
            const auto& bends=wheel[size_t(e->message.getChannel()-1)].cents;
            const auto next=bends.upper_bound(tick),last=bends.lower_bound(tick+note.length);
            const int startCents=next==bends.begin()?0:std::prev(next)->second;
            const bool changing=next!=last && std::any_of(next,last,[](const auto& event){return event.second!=0;});
            if(startCents!=0 || changing){
                note.pitchCurve.push_back({0,startCents});
                const auto count=std::distance(next,last);
                const auto step=std::max<decltype(count)>(1,(count+maxNotePitchPoints-3)/(maxNotePitchPoints-2));
                int read=0;
                for(auto point=next;point!=last;++point,++read){
                    if(read%step==0 || std::next(point)==last)note.pitchCurve.push_back({point->first-tick,point->second});
                }
            }
        }
    }
    if(result.notes.empty()) result.error="No MIDI notes were found.";
    return result;
}

struct SampleTags { double bpm=0; int tonic=-1; bool minor=false; };

inline SampleTags sampleTags(const String& filename) {
    SampleTags tags;
    const std::string name=filename.toStdString();
    std::smatch match;
    static const std::regex tempo(R"((?:^|[^0-9])([0-9]{2,3}(?:\.[0-9]+)?)\s*bpm(?:$|[^[:alnum:]]))",std::regex::icase);
    static const std::regex pitch(R"((?:^|[^[:alnum:]])([A-Ga-g])([#b]?)[ _-]?(minor|min|major|maj|m)(?:$|[^[:alnum:]]))");
    if(std::regex_search(name,match,tempo)) {
        const double bpm=String(match[1].str()).getDoubleValue();
        if(bpm>=40 && bpm<=240) tags.bpm=bpm;
    }
    if(std::regex_search(name,match,pitch)) {
        constexpr int roots[]{9,11,0,2,4,5,7};
        const auto a=match[2].str();
        tags.tonic=(12+roots[std::toupper(match[1].str()[0])-'A']+(a=="#"?1:a=="b"?-1:0))%12;
        tags.minor=match[3].str()=="m" || match[3].str().starts_with("min");
    }
    return tags;
}

inline void estimateSampleTags(const Sample& sample,SampleTags& tags) {
    const auto& audio=sample.audio;
    const int length=std::min(audio.getNumSamples(),int(sample.rate*20));
    if(tags.bpm==0 && length>=sample.rate*3.0) {
        const int hop=std::max(1,roundToInt(sample.rate/100.));
        std::vector<float> onset;
        float previous=0;
        for(int start=0;start+hop<=length;start+=hop) {
            const float rms=audio.getRMSLevel(0,start,hop);
            onset.push_back(std::max(0.f,rms-previous));
            previous=rms;
        }
        auto correlation=[&](int lag) {
            double cross=0,a=0,b=0;
            for(int i=lag;i<(int)onset.size();++i) {
                cross+=onset[i]*onset[i-lag];a+=onset[i]*onset[i];b+=onset[i-lag]*onset[i-lag];
            }
            return cross/(1e-8+std::sqrt(a*b));
        };
        double best=.30;
        for(int lag=30;lag<=93;++lag) {
            const auto now=correlation(lag);
            if(now<=correlation(lag-1) || now<correlation(lag+1)) continue;
            const auto score=now*.74+correlation(lag*2)*.26;
            if(score>best) {best=score;tags.bpm=sample.rate*60/(lag*hop);}
        }
    }
    if(tags.tonic>=0 || length<2048) return;
    constexpr int size=8192;
    juce::dsp::FFT fft(13);
    std::vector<float> data(2*size);
    std::array<double,12> chroma{};
    const int stride=std::max(1,roundToInt(sample.rate/22050));
    for (int start=0;start+size*stride<length;start+=size*stride/2) {
        for(int i=0;i<size;++i) {
            const float mono=audio.getSample(0,start+i*stride);
            data[i]=mono*(.5f-.5f*std::cos(MathConstants<float>::twoPi*i/size));
        }
        fft.performFrequencyOnlyForwardTransform(data.data(),true);
        for (int bin=2;bin<size/2-1;++bin) {
            const double hz=bin*sample.rate/(size*stride);
            if(hz<55) continue;
            if(hz>2100) break;
            if(data[bin]<data[bin-1] || data[bin]<=data[bin+1]) continue;
            const auto delta=.5*(data[bin+1]-data[bin-1])/(2*data[bin]-data[bin-1]-data[bin+1]+1e-9);
            const int key=roundToInt(69+12*std::log2((bin+delta)*sample.rate/(size*stride*440.)));
            chroma[(key+120)%12]+=data[bin]/std::sqrt(hz);
        }
    }
    const double sum=std::accumulate(chroma.begin(),chroma.end(),0.);
    if(sum<=1e-6) return;
    static constexpr double major[]{6.35,2.23,3.48,2.33,4.38,4.09,2.52,5.19,2.39,3.66,2.29,2.88};
    static constexpr double minor[]{6.33,2.68,3.52,5.38,2.60,3.53,2.54,4.75,3.98,2.69,3.34,3.17};
    double best=0,next=0;
    int root=-1;bool isMinor=false;
    for(bool m:{false,true}) for(int key=0;key<12;++key) {
        double score=0;
        for(int i=0;i<12;++i)score+=chroma[(i+key)%12]*(m?minor[i]:major[i])/sum;
        if(score>best){next=best;best=score;root=key;isMinor=m;}
        else next=std::max(next,score);
    }
    if(best>4.05 && best-next>.14){tags.tonic=root;tags.minor=isMinor;}
}

inline std::shared_ptr<Sample> renderMatchedSample(const Sample& sample,double durationRatio,int transpose) {
    if (std::abs(durationRatio-1)<.002 && transpose==0) return {};
    const auto& source=sample.audio;
    const double pitch=std::exp2(transpose/12.);
    const int finalSize=roundToInt(source.getNumSamples()*durationRatio);
    const int stretchedSize=roundToInt(finalSize*pitch);
    if(finalSize<1 || stretchedSize<1 || finalSize>sample.rate*120 || stretchedSize>22000000) return {};
    const auto window=jlimit(128,8192,roundToInt(sample.rate*.04));
    const int hop=window/2, channels=source.getNumChannels();
    AudioBuffer<float> stretched(channels,stretchedSize+window);
    stretched.clear();
    const int available=source.getNumSamples(), last=std::max(0,available-window);
    const double stretch=double(stretchedSize)/available;
    for(int at=0;at<stretchedSize;at+=hop) {
        const int nominal=jlimit(0,last,roundToInt(at/stretch));
        const int search=std::min(hop/2,nominal);
        int position=nominal;
        if(at>0 && search>0) {
            double best=-2;
            for(int offset=-search;offset<=std::min(search,last-nominal);offset+=std::max(1,window/128)){
                const auto* a=stretched.getReadPointer(0,at);
                const auto* b=source.getReadPointer(0,nominal+offset);
                double cross=0, aa=0, bb=0;
                for(int j=0;j<hop;j+=std::max(1,hop/48)){cross+=a[j]*b[j];aa+=a[j]*a[j];bb+=b[j]*b[j];}
                const auto score=cross/(1e-8+std::sqrt(aa*bb))-.035*std::abs(offset)/search;
                if(score>best){best=score;position=nominal+offset;}
            }
        }
        for(int c=0;c<channels;++c) for(int j=0;j<window;++j) {
            const auto value=position+j<available?source.getSample(c,position+j):0.f;
            const float gain=at==0 || j>=hop ? 1.f : float(j)/hop;
            stretched.setSample(c,at+j,stretched.getSample(c,at+j)*(1.f-gain)+value*gain);
        }
    }
    AudioBuffer<float> output(channels,finalSize);
    for(int c=0;c<channels;++c) for(int i=0;i<finalSize;++i) {
        const auto at=i*pitch;
        const int base=std::min(int(at),stretchedSize-1);
        const auto a=stretched.getSample(c,base),b=stretched.getSample(c,base+1);
        output.setSample(c,i,a+(b-a)*float(at-base));
    }
    MemoryBlock data;
    WavAudioFormat wave;
    std::unique_ptr<AudioFormatWriter> writer(wave.createWriterFor(new MemoryOutputStream(data,false),sample.rate,channels,24,{},0));
    if(!writer || !writer->writeFromAudioSampleBuffer(output,0,finalSize)) return {};
    writer.reset();
    MemoryInputStream stream(data,false);
    return decodeSample(stream,sample.name);
}
}
