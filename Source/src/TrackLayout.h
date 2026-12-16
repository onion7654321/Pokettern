#pragma once
#include "Project.h"

namespace pp {
struct TrackRow {
    int lane,group,top,height,depth=0;
};

class TrackLayout {
public:
    static constexpr int compactHeight=25, groupHeight=27, normalHeight=48;
    void rebuild(const Project& project) {
        rows.clear();
        total=0;
        const auto append=[this](int lane,int group,int height,int depth){
            rows.push_back({lane,group,total,height,depth});
            total+=height;
        };
        const auto subtree=[&](const auto& each,int parent,int depth)->void {
            if(depth>int(project.groups.size()))return;
            TrackMask shown=0;
            for(int i=0;i<project.count;++i){
                if(shown&(TrackMask{1}<<i))continue;
                const auto& track=project.channels[size_t(i)];
                if(track.group==parent || (parent==0 && !project.groupById(track.group))){
                    append(i,parent,track.compact?compactHeight:track.rowHeight,depth);
                    continue;
                }
                if(parent>0 && !project.insideGroup(track.group,parent))continue;
                const auto* group=project.groupById(track.group);
                for(int step=0;group && group->parent!=parent && step<int(project.groups.size());++step)
                    group=project.groupById(group->parent);
                if(!group || group->parent!=parent)continue;
                shown|=project.groupMembers(group->id);
                append(-1,group->id,groupHeight,depth);
                if(!group->collapsed)each(each,group->id,depth+1);
            }
        };
        subtree(subtree,0,0);
    }
    const TrackRow* at(int y) const {
        if(y<0 || y>=total)return nullptr;
        const auto it=std::upper_bound(rows.begin(),rows.end(),y,[](int t,const TrackRow& row){return t<row.top;});
        return &*std::prev(it);
    }
    const TrackRow* forLane(int lane) const {
        const auto it=std::find_if(rows.begin(),rows.end(),[lane](const auto& row){return row.lane==lane;});
        return it==rows.end()?nullptr:&*it;
    }
    int laneAt(int y) const {if(const auto* row=at(y))return row->lane;return -1;}
    int height() const {return total;}
    const std::vector<TrackRow>& visible() const {return rows;}
private:
    int total=0;
    std::vector<TrackRow> rows;
};
}
