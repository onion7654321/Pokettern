#pragma once
#include "Project.h"
namespace pp {
inline bool isPluginPreset(const File& file){return file.hasFileExtension("vstpreset;fxp;fxb");}
inline Array<File> indexAudioFiles(const File& root,bool recursive,const std::function<bool()>& cancel={}) {
    std::vector<File> list;
    for(const auto& entry:RangedDirectoryIterator(root,recursive,"*",File::findFiles|File::ignoreHiddenFiles,File::FollowSymlinks::no)){
        if(cancel && cancel())return {};
        const auto& f=entry.getFile();
        if(f.hasFileExtension("wav;aif;aiff;flac;ogg;mp3") || isPluginPreset(f))list.push_back(f);
    }
    std::sort(list.begin(),list.end(),[](const File& a,const File& b){
        return a.getFullPathName().compareNatural(b.getFullPathName())<0;
    });
    Array<File> result;result.ensureStorageAllocated(int(list.size()));
    for(const auto& f:list)result.add(f);
    return result;
}
inline String relativeAudioName(const File& f,const File& root){
    return f.getRelativePathFrom(root).replaceCharacter('\\','/');
}
}
