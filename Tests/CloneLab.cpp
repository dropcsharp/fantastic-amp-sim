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
        for (auto t : { T { AmpMode::clean, 3, 0, 5, 0, 0, 2 }, T { AmpMode::clean, 2, 5, 6, 9, 1, 2 }, T { AmpMode::clean, 8, 3, 6, 6, 1, 1 }, T { AmpMode::rhythm, 3, 0, 5, 0, 0, 1 }, T { AmpMode::rhythm, 7, 2, 4, 6, 1, 0 }, T { AmpMode::lead, 6, 3, 5, 0, 0, 3 }, T { AmpMode::lead, 6, 3, 5, 8, 1, 3 } })
        {
            Cloner::Candidate k; k.mode = t.m; k.gain = t.g; k.reverbMix = t.rev; k.reverbSize = t.size; k.master = t.master;
            auto ref = c.render (a, k); if (t.rev > 0) ref = Cloner::room (ref, k);
            ref = Cloner::convolve (ref, makeCabIR (t.cab, 48000));
            float e = 0; for (float v : ref) e += v * v; e = std::sqrt (e / (float) ref.size()); for (float& v : ref) v *= 0.12f / e;
            ref = Cloner::mastered (ref, t.master); float lp = 0;
            if (t.noise > 0) for (float& v : ref) { const float w = rnd.nextFloat() - 0.5f; v += 0.004f * (w - lp); lp = w; }      // cymbalbrus
            std::cout << "FACIT "; show (k);
            const auto r = c.run (ref, b, 0, {}); std::cout << "HITTAT"; show (r.best); std::cout << "       EQ-fel " << r.eqErrorDb << " dB\n";
        }
        return 0;
    }
    Array<File> nams; if (argc > 4) nams = File::getCurrentWorkingDirectory().getChildFile (argv[4]).findChildFiles (File::findFiles, false, "*.nam");
    const auto t0 = Time::getMillisecondCounterHiRes();
    auto r = c.run (load (argv[1]), load (argv[2]), 0, nams);
    if (r.error.isNotEmpty()) { std::cout << r.error << "\n"; return 1; }
    for (size_t i = 0; i < 8 && i < r.tried.size(); ++i) show (r.tried[i]);
    for (auto m : { AmpMode::clean, AmpMode::rhythm, AmpMode::lead }) for (auto& k : r.tried) if (k.mode == m) { std::cout << "bast i laget:"; show (k); break; }
    std::cout << "EQ-fel " << r.eqErrorDb << " dB, tid " << (Time::getMillisecondCounterHiRes() - t0) / 1000 << " s\n";
    float p = 0; for (float v : r.preview) p = jmax (p, std::abs (v)); for (float& v : r.preview) v *= 0.7f / p;
    const auto out = File::getCurrentWorkingDirectory().getChildFile (argv[3]);
    saveWav (out, r.preview.data(), (int) r.preview.size()); saveWav (out.getSiblingFile (out.getFileNameWithoutExtension() + "_IR.wav"), r.ir.getReadPointer (0), r.ir.getNumSamples());
}
