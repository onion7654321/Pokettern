#pragma once
#include "NoteEditing.h"

namespace pp {
enum class PianoTool { chords, arpeggiator, chop, span, strum, swing, tranceGate, randomVelocity };

inline const StringArray pianoToolNames{
    "Generate chords","Arpeggiator","Chop","Span","Strum","Swing","Trance gate","Random velocity"
};
inline const StringArray chordProgressions{
    "I - V - vi - IV","vi - IV - I - V","ii - V - I - vi","I - IV - V - I","I - vi - IV - V"
};
inline constexpr std::array<int,4> arpRates{ppq,ppq/2,ppq/4,ppq/8};
inline constexpr std::array<int,3> swingRates{ppq/2,ppq/4,ppq/8};
inline constexpr std::array<int,5> chopParts{2,3,4,6,8};

struct PhraseOptions {
    int tonic=0,scale=0,bars=4,seed=1;
    bool playhead=true,replace=true;
};
struct ChordOptions : PhraseOptions {
    int progression=0,voices=3,octave=3,variation=20;
    bool voiceLeading=true;
};
struct ArpeggioOptions {
    int order=0,rate=ppq/4,octaves=2,gate=80;
    bool triplet=false,stepVelocity=true,replace=true;
    std::array<int,8> steps{104,65,82,66,102,0,73,62};
};
struct ChopOptions {
    bool byLength=false;
    int parts=4,length=ppq/4,gap=10,velocity=-10,minimum=ppq/16;
};
struct SpanOptions {
    int low=36,high=72,overflow=0,octaves=0;
    bool stayInScale=true;
};
struct StrumOptions {
    int direction=0,delayMs=40,curve=0,velocity=-15;
    bool keepEnds=true;
};
struct SwingOptions {
    int amount=58,grid=ppq/4,velocity=-10;
    bool keepLength=true,onGrid=true;
};
struct PianoToolOptions {
    bool selectedOnly=false;
    ChordOptions chords;
    ArpeggioOptions arpeggio;
    ChopOptions chop;
    SpanOptions span;
    StrumOptions strum;
    SwingOptions swing;
};

struct PianoToolContext {
    const Pattern& pattern;
    const std::set<size_t>& selection;
    int lane,playhead;
    double tempo;
};
struct PianoToolDraft {
    Notes notes;
    StringArray chordNames;
    String sourceSpan,message;
    bool changed=false;
};
PianoToolDraft makePianoToolDraft(PianoTool,const PianoToolOptions&,const PianoToolContext&);
}
