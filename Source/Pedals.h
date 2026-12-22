#pragma once
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <cmath>
#include <vector>

// ============================================================================
//  PEDALERNA
//  Före ampen: kompressor -> auto-wah -> overdrive -> boost
//  Efter kabinettet: doubler -> chorus -> delay -> reverb (i stereo)
//  Alla rattar går 0-10, utom delay-tid (ms) och boost (dB).
// ============================================================================
struct PedalSettings
{
    bool comp = false, wah = false, drive = false, boost = false, chorus = false, delay = false, reverb = false;
    float compAmount = 5, compLevel = 5, wahSens = 5, wahPeak = 5, driveGain = 4, driveTone = 5, driveLevel = 5, boostDb = 6;
    float chorusRate = 3, chorusDepth = 5, chorusMix = 5, delayMs = 380, delayRepeats = 4, delayMix = 3, reverbSize = 5, reverbTone = 5, reverbMix = 3;
    int wahMode = 0;                 // 0 = känner av anslaget, 1 = svänger själv (Auto), 2 = fast läge
    bool delayTape = false, delayPing = false, doubler = false;
    float doubleSpread = 7, doubleLoose = 4;
    float wahHz = 0, chorusHz = 0;   // över 0 = styrs av låtens tempo i stället för ratten
};

// Tonar in och ut en pedal, så att det inte knäpper när man trampar på den.
struct Switch
{
    float v = 0, step = 0.002f;
    void prepare (double sr) { step = 1.0f / (float) (sr * 0.012); v = 0; }
    bool idle (bool on) const { return ! on && v <= 0; }
    float next (bool on) { v = juce::jlimit (0.0f, 1.0f, v + (on ? step : -step)); return v; }
};

// Notvärden för BPM-synk. Längden räknas i fjärdedelar.
struct NoteValue { const char* name; float beats; };
inline const std::array<NoteValue, 8> delayNotes {{ {"1/16",.25f}, {"1/8T",1/3.f}, {"1/8",.5f}, {"1/4T",2/3.f}, {"1/8D",.75f}, {"1/4",1}, {"1/4D",1.5f}, {"1/2",2} }};
inline const std::array<NoteValue, 7> sweepNotes {{ {"4 bars",16}, {"2 bars",8}, {"1 bar",4}, {"1/2",2}, {"1/4",1}, {"1/8",.5f}, {"1/16",.25f} }};
template <size_t N> const NoteValue& noteFor (const std::array<NoteValue, N>& list, float knob01)     // rattens läge väljer notvärde
{ return list[(size_t) juce::jlimit (0, (int) N - 1, juce::roundToInt (knob01 * (float) (N - 1)))]; }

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
            const float at = coef (0.006f), rel = coef (0.13f), glide = p.wahMode == 2 ? coef (0.03f) : coef (0.002f);
            for (int i = 0; i < n; ++i)
            {
                const float a = std::abs (x[i]);
                wahEnv += (a > wahEnv ? at : rel) * (a - wahEnv);
                wahPhase += (p.wahHz > 0 ? p.wahHz : 0.25f * std::pow (24.0f, p.wahSens / 10)) / (float) sr; if (wahPhase >= 1) wahPhase -= 1;
                const float want = p.wahMode == 0 ? 1 - std::exp (-wahEnv * sens) : p.wahMode == 1 ? 0.5f - 0.5f * std::cos (2 * pi * wahPhase) : p.wahSens / 10;
                wahOpen += glide * (want - wahOpen);
                const float open = wahOpen;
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
    float env = 0, wahEnv = 0, ic1 = 0, ic2 = 0, hp = 0, lp = 0, boost = 1, wahPhase = 0, wahOpen = 0;
};

// ============================================================================
//  MASTER: sista putsen, som i en färdig mix. EQ -> kompressor -> limiter
// ============================================================================
struct MasterSettings { float comp = 0, low = 0, mid = 0, high = 0, loud = 0; };   // 0 på allt = av

class Master
{
public:
    void prepare (double sampleRate) { sr = sampleRate; env = 0; lim = 1; for (auto& c : f) for (auto& x : c) x = {}; last = {}; last.low = 99; makeup = 1; comp = 0; }
    void process (float* L, float* R, int n, const MasterSettings& s)
    {
        if (s.low != last.low || s.mid != last.mid || s.high != last.high)
        {
            last = s;
            using C = juce::dsp::IIR::ArrayCoefficients<float>;
            auto g = [] (float d) { return juce::Decibels::decibelsToGain (d); };
            q[0] = C::makeLowShelf (sr, 140, 0.7f, g (s.low)); q[1] = C::makePeakFilter (sr, 750, 0.6f, g (s.mid)); q[2] = C::makeHighShelf (sr, 4000, 0.7f, g (s.high));
        }
        const float at = 1 - std::exp (-1 / (float) (sr * 0.006)), rel = 1 - std::exp (-1 / (float) (sr * 0.11)), sm = 1 - std::exp (-1 / (float) (sr * 0.03));
        const float lr = 1 - std::exp (-1 / (float) (sr * 0.06)), loud = juce::Decibels::decibelsToGain (s.loud);
        for (int i = 0; i < n; ++i)
        {
            float x[2] = { L[i], R[i] };
            for (size_t c = 0; c < 2; ++c) for (size_t k = 0; k < 3; ++k)
            {
                auto& z = f[c][k]; const auto& b = q[k]; const float inv = 1 / b[3];
                const float y = b[0] * inv * x[c] + z[0]; z[0] = b[1] * inv * x[c] - b[4] * inv * y + z[1]; z[1] = b[2] * inv * x[c] - b[5] * inv * y; x[c] = y;
            }
            comp += sm * (s.comp - comp);
            const float e = juce::jmax (x[0] * x[0], x[1] * x[1]);
            env += (e > env ? at : rel) * (e - env);
            const float over = juce::jmax (0.0f, 4.343f * std::log (env + 1e-12f) + 14 + comp * 3.2f);
            const float slope = 1 - 1 / (1 + comp * 0.9f);
            makeup += sm * ((comp * 3.2f + 2) * slope * 0.8f - makeup);
            const float g = std::exp (0.115129f * (makeup * juce::jmin (1.0f, comp) - over * slope)) * loud;
            x[0] *= g; x[1] *= g;
            const float p = juce::jmax (std::abs (x[0]), std::abs (x[1])), want = p > 0.79f ? 0.79f / p : 1.0f;
            lim = want < lim ? want : lim + lr * (want - lim);
            L[i] = x[0] * lim; R[i] = x[1] * lim;
        }
        if (! std::isfinite (env + L[n - 1] + R[n - 1])) { prepare (sr); juce::FloatVectorOperations::clear (L, n); juce::FloatVectorOperations::clear (R, n); }
    }
private:
    double sr = 48000; float env = 0, lim = 1, makeup = 0, comp = 0; MasterSettings last;
    std::array<std::array<float, 6>, 3> q {}; std::array<std::array<std::array<float, 2>, 3>, 2> f {};
};

class PostPedals
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto* s : { &swDouble, &swChorus, &swDelay, &swReverb }) s->prepare (sr);
        dbl.make ((int) (sr * 0.08)); dblTime = dblAim = dblNow = 0; dblCount = 0; tapeAmt = pingAmt = 0; wow = flutter = 0; hum = {};
        for (auto& l : cho) l.make ((int) (sr * 0.05));
        for (auto& l : dly) l.make ((int) (sr * 3.2));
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
        const float ta = 1 - std::exp (-1 / (float) (sr * 0.12)), dl = 1 - std::exp (-pi2 * 2600 / (float) sr), dd = 1 - std::exp (-pi2 * 9000 / (float) sr);
        const float hl = 1 - std::exp (-pi2 * 140 / (float) sr), da2 = 1 - std::exp (-1 / (float) (sr * 0.12));
        const float rate = (p.chorusHz > 0 ? p.chorusHz : 0.12f * std::pow (22.0f, p.chorusRate / 10)) / (float) sr;
        const float depth = (0.0004f + p.chorusDepth * 0.00038f) * (float) sr, repeats = p.delayRepeats * 0.088f;
        const float rt = 0.5f * std::pow (12.0f, p.reverbSize / 10);       // efterklang i sekunder
        const float da = 1 - std::exp (-pi2 * 1400 * std::pow (7.0f, p.reverbTone / 10) / (float) sr);
        const float lc = 1 - std::exp (-pi2 * 160 / (float) sr);
        std::array<float, 8> fb;
        for (size_t k = 0; k < 8; ++k) fb[k] = std::pow (10.0f, -3 * len[k] / (float) sr / rt);

        for (int i = 0; i < n; ++i)
        {
            // Doubler: låter som en andra gitarrist. Höger sida får en kopia som aldrig ligger
            // exakt i takt eller ton, precis som när man spelar in samma riff två gånger.
            const float du = swDouble.next (p.doubler);
            dbl.push (0.5f * (L[i] + R[i]));
            if (--dblCount <= 0) { dblCount = (int) (sr * (0.12 + 0.25 * rnd.nextFloat())); dblAim = rnd.nextFloat() * 2 - 1; }
            dblNow += da2 * (dblAim - dblNow);
            dblTime += da2 * ((0.009f + 0.0014f * p.doubleSpread) * (float) sr + dblNow * p.doubleLoose * 0.0005f * (float) sr - dblTime);
            if (du > 0) { const float w = du * juce::jmin (1.0f, 0.4f + p.doubleSpread * 0.075f); R[i] += w * (dbl.read (dblTime) * 1.02f - R[i]); }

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
            // Tape: bandet svajar, mättas och blir mörkt. Digital: exakta, klara kopior.
            tapeAmt += a * ((p.delayTape ? 1.0f : 0.0f) - tapeAmt); pingAmt += a * ((p.delayPing ? 1.0f : 0.0f) - pingAmt);
            wow += 0.7f / (float) sr; if (wow >= 1) wow -= 1;
            flutter += 6.1f / (float) sr; if (flutter >= 1) flutter -= 1;
            const float t = time + tapeAmt * (float) sr * (0.0009f * std::sin (pi2 * wow) + 0.00009f * std::sin (pi2 * flutter));
            std::array<float, 2> echo;
            for (size_t k = 0; k < 2; ++k)
            {
                const float z = dly[k].read (t), bright = dd + tapeAmt * (dl - dd);
                tone[k] += bright * (z - tone[k]); hum[k] += hl * (tone[k] - hum[k]);
                const float y = tone[k] - tapeAmt * hum[k], dirty = std::tanh (y * 2.2f) / 2.2f;
                echo[k] = y + tapeAmt * (dirty - y);
            }
            // Stereo: ekona studsar vänster, höger, vänster ...
            const float mid = 0.5f * (L[i] + R[i]);
            dly[0].push ((L[i] + pingAmt * (mid - L[i])) * d + (echo[0] + pingAmt * (echo[1] - echo[0])) * repeats);
            dly[1].push (R[i] * (1 - pingAmt) * d + (echo[1] + pingAmt * (echo[0] / juce::jmax (0.2f, repeats) - echo[1])) * repeats);
            L[i] += echo[0] * delayMix; R[i] += echo[1] * delayMix;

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
    Switch swDouble, swChorus, swDelay, swReverb;
    Line dbl; juce::Random rnd { 7 }; int dblCount = 0; std::array<float, 2> hum {};
    float dblTime = 0, dblAim = 0, dblNow = 0, tapeAmt = 0, pingAmt = 0, wow = 0, flutter = 0;
    std::array<Line, 2> cho, dly; std::array<Line, 8> rev; std::array<Line, 4> diff;
    std::array<float, 8> len {}, damp {}, low {}; std::array<int, 4> dlen {}; std::array<float, 2> tone {};
    float phase = 0, rphase = 0, time = -1, chorusMix = 0, chorusDepth = 0, delayMix = 0, reverbMix = 0;
};
