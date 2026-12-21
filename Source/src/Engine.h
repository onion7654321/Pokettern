#pragma once
#include "Project.h"
#include "LiveCapture.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_dsp/juce_dsp.h>
#include <atomic>

namespace pp {
struct PluginParameterInfo {
    FxParameterKey key;
    String pluginName, name;
    int value=0;
    int steps=0;
};
struct AutomationTouch { int track=-1; PluginParameterInfo parameter; };
struct ParameterDisplay { StringArray ticks; String value; };

class Engine final : public AudioIODeviceCallback, private MidiInputCallback {
public:
    Engine();
    ~Engine() override;
    AudioDeviceManager devices;
    AudioPluginFormatManager formats;
    String init();
    void sync(const Project&, int pattern, bool song, bool restart = false);
    void syncNotes(const Project&,int pattern,bool song);
    void updateMix(int track, const Mix&);
    void updateBusMix(int group,int returnIndex,const Mix&);
    std::optional<std::array<float,2>> busMeter(int group,int returnIndex) const;
    void updateSend(int track,int send,float amount);
    void updatePatch(int track,SynthPatch);
    std::atomic<bool> loopEnabled{true}, clickEnabled{false};
    void play();
    void pause();
    void seek(int tick);
    void setLoopRegion(LoopRegion);
    int timelineTick() const {return shownTimeline.load();}
    float stereoMeter(int channel) const {return outputPeaks[channel].load();}
    std::atomic<bool> reduceLatency{false}, clickRecordingOnly{false};
    std::atomic<int> clickSound{0}, clickRhythm{0}, countInBars{0};
    String startTake(int lane, bool mic, bool computerKeys=false,int startTick=0);
    TakeDisplay liveTake() const {return capture.display();}
    std::optional<Notes> liveMidi();
    bool pauseSamplePreview(bool pause);
    bool toggleSamplePreview(bool resumeOnly,bool fromEditor);
    bool loadPreset(int lane,int insert,const String& extension,const MemoryBlock& bytes);
    std::atomic<bool> compensateRecording{true};
    std::atomic<unsigned> missedBlocks{0};
    std::atomic<float> inputPeak{0};
    String ensureAudioInput();
    void computerNote(int track,int key,int velocity,bool on);
    void finishTake(Notes&, std::shared_ptr<Sample>&);
    bool takeComplete();
    String midiPort, micPort;
    StringArray enabledMidi, openMidi;
    bool explicitMidiDevices=false;
    MidiDeviceListConnection midiDeviceConnection;
    std::atomic<int> monitorMidiTrack{0}, midiChannelFilter{0}, velocityCurve{1}, inputChannel{0}, audioOffsetMs{0};
    std::atomic<bool> forwardPerformance{true}, playSelectedLive{true}, inputMonitoring{false};
    std::atomic<unsigned> midiActivity{0};
    std::atomic<int> inputLatency{0},outputLatency{0};
    std::atomic<double> deviceRate{0};
    void refreshMidiDevices();
    void allNotesOff() {midiPanic=true;}
    void playTestTone() {toneRequest=true;}
    std::atomic<int> midiControl{0};
    String enableMidiControl();
    std::atomic<unsigned> midiCounter{0};
    void stop();
    void previewSample(std::shared_ptr<Sample>,int first=0,int last=0,int seek=-1,bool editor=false);
    std::atomic<bool> editorPreview{false};
    std::atomic<float> browserProgress{-1.f};
    std::atomic<bool> browserLoop{false}, browserRepeat{false};
    std::atomic<double> browserBarSeconds{2.};
    std::atomic<float> browserLevel{.6f};
    void preview(int track, int pitch, int velocity, bool on);
    bool playing() const { return running.load(); }
    int tick() const { return shownTick.load(); }
    int pattern() const { return shownPattern.load(); }
    float meter(int track) const {return peaks[size_t(track<0?tracks:track)].load();}
    float trackStereoMeter(int track,int channel) const {
        return track<0?stereoMeter(channel):trackPeaks[size_t(track)][size_t(channel)].load();
    }
    bool loadPlugin(int track,const PluginDescription&,const MemoryBlock&,String& error,const String& automationId={});
    std::vector<PluginParameterInfo> automationParameters(int track);
    uint32_t automationRevision() const;
    std::optional<AutomationTouch> lastAutomationTouch();
    ParameterDisplay formatParameter(int track,const PluginParameterInfo&,bool axis);
    std::optional<int> parameterValueForText(int track,const PluginParameterInfo&,String text);
    AudioPluginInstance* instance(int track) const;
    void removePlugin(int track);
    bool loadEffect(int track,int index,const ExternalEffect&,String& error);
    AudioPluginInstance* effectInstance(int track,int index) const;
    void removeEffect(int track,int index);
    void moveEffect(int track,int from,int to);
    void moveTrack(int from,int to);
    void clearEffects(int track);
    void removeTrack(int track,int count);
    void snapshotPlugins(Project&);
    bool exportAudio(const Project&, const Plan&, const File&, bool stems, String&, TrackMask included=~TrackMask{},
                     const std::function<void(double)>& progress={});

private:
    void handleIncomingMidiMessage(MidiInput*,const MidiMessage&) override;
    struct MidiPacket {std::array<uint8,3> bytes{};int size=0;double time=0;int64 source=0;};
    AbstractFifo midiQueue{1024};
    std::array<MidiPacket,1024> midiPackets{};
    std::atomic<bool> midiPanic{false},toneRequest{false};
    int toneFrames=0,lastLiveTrack=-1;
    std::array<bool,128> liveMidiKeys{};
    void drainMidi();
    int recordLane=-1, written=0, captureFrames=0;
    double takeRate=48000;
    std::shared_ptr<Sample> browserPreview;
    double previewCursor=0, browserRepeatPhase=0;
    bool previewPaused=false;
    int browserFirst=0,browserLast=0;
    bool micTake=false;
    int countInRemaining=0, countInTotal=0;
    void captureMidi(const MidiMessage&);
    LiveCapture capture;
    int takeShift=0,takeStartFrame=0;
    SamplePlayback previewPlayback;
    Notes midiTake;
    std::array<int,128> held{};
    struct Runtime;
    std::unique_ptr<Runtime> runtime;
    CriticalSection lock;
    std::atomic<bool> running {false};
    std::atomic<int> shownTimeline{0};
    std::array<std::atomic<float>,2> outputPeaks{};
    std::atomic<int> shownTick {-1}, shownPattern {-1};
    std::array<std::atomic<float>,tracks+1> peaks {};
    std::array<std::array<std::atomic<float>,2>,tracks> trackPeaks {};
    void audioDeviceAboutToStart(AudioIODevice*) override;
    void audioDeviceStopped() override;
    void audioDeviceIOCallbackWithContext(const float* const*, int, float* const*, int, int,
                                          const AudioIODeviceCallbackContext&) override;
};
}
