#pragma once
#include "Roll.h"

namespace pp {
class Routing final : public Component {
    enum { patternNode=-1, instrument=-2, output=-3, fxStart=10, w=148, h=44 };
    struct Node { int id; String name; Point<float> pos; };
    Track& track;
    std::function<void()> changed;
    std::function<void(int)> openSlot;
    std::vector<Node> nodes;
    int from=-1, moving=-1;
    Point<float> cursor,grab;
    Point<float> pin(const Node& n,bool out)const {return n.pos+Point<float>(out?w:0,h/2);}
    static void cable(Graphics& g,Point<float> a,Point<float> b){
        Path p;p.startNewSubPath(a);float dx=std::max(40.f,std::abs(b.x-a.x)*.5f);
        p.cubicTo(a.x+dx,a.y,b.x-dx,b.y,b.x,b.y);g.strokePath(p,PathStrokeType(2));
    }
    void rebuild(){
        std::vector<std::pair<int,String>> order{{patternNode,"Pattern"}};
        for(auto id:track.generators)order.emplace_back(id,StringArray{"Arpeggiator","Trance gate","Random velocity"}[id]);
        order.emplace_back(instrument,track.sound==Sound::plug?track.plugin.name:track.sampleLane?"Sampler":"Instrument");
        const StringArray effectNames{"Compressor","EQ 8","Delay","Reverb","Limiter"};
        for(int slot:orderedInserts(track)){
            String label;
            if(slot<fxCount)label=track.mix.names[slot].isNotEmpty()?track.mix.names[slot]:effectNames[slot];
            else{
                const auto& fx=track.externalEffects[size_t(slot-fxCount)];
                label=fx.name.isNotEmpty()?fx.name:fx.description.name;
            }
            order.emplace_back(fxStart+slot,std::move(label));
        }
        order.emplace_back(output,"Output");
        auto previous=std::move(nodes);nodes.clear();
        for(auto [id,label]:order){
            auto old=std::find_if(previous.begin(),previous.end(),[id](auto& n){return n.id==id;});
            int i=(int)nodes.size(),row=i/3,col=row%2?2-i%3:i%3;
            auto pos=old==previous.end()?Point<float>(22+col*204,55+row*78):old->pos;
            nodes.push_back({id,label,pos});
        }
        repaint();
    }
    static bool connectGroup(std::vector<int>& ids,int a,int b,int source,int sink){
        auto valid=[&](int x){return std::find(ids.begin(),ids.end(),x)!=ids.end();};
        if(a==b || (a!=source && !valid(a)) || (b!=sink && !valid(b)) || (a==source && b==sink))return false;
        auto before=ids;
        if(b==sink){std::erase(ids,a);ids.push_back(a);}
        else {std::erase(ids,b);auto at=a==source?ids.begin():std::next(std::find(ids.begin(),ids.end(),a));ids.insert(at,b);}
        return ids!=before;
    }
    void connect(int a,int b){
        bool edit=connectGroup(track.generators,a,b,patternNode,instrument);
        auto fx=orderedInserts(track);
        for(auto& slot:fx)slot+=fxStart;
        if(connectGroup(fx,a,b,instrument,output)){
            for(auto& slot:fx)slot-=fxStart;
            track.insertOrder=std::move(fx);
            edit=true;
        }
        if(edit){changed();rebuild();}
    }
public:
    Routing(Track& t,std::function<void()> cb,std::function<void(int)> open)
        :track(t),changed(std::move(cb)),openSlot(std::move(open)){
        rebuild();
        setSize(610,jmax(365,47+78*(int(nodes.size())+2)/3));
    }
    void paint(Graphics& g)override{
        g.fillAll(ui::bg);g.setFont(ui::font(12));g.setColour(ui::subtle);g.drawText("Drag nodes or connect ports. Double-click a plug-in to open its editor.",14,5,582,24,Justification::centredLeft);
        g.setColour(ui::line);for(int x=10;x<getWidth();x+=14)for(int y=36;y<getHeight();y+=14)g.fillRect(x,y,1,1);
        for(size_t i=1;i<nodes.size();++i){g.setColour(nodes[i].id>=fxStart || nodes[i].id==output?ui::mint:ui::orange);cable(g,pin(nodes[i-1],true),pin(nodes[i],false));}
        for(auto& n:nodes){
            auto b=Rectangle<float>(n.pos.x,n.pos.y,w,h);g.setColour(ui::raised);g.fillRoundedRectangle(b,5);
            g.setColour(ui::line);g.drawRoundedRectangle(b,5,1);g.setColour(ui::text);g.setFont(ui::font(14,true));g.drawFittedText(n.name,b.reduced(10,0).toNearestInt(),Justification::centred,1);
            for(bool out:{false,true}){if((n.id==patternNode && !out)||(n.id==output && out))continue;
                bool audio=n.id==output || n.id>=fxStart || (out && n.id==instrument);g.setColour(audio?ui::mint:ui::orange);
                auto p=pin(n,out);g.fillEllipse(p.x-5,p.y-5,10,10);}
        }
        if(from>=0){g.setColour(ui::text);cable(g,pin(nodes[from],true),cursor);}
    }
    void mouseDown(const MouseEvent& e)override{
        for(int i=(int)nodes.size()-1;i>=0;--i){auto& n=nodes[i];
            if(n.id!=output && pin(n,true).getDistanceFrom(e.position)<12){from=i;cursor=e.position;break;}
            if(Rectangle<float>(n.pos.x,n.pos.y,w,h).contains(e.position)){moving=i;grab=e.position-n.pos;break;}}
    }
    void mouseDoubleClick(const MouseEvent& e)override{
        for(auto it=nodes.rbegin();it!=nodes.rend();++it){
            const auto& n=*it;
            if(!Rectangle<float>(n.pos.x,n.pos.y,w,h).contains(e.position))continue;
            if(n.id!=instrument && n.id<fxStart)return;
            const int slot=n.id==instrument?-1:n.id-fxStart;
            auto show=openSlot;
            if(auto* window=findParentComponentOfClass<DialogWindow>())window->exitModalState(0);
            MessageManager::callAsync([show=std::move(show),slot]{if(show)show(slot);});
            return;
        }
    }
    void mouseDrag(const MouseEvent& e)override{cursor=e.position;if(moving>=0)nodes[moving].pos={jlimit(8.f,float(getWidth()-w-8),cursor.x-grab.x),jlimit(32.f,float(getHeight()-h-8),cursor.y-grab.y)};repaint();}
    void mouseUp(const MouseEvent& e)override{if(from>=0){int a=nodes[from].id;for(auto& n:nodes)if(pin(n,false).getDistanceFrom(e.position)<14){int b=n.id;connect(a,b);break;}}from=moving=-1;repaint();}
};
}
