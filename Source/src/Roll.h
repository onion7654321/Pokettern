#pragma once
#include "NoteEditing.h"
#include "RulerMarkers.h"
#include <set>
#include "Typography.h"

namespace pp {
namespace ui {
inline bool lightTheme=false;
inline Colour bg(0xff191a1c), panel(0xff222326), raised(0xff2d2e31), line(0xff3c3e42);
inline Colour text(0xffeff0f2), subtle(0xffabafb7), dim(0xff858991), accent(0xff75d998), mint(0xff92d4a4);
inline Colour orange(0xfff0b18c);
inline Colour surface(uint32 argb){
    const Colour dark(argb);
    if(!lightTheme)return dark;
    const auto luminance=dark.getBrightness();
    return Colour::fromHSV(dark.getHue(),dark.getSaturation()*.32f,
        jlimit(.56f,.93f,.97f-luminance),dark.getFloatAlpha());
}
inline void setLightTheme(bool enabled){
    lightTheme=enabled;
    bg=Colour(enabled?0xffb3b3b3:0xff191a1c);
    panel=Colour(enabled?0xffcccccc:0xff222326);
    raised=Colour(enabled?0xffe6e6e6:0xff2d2e31);
    line=Colour(enabled?0xff6e6e6e:0xff3c3e42);
    text=Colour(enabled?0xff101010:0xffeff0f2);
    subtle=Colour(enabled?0xff2e2e2e:0xffabafb7);
    dim=Colour(enabled?0xff454545:0xff858991);
    accent=Colour(enabled?0xff0a4a21:0xff75d998);
    mint=Colour(enabled?0xff0e5228:0xff92d4a4);
}
inline float luminance(Colour c){
    const auto linear=[](float v){return v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f);};
    return .2126f*linear(c.getFloatRed())+.7152f*linear(c.getFloatGreen())+.0722f*linear(c.getFloatBlue());
}
inline float contrast(Colour a,Colour b){
    const auto x=luminance(a)+.05f,y=luminance(b)+.05f;
    return x>y?x/y:y/x;
}
// Light theme only: darkens a dark-theme accent until it reaches `ratio` against the surface it is drawn on.
inline Colour tone(Colour c,Colour on=panel,float ratio=4.5f){
    if(!lightTheme)return c;
    for(int i=0;i<30 && contrast(c,on)<ratio;++i)c=c.withMultipliedBrightness(.92f);
    return c;
}
inline Colour inkOn(Colour fill){
    const auto linear=[](float c){return c<=.04045f?c/12.92f:std::pow((c+.055f)/1.055f,2.4f);};
    const auto light=.2126f*linear(fill.getFloatRed())+.7152f*linear(fill.getFloatGreen())+.0722f*linear(fill.getFloatBlue());
    return light>.179f?Colours::black:Colours::white;
}
inline Colour lane(int i) {
    static const std::array<Colour,8> colours {accent,mint,orange,Colour(0xff8eb9ff),Colour(0xfff395c5),
        Colour(0xffd4dd94),Colour(0xffaab8f8),Colour(0xff6dcad7)};
    return colours[size_t(i)%colours.size()];
}
}
class Roll final : public Component, private ScrollBar::Listener {
public:
    Roll();
    static constexpr int keys=76,ruler=59,footer=14,sideGutter=26,parameterHeader=31;
    static constexpr int defaultParameterHeight=142;
    int preferredParameterHeight=defaultParameterHeight;
    int parameterHeight() const;
    Rectangle<int> parameterBounds() const {
        return {0,grid().getBottom(),getWidth(),getHeight()-grid().getBottom()};
    }
    void view(Pattern*, int lane, int root, int scale, bool keepSelection = false);
    void playhead(int tick,bool follow=false);
    void setGrid(Grid choice,bool enabled) { gridMode=choice;snapEnabled=enabled;repaint(); }
    void setGhost(bool b) { ghost = b; repaint(); }
    void setFolded(bool enabled);
    void setDisplayScale(MusicalScale, bool enabled);
    void fit();
    void zoom(float ratio);
    void zoomHeight(float ratio);
    void fitHeight();
    bool hasOutOfScaleNotes() const;
    void stopAudition();
    int snappedMarker(int tick) const;
    int editCursor() const { return cursor; }
    bool showGrid=true,showNames=false,showMarkers=true,readOnly=false,paintNotes=false;
    Colour noteTint{0xffbbef76};
    const std::set<size_t>& selectedNotes() const { return selection; }
    std::function<void(int,std::optional<TimeMark>,Point<int>)> timelineMenu;
    std::function<void(const TimeMark&,int)> markerMoved;
    std::function<void()> editStarted;
    std::function<void(LoopRegion)> loopEdited;
    static constexpr int notePitchTool=6, noteEraserTool=7;
    static constexpr int defaultDrumLabelWidth=110;
    static constexpr int minDrumLabelWidth=42,maxDrumLabelWidth=260;
    int drumLabelWidth=defaultDrumLabelWidth;
    int keyboardWidth() const;
    void setDrumPads(const std::map<int,std::shared_ptr<Sample>>*);
    void drumPadsChanged();
    std::function<void()> keyboardWidthChanged,keyboardResizeFinished;
    bool notePreviewEnabled=true,lockScale=false,frozen=false;
    bool zoomOutTool=false;
    std::optional<MusicalScale> detectScale() const;
    bool staffNames=true,staffLight=false;
    Colour staffTint{Colours::transparentBlack};
    void setStepGrid(Grid grid){stepGrid=grid;repaint();}
    void resetPencilLength(){lastLength=ppq/2;}
    bool parameterHasFocus() const {return envelopeFocused;}
    enum class ParameterTool { select, pencil, erase };
    enum class EnvelopeCommand { erase, flip, clone, invert, simplify, smooth };
    bool ghostParameter=false,highContrast=false,snapParameterTime=true;
    void showEnvelope(EnvelopeTarget next,int fallback=8192,int valueSteps=0,StringArray labels={});
    void updateEnvelopeBaseline(int value);
    void setParameterTool(ParameterTool tool,bool takeFocus=true);
    void showGeneratorPreview(const Notes*);
    Notes recordingPreview;
    std::function<bool(const KeyPress&)> regionShortcut;
    std::function<void()> rulerFocused;
    void clearEnvelopeSelection();
    void editEnvelope(EnvelopeCommand,bool onlySelected=true);
    const EnvelopeTarget& envelopeTarget() const { return target; }
    bool hasEnvelope() const { return target.builtin>0 && target.builtin<5; }
    Notes ghostTake;
    AutomationCurve ghostEnvelope;
    enum class Display { piano, staff, steps };
    Display displayMode=Display::piano;
    int tool=0;
    bool folded=false, highlight=false;
    std::array<TrackMask,tracks> ghostMask{};
    std::function<void(const EnvelopeTarget&,AutomationCurve)> automationChanged;
    std::function<String(const EnvelopeTarget&,int)> formatEnvelopePoint;
    std::function<void(const EnvelopeTarget&,int,std::function<void(int)>)> inputEnvelopePoint;
    std::function<void(Take,const Take&,int,int)> pasteNoteParameters;
    std::function<void(int)> seek,pasteFinished;
    std::function<void(int,Point<int>)> selectMenu;
    std::function<int()> pastePosition;
    std::function<std::optional<int>(const EnvelopeTarget&,int,int,int)> snapPluginPoint;
    void editNotes(NoteCommand command,NoteEditOptions options={});

    int dropTick(Point<int> pos) const { return grid().contains(pos) ? tickAt(pos.x) : -1; }
    void selectAll();
    void deselect();
    void copy(bool withParameters=false);
    std::function<void()> onMidiCopied;
    bool noteClipboardReady() const {return clipboardKind==1 && !clipboard.empty();}
    void paste(int destination=-1);
    void erase();
    void duplicate();
    void quantize();
    void transpose(int);
    void nudge(int direction,bool resize);
    void toggleNotes();
    std::function<void(Notes)> onCommit;
    std::function<void(int,int,bool)> audition;
    std::function<bool(const KeyPress&)> shortcut,toolShortcut;
    std::function<void(const String&)> onHint;
    void paint(Graphics&) override;
    void resized() override;
    void mouseMove(const MouseEvent&) override;
    void mouseExit(const MouseEvent&) override;
    void modifierKeysChanged(const ModifierKeys&) override;
    void mouseDown(const MouseEvent&) override;
    void mouseDrag(const MouseEvent&) override;
    void mouseUp(const MouseEvent&) override;
    void mouseWheelMove(const MouseEvent&, const MouseWheelDetails&) override;
    bool keyPressed(const KeyPress&) override;
private:
    enum class Mode { selectMenu, resizeDrumLabels, slice, scrub, duplicateDrag, hand, idle, paint, add, drawLength, move, length, lengthLeft, select, velocity, point, segment, bend, stroke, pointErase, marquee, area, notePitch, loop, marker, erase, key, audition, zoomBox, zoomWidth, zoomHeight };
    Pattern* pattern = nullptr;
    const Notes* generatorPreview=nullptr;
    struct PreviewView {int top,height,foldOffset;};
    std::optional<PreviewView> previewView;
    int lane = 0, root = 0, scale = 0;
    Grid gridMode=Grid::eighth,stepGrid=Grid::sixteenth;
    bool snapEnabled=true;
    int noteHeight = 20, topKey = 76, head = -1, anchor = 0, previewed = -1;
    int guide = -1, lastLength = ppq/2, cursor=0;
    int hoverNote=-1;
    String hoverHint;
    std::vector<int> foldedPitches;
    std::array<int,128> foldedRows{};
    const std::map<int,std::shared_ptr<Sample>>* drumPads=nullptr;
    int drumLabelDragStart=defaultDrumLabelWidth;
    bool compactPitches() const {return drumPads!=nullptr || folded;}
    bool visiblePitch(int key) const {return !drumPads || foldedRows[size_t(key)]>=0;}
    bool hasPitchAt(int y) const;
    int draggedPitch(int key,int fromY,int toY) const;
    Rectangle<int> drumLabelGrip() const;
    void resizeDrumLabels(int width);
    std::vector<int> previewKeys;
    float leftTick = 0, pixelsPerTick = .9f;
    bool ghost = true, autoFit = true, justAdded = false;
    Notes before, pressedNotes, clipboard;
    std::optional<Take> noteParameterClipboard;
    int noteClipboardDuration=0;
    std::set<size_t> selection, initialSelection;
    bool centrePitch = false;
    void centreOnNotes();
    Mode mode = Mode::idle;
    Point<int> start, endDrag;
    EnvelopeTarget target;
    ParameterTool parameterTool=ParameterTool::pencil;
    int envelopeBaseline=8192,parameterValueSteps=0;
    StringArray parameterLabels;
    int grabbedPoint=-1,segmentFirst=-1,segmentLast=-1;
    int grabbedVelocity=-1;
    int strokeTick=-1,strokeValue=0,strokeFirst=0,strokeLast=0;
    bool drewEnvelopeStroke=false;
    Point<int> lastEnvelopePointer;
    bool envelopeFocused=false;
    LoopRegion envelopeArea;
    AutomationCurve envelopeClipboard;
    struct CopiedVelocity { int tick,key,value; };
    std::vector<CopiedVelocity> velocityClipboard;
    int clipboardKind=-1;
    int envelopeClipboardLength=0,areaAnchor=0;
    bool armEnvelopeArea=false;
    String dragParameterText;
    Point<int> dragParameterAt;
    std::set<int> envelopeSelection,envelopeSelectionAtDown;
    AutomationCurve envelopeBefore;
    std::optional<AutomationCurve> envelopeDraft;
    int previousPaintTick=-1,previousPaintKey=-1;
    std::optional<TimeMark> dragMarker;
    int markerDraftTick=-1;
    std::optional<TimeMark> markerAt(Point<int>) const;
    float dragPixels=1.f,dragLeft=0.f;
    int dragHeight=20,dragTop=76,foldOffset=0,dragFold=0;
    std::optional<std::pair<int,int>> lastNoteDrag;
    bool zoomOut=false;
    unsigned editGesture=0;
    ScrollBar horizontal{false}, vertical{true};
    bool releaseVelocity() const {return target.builtin==5;}
    bool hasVelocityLane() const {return target.builtin==0 || releaseVelocity();}
    int pitchPoint=-1,pitchNote=-1,pitchStartCents=0;
    float pitchStartX=0.f;
    std::vector<PitchPoint> originalPitch;
    void drawNotePitch(Graphics&,Rectangle<int>) const;
    void startNotePitch(const MouseEvent&);
    void dragNotePitch(const MouseEvent&);
    int pitchNoteAt(Point<int>) const;
    int pitchPointAt(const Note&,Point<int>) const;
    float notePitchY(const Note&,int cents) const;
    int loopAnchor=0;
    LoopRegion loopBeforeDrag;
    LoopHandle loopHandle=LoopHandle::none;
    LoopHandle loopHandleFor(Point<int>) const;
    int noteParameterTick(const Note& note) const {return note.tick+(releaseVelocity()?note.length:0);}
    int noteVelocity(const Note& note) const {return releaseVelocity()?note.releaseVelocity:note.velocity;}
    AutomationCurve currentEnvelope() const;
    float envelopeY(double value) const;
    int valueAtY(int y) const;
    int legalEnvelopeValue(int value) const;
    String envelopePointText(int value) const;
    void copyEnvelope();
    void selectAllParameterPoints();
    void pasteEnvelope(int tick);
    void advanceAfterPaste(int tick);
    void selectParameterRange(int tick);
    void velocityMenu(const MouseEvent&);
    void showParameterDrag(Point<int>,String);
    int pointAt(Point<int>,EnvelopeView,float radius=8.f) const;
    int velocityPointAt(Point<int>) const;
    int envelopeTick(float x,const ModifierKeys&) const;
    void drawEnvelope(Graphics&,EnvelopeView,Colour,bool ghost) const;
    void startEnvelopeEdit(const MouseEvent&);
    void dragEnvelope(const MouseEvent&);
    void envelopeMenu(const MouseEvent&);
    void setPoint(AutomationCurve&,int tick,int value,EnvelopeShape);
    void commitEnvelope(AutomationCurve);
    void eraseEnvelopeSweep(Point<int> from,Point<int> to);
    bool onEnvelopeLine(Point<int>,EnvelopeView) const;
    void paintEnvelopeStroke(int tick,int value);
    void simplifySmoothStroke(AutomationCurve&) const;
    void moveEnvelopePoints(int tickDelta,int valueDelta);
    std::pair<int,int> envelopeSegmentAt(int x,EnvelopeView) const;
    Notes& notes() { return pattern->lanes[size_t(lane)]; }
    const Notes& notes() const { return pattern->lanes[size_t(lane)]; }
    int length() const { return pattern ? pattern->length() : 4*barTicks; }
    std::pair<int,int> gridAt(int tick) const;
    MusicalScale scaleFor(int tick,bool display) const;
    int scaleKey(int key,int at) const;
    Rectangle<int> zoomGrip(bool vertical) const;
    void zoomAt(float ratio,int x);
    void zoomHeightAt(float ratio,int y);
    void finishZoom();
    void paintStaff(Graphics&);
    void paintSteps(Graphics&);
    void updateCursor(Point<int>,const ModifierKeys&,int activeNote=-2);
    void auditionAt(int index,int tick);
    Rectangle<int> grid() const;
    Rectangle<int> velocityArea() const;
    Rectangle<float> block(const Note&) const;
    int rowForPitch(int key) const;
    void rebuildFold();
    void setGuide(int key);
    float xAt(int tick) const { return keyboardWidth() + (tick - leftTick) * pixelsPerTick; }
    int tickAt(int x, bool unsnapped = false) const;
    int loopTickAt(float x,bool onGrid) const;
    int keyAt(int y) const;
    int find(Point<int>) const;
    Mode noteEdge(const Note&,int x) const;
    int findVelocity(Point<int>) const;
    void applyVelocity(Point<int> from,Point<int> to,const ModifierKeys&,bool reset=false);
    void listen(int key);
    void adjustScroll();
    void scrollBarMoved(ScrollBar*, double start) override;
    void edited(Notes old);
    void compactNotes();
};
}
