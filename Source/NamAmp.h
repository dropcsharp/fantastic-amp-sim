#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <memory>

// Spelar upp .nam-filer: AI-kopior av riktiga förstärkare (t.ex. från tone3000.com).
class NamAmp
{
public:
    NamAmp();
    ~NamAmp();
    void prepare (double sampleRate, int maxBlock);
    juce::String load (const juce::File&);      // tom text = gick bra, annars felmeddelande
    void clear();
    bool isLoaded() const { return loaded; }
    int latencySamples() const { return latency; }
    void process (float* x, int n);             // körs i ljudtråden

private:
    struct Model;
    std::unique_ptr<Model> make (const juce::File&) const;
    std::unique_ptr<Model> model;
    juce::SpinLock lock;
    std::atomic<bool> loaded { false };
    std::atomic<int> latency { 0 };
    juce::File current;
    double sr = 48000;
    int block = 512;
};
