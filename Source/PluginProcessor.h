#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "AmpEngine.h"
#include "CloneSession.h"

// Kopplar ihop ljudmotorn med rattarna, och med datorns ljudkort eller en DAW.
class AmpProcessor : public juce::AudioProcessor,
                     private juce::AudioProcessorValueTreeState::Listener,
                     private juce::AsyncUpdater
{
public:
    AmpProcessor();
    ~AmpProcessor() override;

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "RIGFORM"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // Laddar filer. Tom text tillbaka = gick bra, annars ett felmeddelande.
    juce::String loadCabIR (const juce::File&);
    juce::String loadAcousticIR (const juce::File&);
    juce::String loadNam (const juce::File&);
    juce::String fileName (const char* key) const;
    void refresh();      // laddar rätt kabinett och uppdaterar fördröjningen

    // Presets: varje sparat ljud är en egen fil i mappen Presets.
    juce::StringArray userPresets() const;
    juce::String savePreset (const juce::String& name);
    juce::String loadUserPreset (const juce::String& name);
    void loadFactoryPreset (int index);
    juce::String presetName() const { return params.state.getProperty ("preset").toString(); }
    bool presetChanged() const;
    juce::String takeNotice() { auto n = notice; notice.clear(); return n; }

    void startClone();
    juce::String useVersion (int);          // ställer in alla rattar efter en klonad version
    CloneSession clone;

    // Tempo: från låten i musikprogrammet, eller från BPM-rutan
    bool followsHost() const { return hostBpm > 0 && *hostSync > 0.5f; }
    float tempo() const { return followsHost() ? hostBpm.load() : bpm->load(); }
    std::atomic<float> hostBpm { 0 };

    static juce::File userFolder (const juce::String& sub);

    juce::AudioProcessorValueTreeState params;
    Tuner tuner;
    std::atomic<bool> tunerOn { false };     // stämapparaten öppen = tyst ut
    std::atomic<float> inPeak { 0 }, outPeak { 0 };
    std::atomic<float> deadSeconds { 0 };       // hur länge ingången varit exakt noll (ett ljudkort som lever brusar alltid lite)
    static constexpr int customCab = 4, noCab = 5;

private:
    void parameterChanged (const juce::String&, float) override { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override { refresh(); }
    juce::String checkIR (const juce::File&) const;

    using Values = std::vector<std::pair<juce::String, float>>;
    void applyValues (const Values&);
    Values currentValues() const;
    juce::File keepCopy (const juce::String& path, const char* folder) const;
    static juce::File findFile (const juce::String& path, const char* folder);
    PedalSettings pedalSettings() const;
    MasterSettings masterSettings() const;

    AmpEngine engine;
    PostPedals post;
    Master master;
    juce::SmoothedValue<float> outGain { 1.0f };
    juce::AudioBuffer<float> mono, right;
    juce::String notice;
    juce::File lastCloneIR; bool lastCloneSaved = true;
    bool cabTurnedOffByNam = false;
    Values clean;       // rattarna som de stod när ljudet laddades
    std::vector<std::atomic<float>*> pedal;
    juce::File cabFile;
    int loadedCab = -1;
    std::atomic<float> *mode, *gain, *bass, *mid, *treble, *presence, *input, *output, *channel, *cab, *source, *gate, *transpose, *bpm, *hostSync;
    std::atomic<float> *wahSync, *choSync, *dlySync, *wahSens, *choRate; juce::RangedAudioParameter* dlyTime;
    float mute = 1;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AmpProcessor)
};
