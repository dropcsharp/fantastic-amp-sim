// Labb för kloningen: CloneLab ref.wav di.wav ut.wav [nam-mapp]   eller   CloneLab --blind ref-di.wav din-di.wav
#include <juce_audio_formats/juce_audio_formats.h>
#include "../Source/Cloner.h"
#include <iostream>
using namespace juce;
static Cloner::Audio load (const String& p)
{
    AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (File::getCurrentWorkingDirectory().getChildFile (p)));
    AudioBuffer<float> b (2, (int) r->lengthInSamples); r->read (&b, 0, b.getNumSamples(), 0, true, true);
    Cloner::Audio x ((size_t) b.getNumSamples()); for (size_t i = 0; i < x.size(); ++i) x[i] = 0.5f * (b.getSample (0, (int) i) + b.getSample (1, (int) i));
    return x;
}
static void saveWav (const File& f, const float* x, int n)
{ f.deleteFile(); WavAudioFormat w; std::unique_ptr<AudioFormatWriter> o (w.createWriterFor (new FileOutputStream (f), 48000, 1, 24, {}, 0)); const float* c[] = { x }; o->writeFromFloatArrays (c, 1, n); }
static void show (const Cloner::Candidate& c) { std::cout << "   " << c.name() << " gain " << c.gain << " comp " << c.comp << " reverb " << c.reverbMix << "/" << c.reverbSize << " master " << c.master << "  fel " << String (c.loss, 3) << "\n"; }
int main (int argc, char** argv)
{
    Cloner c;
    if (String (argv[1]) == "--blind")
    {
        const auto a = load (argv[2]), b = load (argv[3]);
        struct T { AmpMode m; float g, rev, size, master, noise; int cab; };
        Random rnd (3);
        for (auto t : { T { AmpMode::clean, 2, 5, 6, 9, 1, 2 }, T { AmpMode::clean, 8, 3, 6, 6, 1, 1 }, T { AmpMode::rhythm, 7, 2, 4, 6, 1, 0 }, T { AmpMode::lead, 6, 3, 5, 8, 1, 3 } })
        {
            Cloner::Candidate k; k.mode = t.m; k.gain = t.g; k.reverbMix = t.rev; k.reverbSize = t.size; k.master = t.master;
            auto ref = c.render (a, k); if (t.rev > 0) ref = Cloner::room (ref, k);
            ref = Cloner::convolve (ref, makeCabIR (t.cab, 48000));
            float e = 0; for (float v : ref) e += v * v; e = std::sqrt (e / (float) ref.size()); for (float& v : ref) v *= 0.12f / e;
            ref = Cloner::mastered (ref, t.master); float lp = 0;
            if (t.noise > 0) for (float& v : ref) { const float w = rnd.nextFloat() - 0.5f; v += 0.004f * (w - lp); lp = w; }      // cymbalbrus
            std::cout << "FACIT "; show (k);
            const auto r = c.run (ref, b, 0, 0, {}); std::cout << "HITTAT"; show (r.best); std::cout << "       EQ-fel " << r.eqErrorDb << " dB\n";
        }
        return 0;
    }
    if (String (argv[1]) == "--table")     // --table riktig-ref strat split : mätvärden för alla kombinationer, att ställa in vikterna efter
    {
        struct Cand { Cloner::Candidate c; Cloner::Features f; };
        const Cloner::Audio di[2] = { load (argv[3]), load (argv[4]) };
        std::vector<Cand> cands[2];
        for (int d = 0; d < 2; ++d) for (auto m : { AmpMode::clean, AmpMode::rhythm, AmpMode::lead }) for (float gn : { 1.f, 3.f, 5.f, 7.f, 9.f }) for (float cp : { 0.f, 6.f })
        {
            Cloner::Candidate k; k.mode = m; k.gain = gn; k.comp = cp; const auto dry = c.render (di[d], k);
            for (float mix : { 0.f, 2.f, 5.f, 9.f }) for (float size : { 3.f, 7.f }) { if (mix <= 0 && size > 3) continue; k.reverbMix = mix; k.reverbSize = size; cands[d].push_back ({ k, Cloner::describe (mix > 0 ? Cloner::room (dry, k) : dry) }); }
        }
        auto dump = [&] (const String& name, const Cloner::Candidate& t, const Cloner::Audio& ref, int d)
        {
            const auto a = Cloner::describe (ref);
            for (auto& k : cands[d]) { std::cout << name << "," << (int) t.mode << "," << t.gain << "," << (int) k.c.mode << "," << k.c.gain << "," << k.c.reverbMix << "," << k.c.reverbSize + 100 * (k.c.comp > 0); for (float v : Cloner::parts (a, k.f)) std::cout << "," << v; std::cout << "," << Cloner::dynamics (a, k.f); std::cout << "\n"; }
        };
        for (int d = 0; d < 2; ++d) { Cloner::Candidate t; t.mode = AmpMode::clean; t.gain = 8.5f; dump ("REAL" + String (d), t, load (argv[2]), d); }
        Random rnd (11);
        for (int i = 0; i < 30; ++i)
        {
            Cloner::Candidate t; t.mode = (AmpMode) (1 + i % 3); t.gain = rnd.nextFloat() * 9 + 0.5f; t.reverbMix = rnd.nextBool() ? rnd.nextFloat() * 10 : 0; t.comp = rnd.nextInt (3) == 0 ? 6.f : 0.f; t.reverbSize = 3 + rnd.nextFloat() * 4; t.master = rnd.nextBool() ? rnd.nextFloat() * 9 : 0;
            const int d = (i / 3) % 2; auto x = c.render (di[1 - d], t); if (t.reverbMix > 0) x = Cloner::room (x, t);
            x = Cloner::convolve (x, makeCabIR (rnd.nextInt (4), 48000)); float e = 0; for (float v : x) e += v * v; e = std::sqrt (e / (float) x.size()); for (float& v : x) v *= 0.12f / e;
            x = Cloner::mastered (x, t.master);
            if (rnd.nextBool()) { float lp = 0; const float amt = 0.001f + 0.006f * rnd.nextFloat(); for (float& v : x) { const float w = rnd.nextFloat() - 0.5f; v += amt * (w - lp); lp = w; } }
            dump ("S" + String (i), t, x, d);
        }
        return 0;
    }
    if (String (argv[1]) == "--wet")       // --wet in.wav läge gain ir.wav ut.wav : ampen + IR, för att träna en NAM-fil
    {
        Cloner::Candidate k; k.mode = (AmpMode) String (argv[3]).getIntValue(); k.gain = String (argv[4]).getFloatValue();
        const auto h = load (argv[5]); AudioBuffer<float> ir (1, (int) h.size()); ir.copyFrom (0, 0, h.data(), (int) h.size());
        const auto y = Cloner::convolve (c.render (load (argv[2]), k), ir);
        saveWav (File::getCurrentWorkingDirectory().getChildFile (argv[6]), y.data(), (int) y.size()); return 0;
    }
    Array<File> nams; if (argc > 4) nams = File::getCurrentWorkingDirectory().getChildFile (argv[4]).findChildFiles (File::findFiles, false, "*.nam");
    const auto t0 = Time::getMillisecondCounterHiRes();
    auto r = c.run (load (argv[1]), load (argv[2]), 0, 0, nams);
    if (r.error.isNotEmpty()) { std::cout << r.error << "\n"; return 1; }
    for (size_t i = 0; i < 8 && i < r.tried.size(); ++i) show (r.tried[i]);
    for (auto& v : r.versions) { std::cout << v.setting.label << ":"; show (v.setting); }
    std::cout << "EQ-fel " << r.eqErrorDb << " dB, tid " << (Time::getMillisecondCounterHiRes() - t0) / 1000 << " s\n";
    float p = 0; for (float v : r.preview) p = jmax (p, std::abs (v)); for (float& v : r.preview) v *= 0.7f / p;
    const auto out = File::getCurrentWorkingDirectory().getChildFile (argv[3]);
    saveWav (out, r.preview.data(), (int) r.preview.size()); saveWav (out.getSiblingFile (out.getFileNameWithoutExtension() + "_IR.wav"), r.ir.getReadPointer (0), r.ir.getNumSamples());
}
