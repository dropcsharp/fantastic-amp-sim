#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include "Cloner.h"

// Håller ordning på kloningen: referensen, din inspelning, uppspelning och själva jobbet.
class CloneSession : private juce::Thread
{
public:
    CloneSession() : juce::Thread ("Kloning") {}
    ~CloneSession() override { stopThread (30000); }

    using Audio = Cloner::Audio;
    enum class Deck { none, reference, take, result };
    struct Version { Cloner::Candidate setting; juce::AudioBuffer<float> ir; Audio preview; };

    // ---- ljudtråden
    void prepare (double rate)
    {
        const juce::SpinLock::ScopedLockType l (lock);
        sr = rate; recording = false; playing = Deck::none;
        tape.assign ((size_t) (sr * 30), 0.0f); written = 0; deck.clear();
    }
    void record (const float* x, int n)
    {
        if (! recording) return;
        int w = written;
        for (int i = 0; i < n && w < (int) tape.size(); ++i) tape[(size_t) w++] = x[i];
        written = w;
        if (w >= (int) tape.size()) recording = false;
    }
    bool replacesGuitar() const { return playing != Deck::none && ! recording; }    // tyst gitarr när vi lyssnar
    void play (float* L, float* R, int n)
    {
        const juce::SpinLock::ScopedTryLockType l (lock);
        if (! l.isLocked() || playing == Deck::none) return;
        for (int i = 0; i < n; ++i)
        {
            if (pos >= deck.size()) { playing = Deck::none; return; }
            const float v = deck[pos++]; L[i] += v; R[i] += v;
        }
    }

    // ---- fönstret
    static juce::String formats() { return "*.wav;*.mp3;*.m4a;*.aif;*.aiff;*.flac;*.ogg"; }

    juce::String loadReference (const juce::File& f) { return loadFile (f, reference, referenceName); }
    juce::String loadTake (const juce::File& f)      { return loadFile (f, take, takeName); }

    void startRecording (bool playAlong)
    {
        startDeck (Deck::none);
        written = 0;
        if (playAlong) startDeck (Deck::reference);
        recording = true;
    }
    void stopRecording()
    {
        const bool was = recording.exchange (false);
        if (was || written > 0) finishTake();
        startDeck (Deck::none);
    }
    bool isRecording() const { return recording; }
    float recordedSeconds() const { return (float) (written / sr); }
    bool takeWaiting() const { return ! recording && written > 0; }      // bandet tog slut av sig självt

    void startDeck (Deck d)
    {
        Audio next;
        if (d == Deck::reference) next = resample (reference, Cloner::rate, sr);
        if (d == Deck::take) next = resample (take, Cloner::rate, sr);
        if (d == Deck::result && chosen < (int) versions.size()) next = resample (versions[(size_t) chosen].preview, Cloner::rate, sr);
        if (d != Deck::none)        // samma styrka på allt, annars lurar volymen örat
        {
            double e = 0; float p = 0; for (float v : next) { e += v * v; p = juce::jmax (p, std::abs (v)); }
            const float g = juce::jmin (0.12f / (float) std::sqrt (e / (double) juce::jmax ((size_t) 1, next.size()) + 1e-12), 0.9f / (p + 1e-6f));
            for (float& v : next) v *= g;
        }
        const juce::SpinLock::ScopedLockType l (lock);
        std::swap (deck, next); pos = 0; playing = deck.empty() ? Deck::none : d;
    }
    Deck nowPlaying() const { return playing; }

    void start (float inputDb, int transpose, juce::Array<juce::File> nams)
    {
        if (isThreadRunning() || reference.empty() || take.empty()) return;
        startDeck (Deck::none);
        jobRef = reference; jobTake = take; input = inputDb; semitones = transpose; files = std::move (nams);
        done = false; amount = 0; setStatus ("Listening");
        startThread();
    }
    void cancel() { signalThreadShouldExit(); }
    bool isRunning() const { return isThreadRunning(); }
    bool takeFinished()         // sant en gång när jobbet blivit klart
    {
        if (! done || isThreadRunning()) return false;
        done = false; versions = std::move (fresh); chosen = 0; return true;
    }
    float progress() const { return amount; }
    juce::String status() const { const juce::ScopedLock l (textLock); return text; }

    Audio reference, take;
    juce::String referenceName, takeName, error;
    std::vector<Version> versions;
    int chosen = 0;

private:
    void run() override
    {
        Cloner c;
        c.progress = [this] (float p, const juce::String& s) { amount = p; setStatus (s); return ! threadShouldExit(); };
        auto r = c.run (jobRef, jobTake, input, semitones, files);
        fresh.clear();
        for (auto& v : r.versions) fresh.push_back ({ v.setting, v.ir, v.preview });
        error = r.error; amount = 1; done = true;
    }
    void finishTake()
    {
        take = resample (Audio (tape.begin(), tape.begin() + written), sr, Cloner::rate);
        float p = 0; for (float v : take) p = juce::jmax (p, std::abs (v));
        takeName = p < 0.003f ? juce::String() : "Recorded take";
        if (p < 0.003f) take.clear();
        written = 0;
    }
    juce::String loadFile (const juce::File& f, Audio& to, juce::String& name)
    {
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
        if (r == nullptr || r->lengthInSamples < 1000) return "Can't read this audio file: " + f.getFileName();
        const int n = (int) juce::jmin (r->lengthInSamples, (juce::int64) (r->sampleRate * 30));      // 30 sekunder räcker gott
        juce::AudioBuffer<float> b (2, n); r->read (&b, 0, n, 0, true, true);
        Audio x ((size_t) n);
        const bool mono = r->numChannels < 2;
        for (int i = 0; i < n; ++i) x[(size_t) i] = mono ? b.getSample (0, i) : 0.5f * (b.getSample (0, i) + b.getSample (1, i));
        startDeck (Deck::none);
        to = resample (x, r->sampleRate, Cloner::rate);
        name = f.getFileNameWithoutExtension();
        return {};
    }
    static Audio resample (const Audio& x, double from, double to)
    {
        if (x.empty() || std::abs (from - to) < 1) return x;
        Audio in (x); in.resize (x.size() + 400, 0.0f);
        Audio y ((size_t) ((double) x.size() * to / from));
        juce::WindowedSincInterpolator s; s.process (from / to, in.data(), y.data(), (int) y.size());
        return y;
    }
    void setStatus (const juce::String& s) { const juce::ScopedLock l (textLock); text = s; }

    double sr = 48000;
    juce::SpinLock lock; juce::CriticalSection textLock;
    std::vector<float> tape; Audio deck; size_t pos = 0;
    std::atomic<int> written { 0 };
    std::atomic<bool> recording { false }, done { false };
    std::atomic<Deck> playing { Deck::none };
    std::atomic<float> amount { 0 };
    juce::String text; std::vector<Version> fresh;
    Audio jobRef, jobTake; juce::Array<juce::File> files; float input = 0; int semitones = 0;
};
