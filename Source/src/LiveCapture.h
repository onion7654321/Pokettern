#pragma once
#include "Project.h"
#include <atomic>
#include <thread>

namespace pp {
// One audio-thread writer. begin/finish run on the message thread. The display
// reads only atomic peaks, never the buffer being filled by the device.
struct TakeDisplay {
    static constexpr int bins=1024;
    std::array<float,bins> peaks{};
    int start=0,position=0,limit=0,lead=0;
    double rate=0;
    float level=0;
};
class LiveCapture {
    AudioBuffer<float> buffer;
    std::array<std::atomic<float>,TakeDisplay::bins> peaks{};
    std::atomic<int> position{0},lead{0},playback{0};
    std::atomic<bool> accepting{false},writing{false};
    std::atomic<float> level{0};
    int start=0,limit=0,discard=0;
    double rate=0;
    bool received=false;
public:
    static constexpr int capacity=22000000;
    void begin(AudioBuffer<float> preallocated,int first,int countIn,double sampleRate,int driverDelay=0) {
        close();
        buffer=std::move(preallocated);
        start=first;limit=buffer.getNumSamples();rate=sampleRate;
        position=start;playback=start;lead=countIn;level=0;received=false;
        discard=std::max(0,driverDelay);
        for(auto& p:peaks)p.store(0,std::memory_order_relaxed);
        accepting=true;
    }
    void close() {
        accepting=false;
        while(writing.load())std::this_thread::yield();
    }
    void push(const float* input,int frames) noexcept {
        if(!accepting.load() || frames<=0)return;
        writing=true;
        if(accepting.load()){
            int skip=std::min(lead.load(),frames);
            lead-=skip;
            playback=std::min(limit,playback.load()+frames-skip);
            // Advance input by dropping the delayed prefix, then keep reading
            // the corresponding tail after transport reaches the pattern end.
            const int prefix=std::min(discard,frames-skip);
            discard-=prefix;skip+=prefix;
            int at=position.load();
            const int n=std::min(limit-at,frames-skip);
            if(n>0 && input){
                input+=skip;
                received=true;
                buffer.copyFrom(0,at,input,n);
                float peak=0;
                for(int i=0;i<n;){
                    const int bin=int(int64(at+i)*TakeDisplay::bins/limit);
                    const int end=std::min(n,int((int64(bin+1)*limit+TakeDisplay::bins-1)/TakeDisplay::bins)-at);
                    const float value=buffer.getMagnitude(0,at+i,end-i);
                    auto& p=peaks[size_t(bin)];
                    if(p.load(std::memory_order_relaxed)<value)p.store(value,std::memory_order_relaxed);
                    peak=std::max(peak,value);i=end;
                }
                level=std::max(level.load()*.87f,peak);
            }
            position=at+n;
        }
        writing=false;
    }
    int playPosition() const noexcept {return playback.load();}
    int current() const noexcept {return position.load();}
    int countIn() const noexcept {return lead.load();}
    TakeDisplay display() const {
        TakeDisplay d;
        d.position=current();d.lead=countIn();d.limit=limit;d.start=start;d.rate=rate;d.level=level;
        for(int i=0;i<d.bins;++i)d.peaks[size_t(i)]=peaks[size_t(i)].load(std::memory_order_relaxed);
        return d;
    }
    AudioBuffer<float> finish(int& frames) {
        close();frames=received && current()>start?current():0;
        return std::move(buffer);
    }
};
}
