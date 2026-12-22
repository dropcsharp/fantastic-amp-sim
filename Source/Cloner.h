#pragma once
#include "AmpEngine.h"
#include <atomic>
#include <functional>
#include <mutex>
#include <thread>
#include <map>

// ============================================================================
//  KLONINGEN
//  In: ett klipp med ljudet vi vill ha, och en torr inspelning av samma riff.
//  1. Kör din inspelning genom många ampar och gain-lägen.
//  2. EQ kan alltid rättas i efterhand. Därför jämförs det EQ INTE kan rätta:
//     hur ljudet pressas ihop, hur det klingar ut och hur mycket dist det har.
//  3. Den bästa ampen vinner, och skillnaden i klangfärg som är kvar blir en IR.
//  Tagningarna behöver inte ligga exakt i takt, för allt jämförs som statistik.
// ============================================================================
class Cloner
{
public:
    static constexpr double rate = 48000;
    using Audio = std::vector<float>;

    struct Candidate
    {
        AmpMode mode = AmpMode::clean; juce::File nam;
        float gain = 5; float comp = 0;            // comp 0 = av
        float reverbMix = 0, reverbSize = 5;       // mix 0 = av
        float master = 0;                          // kompression i mastern
        float loss = 1e9f;
        // Ungefär hur hårt ampen drivs, i dB. Gör det möjligt att säga "renare" och "smutsigare".
        float drive() const
        {
            if (nam != juce::File()) return gain * 4;
            return mode == AmpMode::clean ? -4 + 2.6f * gain : mode == AmpMode::rhythm ? 12 + 4 * gain : 26 + 3.8f * gain;
        }
        juce::String label;                        // "Best match", "Cleaner" eller "Dirtier"
        juce::String name() const
        { return nam != juce::File() ? nam.getFileNameWithoutExtension() : mode == AmpMode::clean ? "Clean" : mode == AmpMode::rhythm ? "Rhythm" : "Lead"; }
    };
    struct Version { Candidate setting; juce::AudioBuffer<float> ir; Audio preview; float eqErrorDb = 0; };
    struct Result { std::vector<Version> versions; Candidate best; std::vector<Candidate> tried; juce::AudioBuffer<float> ir; juce::String error; float eqErrorDb = 0; Audio preview; };

    // ------------------------------------------------------------ mätningar
    static constexpr int fine = 90, bands = 20;
    struct Features
    {
        std::array<float, fine> ltas {};                             // klangfärg i 1/12 oktav, dB
        std::vector<std::array<float, bands>> frames;                // varje band över tid, dB
        std::array<std::array<float, 3>, bands> dense {};            // rena övertoner (lågt) eller grötigt (högt)
        std::array<float, 4> fall {};                                // hur snabbt ljudet faller
        std::array<float, bands> power {};
        float mean = 0;
    };

    std::function<bool (float, const juce::String&)> progress = [] (float, const juce::String&) { return true; };   // false = avbryt

    Result run (Audio ref, Audio di, float inputDb, int transpose, const juce::Array<juce::File>& nams)
    {
        Result r;
        trim (ref); trim (di);
        if (ref.size() < rate * 1.5) { r.error = "The reference is too short. Use at least 3 seconds."; return r; }
        if (di.size() < rate * 1.5)  { r.error = "Your take is too short or too quiet."; return r; }
        input = inputDb; semitones = transpose;
        const auto target = describe (ref);

        std::vector<Candidate> list;
        for (float k : { 0.f, 6.f })
        {
            for (auto m : { AmpMode::clean, AmpMode::rhythm, AmpMode::lead })
                for (float g : { 1.f, 3.f, 5.f, 7.f, 9.f }) { Candidate c; c.mode = m; c.gain = g; c.comp = k; list.push_back (c); }
            for (auto& f : nams) for (float g : { 2.f, 5.f, 8.f }) { Candidate c; c.mode = AmpMode::rhythm; c.nam = f; c.gain = g; c.comp = k; if (k <= 0 || g < 6) list.push_back (c); }
        }
        std::atomic<int> done { 0 }; const float total = (float) list.size() + 10; bool cancelled = false; std::mutex gate;

        // Provar en amp med olika mycket rum. Flera ampar provas samtidigt, en per processorkärna.
        auto testAll = [&] (const std::vector<Candidate>& jobs, bool fineRoom)
        {
            std::vector<std::vector<Candidate>> found (jobs.size()); std::atomic<size_t> next { 0 };
            auto work = [&]
            {
                for (size_t i; (i = next++) < jobs.size();)
                {
                    auto c = jobs[i];
                    { const std::lock_guard<std::mutex> l (gate); if (cancelled || ! progress (0.9f * (float) done++ / total, "Testing " + c.name() + ", gain " + juce::String (c.gain, 1))) { cancelled = true; return; } }
                    const auto dry = render (di, c);
                    if (dry.empty()) continue;
                    for (float size : { 3.f, 7.f }) for (float mix : fineRoom ? std::vector<float> { 0, 1, 2, 3.5f, 5, 7, 9 } : std::vector<float> { 0, 2, 5, 9 })
                    {
                        if (mix <= 0 && size > 3) continue;
                        c.reverbMix = mix; c.reverbSize = size;
                        c.loss = compare (target, describe (mix > 0 ? room (dry, c) : dry)) + 0.003f * juce::jmax (0.f, c.drive());   // vid lika resultat vinner det renare
                        if (std::isfinite (c.loss) && c.loss < 1e8f) found[i].push_back (c);
                    }
                }
            };
            std::vector<std::thread> crew; const int extra = juce::jlimit (0, 5, juce::SystemStats::getNumPhysicalCpus() - 2);
            for (int i = 0; i < extra; ++i) crew.emplace_back (work);
            work(); for (auto& t : crew) t.join();
            for (auto& f : found) r.tried.insert (r.tried.end(), f.begin(), f.end());
            std::stable_sort (r.tried.begin(), r.tried.end(), [] (auto& x, auto& y) { return x.loss < y.loss; });
            return ! cancelled;
        };
        auto stop = [&] { r.error = "Cancelled"; return r; };
        if (! testAll (list, false)) return stop();
        if (r.tried.empty()) { r.error = "Couldn't analyse these recordings."; return r; }

        // Finslipa vinnaren: gain och kompressor i mindre steg
        for (float step : { 1.f, 0.5f })
        {
            const auto c = r.tried.front(); std::vector<Candidate> near;
            for (float d : { -step, 0.f, step }) { auto n = c; n.gain = juce::jlimit (0.f, 10.f, c.gain + d); if (d == 0) { n.comp = c.comp > 0 ? c.comp - 3 * step : 3; } near.push_back (n); }
            if (! testAll (near, true)) return stop();
        }

        // Är flera gain-lägen i praktiken lika bra? Ta mitten i stället för en slumpmässig kant.
        {
            const auto top = r.tried.front(); std::map<float, Candidate> level;
            for (auto& c : r.tried) if (c.name() == top.name() && c.loss < top.loss * 1.025f && level.count (c.gain) == 0) level[c.gain] = c;
            const float mid = 0.5f * (level.begin()->first + level.rbegin()->first); Candidate pick = top;
            for (auto& [g, c] : level) if (std::abs (g - mid) < std::abs (pick.gain - mid)) pick = c;
            pick.loss = top.loss - 1e-4f; r.tried.insert (r.tried.begin(), pick);
        }

        // Den bästa, plus den bästa lite renare och den bästa lite smutsigare. Örat får avgöra till sist.
        std::vector<Candidate> finalists { r.tried.front() }; finalists[0].label = "Best match";
        for (int dir : { -1, 1 })
            for (auto& c : r.tried)
            {
                const bool same = (c.nam == juce::File()) == (finalists[0].nam == juce::File()) && (c.nam == juce::File() || c.nam == finalists[0].nam);
                const float d = (float) dir * (c.drive() - finalists[0].drive());
                if (same && d > 3 && d < 10) { finalists.push_back (c); finalists.back().label = dir < 0 ? "Cleaner" : "Dirtier"; break; }
            }
        for (auto& c : finalists)
        {
            if (! progress (0.9f + 0.03f * (float) r.versions.size(), "Building version " + juce::String (r.versions.size() + 1))) return stop();
            r.versions.push_back (finish (di, target, c));
        }
        r.best = r.versions.front().setting; r.ir = r.versions.front().ir; r.preview = r.versions.front().preview; r.eqErrorDb = r.versions.front().eqErrorDb;
        return r;
    }

    // Bygger IR och ställer in mastern för en vald amp.
    Version finish (const Audio& di, const Features& target, Candidate c)
    {
        Version v;
        auto raw = render (di, c); if (c.reverbMix > 0) raw = room (raw, c);
        v.ir = makeIR (target, describe (raw), nullptr);
        // Hur hårt är originalet komprimerat i mixen? Prova mastern i olika lägen.
        float bestDyn = 1e9f; const auto wet = convolve (raw, v.ir);
        for (float m : { 0.f, 1.f, 2.f, 3.f, 4.f, 5.f, 6.f, 7.f, 8.f, 9.f, 10.f })
            if (const float d = dynamics (target, describe (mastered (wet, m))) + 0.03f * m; d < bestDyn) { bestDyn = d; c.master = m; }
        // Kontroll: lyssna på resultatet, mät felet i klangfärg och rätta en gång till.
        v.ir = makeIR (target, describe (mastered (wet, c.master)), &v.ir);
        v.preview = mastered (convolve (raw, v.ir), c.master);
        v.setting = c;
        const auto check = describe (v.preview);
        double e = 0, w = 0;
        for (int b = 0; b < fine; ++b) { const double f = fineHz (b); if (f < 100 || f > 5000) continue; const double d = (target.ltas[(size_t) b] - target.mean) - (check.ltas[(size_t) b] - check.mean); e += d * d; w += 1; }
        v.eqErrorDb = (float) std::sqrt (e / w);
        return v;
    }

    static Audio mastered (Audio x, float amount)
    {
        Master m; m.prepare (rate); MasterSettings s; s.comp = amount; Audio r (x);
        for (size_t i = 0; i < x.size(); i += 512) m.process (x.data() + i, r.data() + i, (int) juce::jmin ((size_t) 512, x.size() - i), s);
        return x;
    }
    static Audio room (Audio y, const Candidate& c)
    {
        PostPedals post; post.prepare (rate); PedalSettings p; p.reverb = true; p.reverbMix = c.reverbMix; p.reverbSize = c.reverbSize;
        Audio right (y);
        for (size_t i = 0; i < y.size(); i += 512) post.process (y.data() + i, right.data() + i, (int) juce::jmin ((size_t) 512, y.size() - i), p);
        for (size_t i = 0; i < y.size(); ++i) y[i] = 0.5f * (y[i] + right[i]);
        return y;
    }

    // Kör en inspelning genom ampen, utan kabinett och rum.
    Audio render (const Audio& di, const Candidate& c)
    {
        auto e = std::make_unique<AmpEngine>();
        e->prepare (rate, 512);
        AmpSettings s; s.mode = c.mode; s.gain = c.gain; s.cabOn = false; s.inputDb = input; s.gate = 0; s.transpose = semitones;
        s.pedals.comp = c.comp > 0; s.pedals.compAmount = c.comp;
        if (c.nam != juce::File()) { if (e->nam.load (c.nam).isNotEmpty()) return {}; s.useNam = true; }
        Audio y (di); Audio warm (9600, 0.0f);
        e->process (warm.data(), (int) warm.size(), s);
        for (size_t i = 0; i < y.size(); i += 512) e->process (y.data() + i, (int) juce::jmin ((size_t) 512, y.size() - i), s);
        return y;
    }

    static Audio convolve (const Audio& x, const juce::AudioBuffer<float>& ir)
    {
        const int n = ir.getNumSamples(), order = 13, N = 1 << order, hop = N - n;
        juce::dsp::FFT fft (order); std::vector<float> H ((size_t) N * 2, 0.f), b; Audio y (x.size() + (size_t) N, 0.f);
        std::copy_n (ir.getReadPointer (0), n, H.begin()); fft.performRealOnlyForwardTransform (H.data());
        for (size_t p = 0; p < x.size(); p += (size_t) hop)
        {
            b.assign ((size_t) N * 2, 0.f); std::copy_n (x.begin() + (long) p, juce::jmin ((size_t) hop, x.size() - p), b.begin());
            fft.performRealOnlyForwardTransform (b.data());
            for (int k = 0; k <= N / 2; ++k) { const size_t q = (size_t) k * 2; const float re = b[q] * H[q] - b[q + 1] * H[q + 1], im = b[q] * H[q + 1] + b[q + 1] * H[q]; b[q] = re; b[q + 1] = im; }
            for (int k = N / 2 + 1; k < N; ++k) { b[(size_t) k * 2] = b[(size_t) (N - k) * 2]; b[(size_t) k * 2 + 1] = -b[(size_t) (N - k) * 2 + 1]; }
            fft.performRealOnlyInverseTransform (b.data());
            for (int k = 0; k < N; ++k) y[p + (size_t) k] += b[(size_t) k];
        }
        y.resize (x.size()); return y;
    }

    static double fineHz (int b) { return 60 * std::pow (2.0, b / 12.0); }
    static double bandHz (int b) { return 90 * std::pow (2.0, b * 0.28); }

    static Features describe (const Audio& x)
    {
        Features F; if (x.size() < 8192) { F.mean = NAN; return F; }
        const int N = 4096, hop = 960; juce::dsp::FFT fft (12);
        std::vector<float> win ((size_t) N), buf ((size_t) N * 2);
        for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / N);
        const int T = (int) ((x.size() - (size_t) N) / (size_t) hop) + 1;
        std::vector<std::array<float, bands>> E ((size_t) T), D ((size_t) T); std::vector<float> all ((size_t) T);
        std::vector<double> sum ((size_t) N / 2 + 1, 0.0);
        std::vector<std::vector<float>> spec ((size_t) T);
        for (int t = 0; t < T; ++t)
        {
            std::fill (buf.begin(), buf.end(), 0.f);
            for (int i = 0; i < N; ++i) buf[(size_t) i] = x[(size_t) (t * hop + i)] * win[(size_t) i];
            fft.performFrequencyOnlyForwardTransform (buf.data());
            auto& s = spec[(size_t) t]; s.resize ((size_t) N / 2 + 1); double tot = 0;
            for (int k = 0; k <= N / 2; ++k) { s[(size_t) k] = buf[(size_t) k] * buf[(size_t) k]; const double f = k * rate / N; if (f > 80 && f < 6000) tot += s[(size_t) k]; }
            all[(size_t) t] = todb (tot);
            for (int b = 0; b < bands; ++b)
            {
                const int lo = (int) (bandHz (b) * std::pow (2.0, -0.14) * N / rate), hi = juce::jmax (lo + 3, (int) (bandHz (b) * std::pow (2.0, 0.14) * N / rate));
                double p = 0, g = 0; for (int k = lo; k < hi; ++k) { p += s[(size_t) k]; g += std::log (s[(size_t) k] + 1e-14); }
                E[(size_t) t][(size_t) b] = todb (p);
                D[(size_t) t][(size_t) b] = (float) (4.343 * (g / (hi - lo)) - 4.343 * std::log (p / (hi - lo) + 1e-14));
            }
        }
        auto sorted = all; std::sort (sorted.begin(), sorted.end());
        const float gate = sorted[(size_t) (T * 0.95)] - 38;
        std::vector<int> on; for (int t = 0; t < T; ++t) if (all[(size_t) t] > gate) on.push_back (t);
        if (on.size() < 20) { F.mean = NAN; return F; }
        for (int t : on) for (int k = 0; k <= N / 2; ++k) sum[(size_t) k] += spec[(size_t) t][(size_t) k];
        double tot = 0, cnt = 0;
        for (int b = 0; b < fine; ++b)
        {
            // Bredare i basen, där enskilda toner annars skulle styra klangfärgen.
            const double c = fineHz (b), w = c < 300 ? 0.30 : c < 1200 ? 0.22 : 0.16; double p = 0, n = 0;
            for (int k = juce::jmax (1, (int) (c * std::pow (2.0, -3 * w) * N / rate)); k <= juce::jmin (N / 2, (int) (c * std::pow (2.0, 3 * w) * N / rate) + 1); ++k)
            { const double o = std::log2 (k * rate / N / c) / w, g = std::exp (-0.5 * o * o) / k; p += g * sum[(size_t) k] * k; n += g; }
            F.ltas[(size_t) b] = todb (p / n / (double) on.size());
            if (c > 100 && c < 5000) { tot += F.ltas[(size_t) b]; cnt += 1; }
        }
        F.mean = (float) (tot / cnt);
        for (int t : on) F.frames.push_back (E[(size_t) t]);
        std::vector<float> v (on.size());
        for (int b = 0; b < bands; ++b)
        {
            double p = 0; for (size_t i = 0; i < on.size(); ++i) { v[i] = E[(size_t) on[i]][(size_t) b]; p += std::pow (10.0, v[i] / 10); }
            F.power[(size_t) b] = todb (p / (double) on.size());
            std::sort (v.begin(), v.end());
            for (size_t i = 0; i < on.size(); ++i) v[i] = D[(size_t) on[i]][(size_t) b];
            std::sort (v.begin(), v.end());
            for (int q = 0; q < 3; ++q) F.dense[(size_t) b][(size_t) q] = v[(size_t) ((0.2 + 0.3 * q) * (double) (v.size() - 1))];
        }
        std::vector<float> d; for (int t = 5; t < T; ++t) if (all[(size_t) t - 5] > gate + 8) d.push_back (all[(size_t) t] - all[(size_t) t - 5]);
        std::sort (d.begin(), d.end()); if (d.size() > 10) for (int q = 0; q < 4; ++q) F.fall[(size_t) q] = d[(size_t) ((0.05 + 0.15 * q) * (double) (d.size() - 1))];
        return F;
    }

    static float at (std::vector<float>& sorted, double q) { return sorted[(size_t) (q * (double) (sorted.size() - 1))]; }

    // Hur mycket som skiljer EFTER att klangfärgen rättats, och oberoende av volym över tid.
    // I ren ton dör diskanten före basen. Med dist hänger övertonerna kvar. Det syns här,
    // och varken EQ eller kompression i mixen kan dölja det.
    // Delar: bas, mellan, diskant (hur banden rör sig), täthet, och hur orimlig EQ som krävs
    static std::array<float, 6> parts (const Features& a, const Features& b)
    {
        const float top = *std::max_element (a.power.begin(), a.power.end());
        std::array<float, bands> floor {}, shift {};
        for (size_t k = 0; k < bands; ++k)
        {
            std::vector<float> v; for (auto& f : a.frames) v.push_back (f[k]);
            std::sort (v.begin(), v.end()); floor[k] = at (v, 0.03); shift[k] = a.power[k] - b.power[k];
        }
        auto relative = [&] (const Features& f, bool own)      // band minus helhet, med referensens bakgrundsbrus på båda
        {
            std::array<std::vector<float>, bands> out;
            for (auto e : f.frames)
            {
                double sum = 0;
                for (size_t k = 0; k < bands; ++k)
                { double p = std::exp (0.2302585 * (e[k] + (own ? 0.f : shift[k]))); if (! own) p += std::exp (0.2302585 * floor[k]); sum += p; e[k] = todb (p); }
                for (size_t k = 0; k < bands; ++k) out[k].push_back (e[k] - todb (sum));
            }
            for (auto& v : out) std::sort (v.begin(), v.end());
            return out;
        };
        auto ra = relative (a, true), rb = relative (b, false);
        std::array<double, 3> lev {}, wl { 1e-6, 1e-6, 1e-6 }; double den = 0, sden = 0, wd = 1e-6;
        for (size_t k = 0; k < bands; ++k)
        {
            const double hz = bandHz ((int) k), c = juce::jlimit (0.0, 1.0, (a.power[k] - top + 55) / 25.0);
            const size_t g = hz < 600 ? 0 : hz < 2200 ? 1 : 2;
            double l = 0, d = 0; for (double q : { .1, .25, .4, .55, .7, .85, .95 }) l += std::abs (at (ra[k], q) - at (rb[k], q)) / 7;
            for (size_t q = 0; q < 3; ++q) { d += std::abs (a.dense[k][q] - b.dense[k][q]) / 3; }
            lev[g] += c * l; wl[g] += c; const double cd = hz > 140 && hz < 2600 ? c : 0; den += cd * d; sden += cd * (b.dense[k][1] - a.dense[k][1]); wd += cd;
        }
        // Skillnaden i klangfärg ska kunna vara ett kabinett. Krävs något helt annat är det fel amp.
        static const auto cabShape = []
        {
            std::array<double, fine> m {};
            for (int t = 0; t < 4; ++t)
            {
                const auto ir = makeCabIR (t, rate); std::vector<float> h (16384, 0.f); std::copy_n (ir.getReadPointer (0), ir.getNumSamples(), h.begin());
                juce::dsp::FFT f (13); f.performFrequencyOnlyForwardTransform (h.data());
                for (int b2 = 0; b2 < fine; ++b2) m[(size_t) b2] += todb ((double) h[(size_t) (fineHz (b2) * 8192 / rate)] * h[(size_t) (fineHz (b2) * 8192 / rate)]) / 4;
            }
            double mean = 0; int n = 0; for (int b2 = 0; b2 < fine; ++b2) if (fineHz (b2) > 100 && fineHz (b2) < 5000) { mean += m[(size_t) b2]; ++n; }
            for (auto& v : m) v -= mean / n; return m;
        }();
        double eq = 0; int n = 0;
        for (int k = 0; k < fine; ++k)
            if (const double hz = fineHz (k); hz > 100 && hz < 7000)
            { const double need = (a.ltas[(size_t) k] - a.mean) - (b.ltas[(size_t) k] - b.mean) - cabShape[(size_t) k]; eq += juce::jmax (0.0, std::abs (need) - 3.0); ++n; }
        return { (float) (lev[0] / wl[0]), (float) (lev[1] / wl[1]), (float) (lev[2] / wl[2]), (float) (den / wd), (float) (sden / wd), (float) (eq / n) };
    }
    static float compare (const Features& a, const Features& b)
    {
        if (std::isnan (a.mean) || std::isnan (b.mean)) return 1e9f;
        const auto p = parts (a, b);
        // Vikterna är inställda på 30 påhittade klipp med känt facit (CloneLab --table).
        return 0.5f * p[0] + 0.1f * p[1] + 0.03f * p[2] + 0.85f * p[3] + 0.3f * p[5];
    }

    // Skillnad i hur volymen rör sig: anslag, sustain och hur jämnt det är
    static float dynamics (const Features& a, const Features& b)
    {
        auto q = [] (const Features& f)
        {
            std::vector<float> v; double m = 0;
            for (auto& e : f.frames) { double p = 0; for (float x : e) p += std::exp (0.2302585 * x); v.push_back (todb (p)); m += p; }
            std::sort (v.begin(), v.end()); const float mean = todb (m / (double) f.frames.size());
            std::array<float, 5> o; int i = 0; for (double x : { .15, .3, .5, .7, .9 }) o[(size_t) i++] = at (v, x) - mean; return o;
        };
        if (std::isnan (a.mean) || std::isnan (b.mean)) return 1e9f;
        const auto x = q (a), y = q (b); float d = 0; for (size_t i = 0; i < 5; ++i) d += std::abs (x[i] - y[i]) / 5;
        for (size_t i = 0; i < 4; ++i) d += 0.15f * std::abs (a.fall[i] - b.fall[i]);
        return d;
    }

private:
    static float todb (double p) { return (float) (10 * std::log10 (p + 1e-12)); }
    static void trim (Audio& x)     // klipp bort tystnad i början och slutet, max 12 sekunder
    {
        float peak = 0; for (float v : x) peak = juce::jmax (peak, std::abs (v));
        if (peak < 1e-3f) { x.clear(); return; }
        size_t a = 0, b = x.size(); while (a < b && std::abs (x[a]) < peak * 0.03f) ++a; while (b > a && std::abs (x[b - 1]) < peak * 0.01f) --b;
        b = juce::jmin (b, a + (size_t) (rate * 12)); x = Audio (x.begin() + (long) a, x.begin() + (long) b);
    }

    // Skillnaden i klangfärg blir en IR, precis som ett kabinett.
    static juce::AudioBuffer<float> makeIR (const Features& want, const Features& have, const juce::AudioBuffer<float>* old)
    {
        const int order = 13, N = 1 << order, len = 2048; juce::dsp::FFT fft (order);
        std::array<float, fine> eq {}; float peak = -200; for (float v : want.ltas) peak = juce::jmax (peak, v);
        for (int b = 0; b < fine; ++b)
        {
            const float limit = old ? 8.f : 30.f;
            const float trust = juce::jlimit (0.f, 1.f, (want.ltas[(size_t) b] - peak + 75) / 15);      // under -75 dB är det bara brus
            eq[(size_t) b] = juce::jlimit (-limit * 1.6f, limit, (want.ltas[(size_t) b] - want.mean) - (have.ltas[(size_t) b] - have.mean));
            if (trust < 1 && b > 0) eq[(size_t) b] = trust * eq[(size_t) b] + (1 - trust) * juce::jmin (eq[(size_t) b], eq[(size_t) b - 1] - (old ? 0.f : 1.5f));
        }
        // Höj inte diskanten mer än mellanregistret. Annars blåses fuzz och brus upp.
        if (! old)
        {
            float top = -99; for (int b = 0; b < fine; ++b) if (fineHz (b) > 1500 && fineHz (b) < 4500) top = juce::jmax (top, eq[(size_t) b]);
            for (int b = 0; b < fine; ++b) if (fineHz (b) >= 4500) eq[(size_t) b] = juce::jmin (eq[(size_t) b], top + 2);
        }
        std::vector<float> oldMag;
        if (old) { oldMag.assign ((size_t) N * 2, 0.f); std::copy_n (old->getReadPointer (0), old->getNumSamples(), oldMag.begin()); fft.performFrequencyOnlyForwardTransform (oldMag.data()); }
        std::vector<juce::dsp::Complex<float>> a ((size_t) N), c ((size_t) N);
        for (int k = 0; k <= N / 2; ++k)
        {
            const double f = juce::jmax (1.0, k * rate / N), p = juce::jlimit (0.0, fine - 1.001, 12 * std::log2 (f / 60)); const int i = (int) p; const float t = (float) (p - i);
            float g = eq[(size_t) i] * (1 - t) + eq[(size_t) i + 1] * t;
            if (! old) { if (f < 60) g -= (float) (24 * std::log2 (60 / f)); if (f > 10000) g -= (float) (36 * std::log2 (f / 10000)); g = juce::jmax (g, -90.f); }
            float lin = g * 0.115129f; if (old) lin += std::log (oldMag[(size_t) k] + 1e-6f);
            a[(size_t) k] = { lin, 0 }; if (k > 0 && k < N / 2) a[(size_t) (N - k)] = { lin, 0 };
        }
        // Minsta möjliga fördröjning (minimum phase), så att anslaget inte smetas ut
        fft.perform (a.data(), c.data(), true);
        for (int i = 1; i < N / 2; ++i) c[(size_t) i] *= 2.f;
        for (int i = N / 2 + 1; i < N; ++i) c[(size_t) i] = 0;
        fft.perform (c.data(), a.data(), false);
        for (auto& z : a) z = std::exp (z);
        fft.perform (a.data(), c.data(), true);
        juce::AudioBuffer<float> ir (1, len); double en = 0;
        for (int i = 0; i < len; ++i) { const float v = c[(size_t) i].real() * (i > len * 3 / 4 ? (float) (len - i) / (len / 4) : 1.f); ir.setSample (0, i, v); en += v * v; }
        ir.applyGain ((float) (0.5 / std::sqrt (en + 1e-20)));
        return ir;
    }

    float input = 0; int semitones = 0;
};
