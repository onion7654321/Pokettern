#pragma once
#include "SampleIndex.h"
#include "Icons.h"

namespace pp {
class SampleTree final : public ListBoxModel {
public:
    enum class Sort { name, modified, lastUsed, size, type, relevance, folder };
    struct Entry {
        File path;
        int depth=0;
        bool folder=false;
        int64 size=0, modified=0;
    };
    using Metadata=std::map<File,std::pair<int64,int64>>;
    Metadata metadata;
    static Metadata collectMetadata(const Array<File>& files,const File& root,const std::function<bool()>& cancelled) {
        Metadata result;
        for(const auto& file:files){
            if(cancelled())return {};
            result.emplace(file,std::pair{file.getSize(),file.getLastModificationTime().toMilliseconds()});
            for(auto parent=file.getParentDirectory();parent.isAChildOf(root);parent=parent.getParentDirectory()){
                if(result.contains(parent))break;
                result.emplace(parent,std::pair{int64(0),parent.getLastModificationTime().toMilliseconds()});
            }
        }
        return result;
    }
    Array<File> roots;
    Sort sort=Sort::name;
    bool ascending=true,showExtension=true,showColumn=false;
    int durationRow=-1;
    double seconds=0;
    std::function<void()> rebuild;
    std::function<void(int)> activate,selected;
    int getNumRows() override {return int(rows.size());}
    File sampleAt(int row) const {
        return valid(row) && !rows[size_t(row)].folder?rows[size_t(row)].path:File{};
    }
    void openRoot(const File& root){opened.insert(root);}
    void use(const File& file) {lastUsed[file]=Time::currentTimeMillis();}
    String title() const {
        return StringArray{"Name","Date modified","Date last used","Size","Type","Rank","Place"}[int(sort)];
    }
    void refresh(const Array<File>& files,const String& query) {
        rows.clear();
        search=query;
        const auto entry=[this](const File& file,bool directory) {
            const auto found=metadata.find(file);
            return found!=metadata.end()?Entry{file,0,directory,found->second.first,found->second.second}
                                         :Entry{file,0,directory};
        };
        std::map<File,std::vector<Entry>> folders;
        std::set<File> added;
        for(const auto& file:files){
            File root;
            for(const auto& candidate:roots)
                if(file.isAChildOf(candidate) && candidate.getFullPathName().length()>root.getFullPathName().length())root=candidate;
            if(root==File() || (query.isNotEmpty() && !(root.getFileName()+"/"+relativeAudioName(file,root)).containsIgnoreCase(query)))continue;
            auto directory=file.getParentDirectory();
            folders[directory].push_back(entry(file,false));
            while(directory!=root && directory.isAChildOf(root) && added.insert(directory).second){
                const auto parent=directory.getParentDirectory();
                folders[parent].push_back(entry(directory,true));
                directory=parent;
            }
        }
        const auto append=[&](const auto& self,const File& directory,int depth)->void{
            auto found=folders.find(directory);
            if(found==folders.end())return;
            auto& entries=found->second;
            std::sort(entries.begin(),entries.end(),[this](const Entry& a,const Entry& b) {
                if(a.folder!=b.folder)return a.folder;
                const int order=compare(a,b);
                return ascending?order<0:order>0;
            });
            for(auto row:entries){
                row.depth=depth;
                rows.push_back(row);
                if(row.folder && (query.isNotEmpty() || opened.contains(row.path)))
                    self(self,row.path,depth+1);
            }
        };
        for(const auto& root:roots){
            if(!folders.contains(root) && query.isNotEmpty())continue;
            rows.push_back(entry(root,true));
            if(query.isNotEmpty() || opened.contains(root))
                append(append,root,1);
        }
    }
    void paintListBoxItem(int row,Graphics& g,int width,int height,bool highlighted) override {
        if(!valid(row))return;
        const auto& item=rows[size_t(row)];
        if(highlighted){g.setColour(ui::lightTheme?Colour(0xffa7c7c0):Colour(0xff365047));g.fillRect(1,0,width-2,height);}
        const int x=5+std::min(item.depth*14,std::max(0,width/2-22));
        if(item.folder){
            const bool expanded=(valid(row+1) && rows[size_t(row+1)].depth>item.depth);
            Path chevron;
            if(expanded)chevron.addTriangle(float(x),height*.43f,float(x+8),height*.43f,float(x+4),height*.65f);
            else chevron.addTriangle(float(x+2),height*.30f,float(x+8),height*.50f,float(x+2),height*.70f);
            g.setColour(ui::subtle);g.fillPath(chevron);
            g.drawRoundedRectangle(float(x+13),height*.38f,13.f,9.f,1.f,1.f);
            g.drawHorizontalLine(roundToInt(height*.32f),float(x+13),float(x+19));
        }else ui::drawIcon(g,"Preview",Rectangle<float>(float(x+13),(height-12.f)*.5f,12,12),ui::subtle);

        const int column=showColumn && sort!=Sort::name?76:row==durationRow?47:0;
        g.setFont(ui::font(12.5f));g.setColour(ui::text);
        g.drawText(item.folder || showExtension?item.path.getFileName():item.path.getFileNameWithoutExtension(),
                   x+32,0,std::max(1,width-x-38-column),height,Justification::centredLeft,true);
        if(!column)return;
        g.setColour(ui::subtle);g.setFont(ui::font(11.f));
        const auto info=showColumn && sort!=Sort::name?columnValue(item):String(seconds,1)+" s";
        g.drawText(info,width-column-4,0,column,height,Justification::centredRight,true);
    }
    void selectedRowsChanged(int row) override {if(selected)selected(row);}
    void listBoxItemClicked(int row,const MouseEvent& event) override {
        if(event.mods.isPopupMenu() || !valid(row))return;
        openRow(row);
    }
    void returnKeyPressed(int row) override {if(valid(row))openRow(row);}
    var getDragSourceDescription(const SparseSet<int>& selectedRows) override {
        const auto file=selectedRows.size()?sampleAt(selectedRows[0]):File{};
        return file!=File()?var(String(isPluginPreset(file)?"PocketPreset:":"PocketSample:")+file.getFullPathName()):var{};
    }

private:
    String search;
    std::set<File> opened;
    std::map<File,int64> lastUsed;
    std::vector<Entry> rows;
    bool valid(int row) const {return isPositiveAndBelow(row,int(rows.size()));}
    void openRow(int row) {
        if(!rows[size_t(row)].folder){if(activate)activate(row);return;}
        const auto path=rows[size_t(row)].path;
        if(!opened.erase(path))opened.insert(path);
        if(rebuild)rebuild();
    }
    int64 used(const File& file) const {
        auto it=lastUsed.find(file);
        return it==lastUsed.end()?0:it->second;
    }
    int compare(const Entry& a,const Entry& b) const {
        int order=0;
        const auto difference=[](auto left,auto right){return (left>right)-(left<right);};
        switch(sort){
            case Sort::modified: order=difference(a.modified,b.modified);break;
            case Sort::lastUsed: order=difference(used(a.path),used(b.path));break;
            case Sort::size: order=difference(a.size,b.size);break;
            case Sort::type: order=a.path.getFileExtension().compareIgnoreCase(b.path.getFileExtension());break;
            case Sort::relevance: order=difference(rank(a.path),rank(b.path));break;
            case Sort::folder: order=a.path.getParentDirectory().getFullPathName().compareNatural(b.path.getParentDirectory().getFullPathName());break;
            case Sort::name: break;
        }
        return order?order:a.path.getFileName().compareNatural(b.path.getFileName());
    }
    int rank(const File& path) const {
        if(search.isEmpty())return 0;
        const auto fileName=path.getFileNameWithoutExtension();
        if(fileName.equalsIgnoreCase(search))return 3;
        if(fileName.startsWithIgnoreCase(search))return 2;
        if(fileName.containsIgnoreCase(search))return 1;
        return 0;
    }
    String columnValue(const Entry& item) const {
        switch(sort){
            case Sort::modified:return item.modified>0?Time(item.modified).formatted("%Y-%m-%d"):String{};
            case Sort::lastUsed:{const auto time=used(item.path);return time?Time(time).formatted("%Y-%m-%d"):String("-");}
            case Sort::size:return item.folder?String{}:File::descriptionOfSizeInBytes(item.size);
            case Sort::type:return item.folder?"Folder":item.path.getFileExtension().substring(1).toUpperCase();
            case Sort::relevance:return search.isEmpty()?String{}:String(rank(item.path));
            case Sort::folder:return item.path.getParentDirectory().getFileName();
            case Sort::name:return {};
        }
        return {};
    }
};
}
