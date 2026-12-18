#include "PianoTools.h"
#include <limits>
#include <random>

namespace pp {
namespace {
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
    Notes input;
    for(size_t i=0;i<original.size();++i){
        if(!options.selectedOnly || context.selection.contains(i))input.push_back(original[i]);
        else kept.push_back(original[i]);
    }
    if(input.empty()){
        draft.message=options.selectedOnly?"Select MIDI notes first.":"Add MIDI notes to this idea first.";
        return draft;
    }
    switch(tool){
        case PianoTool::chop: edited=chopNotes(input,options.chop);break;
        case PianoTool::strum: edited=strumNotes(input,options.strum,context.tempo);break;
        case PianoTool::randomVelocity:{
            edited=input;
            Random rng(7162);
            randomiseNoteVelocity(edited,rng);
            break;
        }
    }
    keepUnchanged(input,edited,kept);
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
