#pragma once
#include "Project.h"

namespace pp {
inline AutomationCurve copyCurveRange(EnvelopeView src,LoopRegion range) {
    AutomationCurve result;
    result.enabled=src.enabled;
    if(!range.valid() || src.points.empty())return result;
    const auto takeBoundary=[&](int tick) {
        const auto next=src.points.upper_bound(tick);
        if(next==src.points.begin())return;
        result.points[tick-range.start]=roundToInt(envelopeValue(src.points,src.shapes,tick,0));
        setSegment(result.shapes,tick-range.start,pointSegment(src.shapes,std::prev(next)->first));
    };
    for(auto it=src.points.lower_bound(range.start);it!=src.points.end() && it->first<range.end;++it){
        const int offset=it->first-range.start;
        result.points[offset]=it->second;
        setSegment(result.shapes,offset,pointSegment(src.shapes,it->first));
    }
    if(!src.points.contains(range.start))takeBoundary(range.start);
    if(!src.points.contains(range.end-1) && range.end-1>range.start)takeBoundary(range.end-1);
    return result;
}
inline void pasteCurveRange(AutomationCurve& dest,const AutomationCurve& src,int at,int duration,int total) {
    if(src.points.empty() || duration<=0)return;
    const int end=std::min(total,at+duration);
    if(at<0 || at>=end)return;
    if(dest.points.empty())dest.enabled=src.enabled;
    const int before=at-1;
    const auto addBoundary=[&](int tick) {
        if(tick<0 || tick>=total || dest.points.empty() || tick<dest.points.begin()->first)return;
        insertValuePoint(dest,tick,8192);
    };
    addBoundary(end);addBoundary(before);
    dest.points.erase(dest.points.lower_bound(at),dest.points.lower_bound(end));
    dest.shapes.erase(dest.shapes.lower_bound(at),dest.shapes.lower_bound(end));
    for(auto [offset,value]:src.points)if(offset>=0 && offset<end-at && dest.points.size()<maxAutomationPoints){
        dest.points[at+offset]=value;
        setSegment(dest.shapes,at+offset,pointSegment(src.shapes,offset));
    }
}
inline Take copyTakeRange(const Pattern& p,int lane,LoopRegion region,bool withNotes) {
    Take result;
    if(withNotes){
        for(const auto& note:p.lanes[size_t(lane)]){
            const int begin=std::max(note.tick,region.start),end=std::min(note.tick+note.length,region.end);
            if(end<=begin)continue;
            auto clipped=sliceNote(note,begin,end);
            clipped.tick-=region.start;
            result.notes.push_back(std::move(clipped));
        }
    }
    const std::array<std::map<int,int>*,3> points{&result.bends,&result.pan,&result.gain};
    for(int index=0;index<3;++index){
        auto copy=copyCurveRange(p.viewEnvelope(lane,{index+1,{}}),region);
        *points[size_t(index)]=std::move(copy.points);
        result.automation.shapes[size_t(index)]=std::move(copy.shapes);
        result.automation.disabled[size_t(index)]=!copy.enabled;
    }
    for(const auto& [key,curve]:p.automation[size_t(lane)].fx){
        auto copy=copyCurveRange(curve.view(),region);
        if(!copy.points.empty())result.automation.fx.emplace(key,std::move(copy));
    }
    return result;
}
inline void pasteTakeAutomation(Pattern& p,int lane,const Track& track,const Take& content,int at,int duration) {
    const auto paste=[&](EnvelopeTarget target,const AutomationCurve& copy) {
        if(copy.points.empty())return;
        auto dest=p.envelopeSnapshot(lane,target);
        pasteCurveRange(dest,copy,at,duration,p.length());
        p.setEnvelope(lane,target,std::move(dest));
    };
    const std::array<const std::map<int,int>*,3> points{&content.bends,&content.pan,&content.gain};
    for(int i=0;i<3;++i)if(!points[size_t(i)]->empty())
        paste({i+1,{}},{*points[size_t(i)],content.automation.shapes[size_t(i)],!content.automation.disabled[size_t(i)]});
    for(const auto& [key,curve]:content.automation.fx)if(hasAutomationPlugin(track,key.plugin))paste({4,key},curve);
}
inline void restoreTakeContent(Pattern& p,int lane,const Take& take) {
    p.lanes[lane]=take.notes;p.bends[lane]=take.bends;p.pans[lane]=take.pan;p.gains[lane]=take.gain;
    p.automation[lane]=take.automation;
}

struct AudioExcerpt {
    std::shared_ptr<Sample> source;
    int start=0,end=0;
};
// Clipboard coordinates are in the audible timeline, not the original file.
inline int playbackFrames(const Sample& sample,double duration){
    const SamplePlayback playback(sample);
    double frames=std::max(0.,std::round(duration*sample.rate));
    if(!playback.loop)frames=std::min(frames,std::ceil(playback.length/playback.ratio));
    return int(std::min(frames,double(std::numeric_limits<int>::max())));
}
inline float playbackSample(const Sample& sample,const SamplePlayback& playback,int channel,double frame){
    auto cursor=frame*playback.ratio;
    if(cursor>=playback.length && playback.loop && playback.length>0)
        cursor=std::fmod(cursor,double(playback.length));
    return playback.read(sample,channel,cursor);
}
inline AudioExcerpt excerptFrom(const std::shared_ptr<Sample>& sample,double start,double end) {
    if(!sample)return {};
    const int length=playbackFrames(*sample,end);
    const int first=int(jlimit(0.,double(length),std::round(start*sample->rate)));
    return length>first?AudioExcerpt{sample,first,length}:AudioExcerpt{};
}
inline std::optional<std::shared_ptr<Sample>> editRecordedRange(const std::shared_ptr<Sample>& current,
    double start,double end,const AudioExcerpt& insert,double duration) {
    if(!current && !insert.source)return std::shared_ptr<Sample>{};
    const auto rate=current?current->rate:insert.source->rate;
    if(start<0 || end<=start || start*rate>22000000.)return {};
    const int from=roundToInt(start*rate),to=roundToInt(std::min(22000001.,end*rate));
    const int existing=current?playbackFrames(*current,duration):0;
    if(!insert.source && from>=existing)return current;
    if(!insert.source && from==0 && to>=existing)return std::shared_ptr<Sample>{};
    const int channels=std::max(current?current->audio.getNumChannels():1,insert.source?insert.source->audio.getNumChannels():1);
    const int inserted=insert.source?roundToInt(std::min(double(to-from),(insert.end-insert.start)*rate/insert.source->rate)):0;
    const int frames=std::max(existing,inserted>0?from+inserted:0);
    if(frames<=0 || frames>22000000 || size_t(frames)*channels*3+1024>maxSampleBytes)return {};
    auto sample=std::make_shared<Sample>();
    sample->rate=rate;
    sample->name=current?current->name:insert.source->name;
    auto& buffer=sample->audio;
    buffer.setSize(channels,frames);buffer.clear();
    for(int c=0;c<channels;++c){
        if(current){
            const SamplePlayback reader(*current);
            auto* output=buffer.getWritePointer(c);
            for(int i=0;i<existing;++i)output[i]=playbackSample(*current,reader,c,i);
        }
        if(from<frames)buffer.clear(c,from,std::min(to,frames)-from);
        if(inserted>0){
            const SamplePlayback reader(*insert.source);
            auto* output=buffer.getWritePointer(c,from);
            for(int i=0;i<inserted;++i){
                const double pos=std::min(double(insert.end-1),insert.start+i*insert.source->rate/rate);
                output[i]=playbackSample(*insert.source,reader,c,pos);
            }
        }
    }
    WavAudioFormat format;
    std::unique_ptr<AudioFormatWriter> writer(format.createWriterFor(new MemoryOutputStream(sample->source,false),
        rate,unsigned(channels),24,{},0));
    if(!writer || !writer->writeFromAudioSampleBuffer(buffer,0,frames))return {};
    writer.reset();
    sample->cachePeaks();
    return sample;
}
}
