#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "AmpEngine.h"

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
    const juce::String getName() const override { return "Dropcsharp's Fantastic Amp Sim"; }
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

    static juce::File userFolder (const juce::String& sub);

    juce::AudioProcessorValueTreeState params;
    Tuner tuner;
    std::atomic<bool> tunerOn { false };     // stämapparaten öppen = tyst ut
    std::atomic<float> inPeak { 0 }, outPeak { 0 };
    static constexpr int customCab = 4, noCab = 5;

private:
    void parameterChanged (const juce::String&, float) override { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override { refresh(); }
    juce::String checkIR (const juce::File&) const;

    AmpEngine engine;
    juce::AudioBuffer<float> mono;
    juce::File cabFile;
    int loadedCab = -1;
    std::atomic<float> *mode, *gain, *bass, *mid, *treble, *presence, *input, *output, *channel, *cab, *source, *gate, *transpose;
    float mute = 1;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AmpProcessor)
};
