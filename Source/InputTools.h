#pragma once
#include <array>
#include <complex>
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

// Håller den klingande tonen stadig vid nedstämning. Ljudet delas upp i sina deltoner (FFT), tonerna
// får klinga längre och allt spelas sedan långsammare. Inga skarvar, men anslag blir otydliga,
// så den här används först när anslaget är över.
class SustainShifter
{
public:
    int latency = 0;
    bool follow = false;                        // true: ligg i fas med den direkta vägen
    double followDelay = 0; juce::int64 followTime = 0;

    void prepare (double sr)
    {
        const int k = sr > 170000 ? 4 : sr > 85000 ? 2 : 1;
        N = 4096 * k; A = 3072 * k; S = 1280 * k; H = 128 * k;
        half = N / 2;
        twiddle.resize ((size_t) half); order.resize ((size_t) half);
        for (int i = 0; i < half; ++i) twiddle[(size_t) i] = std::polar (1.0f, -pi2 * (float) i / (float) N);
        int bits = 0; while ((1 << bits) < half) ++bits;
        for (int i = 0; i < half; ++i) { int r = 0; for (int b = 0; b < bits; ++b) if ((i >> b) & 1) r |= 1 << (bits - 1 - b); order[(size_t) i] = r; }

        // Långt fönster in (skiljer strängarna åt), kort fönster ut (låg fördröjning).
        winIn.assign ((size_t) N, 0.0f); winOut.assign ((size_t) N, 0.0f);
        for (int i = 0; i < A - S / 2; ++i) winIn[(size_t) (N - A + i)] = std::sin (pi2 / 4 * ((float) i + 0.5f) / (float) (A - S / 2));
        for (int i = 0; i < S / 2; ++i)     winIn[(size_t) (N - S / 2 + i)] = std::cos (pi2 / 4 * ((float) i + 0.5f) / (float) (S / 2));
        auto hann = [this] (int i) { return 0.5f - 0.5f * std::cos (pi2 * ((float) i + 0.5f) / (float) S); };
        float sum = 0; for (int i = 0; i < S; i += H) sum += hann (i);
        for (int i = 0; i < S; ++i) if (const float a = winIn[(size_t) (N - S + i)]; a > 1.0e-4f) winOut[(size_t) (N - S + i)] = hann (i) / a / sum;

        in.assign ((size_t) size, 0.0f); out.assign ((size_t) size, 0.0f);
        work.assign ((size_t) half, {}); X.assign ((size_t) half + 1, {}); last = spin = X;
        mag.assign ((size_t) half + 1, 0.0f); lastMag = turn = lastTurn = mag;
        peaks.assign ((size_t) half, 0);
        restart (1);
    }

    void restart (double newRatio)              // får köras i ljudtråden: ingen minnesallokering
    {
        ratio = newRatio; count = frames = lastFrame = 0;
        for (auto* v : { &in, &out, &lastMag, &lastTurn }) std::fill (v->begin(), v->end(), 0.0f);
        std::fill (last.begin(), last.end(), std::complex<float>());
        latency = S / 2 + (int) std::ceil ((S / 2 + 4) / ratio + H / ratio) + 2;
    }

    bool ready() const { return count > A + latency; }

    float tick (float x)
    {
        in[(size_t) (count & (size - 1))] = x; ++count;
        for (;;)
        {
            const auto a = (juce::int64) std::llround ((double) frames * H / ratio);
            if (a + S / 2 > count) break;
            frame (a); lastFrame = a; ++frames;
        }
        const double pos = (double) (count - latency) * ratio;
        if (pos < 2) return 0;
        const auto i = (juce::int64) std::floor (pos); const float t = (float) (pos - (double) i);
        auto g = [this] (juce::int64 k) { return out[(size_t) (k & (size - 1))]; };
        const float a = g (i - 1), b = g (i), c = g (i + 1), d = g (i + 2);
        return ((((0.5f * (d - a) + 1.5f * (b - c)) * t + a - 2.5f * b + 2 * c - 0.5f * d) * t) + 0.5f * (c - a)) * t + b;
    }

private:
    using Cf = std::complex<float>;
    static constexpr float pi2 = juce::MathConstants<float>::twoPi;
    static float wrap (float a) { return a - pi2 * std::round (a / pi2); }
    static Cf mul (Cf a, Cf b) { return { a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real() }; }

    void fft (bool inverse)
    {
        auto* a = work.data();
        for (int i = 0; i < half; ++i) if (i < order[(size_t) i]) std::swap (a[i], a[order[(size_t) i]]);
        for (int len = 2; len <= half; len *= 2)
            for (int h = len / 2, step = N / len, i = 0; i < half; i += len)
                for (int k = 0; k < h; ++k)
                {
                    const Cf w = twiddle[(size_t) (k * step)], v = mul (a[i + k + h], inverse ? std::conj (w) : w), u = a[i + k];
                    a[i + k] = u + v; a[i + k + h] = u - v;
                }
    }
    void forward (juce::int64 first)            // riktiga tal in, halva spektrumet ut
    {
        auto x = [&] (int i) { const auto k = first + i; return k < 0 ? 0.0f : in[(size_t) (k & (size - 1))] * winIn[(size_t) i]; };
        for (int i = 0; i < half; ++i) work[(size_t) i] = { x (2 * i), x (2 * i + 1) };
        fft (false);
        for (int k = 0; k <= half; ++k)
        {
            const Cf a = work[(size_t) (k % half)], b = std::conj (work[(size_t) ((half - k) % half)]);
            const Cf w = k < half ? twiddle[(size_t) k] : Cf (-1, 0), d = mul (a - b, w);
            X[(size_t) k] = 0.5f * (a + b) + 0.5f * Cf (d.imag(), -d.real());
        }
    }
    void backward()                             // tvärtom, resultatet hamnar i work
    {
        for (int k = 0; k < half; ++k)
        {
            const Cf a = X[(size_t) k], b = std::conj (X[(size_t) (half - k)]), d = mul (a - b, std::conj (twiddle[(size_t) k]));
            work[(size_t) k] = 0.5f * (a + b) + 0.5f * Cf (-d.imag(), d.real());
        }
        fft (true);
    }

    void frame (juce::int64 a)
    {
        const int top = half;
        forward (a + S / 2 - N);
        for (int k = 0; k <= top; ++k) mag[(size_t) k] = std::norm (X[(size_t) k]);

        int found = 0;
        for (int k = 2; k < top - 1; ++k)
        { const float m = mag[(size_t) k]; if (m > 1.0e-9f && m > mag[(size_t) k - 1] && m >= mag[(size_t) k + 1] && m > mag[(size_t) k - 2] && m >= mag[(size_t) k + 2]) { peaks[(size_t) found++] = k; ++k; } }

        const int hop = (int) (a - lastFrame);
        std::fill (turn.begin(), turn.end(), 0.0f);
        for (int q = 0, lo = 0; q < found; ++q)
        {
            const int k = peaks[(size_t) q]; int hi = top;
            if (q + 1 < found) { hi = k; for (int j = k; j <= peaks[(size_t) q + 1]; ++j) if (mag[(size_t) j] < mag[(size_t) hi]) hi = j; }
            float angle = 0;
            if (hop > 0)
            {
                // Hur snabbt svänger deltonen egentligen? Mät hur fasen flyttat sig sedan förra bilden.
                const float moved = std::arg (X[(size_t) k] * std::conj (last[(size_t) k]));
                const double grid = juce::MathConstants<double>::twoPi * k / N;
                const double speed = grid + wrap (moved - (float) std::fmod (grid * hop, juce::MathConstants<double>::twoPi)) / hop;
                if (follow)
                {
                    const double heard = (double) frames * H / ratio + latency;
                    const double source = heard - (followDelay + (1 - ratio) * (heard - (double) followTime));
                    angle = (float) std::fmod (speed * (source - (double) a), juce::MathConstants<double>::twoPi);
                }
                else
                {
                    int from = k; for (int j = k - 1; j <= k + 1; ++j) if (lastMag[(size_t) j] > lastMag[(size_t) from]) from = j;
                    angle = wrap (lastTurn[(size_t) from] - moved + (float) std::fmod (speed * H, juce::MathConstants<double>::twoPi));
                }
            }
            // Samma vridning för hela toppen, så att den behåller sin form.
            const Cf w = std::polar (1.0f, angle);
            for (int j = lo; j <= hi; ++j) { turn[(size_t) j] = angle; spin[(size_t) j] = w; }
            lo = hi + 1;
        }
        last.swap (X);
        for (int k = 0; k <= top; ++k) X[(size_t) k] = found > 0 ? mul (last[(size_t) k], spin[(size_t) k]) : last[(size_t) k];
        X[0] = X[0].real(); X[(size_t) top] = X[(size_t) top].real();
        lastMag.swap (mag); lastTurn.swap (turn);
        backward();

        const auto start = frames * H - S / 2; const float level = 1.0f / (float) half;
        for (int i = 0; i < S; ++i)
        {
            const auto k = start + i; if (k < 0) continue;
            auto& o = out[(size_t) (k & (size - 1))];
            if (i >= S - H) o = 0;
            const int j = N - S + i; const auto& z = work[(size_t) (j / 2)];
            o += (j & 1 ? z.imag() : z.real()) * level * winOut[(size_t) j];
        }
    }

    static constexpr int size = 1 << 16;
    int N = 0, A = 0, S = 0, H = 1, half = 0;
    double ratio = 1;
    juce::int64 count = 0, frames = 0, lastFrame = 0;
    std::vector<Cf> twiddle, work, X, last, spin;
    std::vector<int> order, peaks;
    std::vector<float> winIn, winOut, in, out, mag, lastMag, turn, lastTurn;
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
        write = 0; mix = 0; fadePos = -1; onset = -size; quiet = 0;
        blockLen = juce::jmax (1, (int) (sr / 1000)); edgeScale = (float) (sr * sr / (48000.0 * 48000.0));
        loud.fill (0); edges.fill (0); slot = inBlock = 0; nowLoud = nowEdge = refLoud = refEdge = prev1 = prev2 = 0;
        maxJump = (int) (sr * 0.028); minJump = (int) (sr * 0.006);
        window = (int) (sr * 0.012); margin = (int) (sr * 0.001) + 4;
        delay = margin;
        sustain.prepare (sr); active = 1; blend = 0; direct = true;
    }

    void process (float* x, int n, int semitones)
    {
        const bool on = semitones != 0;
        if (on) ratio = std::pow (2.0, semitones / 12.0);
        if (const double want = on && ratio < 1 ? ratio : 1.0; want != active) { active = want; sustain.restart (want); direct = true; blend = 0; onset = write; }
        const float mixStep = 1.0f / (float) (sr * 0.006);
        for (int i = 0; i < n; ++i)
        {
            const float in = x[i];
            buf[(size_t) (write & (size - 1))] = in;
            const bool attack = detectAttack (in);
            mix = juce::jlimit (0.0f, 1.0f, mix + (on ? mixStep : -mixStep));
            if (mix <= 0) { delay = ratio < 1 ? margin : maxJump; fadePos = -1; ++write; continue; }

            delay += 1 - ratio;
            if (attack) pending = true;       // mitt i en skarv? vänta tills den är klar
            if (fadePos >= 0) oldDelay += 1 - ratio;
            else if (ratio < 1)
            {
                // Nytt anslag: hoppa fram direkt, så att tonen kommer när du slår an.
                if (pending && delay > margin * 3) landOnAttack();
                else if (delay > (active < 1 ? juce::jmax ((double) (maxJump + margin), sustain.latency * 1.15) : (double) (maxJump + margin))) jump (1);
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
            if (active < 1) y = withSustain (in, y, attack);
            x[i] = in + mix * (y - in);
            ++write;
        }
    }

private:
    // Stämma ner: anslaget kommer rakt igenom (bara långsammare uppspelat, inga skarvar). Då halkar det
    // efter lite för varje sampel, och när det är lika sent som SustainShifter tar den över, i samma fas.
    float withSustain (float in, float y, bool attack)
    {
        if (attack) direct = true;
        if (direct && fadePos < 0 && sustain.ready() && write - onset > sustain.latency + (juce::int64) (sr * 0.02) && delay >= sustain.latency * 0.97) direct = false;
        sustain.follow = direct; sustain.followDelay = delay; sustain.followTime = write;
        const float held = sustain.tick (in);
        blend = juce::jlimit (0.0f, 1.0f, blend + (direct ? -1.0f / (float) (sr * 0.003) : 1.0f / (float) (sr * 0.012)));
        if (blend <= 0) return y;
        if (! direct) return y + blend * (held - y);
        const float a = blend * juce::MathConstants<float>::halfPi;
        return std::sin (a) * held + std::cos (a) * y;
    }
    // Nytt anslag medan strängarna redan klingar: landa där vågorna passar bäst ihop, annars knäpper det.
    void landOnAttack()
    {
        double best = margin * 2;
        float score = 0;
        if (blend < 0.5f)
        {
            const auto from = write - (juce::int64) std::llround (delay); const int step = juce::jmax (1, (int) (sr / 24000)); score = -2;
            for (int d = margin * 2; d <= juce::jmin ((int) delay - margin, margin * 2 + (int) (sr * 0.003)); d += step)
                if (const float s = similarity (from, write - d, step * 2); s > score) { score = s; best = d; }
        }
        startJump (best, 0.003, juce::jmax (0.0f, score));
    }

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
    // Ett anslag är starkare än ALLT de senaste 45 ms, eller mycket vassare i diskanten (plektrumet).
    // Att jämföra med ett medelvärde räcker inte: strängarna i ett ackord svävar och ser då ut som anslag.
    bool detectAttack (float in)
    {
        const float edge = std::abs (in - 2 * prev1 + prev2) * edgeScale;
        prev2 = prev1; prev1 = in;
        nowLoud = juce::jmax (nowLoud, std::abs (in)); nowEdge = juce::jmax (nowEdge, edge);
        if (quiet > 0) --quiet;
        const bool hit = quiet == 0 && nowLoud > 0.004f
                         && (nowLoud > 1.4f * refLoud + 1.0e-4f || (nowEdge > 2.5f * refEdge + 4.0e-4f && nowLoud > 0.8f * refLoud));
        if (hit) { quiet = (int) (sr * 0.06); onset = write; }
        if (++inBlock >= blockLen)          // en ruta per millisekund
        {
            loud[(size_t) slot] = nowLoud; edges[(size_t) slot] = nowEdge;
            slot = (slot + 1) % history; inBlock = 0; nowLoud = nowEdge = refLoud = refEdge = 0;
            for (int k = 0; k < history - 3; ++k)       // hoppa över de tre senaste
            { const auto q = (size_t) ((slot + k) % history); refLoud = juce::jmax (refLoud, loud[q]); refEdge = juce::jmax (refEdge, edges[q]); }
        }
        return hit;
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
    float mix = 0, match = 0;
    static constexpr int history = 45;
    std::array<float, history> loud {}, edges {};
    int blockLen = 48, inBlock = 0, slot = 0;
    float nowLoud = 0, nowEdge = 0, refLoud = 0, refEdge = 0, prev1 = 0, prev2 = 0, edgeScale = 1;
    bool pending = false;

    SustainShifter sustain;
    double active = 1;          // tonhöjden SustainShifter är inställd på (1 = av)
    float blend = 0;            // 0 = direkta vägen, 1 = SustainShifter
    bool direct = true;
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
