#include "PianoTools.h"
#include <limits>
#include <random>

namespace pp {
namespace {
struct PhraseRange {
    int end=0;
    std::vector<int> bars;
    bool clipped=false;
};

PhraseRange phraseRange(const PianoToolContext& context,const PhraseOptions& options) {
    const auto& pattern=context.pattern;
    const int duration=pattern.length();
    const int start=options.playhead?jlimit(0,duration-1,context.playhead):0;
    const int firstBar=pattern.barAt(start);
    const int offset=start-pattern.barTick(firstBar);
    PhraseRange range;
    for(int bar=firstBar;bar<pattern.bars && bar<firstBar+options.bars;++bar){
        const int tick=pattern.barTick(bar)+offset;
        if(tick>=duration)break;
        range.bars.push_back(tick);
    }
    const int intended=pattern.barTick(jmin(pattern.bars,firstBar+options.bars))+offset;
    range.end=jmin(duration,intended);
    range.clipped=firstBar+options.bars>pattern.bars || intended>duration;
    return range;
}

std::vector<int> scalePitches(int tonic,int scale,int from,int to) {
    std::vector<int> keys;
    for(int key=from;key<=to;++key)if(inScale(key,tonic,scale))keys.push_back(key);
    return keys;
}

Notes chordsFor(const ChordOptions& options,const PhraseRange& range,StringArray& names) {
    static constexpr std::array<std::array<int,4>,5> progressions{{
        {0,4,5,3},{5,3,0,4},{1,4,0,5},{0,3,4,0},{0,5,3,4}
    }};
    const auto scale=scalePitches(options.tonic,options.scale,options.tonic,options.tonic+11);
    const auto& progression=progressions[size_t(jlimit(0,int(progressions.size())-1,options.progression))];
    const int octave=12*(options.octave+1);
    const int count=int(scale.size());
    const auto pitch=[&](int degree){return octave+scale[size_t(degree%count)]+12*(degree/count);};
    Random rng(options.seed);
    std::vector<int> previous;
    Notes notes;
    const auto add=[&](int degree,int start,int end,bool main){
        std::vector<int> chord;
        for(int i=0;i<options.voices;++i)chord.push_back(pitch(degree+i*2));
        while(chord.back()>127)for(auto& key:chord)key-=12;
        if(options.voiceLeading && chord.size()==previous.size()){
            auto inversion=chord,best=chord;
            int bestDistance=std::numeric_limits<int>::max();
            for(size_t i=0;i<chord.size();++i){
                for(int shift:{0,-12,12}){
                    if(inversion.front()+shift<0 || inversion.back()+shift>127)continue;
                    int distance=0;
                    for(size_t voice=0;voice<inversion.size();++voice)
                        distance+=std::abs(inversion[voice]+shift-previous[voice]);
                    if(distance<bestDistance){
                        bestDistance=distance;
                        std::transform(inversion.begin(),inversion.end(),best.begin(),[shift](int key){return key+shift;});
                    }
                }
                std::rotate(inversion.begin(),inversion.begin()+1,inversion.end());
                int& highest=inversion.back();
                const int previousHighest=inversion[inversion.size()-2];
                while(highest<=previousHighest)highest+=12;
            }
            chord=std::move(best);
        }
        if(main && names.size()<4){
            const int root=pitch(degree);
            const int third=(pitch(degree+2)-root)%12,fifth=(pitch(degree+4)-root)%12;
            String name=pitchNames()[root%12];
            if(fifth==6)name+="dim";
            else if(fifth==8)name+="aug";
            else if(third==3)name+="m";
            if(options.voices>=4){
                if((pitch(degree+6)-root)%12==11)name+="maj";
                name+=options.voices==4?"7":"9";
            }
            names.add(name);
        }
        const int duration=end-start;
        for(int key:chord)notes.push_back({start,jmax(1,duration-jmin(12,duration/12)),key,84+rng.nextInt(17)});
        previous=std::move(chord);
    };
    for(size_t i=0;i<range.bars.size();++i){
        const int start=range.bars[i],end=i+1<range.bars.size()?range.bars[i+1]:range.end;
        const int degree=progression[i%4]%count;
        const bool passing=end-start>=ppq && rng.nextInt(100)<options.variation;
        const int middle=passing?start+(end-start)*3/4:end;
        add(degree,start,middle,true);
        if(passing)add((degree+1)%count,middle,end,false);
    }
    return notes;
}

template<class Action>
void forChords(Notes phrase,Action action) {
    std::stable_sort(phrase.begin(),phrase.end(),[](const Note& a,const Note& b){
        return std::tie(a.tick,a.key)<std::tie(b.tick,b.key);
    });
    for(auto first=phrase.begin();first!=phrase.end();){
        auto next=std::find_if(first,phrase.end(),[tick=first->tick](const Note& note){return note.tick!=tick;});
        action(Notes(first,next),next==phrase.end()?std::numeric_limits<int>::max():next->tick);
        first=next;
    }
}

Notes arpeggiate(const Notes& input,const ArpeggioOptions& options) {
    Notes output;
    const int step=jmax(1,options.rate*(options.triplet?2:3)/3);
    Random rng(9823);
    forChords(input,[&](const Notes& chord,int nextChord){
        Notes pitches;
        std::array<bool,128> used{};
        int end=chord.front().tick;
        for(const auto& note:chord)end=jmax(end,note.tick+note.length);
        end=jmin(end,nextChord);
        for(int octave=0;octave<options.octaves;++octave){
            for(auto note:chord){
                note.key+=12*octave;
                if(note.key>127 || used[size_t(note.key)])continue;
                used[size_t(note.key)]=true;
                pitches.push_back(note);
            }
        }
        std::stable_sort(pitches.begin(),pitches.end(),[](const Note& a,const Note& b){return a.key<b.key;});
        const int count=int(pitches.size());
        if(count==0)return;
        for(int tick=chord.front().tick,index=0;tick<end && output.size()<=maxRollNotes;tick+=step,++index){
            const int velocity=options.steps[size_t(index%int(options.steps.size()))];
            if(velocity<=0)continue;
            int voice=index%count;
            if(options.order==1)voice=count-1-voice;
            if(options.order==2 && count>1){
                const int cycle=2*count-2;
                voice=index%cycle;
                if(voice>=count)voice=cycle-voice;
            }
            if(options.order==3)voice=rng.nextInt(count);
            auto note=pitches[size_t(voice)];
            note.tick=tick;
            note.length=jmin(end-tick,jmax(1,roundToInt(step*options.gate/100.)));
            if(options.stepVelocity)note.velocity=velocity;
            output.push_back(note);
        }
    });
    return output;
}

Notes chopNotes(const Notes& input,const ChopOptions& options) {
    Notes output;
    for(auto note:input){
        const int piece=options.byLength?jmax(options.minimum,options.length):options.minimum;
        const int parts=options.byLength?jmax(1,note.length/piece+int(note.length%piece>=options.minimum)):
            jlimit(1,jmax(1,note.length/options.minimum),options.parts);
        for(int i=0;i<parts && output.size()<=maxRollNotes;++i){
            auto cut=note;
            const int offset=options.byLength?i*piece:note.length*i/parts;
            const int end=i==parts-1?note.length:options.byLength?offset+piece:note.length*(i+1)/parts;
            const int length=end-offset;
            cut.tick+=offset;
            cut.length=jlimit(1,length,jmax(jmin(length,options.minimum),roundToInt(length*(100-options.gap)/100.)));
            cut.velocity=jlimit(1,127,roundToInt(note.velocity*(1.+i*options.velocity/100.)));
            output.push_back(cut);
        }
        if(output.size()>maxRollNotes)break;
    }
    return output;
}

Notes spanNotes(const Notes& input,const SpanOptions& options,const PianoToolContext& context) {
    Notes output;
    const int low=jmin(options.low,options.high),high=jmax(options.low,options.high);
    for(auto note:input){
        const int original=note.key;
        int key=note.key+12*options.octaves;
        if(key<low || key>high){
            if(options.overflow==2)continue;
            if(options.overflow==0){
                if(key<low)key+=12*((low-key+11)/12);
                else key-=12*((key-high+11)/12);
            }
            key=jlimit(low,high,key);
        }
        if(options.stayInScale && key!=original){
            const auto scale=context.pattern.scaleAt(context.lane,note.tick,{context.pattern.tonic,context.pattern.mode});
            const auto allowed=scalePitches(scale.tonic,scale.mode,low,high);
            if(!allowed.empty())
                key=*std::min_element(allowed.begin(),allowed.end(),[key](int a,int b){return std::abs(a-key)<std::abs(b-key);});
            else key=original;
        }
        note.key=key;
        output.push_back(note);
    }
    return output;
}

Notes strumNotes(const Notes& input,const StrumOptions& options,double tempo) {
    Notes output;
    const double step=options.delayMs*tempo*ppq/60000.;
    int group=0;
    std::mt19937 rng(743);
    forChords(input,[&](Notes chord,int){
        if(options.direction==1 || (options.direction==2 && group%2))std::reverse(chord.begin(),chord.end());
        if(options.direction==3)std::shuffle(chord.begin(),chord.end(),rng);
        ++group;
        const int last=int(chord.size())-1;
        for(int i=0;i<=last;++i){
            auto note=chord[size_t(i)];
            const double rank=last>0?double(i)/last:0.;
            double curve=rank;
            if(options.curve==1)curve=rank*rank;
            if(options.curve==2)curve=1.-(1.-rank)*(1.-rank);
            const int delay=roundToInt(step*last*curve);
            note.tick+=options.keepEnds?jmin(delay,note.length-1):delay;
            if(options.keepEnds)note.length-=jmin(delay,note.length-1);
            note.velocity=jlimit(1,127,roundToInt(note.velocity*(1.+options.velocity*rank/100.)));
            output.push_back(note);
        }
    });
    return output;
}

Notes swingNotes(Notes notes,const SwingOptions& options,const PianoToolContext& context) {
    const int length=context.pattern.length();
    const int shift=roundToInt(options.grid*(options.amount-50)/50.);
    for(auto& note:notes){
        const int origin=context.pattern.meterAt(context.lane,note.tick).first;
        const int column=roundToInt(double(note.tick-origin)/options.grid);
        if(column%2==0 || (options.onGrid && note.tick!=origin+column*options.grid))continue;
        const int delay=jmin(shift,length-1-note.tick);
        note.tick+=delay;
        if(!options.keepLength)note.length=jmax(1,note.length-delay);
        note.velocity=jlimit(1,127,roundToInt(note.velocity*(100+options.velocity)/100.));
    }
    return notes;
}

// Unchanged notes have priority when new notes land on an occupied pitch.
// Existing imported overlaps in the untouched part of the idea are preserved.
Notes mergeDraft(Notes base,Notes edited,int duration) {
    std::array<std::map<int,int>,128> occupied;
    const auto reserve=[&](int pitch,int from,int until){
        auto& row=occupied[size_t(pitch)];
        auto next=row.lower_bound(from);
        if(next!=row.begin()){
            auto previous=std::prev(next);
            if(previous->second>=from){
                from=previous->first;until=jmax(until,previous->second);next=row.erase(previous);
            }
        }
        while(next!=row.end() && next->first<=until){
            until=jmax(until,next->second);next=row.erase(next);
        }
        row.emplace_hint(next,from,until);
    };
    for(const auto& note:base)reserve(note.key,note.tick,note.tick+note.length);
    std::stable_sort(edited.begin(),edited.end(),[](const Note& a,const Note& b){return a.tick<b.tick;});
    for(auto note:edited){
        if(note.tick<0 || note.tick>=duration || note.length<1)continue;
        const auto& row=occupied[size_t(note.key)];
        const auto next=row.upper_bound(note.tick);
        if(next!=row.begin() && std::prev(next)->second>note.tick)continue;
        int end=jmin(duration,note.tick+note.length);
        if(next!=row.end())end=jmin(end,next->first);
        if(end<=note.tick)continue;
        note.length=end-note.tick;
        reserve(note.key,note.tick,end);
        base.push_back(note);
    }
    return base;
}

auto noteFields(const Note& note) {
    return std::tuple{note.tick,note.key,note.length,note.velocity,note.releaseVelocity,note.muted};
}

void keepUnchanged(const Notes& original,Notes& edited,Notes& kept) {
    std::map<decltype(noteFields(Note{})),size_t> matching;
    for(const auto& note:original)++matching[noteFields(note)];
    std::erase_if(edited,[&](const Note& note){
        const auto known=matching.find(noteFields(note));
        if(known==matching.end() || known->second==0)return false;
        --known->second;
        kept.push_back(note);
        return true;
    });
}

bool equalMusically(const Notes& a,const Notes& b) {
    if(a==b)return true;
    if(a.size()!=b.size())return false;
    auto left=a,right=b;
    const auto less=[](const Note& x,const Note& y){return noteFields(x)<noteFields(y);};
    std::sort(left.begin(),left.end(),less);std::sort(right.begin(),right.end(),less);
    return left==right;
}
}

PianoToolDraft makePianoToolDraft(PianoTool tool,const PianoToolOptions& options,const PianoToolContext& context) {
    PianoToolDraft draft;
    const auto& original=context.pattern.lanes[size_t(context.lane)];
    Notes kept,edited;
    if(tool==PianoTool::chords){
        const auto& phrase=options.chords;
        const auto range=phraseRange(context,phrase);
        if(range.bars.empty())return draft;
        edited=chordsFor(options.chords,range,draft.chordNames);
        if(edited.empty()){
            draft.message="No scale pitches in this range.";
            return draft;
        }
        if(range.clipped)draft.message="Preview ends at the pattern boundary.";
        for(auto note:original){
            const int end=note.tick+note.length;
            if(!phrase.replace || end<=range.bars.front() || note.tick>=range.end){
                kept.push_back(note);
                continue;
            }
            if(note.tick<range.bars.front()){
                kept.push_back(sliceNote(note,note.tick,range.bars.front()));
            }
            if(end>range.end)kept.push_back(sliceNote(note,range.end,end));
        }
    }else{
        Notes input;
        for(size_t i=0;i<original.size();++i){
            if(!options.selectedOnly || context.selection.contains(i))input.push_back(original[i]);
            else kept.push_back(original[i]);
        }
        if(input.empty()){
            draft.message=options.selectedOnly?"Select MIDI notes first.":"Add MIDI notes to this idea first.";
            return draft;
        }
        const auto [low,high]=std::minmax_element(input.begin(),input.end(),[](const Note& a,const Note& b){return a.key<b.key;});
        draft.sourceSpan=noteName(low->key)+" - "+noteName(high->key);
        switch(tool){
            case PianoTool::arpeggiator:
                edited=arpeggiate(input,options.arpeggio);
                if(!options.arpeggio.replace)kept=original;
                break;
            case PianoTool::chop: edited=chopNotes(input,options.chop);break;
            case PianoTool::span: edited=spanNotes(input,options.span,context);break;
            case PianoTool::strum: edited=strumNotes(input,options.strum,context.tempo);break;
            case PianoTool::swing: edited=swingNotes(input,options.swing,context);break;
            case PianoTool::tranceGate:
            case PianoTool::randomVelocity: {
                edited=input;
                Random rng(7162);
                applyMidiGenerator(edited,tool==PianoTool::tranceGate?1:2,rng,maxRollNotes+1);
                break;
            }
            default: break;
        }
        if(tool!=PianoTool::arpeggiator || options.arpeggio.replace)keepUnchanged(input,edited,kept);
    }
    if(edited.size()>maxRollNotes){
        draft.message="This edit exceeds the MIDI note limit.";
        return draft;
    }
    draft.notes=mergeDraft(std::move(kept),std::move(edited),context.pattern.length());
    if(draft.notes.size()>maxRollNotes){
        draft.notes.clear();
        draft.message="This edit exceeds the MIDI note limit.";
        return draft;
    }
    draft.changed=!equalMusically(original,draft.notes);
    if(!draft.changed && draft.message.isEmpty())draft.message="No notes would change.";
    return draft;
}
}
