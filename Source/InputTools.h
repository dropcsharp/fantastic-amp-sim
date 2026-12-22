#pragma once
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <cmath>
#include <vector>

// ============================================================================
//  VERKTYG SOM LIGGER FÖRE FÖRSTÄRKAREN: noise gate, transponering, stämapparat
// ============================================================================

// Tystar brus när du inte spelar. Ratt: 0 = av, 10 = hårdast.
class NoiseGate
{
public:
    void prepare (double sampleRate) { sr = sampleRate; env = 0; gain = 1; hold = 0; open = false; }
    void process (float* x, int n, float amount)
    {
        const bool on = amount > 0.05f;
        const float openAt  = juce::Decibels::decibelsToGain (-80.0f + amount * 4.5f);
        const float closeAt = openAt * 0.5f;            // stänger 6 dB lägre, så att den inte fladdrar
        const float envFall = std::exp (-1.0f / (float) (sr * 0.015));
        const float up   = 1 - std::exp (-1.0f / (float) (sr * 0.0007));    // öppnar direkt
        const float down = 1 - std::exp (-1.0f / (float) (sr * 0.045));     // stänger mjukt
        for (int i = 0; i < n; ++i)
        {
            env = juce::jmax (std::abs (x[i]), env * envFall);
            if (env > openAt) { open = true; hold = (int) (sr * 0.05); }
            else if (env < closeAt && --hold <= 0) open = false;
            const float target = open || ! on ? 1.0f : 0.0f;
            gain += (target > gain ? up : down) * (target - gain);
            x[i] *= gain;
        }
    }
private:
    double sr = 48000; float env = 0, gain = 1; int hold = 0; bool open = false;
};

// Stämmer om gitarren digitalt, -12 till +12 halvtoner.
// Ljudet spelas upp långsammare eller snabbare från ett kort minne. När uppspelningen
// hamnar för långt efter (eller i kapp) hoppar den till ett ställe där vågformen ser
// likadan ut, och skarven tonas över så att den knappt hörs.
class Transposer
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        size = juce::nextPowerOfTwo ((int) (sr * 0.25));
        buf.assign ((size_t) size, 0.0f);
        write = 0; mix = 0; fadePos = -1; onset = -size; fast = slow = 0; quiet = 0;
        maxJump = (int) (sr * 0.028); minJump = (int) (sr * 0.006);
        window = (int) (sr * 0.012); margin = (int) (sr * 0.001) + 4;
        delay = margin;
    }

    void process (float* x, int n, int semitones)
    {
        const bool on = semitones != 0;
        if (on) ratio = std::pow (2.0, semitones / 12.0);
        const float mixStep = 1.0f / (float) (sr * 0.006);
        const float af = 1 - std::exp (-1.0f / (float) (sr * 0.001)), as = 1 - std::exp (-1.0f / (float) (sr * 0.03));
        for (int i = 0; i < n; ++i)
        {
            const float in = x[i];
            buf[(size_t) (write & (size - 1))] = in;
            const bool attack = detectAttack (in, af, as);
            mix = juce::jlimit (0.0f, 1.0f, mix + (on ? mixStep : -mixStep));
            if (mix <= 0) { delay = ratio < 1 ? margin : maxJump; fadePos = -1; ++write; continue; }

            delay += 1 - ratio;
            if (attack) pending = true;       // mitt i en skarv? vänta tills den är klar
            if (fadePos >= 0) oldDelay += 1 - ratio;
            else if (ratio < 1)
            {
                // Nytt anslag: hoppa fram direkt, så att tonen kommer när du slår an.
                if (pending && delay > margin * 3) startJump (margin * 2, 0.002, 0);
                else if (delay > maxJump + margin) jump (1);
                pending = false;
            }
            else if (delay < fadeRoom()) jump (-1);

            float y = read (delay);
            if (fadePos >= 0)
            {
                const float a = (float) fadePos / (float) fadeLen, b = 1 - a;
                y = (y * a + read (oldDelay) * b) / std::sqrt (a * a + b * b + 2 * juce::jmax (0.0f, match) * a * b);
                if (++fadePos >= fadeLen) fadePos = -1;
            }
            x[i] = in + mix * (y - in);
            ++write;
        }
    }

private:
    double fadeRoom() const { return margin + (ratio - 1) * sr * 0.008 + 4; }
    float at (juce::int64 i) const { return buf[(size_t) (i & (size - 1))]; }
    float read (double d) const      // läser mellan två sampel med mjuk kurva
    {
        const double p = (double) write - juce::jmax (2.0, d);
        const auto i = (juce::int64) std::floor (p);
        const float t = (float) (p - (double) i), a = at (i - 1), b = at (i), c = at (i + 1), e = at (i + 2);
        const float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2 * c - 0.5f * e, c3 = 0.5f * (e - a) + 1.5f * (b - c);
        return ((c3 * t + c2) * t + c1) * t + b;
    }
    bool detectAttack (float in, float af, float as)
    {
        const float e = std::abs (in);
        fast += (e > fast ? af : af * 0.1f) * (e - fast);
        slow += as * (e - slow);
        if (quiet > 0) --quiet;
        if (quiet == 0 && fast > 0.004f && fast > slow * 2.5f) { quiet = (int) (sr * 0.06); onset = write; return true; }
        return false;
    }
    void startJump (double newDelay, double fadeSeconds, float m)
    {
        oldDelay = delay; delay = newDelay; match = m;
        fadeLen = juce::jmax (8, (int) (sr * fadeSeconds)); fadePos = 0;
    }
    float similarity (juce::int64 a, juce::int64 b, int step) const
    {
        float ab = 0, aa = 1e-9f, bb = 1e-9f;
        for (int k = 0; k < window; k += step) { const float p = at (a - k), q = at (b - k); ab += p * q; aa += p * p; bb += q * q; }
        return ab / std::sqrt (aa * bb);
    }
    void jump (int dir)     // 1 = framåt (stäm ner), -1 = bakåt (stäm upp)
    {
        const auto pos = write - (juce::int64) std::llround (delay);
        int lo = minJump, hi = dir > 0 ? juce::jmin (maxJump, (int) delay - margin) : maxJump;
        if (dir < 0)        // hoppa helst inte tillbaka förbi ett anslag, då hörs det två gånger
            if (const auto since = pos - onset; since > minJump + 32 && since < hi) hi = (int) since;
        if (hi <= lo) hi = lo + 1;
        const int step = juce::jmax (2, (int) (sr / 12000));
        int best = lo; float score = -2;
        auto tryAt = [&] (int L, int st) { const float s = similarity (pos, pos + dir * L, st); if (s > score) { score = s; best = L; } };
        for (int L = lo; L <= hi; L += step) tryAt (L, step);
        const int mid = best; score = -2;
        for (int L = juce::jmax (lo, mid - step); L <= juce::jmin (hi, mid + step); ++L) tryAt (L, 1);
        startJump (delay - dir * best, 0.008, score);
    }

    double sr = 48000, delay = 0, oldDelay = 0, ratio = 1;
    std::vector<float> buf;
    int size = 0, maxJump = 0, minJump = 0, window = 0, margin = 0, fadePos = -1, fadeLen = 1, quiet = 0;
    juce::int64 write = 0, onset = 0;
    float mix = 0, match = 0, fast = 0, slow = 0;
    bool pending = false;
};

// Stämapparat. Ljudtråden matar in ljud, fönstret frågar efter tonen.
class Tuner
{
public:
    struct Reading { bool valid = false; float hz = 0, cents = 0; int midi = 0; };

    void prepare (double sampleRate)
    {
        step = juce::jmax (1, juce::roundToInt (sampleRate / 12000));
        rate = sampleRate / step;
        const auto c = juce::IIRCoefficients::makeLowPass (sampleRate, 1800);
        for (auto& f : lp) { f.setCoefficients (c); f.reset(); }
        count = 0;
    }
    void push (const float* x, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const float y = lp[1].processSingleSampleRaw (lp[0].processSingleSampleRaw (x[i]));
            if (++count >= step)
            {
                count = 0;
                const auto w = pos.load (std::memory_order_relaxed);
                ring[w & (N - 1)].store (y, std::memory_order_relaxed);
                pos.store (w + 1, std::memory_order_release);
            }
        }
    }
    Reading analyse() const         // YIN: hitta den tid efter vilken vågen upprepar sig
    {
        constexpr int W = 1000, maxLag = 340;
        std::array<float, W + maxLag> x;
        const auto end = pos.load (std::memory_order_acquire);
        float peak = 0;
        for (int i = 0; i < W + maxLag; ++i)
        { x[(size_t) i] = ring[(end - (unsigned) (W + maxLag) + (unsigned) i) & (N - 1)].load (std::memory_order_relaxed); peak = juce::jmax (peak, std::abs (x[(size_t) i])); }
        Reading r;
        if (peak < 0.0015f) return r;
        std::array<float, maxLag> d; d[0] = 1;
        double sum = 0;
        for (int L = 1; L < maxLag; ++L)
        {
            float s = 0;
            for (int i = 0; i < W; ++i) { const float e = x[(size_t) i] - x[(size_t) (i + L)]; s += e * e; }
            sum += s;
            d[(size_t) L] = sum > 0 ? (float) (s * L / sum) : 1.0f;
        }
        const int minLag = (int) (rate / 1000);
        int lag = -1;
        for (int L = juce::jmax (2, minLag); L < maxLag - 1; ++L)
            if (d[(size_t) L] < 0.15f) { while (L + 1 < maxLag - 1 && d[(size_t) L + 1] < d[(size_t) L]) ++L; lag = L; break; }
        if (lag < 0) return r;
        // Finmätning: mät över så många svängningar som får plats, det ger bättre precision.
        auto diff = [&] (int L) { double s = 0; for (int i = 0; i < W; ++i) { const double e = x[(size_t) i] - x[(size_t) (i + L)]; s += e * e; } return s; };
        auto refine = [&] (int L)
        {
            while (L > 2 && diff (L - 1) < diff (L)) --L;
            while (L < maxLag - 2 && diff (L + 1) < diff (L)) ++L;
            const double a = diff (L - 1), b = diff (L), c = diff (L + 1), den = a - 2 * b + c;
            return L + (den > 1e-12 ? 0.5 * (a - c) / den : 0.0);
        };
        double exact = refine (lag);
        for (int k = 2; exact * k < maxLag - 3; ++k) exact = refine (juce::roundToInt (exact * k)) / k;
        r.hz = (float) (rate / exact);
        const float note = 69 + 12 * std::log2 (r.hz / 440.0f);
        r.midi = juce::roundToInt (note);
        r.cents = (note - (float) r.midi) * 100;
        r.valid = true;
        return r;
    }
private:
    static constexpr unsigned N = 4096;
    std::array<std::atomic<float>, N> ring {};
    std::atomic<unsigned> pos { 0 };
    std::array<juce::IIRFilter, 2> lp;
    int step = 4, count = 0;
    double rate = 12000;
};
