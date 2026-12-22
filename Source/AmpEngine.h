#pragma once
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <cmath>
#include "InputTools.h"
#include "NamAmp.h"

// ============================================================================
//  LJUDMOTORN
//  Gitarren går igenom samma steg som en riktig rigg:
//  ingång -> gate -> transponering -> distorsion (rör) -> bas/mid/diskant/presence -> slutsteg -> kabinett -> volym
//  Motorn vet inget om knappar eller fönster. Då kan kloningen (steg 3)
//  köra samma motor på en inspelning utan att något spelas upp.
// ============================================================================

enum class AmpMode { piezo, clean, rhythm, lead };

struct AmpSettings
{
    AmpMode mode = AmpMode::rhythm;
    float gain = 5, bass = 5, mid = 5, treble = 5, presence = 5;   // rattar 0-10
    float inputDb = 0, outputDb = 0;
    float gate = 0;           // 0 = av
    int transpose = 0;        // halvtoner
    bool cabOn = true;
    bool useNam = false;      // true = använd inladdad .nam-förstärkare
};

// Ett EQ-filter ("biquad"), byggstenen för alla tonkontroller.
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void reset() { z1 = z2 = 0; }
    double process (double x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void set (double B0, double B1, double B2, double A0, double A1, double A2)
    { b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0; }

    void highPass (double sr, double f, double q)
    { auto w = wc (sr, f); auto c = std::cos (w), al = std::sin (w) / (2 * q);
      set ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al); }
    void lowPass (double sr, double f, double q)
    { auto w = wc (sr, f); auto c = std::cos (w), al = std::sin (w) / (2 * q);
      set ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al); }
    void peak (double sr, double f, double q, double db)
    { auto w = wc (sr, f); auto c = std::cos (w), al = std::sin (w) / (2 * q), A = std::pow (10.0, db / 40);
      set (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A); }
    void lowShelf (double sr, double f, double db)  { shelf (sr, f, db, -1); }
    void highShelf (double sr, double f, double db) { shelf (sr, f, db, 1); }

private:
    static double wc (double sr, double f) { return juce::MathConstants<double>::twoPi * juce::jmin (f, sr * 0.45) / sr; }
    void shelf (double sr, double f, double db, double s)   // s: -1 = låg hylla, 1 = hög hylla
    {
        auto w = wc (sr, f); auto c = std::cos (w), A = std::pow (10.0, db / 40);
        auto r = 2 * std::sqrt (A) * std::sin (w) / 2 * std::sqrt (2.0);
        set (A * ((A + 1) + s * (A - 1) * c + r), -2 * s * A * ((A - 1) + s * (A + 1) * c), A * ((A + 1) + s * (A - 1) * c - r),
             (A + 1) - s * (A - 1) * c + r, 2 * s * ((A - 1) - s * (A + 1) * c), (A + 1) - s * (A - 1) * c - r);
    }
};

// Så skiljer sig amparna åt.
struct Voicing
{
    int stages;                       // antal rörsteg i rad: fler = mer dist
    std::array<float, 4> stageDb;     // grundförstärkning per steg
    float gainRangeDb;                // hur mycket gain-ratten lägger till
    float bias;                       // sneda rör = jämna övertoner = värme
    float tightHz;                    // kapar bas före disten så att det inte blir grötigt
    float stageLowPassHz, midHz, midOffsetDb;
    float powerDrive, levelDb;
};

inline const Voicing& voicingFor (AmpMode m)
{
    static const Voicing clean  { 2, { -4,  0,  0, 0 }, 26, 0.12f,  55,  8000, 500, -2, 0.5f, -3 };
    static const Voicing rhythm { 3, {  2,  4,  6, 0 }, 40, 0.22f, 110,  4200, 650, -1, 0.9f, -7 };
    static const Voicing lead   { 4, {  6,  6,  8, 6 }, 38, 0.25f, 95,  3800, 800,  2, 0.9f, -8 };
    return m == AmpMode::clean ? clean : m == AmpMode::rhythm ? rhythm : lead;
}

class AmpEngine
{
public:
    void prepare (double sampleRate, int maxBlock)
    {
        sr = sampleRate;
        block = juce::jmax (16, maxBlock);
        os.initProcessing ((size_t) block);
        os.reset();
        osr = sr * (double) os.getOversamplingFactor();
        const juce::dsp::ProcessSpec spec { sr, (juce::uint32) block, 1 };
        cab.prepare (spec);
        acoustic.prepare (spec);
        nam.prepare (sr, block);
        gate.prepare (sr);
        transposer.prepare (sr);
        for (auto* s : { &inGain, &outGain }) s->reset (sr, 0.03);
        for (auto& s : knobs) s = -1;
        dc.highPass (sr, 18, 0.7);
        dc.reset();
        resetFilters();
        lastMode = -1;
    }

    int latencySamples() const { return juce::roundToInt (os.getLatencyInSamples()); }

    juce::dsp::Convolution cab, acoustic;    // kabinett-IR respektive akustisk IR
    std::atomic<bool> acousticLoaded { false };
    NamAmp nam;

    void process (float* x, int n, const AmpSettings& s)
    {
        for (int pos = 0; pos < n; pos += block)
            processBlock (x + pos, juce::jmin (block, n - pos), s);
    }

private:
    void processBlock (float* x, int n, const AmpSettings& s)
    {
        // Gaten lyssnar före allt annat och sitter före disten, så att bruset aldrig förstärks.
        gate.process (x, n, s.mode == AmpMode::piezo ? 0.0f : s.gate);
        transposer.process (x, n, s.transpose);
        inGain.setTargetValue (juce::Decibels::decibelsToGain (s.inputDb));
        for (int i = 0; i < n; ++i) x[i] *= inGain.getNextValue();

        // Byte av ampläge: börja från tystnad och tona in, annars smäller det.
        const int modeKey = (int) s.mode * 2 + (s.useNam && nam.isLoaded() ? 1 : 0);
        if (modeKey != lastMode) { lastMode = modeKey; resetFilters(); fade = 0; for (auto& k : knobs) k = -1; }
        smoothKnobs (s, n);

        float* ch[] = { x };
        juce::dsp::AudioBlock<float> audio (ch, 1, (size_t) n);
        juce::dsp::ProcessContextReplacing<float> ctx (audio);

        if (s.mode == AmpMode::piezo)
        {
            setTone (sr, 500, 0);
            const float lvl = juce::Decibels::decibelsToGain ((knobs[0] - 5) * 3);
            for (int i = 0; i < n; ++i) x[i] = (float) tone (x[i] * lvl);
            if (acousticLoaded) { acoustic.process (ctx); audio.multiplyBy (irMakeup * (float) std::sqrt (48000.0 / sr)); }
        }
        else
        {
            if (modeKey & 1)        // .nam-fil: gain-ratten styr hur hårt vi kör den
            {
                const float drive = juce::Decibels::decibelsToGain ((knobs[0] - 5) * 4);
                for (int i = 0; i < n; ++i) x[i] *= drive;
                nam.process (x, n);
                setTone (sr, 650, 0);
                for (int i = 0; i < n; ++i) x[i] = (float) tone (x[i]);
            }
            else
                tubeAmp (audio, s.mode);

            if (s.cabOn) { cab.process (ctx); audio.multiplyBy (irMakeup * (float) std::sqrt (48000.0 / sr)); }
        }

        outGain.setTargetValue (juce::Decibels::decibelsToGain (s.outputDb));
        const float fadeStep = 1.0f / (float) (sr * 0.02);
        for (int i = 0; i < n; ++i)
        {
            fade = juce::jmin (1.0f, fade + fadeStep);
            float y = (float) dc.process (x[i]) * outGain.getNextValue() * fade;
            if (! std::isfinite (y)) { y = 0; resetFilters(); dc.reset(); }
            x[i] = safety (y);
        }
    }

    // Skydd för öron och högtalare: rundar av toppar över -2 dB, går aldrig över 0 dB.
    static float safety (float y)
    {
        const float a = std::abs (y), t = 0.8f;
        return a <= t ? y : std::copysign (t + (1 - t) * std::tanh ((a - t) / (1 - t)), y);
    }

    void tubeAmp (juce::dsp::AudioBlock<float>& audio, AmpMode mode)
    {
        const auto& v = voicingFor (mode);
        // Översampling: disten räknas i 8x hastighet, annars uppstår falska metalliska toner.
        auto up = os.processSamplesUp (audio);
        setTone (osr, v.midHz, v.midOffsetDb);
        if (tightFor != v.tightHz) { tight.highPass (osr, v.tightHz, 0.6); tightFor = v.tightHz; }

        const double gainDb = v.gainRangeDb * knobs[0] / 10.0;
        std::array<double, 4> g {};
        for (int k = 0; k < v.stages; ++k)
            g[(size_t) k] = std::pow (10.0, (v.stageDb[(size_t) k] + (k < 2 ? gainDb / 2 : 0)) / 20);
        const double lp = 1 - std::exp (-juce::MathConstants<double>::twoPi * v.stageLowPassHz / osr);
        const double hp = 1 - std::exp (-juce::MathConstants<double>::twoPi * 40.0 / osr);
        const double tb = std::tanh (v.bias);
        // Mer gain ska ge mer dist, inte bara mer volym.
        const double level = std::pow (10.0, v.levelDb / 20);

        auto* d = up.getChannelPointer (0);
        for (size_t i = 0; i < up.getNumSamples(); ++i)
        {
            double y = tight.process (d[i]);
            for (int k = 0; k < v.stages; ++k)
            {
                auto& st = stage[(size_t) k];
                y = std::tanh (y * g[(size_t) k] + v.bias) - tb;        // röret
                st.lp += lp * (y - st.lp);                              // rundar av fräs
                st.dc += hp * (st.lp - st.dc);
                y = -(st.lp - st.dc);                                   // rör vänder på signalen
            }
            y = tone (y);
            d[i] = (float) (std::tanh (y * v.powerDrive) / v.powerDrive * level);
        }
        os.processSamplesDown (audio);
    }


    void setTone (double rate, double midHz, double midOffset)
    {
        if (! toneDirty && rate == toneRate) return;
        toneDirty = false; toneRate = rate;
        lo.lowShelf  (rate, 130, (knobs[1] - 5) * 2.4);
        mi.peak      (rate, midHz, 0.7, (knobs[2] - 5) * 2.4 + midOffset);
        hi.highShelf (rate, 2200, (knobs[3] - 5) * 2.4);
        pr.highShelf (rate, 4500, (knobs[4] - 5) * 1.8);
    }
    double tone (double x) { return pr.process (hi.process (mi.process (lo.process (x)))); }

    void smoothKnobs (const AmpSettings& s, int n)   // mjuka rattar, inget knaster när man vrider
    {
        const std::array<float, 5> t { s.gain, s.bass, s.mid, s.treble, s.presence };
        const float a = 1 - std::exp (-(float) n / (float) (sr * 0.03));
        for (size_t k = 0; k < 5; ++k)
        {
            const float old = knobs[k];
            if (old < 0) knobs[k] = t[k];
            else if (std::abs (t[k] - old) < 0.002f) knobs[k] = t[k];
            else knobs[k] += a * (t[k] - old);
            if (knobs[k] != old) toneDirty = true;
        }
    }

    void resetFilters()
    {
        for (auto* f : { &tight, &lo, &mi, &hi, &pr }) f->reset();
        for (auto& st : stage) st = {};
        os.reset();
        toneDirty = true; tightFor = -1;
    }

    NoiseGate gate;
    Transposer transposer;
    static constexpr float irMakeup = 4.0f;
    struct Stage { double lp = 0, dc = 0; };
    double sr = 48000, osr = 384000, toneRate = 0;
    int block = 512, lastMode = -1;
    float tightFor = -1, fade = 0;
    bool toneDirty = true;
    std::array<float, 5> knobs {};
    std::array<Stage, 4> stage;
    Biquad tight, lo, mi, hi, pr, dc;
    juce::SmoothedValue<float> inGain { 1.0f }, outGain { 1.0f };
    juce::dsp::Oversampling<float> os { 1, 3, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true };
};

// ============================================================================
//  INBYGGDA KABINETT
//  Formade med EQ-filter, så att de är helt våra egna (ingens inspelning).
//  En egen IR från en riktig högtalare låter mer levande.
// ============================================================================
inline juce::AudioBuffer<float> makeCabIR (int type, double sr)
{
    struct Band { char kind; double f, q, db; };
    static const std::vector<std::vector<Band>> cabs {
        /* 4x12 Modern  */ { {'h',75,.8,0}, {'p',115,1.0,6}, {'p',420,.9,-3}, {'p',1500,1.2,1}, {'p',2700,1.4,3.5}, {'p',4000,3,1.5}, {'l',5200,.9,0}, {'l',6500,.7,0} },
        /* 4x12 Vintage */ { {'h',85,.8,0}, {'p',125,1.0,5}, {'p',500,.8,-1}, {'p',1300,1.0,2}, {'p',2300,1.3,3}, {'p',3600,3,-3}, {'l',4600,.8,0}, {'l',6000,.7,0} },
        /* 2x12 Combo   */ { {'h',95,.7,0}, {'p',140,1.0,4}, {'p',450,.8,-2}, {'p',2100,1.2,1}, {'p',3400,1.5,3}, {'l',6200,.9,0}, {'l',7800,.7,0} },
        /* 1x12 Small   */ { {'h',120,.8,0}, {'p',190,1.2,4}, {'p',800,.8,2}, {'p',1900,1.2,1.5}, {'p',3000,2,1}, {'l',4400,.8,0}, {'l',5600,.7,0} } };
    std::vector<Biquad> f;
    for (auto& b : cabs[(size_t) juce::jlimit (0, 3, type)])
    {
        Biquad q;
        if (b.kind == 'h') q.highPass (sr, b.f, b.q);
        if (b.kind == 'l') q.lowPass (sr, b.f, b.q);
        if (b.kind == 'p') q.peak (sr, b.f, b.q, b.db);
        f.push_back (q);
    }
    const int len = (int) (sr * 0.045);
    juce::AudioBuffer<float> ir (1, len);
    for (int i = 0; i < len; ++i)
    {
        double y = i == 0 ? 1.0 : 0.0;
        for (auto& q : f) y = q.process (y);
        ir.setSample (0, i, (float) y * (i > len * 3 / 4 ? (float) (len - i) / (float) (len / 4) : 1.0f));
    }
    return ir;
}
