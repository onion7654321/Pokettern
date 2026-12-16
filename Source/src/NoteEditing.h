#pragma once
#include "Timing.h"
#include <algorithm>
#include <set>

namespace pp {
constexpr size_t maxRollNotes=8000;
enum class NoteCommand { quantize=1,span,join,strum,split,legato,swing };
struct NoteEditOptions {
    int division=0, amount=100, direction=0;
    bool ends=false, onGrid=false;
};
inline int availableNoteLength(const Notes& notes,Note note,size_t ignore=maxRollNotes) {
    for(size_t i=0;i<notes.size();++i) {
        const auto& other=notes[i];
        if(i==ignore || other.key!=note.key || other.length<=0)continue;
        if(other.tick<=note.tick && other.tick+other.length>note.tick)return 0;
        if(other.tick>note.tick)note.length=std::min(note.length,other.tick-note.tick);
    }
    return note.length;
}
inline bool addRollNote(Notes& notes,Note note) {
    if(notes.size()>=maxRollNotes || note.length<1)return false;
    const int end=note.tick+note.length;
    for(auto& other:notes){
        if(other.key!=note.key || other.tick>=end || other.tick+other.length<=note.tick)continue;
        const int tail=other.tick+other.length;
        if(other.tick<note.tick)other=sliceNote(std::move(other),other.tick,note.tick);
        else if(other.tick>note.tick && tail>end)other=sliceNote(std::move(other),end,tail);
        else other.length=0;
    }
    std::erase_if(notes,[](const Note& n){return n.length<=0;});
    notes.push_back(note);
    return true;
}
inline void overwriteNotes(Notes& notes,const std::set<size_t>& moved) {
    std::array<std::vector<std::pair<int,int>>,128> rows;
    for(auto i:moved){
        const auto& n=notes[i];
        if(n.length>0)rows[size_t(n.key)].emplace_back(n.tick,n.tick+n.length);
    }
    for(auto& row:rows){
        if(row.size()<2)continue;
        std::sort(row.begin(),row.end());
        size_t kept=0;
        for(size_t i=1;i<row.size();++i){
            if(row[i].first<row[kept].second)row[kept].second=std::max(row[kept].second,row[i].second);
            else row[++kept]=row[i];
        }
        row.resize(kept+1);
    }
    for(size_t i=0;i<notes.size();++i)if(!moved.contains(i)){
        auto& n=notes[i];
        const auto& occupied=rows[size_t(n.key)];
        const auto hit=std::upper_bound(occupied.begin(),occupied.end(),n.tick,
            [](int tick,const auto& span){return tick<span.second;});
        const int tail=n.tick+n.length;
        if(hit==occupied.end() || hit->first>=tail)continue;
        if(hit->first>n.tick)n=sliceNote(std::move(n),n.tick,hit->first);
        else if(hit->first<n.tick && hit->second<tail){
            const auto next=std::next(hit);
            n=sliceNote(std::move(n),hit->second,next==occupied.end()?tail:std::min(tail,next->first));
        }else n.length=0;
    }
}
inline bool cutRollNote(Notes& notes,size_t index,int tick) {
    if(index>=notes.size() || notes.size()>=maxRollNotes)return false;
    auto tail=notes[index];
    const int end=tail.tick+tail.length;
    if(tick<=tail.tick || tick>=end)return false;
    notes[index]=sliceNote(notes[index],tail.tick,tick);
    notes.push_back(sliceNote(std::move(tail),tick,end));
    return true;
}
inline bool preservesNoteIntervals(const Notes& original,const Notes& candidate) {
    std::array<std::vector<size_t>,128> rows;
    for(size_t i=0;i<candidate.size();++i)rows[size_t(candidate[i].key)].push_back(i);
    for(auto& row:rows) {
        std::sort(row.begin(),row.end(),[&](auto a,auto b){return candidate[a].tick<candidate[b].tick;});
        int farthest=-1,farthestEdited=-1;
        for(auto i:row) {
            const auto& n=candidate[i];
            const bool edited=i>=original.size() || n.tick!=original[i].tick
                || n.length!=original[i].length || n.key!=original[i].key;
            if(n.tick<(edited?farthest:farthestEdited))return false;
            farthest=std::max(farthest,n.tick+n.length);
            if(edited)farthestEdited=std::max(farthestEdited,n.tick+n.length);
        }
    }
    return true;
}
inline void joinInPitchRows(Notes& notes,const std::set<size_t>& selection) {
    std::array<std::vector<size_t>,128> rows;
    for(size_t i=0;i<notes.size();++i)rows[size_t(notes[i].key)].push_back(i);
    for(auto& row:rows) {
        std::stable_sort(row.begin(),row.end(),[&](auto a,auto b){return notes[a].tick<notes[b].tick;});
        size_t first=notes.size();
        for(auto i:row){
            if(!selection.empty() && !selection.contains(i)){first=notes.size();continue;}
            if(first==notes.size() || notes[i].muted!=notes[first].muted){first=i;continue;}
            notes[first].length=std::max(notes[first].length,notes[i].tick+notes[i].length-notes[first].tick);
            notes[i].length=0;
        }
    }
    std::erase_if(notes,[](const Note& n){return n.length<=0;});
}

template<class GridAt>
void processNotes(Notes& notes,const std::set<size_t>& selected,int length,NoteCommand command,
                  NoteEditOptions options,GridAt gridAt) {
    if(command==NoteCommand::join){joinInPitchRows(notes,selected);return;}
    std::vector<size_t> ids;
    for(size_t i=0;i<notes.size();++i)
        if(selected.empty() || selected.contains(i))ids.push_back(i);
    std::stable_sort(ids.begin(),ids.end(),[&](size_t a,size_t b){
        const auto& x=notes[a];const auto& y=notes[b];
        if(x.tick!=y.tick)return x.tick<y.tick;
        return options.direction==1?x.key>y.key:x.key<y.key;
    });
    size_t groupEnd=0;
    int groupStart=-1;
    for(size_t rank=0;rank<ids.size();++rank) {
        const size_t i=ids[rank];
        const auto original=notes[i];
        auto n=original;
        const int end=n.tick+n.length;
        const auto [origin,defaultStep]=gridAt(n.tick);
        const int step=options.division>0?options.division:defaultStep;
        if(rank==groupEnd) {
            groupStart=int(rank);
            while(groupEnd<ids.size() && notes[ids[groupEnd]].tick==original.tick)++groupEnd;
        }
        switch(command) {
            case NoteCommand::quantize: {
                const auto correct=[&](int tick) {
                    return tick+roundToInt((alignGrid(tick,origin,step,true)-tick)*options.amount/100.);
                };
                n.tick=jlimit(0,length-1,correct(n.tick));
                if(options.ends)n.length=std::max(1,correct(end)-n.tick);
                break;
            }
            case NoteCommand::span:
                n.length=std::max(1,step*options.amount);
                break;
            case NoteCommand::strum: {
                n.tick=std::min(length-1,n.tick+(int(rank)-groupStart)*options.amount);
                if(options.ends)n.length=std::max(1,end-n.tick);
                break;
            }
            case NoteCommand::split: {
                if(options.onGrid){
                    int index=int(i);
                    for(int t=alignGrid(n.tick,origin,step,false)+step;t<end;t+=step){
                        if(!cutRollNote(notes,size_t(index),t))break;
                        index=int(notes.size())-1;
                    }
                } else {
                    int index=int(i);
                    const int parts=std::min(options.amount,n.length);
                    for(int j=1;j<parts;++j){
                        if(!cutRollNote(notes,size_t(index),n.tick+j*n.length/parts))break;
                        index=int(notes.size())-1;
                    }
                }
                continue;
            }
            case NoteCommand::legato:
                if(groupEnd<ids.size())
                    n.length=std::max(1,roundToInt((notes[ids[groupEnd]].tick-n.tick)*options.amount/100.));
                break;
            case NoteCommand::swing: {
                const int cell=(n.tick-origin)/step;
                const int offset=(cell%2==1)?roundToInt(step*(options.amount-50)/50.):0;
                n.tick=jlimit(0,length-1,n.tick+offset);
                break;
            }
            case NoteCommand::join: break;
        }
        n.length=std::min(n.length,length-n.tick);
        if(n==original)continue;
        n.length=availableNoteLength(notes,n,i);
        if(n.length>0)notes[i]=n;
    }
}
}
