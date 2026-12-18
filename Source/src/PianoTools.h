#pragma once
#include "NoteEditing.h"

namespace pp {
enum class PianoTool { chop, strum, randomVelocity };

inline const StringArray pianoToolNames{
    "Chop","Strum","Random velocity"
};
inline constexpr std::array<int,5> chopParts{2,3,4,6,8};

struct ChopOptions {
    bool byLength=false;
    int parts=4,length=ppq/4,gap=10,velocity=-10,minimum=ppq/16;
};
struct StrumOptions {
    int direction=0,delayMs=40,curve=0,velocity=-15;
    bool keepEnds=true;
};
struct PianoToolOptions {
    bool selectedOnly=false;
    ChopOptions chop;
    StrumOptions strum;
};

struct PianoToolContext {
    const Pattern& pattern;
    const std::set<size_t>& selection;
    int lane;
    double tempo;
};
struct PianoToolDraft {
    Notes notes;
    String message;
    bool changed=false;
};
PianoToolDraft makePianoToolDraft(PianoTool,const PianoToolOptions&,const PianoToolContext&);
}
