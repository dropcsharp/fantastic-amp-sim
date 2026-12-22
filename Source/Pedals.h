#pragma once
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <cmath>
#include <vector>

// ============================================================================
//  PEDALERNA
//  Före ampen: kompressor -> auto-wah -> overdrive -> boost
//  Efter kabinettet: chorus -> delay -> reverb (i stereo)
//  Alla rattar går 0-10, utom delay-tid (ms) och boost (dB).
// ============================================================================
struct PedalSettings
{
    bool comp = false, wah = false, drive = false, boost = false, chorus = false, delay = false, reverb = false;
    float compAmount = 5, compLevel = 5, wahSens = 5, wahPeak = 5, driveGain = 4, driveTone = 5, driveLevel = 5, boostDb = 6;
    float chorusRate = 3, chorusDepth = 5, chorusMix = 5, delayMs = 380, delayRepeats = 4, delayMix = 3, reverbSize = 5, reverbTone = 5, reverbMix = 3;
};

// Tonar in och ut en pedal, så att det inte knäpper när man trampar på den.
struct Switch
{
    float v = 0, step = 0.002f;
    void prepare (double sr) { step = 1.0f / (float) (sr * 0.012); v = 0; }
    bool idle (bool on) const { return ! on && v <= 0; }
    float next (bool on) { v = juce::jlimit (0.0f, 1.0f, v + (on ? step : -step)); return v; }
};

class PrePedals
{
public:
    void prepare (double sampleRate, int maxBlock)
    {
        sr = sampleRate;
        os.initProcessing ((size_t) maxBlock); os.reset();
        dry.assign ((size_t) maxBlock, 0.0f);
        for (auto* s : { &swComp, &swWah, &swDrive, &swBoost }) s->prepare (sr);
        env = wahEnv = 0; ic1 = ic2 = 0; hp = lp = 0; boost = 1;
    }

    void process (float* x, int n, const PedalSettings& p)
    {
        const float pi = juce::MathConstants<float>::pi;
        if (! swComp.idle (p.comp))
        {
            // Trycker ner starka toner och höjer svaga, ger längre sustain.
            const float thr = -18 - p.compAmount * 2.6f, slope = 1 - 1 / (2 + p.compAmount * 0.6f);
            const float makeup = -thr * slope * 0.42f + (p.compLevel - 5) * 3;
            const float at = coef (0.004f), rel = coef (0.14f);
            for (int i = 0; i < n; ++i)
            {
                const float a = std::abs (x[i]);
                env += (a > env ? at : rel) * (a - env);
                const float over = juce::Decibels::gainToDecibels (env, -100.0f) - thr;
                const float g = juce::Decibels::decibelsToGain (makeup - juce::jmax (0.0f, over) * slope);
                const float m = swComp.next (p.comp);
                x[i] += m * (x[i] * g - x[i]);
            }
        }
        if (! swWah.idle (p.wah))
        {
            // Filtret öppnar sig när du slår hårdare.
            const float sens = juce::Decibels::decibelsToGain (p.wahSens * 3.2f), k = 1 / (1.5f + p.wahPeak * 0.6f);
            const float at = coef (0.006f), rel = coef (0.13f);
            for (int i = 0; i < n; ++i)
            {
                const float a = std::abs (x[i]);
                wahEnv += (a > wahEnv ? at : rel) * (a - wahEnv);
                const float open = 1 - std::exp (-wahEnv * sens);
                const float g = std::tan (pi * (320 * std::pow (7.5f, open)) / (float) sr);
                const float a1 = 1 / (1 + g * (g + k)), v3 = x[i] - ic2, v1 = a1 * (ic1 + g * v3), v2 = ic2 + g * v1;
                ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2;
                const float m = swWah.next (p.wah);
                x[i] += m * (1.6f * v1 * std::sqrt (k) * 1.6f + 0.25f * v2 - x[i]);
            }
        }
        if (! swDrive.idle (p.drive))
        {
            std::copy (x, x + n, dry.begin());
            float* ch[] = { x };
            juce::dsp::AudioBlock<float> b (ch, 1, (size_t) n);
            auto up = os.processSamplesUp (b);
            const float r = (float) sr * (float) os.getOversamplingFactor();
            const float g = juce::Decibels::decibelsToGain (8 + p.driveGain * 3.2f), lvl = juce::Decibels::decibelsToGain ((p.driveLevel - 5) * 3 - 2);
            const float ha = 1 - std::exp (-2 * pi * 600 / r), la = 1 - std::exp (-2 * pi * (900 * std::pow (7.0f, p.driveTone / 10)) / r);
            auto* d = up.getChannelPointer (0);
            for (size_t i = 0; i < up.getNumSamples(); ++i)
            {
                hp += ha * (d[i] - hp);                                      // basen slipper disten, tajtar ihop ljudet
                const float y = d[i] * 0.7f + 0.45f * std::tanh ((d[i] - hp) * g);
                lp += la * (y - lp);
                d[i] = lp * lvl;
            }
            os.processSamplesDown (b);
            for (int i = 0; i < n; ++i) { const float m = swDrive.next (p.drive); x[i] = dry[(size_t) i] + m * (x[i] - dry[(size_t) i]); }
        }
        if (! swBoost.idle (p.boost))
        {
            const float target = juce::Decibels::decibelsToGain (p.boostDb), a = coef (0.02f);
            for (int i = 0; i < n; ++i) { boost += a * (target - boost); x[i] *= 1 + swBoost.next (p.boost) * (boost - 1); }
        }
    }

private:
    float coef (float seconds) const { return 1 - std::exp (-1 / (float) (sr * seconds)); }
    double sr = 48000;
    juce::dsp::Oversampling<float> os { 1, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true };
    std::vector<float> dry;
    Switch swComp, swWah, swDrive, swBoost;
    float env = 0, wahEnv = 0, ic1 = 0, ic2 = 0, hp = 0, lp = 0, boost = 1;
};

class PostPedals
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto* s : { &swChorus, &swDelay, &swReverb }) s->prepare (sr);
        for (auto& l : cho) l.make ((int) (sr * 0.05));
        for (auto& l : dly) l.make ((int) (sr * 1.3));
        static const float ms[] = { 29.7f, 34.3f, 39.1f, 44.9f, 50.3f, 56.9f, 62.3f, 69.7f }, dms[] = { 4.7f, 7.3f, 11.9f, 16.1f };
        for (size_t k = 0; k < 8; ++k) { len[k] = ms[k] * (float) sr / 1000; rev[k].make ((int) len[k] + 64); damp[k] = low[k] = 0; }
        for (size_t k = 0; k < 4; ++k) { dlen[k] = (int) (dms[k] * sr / 1000); diff[k].make (dlen[k] + 4); }
        phase = rphase = 0; time = -1; tone = {}; chorusMix = delayMix = reverbMix = 0;
    }

    void process (float* L, float* R, int n, const PedalSettings& p)
    {
        const float pi2 = juce::MathConstants<float>::twoPi, a = 1 - std::exp (-1 / (float) (sr * 0.02));
        const float wantTime = p.delayMs * (float) sr / 1000;
        if (time < 0) time = wantTime;
        const float ta = 1 - std::exp (-1 / (float) (sr * 0.12)), dl = 1 - std::exp (-pi2 * 3800 / (float) sr);
        const float rate = 0.12f * std::pow (22.0f, p.chorusRate / 10) / (float) sr;
        const float depth = (0.0004f + p.chorusDepth * 0.00038f) * (float) sr, repeats = p.delayRepeats * 0.088f;
        const float rt = 0.5f * std::pow (12.0f, p.reverbSize / 10);       // efterklang i sekunder
        const float da = 1 - std::exp (-pi2 * 1400 * std::pow (7.0f, p.reverbTone / 10) / (float) sr);
        const float lc = 1 - std::exp (-pi2 * 160 / (float) sr);
        std::array<float, 8> fb;
        for (size_t k = 0; k < 8; ++k) fb[k] = std::pow (10.0f, -3 * len[k] / (float) sr / rt);

        for (int i = 0; i < n; ++i)
        {
            // Chorus: två kopior som svajar lite i tonhöjd, en i varje öra
            const float c = swChorus.next (p.chorus);
            chorusMix += a * (p.chorusMix * 0.08f - chorusMix); chorusDepth += a * (depth - chorusDepth);
            cho[0].push (L[i]); cho[1].push (R[i]);
            phase += rate; if (phase >= 1) phase -= 1;
            if (c > 0)
            {
                const float base = 0.007f * (float) sr;
                L[i] += c * chorusMix * cho[0].read (base + chorusDepth * (1 + std::sin (pi2 * phase)));
                R[i] += c * chorusMix * cho[1].read (base + chorusDepth * (1 + std::sin (pi2 * (phase + 0.25f))));
                const float trim = 1 - 0.25f * c * chorusMix; L[i] *= trim; R[i] *= trim;
            }
            // Delay: ekon som blir mörkare för varje studs. Klingar ut när pedalen stängs av.
            const float d = swDelay.next (p.delay);
            delayMix += a * (p.delayMix * 0.08f - delayMix); time += ta * (wantTime - time);
            const float eL = dly[0].read (time), eR = dly[1].read (time);
            tone[0] += dl * (eL - tone[0]); tone[1] += dl * (eR - tone[1]);
            dly[0].push (L[i] * d + tone[0] * repeats); dly[1].push (R[i] * d + tone[1] * repeats);
            L[i] += eL * delayMix; R[i] += eR * delayMix;

            // Reverb: åtta ekolinjer som matar varandra och bildar ett rum
            const float r = swReverb.next (p.reverb);
            reverbMix += a * (p.reverbMix * 0.07f - reverbMix);
            float in = 0.5f * (L[i] + R[i]) * r;
            for (size_t k = 0; k < 4; ++k)
            { const float z = diff[k].read ((float) dlen[k]), v = in - 0.62f * z; diff[k].push (v); in = z + 0.62f * v; }
            rphase += 0.6f / (float) sr; if (rphase >= 1) rphase -= 1;
            const float wob = std::sin (pi2 * rphase) * 5;
            std::array<float, 8> o; float sum = 0;
            for (size_t k = 0; k < 8; ++k)
            {
                const float z = rev[k].read (len[k] + (k % 3 == 0 ? wob : k % 3 == 1 ? -wob : 0));
                damp[k] += da * (z - damp[k]); low[k] += lc * (damp[k] - low[k]);
                o[k] = (damp[k] - low[k] * 0.35f) * fb[k]; sum += o[k];
            }
            for (size_t k = 0; k < 8; ++k) rev[k].push (in * 0.35f + o[k] - 0.25f * sum);
            L[i] += reverbMix * (o[0] - o[2] + o[4] - o[6] + 0.5f * o[1]);
            R[i] += reverbMix * (o[1] - o[3] + o[5] - o[7] + 0.5f * o[0]);
        }
        if (! std::isfinite (L[n - 1] + R[n - 1])) { prepare (sr); juce::FloatVectorOperations::clear (L, n); juce::FloatVectorOperations::clear (R, n); }
    }

private:
    struct Line     // ett ljudminne att läsa bakåt i
    {
        std::vector<float> b; int w = 0;
        void make (int size) { b.assign ((size_t) size + 8, 0.0f); w = 0; }
        void push (float x) { b[(size_t) w] = x; if (++w >= (int) b.size()) w = 0; }
        float read (float d) const
        {
            float p = (float) w - juce::jlimit (1.0f, (float) b.size() - 3, d);
            if (p < 0) p += (float) b.size();
            const int i = (int) p; const float t = p - (float) i;
            const float x0 = b[(size_t) (i % (int) b.size())], x1 = b[(size_t) ((i + 1) % (int) b.size())];
            return x0 + t * (x1 - x0);
        }
    };
    double sr = 48000;
    Switch swChorus, swDelay, swReverb;
    std::array<Line, 2> cho, dly; std::array<Line, 8> rev; std::array<Line, 4> diff;
    std::array<float, 8> len {}, damp {}, low {}; std::array<int, 4> dlen {}; std::array<float, 2> tone {};
    float phase = 0, rphase = 0, time = -1, chorusMix = 0, chorusDepth = 0, delayMix = 0, reverbMix = 0;
};
