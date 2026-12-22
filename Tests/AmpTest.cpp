// Kör ljudmotorn utan ljudkort och kontrollerar att inget är trasigt.
// Användning: AmpTest <gitarr.wav> <modell.nam> [mapp för ljudfiler]
#include "../Source/PluginProcessor.h"
#include <iostream>
using namespace juce;

static int fails = 0;
static void check (bool ok, const String& what) { if (! ok) { ++fails; std::cout << "FAIL  " << what << "\n"; } }

static AudioBuffer<float> readWav (const File& f, double sr)
{
    AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
    AudioBuffer<float> in (1, (int) r->lengthInSamples), out (1, (int) (r->lengthInSamples * sr / r->sampleRate));
    r->read (&in, 0, in.getNumSamples(), 0, true, false);
    out.clear();
    LagrangeInterpolator li; li.process (r->sampleRate / sr, in.getReadPointer (0), out.getWritePointer (0), out.getNumSamples() - 8);
    return out;
}
static void set (AmpProcessor& p, const char* id, float v) { auto* q = p.params.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); }

struct RunResult { float peak, rms; bool finite; double cpu; AudioBuffer<float> audio, right; };
static RunResult run (AmpProcessor& p, const AudioBuffer<float>& di, double sr, int block)
{
    p.setPlayConfigDetails (2, 2, sr, block);
    p.prepareToPlay (sr, block);
    Thread::sleep (120);        // IR:en laddas i bakgrunden
    MidiBuffer m; AudioBuffer<float> b (2, block);
    for (int i = 0; i < 40; ++i) { b.clear(); p.processBlock (b, m); }
    RunResult r { 0, 0, true, 0, AudioBuffer<float> (1, di.getNumSamples()), AudioBuffer<float> (1, di.getNumSamples()) };
    r.audio.clear(); r.right.clear();
    const auto t0 = Time::getMillisecondCounterHiRes();
    for (int pos = 0; pos + block <= di.getNumSamples(); pos += block)
    {
        for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, di, 0, pos, block);
        p.processBlock (b, m);
        r.audio.copyFrom (0, pos, b, 0, 0, block); r.right.copyFrom (0, pos, b, 1, 0, block);
    }
    r.cpu = (Time::getMillisecondCounterHiRes() - t0) / (1000.0 * di.getNumSamples() / sr) * 100;
    for (int i = 0; i < di.getNumSamples(); ++i) r.finite &= std::isfinite (r.audio.getSample (0, i));
    r.peak = r.audio.getMagnitude (0, di.getNumSamples()); r.rms = r.audio.getRMSLevel (0, 0, di.getNumSamples());
    return r;
}
static String db (float x) { return String (Decibels::gainToDecibels (x, -120.0f), 1).paddedLeft (' ', 7); }

// Ett påhittat riff med simulerade strängar, för att testa kloningen utan någons musik.
static File fakeRiff (int seed, bool throughAmp)
{
    Random rnd (seed); const int sr = 48000, n = sr * 7; Cloner::Audio x ((size_t) n, 0.0f);
    const double notes[] = { 110, 164.8, 220, 146.8, 196, 246.9, 98, 293.7, 130.8, 220, 329.6, 110 };
    for (int k = 0; k < 14; ++k)
    {
        const int len = (int) (sr / notes[k % 12]); std::vector<float> s ((size_t) len); float lp = 0;
        for (auto& v : s) { lp += (0.35f + 0.1f * (float) seed) * (rnd.nextFloat() - 0.5f - lp); v = lp; }
        const int at = k * sr / 2 + rnd.nextInt (900);
        for (int i = 0; i + at < n && i < sr; ++i) { auto& a = s[(size_t) (i % len)]; x[(size_t) (i + at)] += a * 0.6f; a = 0.498f * (a + s[(size_t) ((i + 1) % len)]); }
    }
    if (throughAmp) { Cloner c; Cloner::Candidate k; k.mode = AmpMode::rhythm; k.gain = 7; x = Cloner::convolve (c.render (x, k), makeCabIR (1, sr)); }
    const auto f = File::createTempFile (".wav"); WavAudioFormat wf; const float* ch[] = { x.data() };
    std::unique_ptr<AudioFormatWriter> w (wf.createWriterFor (new FileOutputStream (f), sr, 1, 24, {}, 0)); w->writeFromFloatArrays (ch, 1, n);
    return f;
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    const File wav (File::getCurrentWorkingDirectory().getChildFile (argv[1])), namFile (File::getCurrentWorkingDirectory().getChildFile (argv[2]));
    const char* names[] = { "Piezo", "Clean", "Rhythm", "Lead" };
    auto p = std::make_unique<AmpProcessor>();
    set (*p, "output", 0); set (*p, "gate", 0);
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        auto di = readWav (wav, sr);
        di.applyGain (0.35f / di.getMagnitude (0, di.getNumSamples()));
        for (int block : { 32, 128, 512 })
            for (int mode = 0; mode < 4; ++mode)
                for (float gain : { 0.0f, 5.0f, 10.0f })
                {
                    if (block != 128 && gain != 5.0f) continue;
                    set (*p, "mode", (float) mode); set (*p, "gain", gain);
                    auto r = run (*p, di, sr, block);
                    check (r.finite && r.peak <= 1.0f && r.rms > 0.001f, String (names[mode]) + " sr " + String (sr) + " block " + String (block));
                    if (sr == 48000 && (block == 128 || gain == 5))
                        std::cout << String (names[mode]).paddedRight (' ', 7) << " gain " << String (gain, 0).paddedLeft (' ', 2) << " block " << String (block).paddedLeft (' ', 3)
                                  << "  rms" << db (r.rms) << "  peak" << db (r.peak) << "  cpu " << String (r.cpu, 1) << "%\n";
                    if (sr == 48000 && block == 128 && argc > 3)
                    {
                        File f (File (File::getCurrentWorkingDirectory().getChildFile (argv[3])).getChildFile (String (names[mode]) + "_" + String (gain, 0) + ".wav"));
                        f.deleteFile(); WavAudioFormat wf;
                        std::unique_ptr<AudioFormatWriter> w (wf.createWriterFor (new FileOutputStream (f), sr, 1, 24, {}, 0));
                        if (w) w->writeFromAudioSampleBuffer (r.audio, 0, r.audio.getNumSamples());
                    }
                }
    }
    // Ljudkortet kan byta samplingsfrekvens och buffert medan appen är igång (till exempel DirectSound till ASIO).
    // Samma förstärkare ska då fortsätta låta, även med ovanliga buffertar.
    for (float mode : { 1.0f, 3.0f })
    {
        set (*p, "mode", mode); set (*p, "gain", 5);
        for (double sr : { 48000.0, 44100.0, 192000.0, 88200.0, 176400.0, 48000.0 })
        {
            auto di = readWav (wav, sr); di.setSize (1, jmin (di.getNumSamples(), (int) sr * 2), true);
            di.applyGain (0.35f / di.getMagnitude (0, di.getNumSamples()));
            for (int block : { 480, 16, 48, 144, 441, 1024, 2048 })
            {
                auto r = run (*p, di, sr, block);
                if (sr == 192000 || ! r.finite || r.rms < 0.003f) std::cout << "Byte till sr " << sr << " block " << block << " rms" << db (r.rms) << " cpu " << String (r.cpu, 0) << "%\n";
                check (r.finite && r.rms > 0.003f, "byte av ljudkort sr " + String (sr) + " block " + String (block));
            }
        }
    }
    // NAM-förstärkare i flera hastigheter
    set (*p, "mode", 2); set (*p, "gain", 5);
    const auto err = p->loadNam (namFile);
    check (err.isEmpty(), "ladda NAM: " + err);
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        auto di = readWav (wav, sr);
        di.applyGain (0.35f / di.getMagnitude (0, di.getNumSamples()));
        for (int block : { 32, 128, 512 })
        {
            auto r = run (*p, di, sr, block);
            check (r.finite && r.rms > 0.001f && r.peak <= 1, "NAM sr " + String (sr));
            std::cout << "NAM sr " << sr << " block " << block << " rms" << db (r.rms) << " peak" << db (r.peak) << " cpu " << String (r.cpu, 1) << "%  latency " << p->getLatencySamples() << "\n";
        }
    }
    // Alla sorters .nam-filer ska gå att ladda och ge ljud (även nya A2-formatet)
    {
        const auto di = readWav (wav, 48000);
        for (const auto& f : namFile.getParentDirectory().findChildFiles (File::findFiles, false, "*.nam"))
        {
            const auto e = p->loadNam (f);
            const auto r = e.isEmpty() ? run (*p, di, 48000, 128) : RunResult { 0, 0, false, 0, {}, {} };
            check (e.isEmpty() && r.finite && r.rms > 1e-5f, f.getFileName() + ": " + e);
            check (r.rms > 0.04f && r.peak <= 1.0f, f.getFileName() + " ar for svag");
            std::cout << "Laddar " << f.getFileName().paddedRight (' ', 30) << " rms" << db (r.rms) << " cpu " << String (r.cpu, 1) << "%\n";
        }
        p->loadNam (namFile);
    }
    // Trasiga filer ska ge fel, inte krasch
    auto bad = File::createTempFile (".nam"); bad.replaceWithText ("{ not json");
    check (p->loadNam (bad).isNotEmpty(), "trasig nam");
    check (p->loadCabIR (bad).isNotEmpty(), "trasig ir");
    check (p->loadCabIR (File ("/finns/inte.wav")).isNotEmpty(), "saknad ir");

    // Egen IR: en ensam puls ska släppa igenom ljudet utan att färga det
    {
        TemporaryFile tf (".wav");
        AudioBuffer<float> ir (1, 256); ir.clear(); ir.setSample (0, 0, 1);
        { WavAudioFormat wf; std::unique_ptr<AudioFormatWriter> w (wf.createWriterFor (new FileOutputStream (tf.getFile()), 48000, 1, 24, {}, 0)); w->writeFromAudioSampleBuffer (ir, 0, 256); }
        check (p->loadCabIR (tf.getFile()).isEmpty(), "egen ir");
        set (*p, "source", 0); set (*p, "mode", 1);
        auto di = readWav (wav, 48000);
        const auto a = run (*p, di, 48000, 128);
        set (*p, "cab", AmpProcessor::noCab);
        const auto b = run (*p, di, 48000, 128);
        double ab = 0, aa = 0, bb = 0;
        for (int i = 0; i < di.getNumSamples(); ++i) { double x = a.audio.getSample (0, i), y = b.audio.getSample (0, i); ab += x * y; aa += x * x; bb += y * y; }
        std::cout << "Puls-IR mot utan kabinett: likhet " << ab / std::sqrt (aa * bb) << "  niva " << 10 * std::log10 (aa / bb) << " dB\n";
        check (ab / std::sqrt (aa * bb) > 0.999, "egen ir farger ljudet");

        // Spara och ladda tillbaka allt
        set (*p, "cab", AmpProcessor::customCab); set (*p, "treble", 7.3f);
        MemoryBlock mb; p->getStateInformation (mb);
        AmpProcessor q; q.setStateInformation (mb.getData(), (int) mb.getSize());
        check (std::abs (q.params.getRawParameterValue ("treble")->load() - 7.3f) < 0.02f, "spara treble");
        check (q.fileName ("nam") == namFile.getFileNameWithoutExtension(), "spara nam");
        check (*q.params.getRawParameterValue ("source") < 0.5f, "spara source");
        check ((int) *q.params.getRawParameterValue ("cab") == AmpProcessor::customCab, "spara cab");
    }
    // Input-väljaren: gitarr bara i uttag 2
    {
        AudioBuffer<float> b (2, 128); MidiBuffer m;
        for (int ch = 0; ch < 2; ++ch)
        {
            set (*p, "channel", (float) ch); float peak = 0;
            p->prepareToPlay (48000, 128); Thread::sleep (100);
            for (int k = 0; k < 60; ++k) { b.clear(); for (int i = 0; i < 128; ++i) b.setSample (1, i, 0.2f * std::sin ((k * 128 + i) * 0.05f)); p->processBlock (b, m); peak = jmax (peak, b.getMagnitude (0, 128)); }
            check (ch == 0 ? peak < 1e-3f : peak > 0.01f, "input " + String (ch + 1) + " " + String (peak));
        }
    }
    // Stämapparat: kända toner, från låg A till hög e
    for (double sr : { 44100.0, 48000.0, 96000.0 })
        for (double hz : { 55.0, 61.74, 82.41, 110.0, 146.83, 196.0, 246.94, 329.63, 659.26, 85.0 })
        {
            Tuner t; t.prepare (sr);
            std::vector<float> s ((size_t) sr);
            for (size_t i = 0; i < s.size(); ++i) { const double w = MathConstants<double>::twoPi * hz * (double) i / sr; s[i] = (float) (0.02 * std::sin (w) + 0.03 * std::sin (2 * w + 1) + 0.015 * std::sin (3 * w + 2)); }
            t.push (s.data(), (int) s.size());
            const auto r = t.analyse(); const double err = r.valid ? 1200 * std::log2 (r.hz / hz) : 999;
            check (std::abs (err) < 1.5, "stamapparat " + String (hz) + " Hz fel " + String (err, 2) + " cent");
        }
    // Transponering: rätt tonhöjd, rent, och snabbt anslag
    for (int st : { -12, -7, -5, -2, -1, 1, 2, 5, 12 })
    {
        const double sr = 48000, hz = 110; Transposer t; t.prepare (sr);
        std::vector<float> s ((size_t) sr * 3, 0.0f);
        for (size_t i = 9600; i < s.size(); ++i) { const double u = (double) (i - 9600) / sr, w = MathConstants<double>::twoPi * hz * u; s[i] = (float) (0.2 * std::exp (-u) * (std::sin (w) + 0.5 * std::sin (1.5 * w) + 0.4 * std::sin (2 * w) + 0.2 * std::sin (3 * w))); }
        const auto t0 = Time::getMillisecondCounterHiRes(); double worst = 0;
        for (size_t i = 0; i < s.size(); i += 128) { const auto a = Time::getMillisecondCounterHiRes(); t.process (s.data() + i, (int) jmin ((size_t) 128, s.size() - i), st); worst = jmax (worst, Time::getMillisecondCounterHiRes() - a); }
        const double cpu = (Time::getMillisecondCounterHiRes() - t0) / 30;
        size_t first = 9600; while (first < s.size() && std::abs (s[first]) < 0.02f) ++first;
        // hur stor del av energin ligger på de rätta tonerna?
        dsp::FFT fft (16); std::vector<float> f (131072, 0.0f); double good = 0, all = 0;
        for (int i = 0; i < 65536; ++i) f[(size_t) i] = s[(size_t) i + 40000] * (0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * (float) i / 65536));
        fft.performFrequencyOnlyForwardTransform (f.data());
        for (int k = 20; k < 32768; ++k)
        { const double e = (double) f[(size_t) k] * f[(size_t) k], fr = k * sr / 65536 / (hz * std::pow (2.0, st / 12.0)); all += e;
          for (double h : { 1.0, 1.5, 2.0, 3.0 }) if (std::abs (1200 * std::log2 (fr / h)) < 35) { good += e; break; } }
        const double ms = (double) (first - 9600) / sr * 1000;
        std::cout << "Transponera " << String (st).paddedLeft (' ', 3) << ": ratt ton " << String (100 * good / all, 1) << "%  anslag " << String (ms, 1) << " ms  cpu " << String (cpu, 2) << "%  varsta block " << String (worst, 2) << " ms\n";
        check (good / all > 0.9 && ms < 35, "transponering " + String (st));
    }
    // Ackord nedåt: varje ton ska ligga still i styrka, både direkt efter anslaget och när den klingar.
    for (int st : { -1, -2, -5, -7, -12 })
    {
        const double sr = 48000, tones[] = { 110.0, 164.9, 207.4, 277.3 }; Transposer t; t.prepare (sr);
        std::vector<float> s ((size_t) sr * 2, 0.0f);
        for (size_t i = 9600; i < s.size(); ++i) for (double f : tones) s[i] += (float) (0.08 * std::sin (MathConstants<double>::twoPi * f * (double) (i - 9600) / sr));
        for (size_t i = 0; i < s.size(); i += 64) t.process (s.data() + i, 64, st);
        double wobble[2] = {};
        for (int part = 0; part < 2; ++part)
            for (double f : tones)
            {
                double lo = 1e9, hi = 0; const int w = 6000;
                for (int at = 9600 + (part == 0 ? 1500 : 24000); at < 9600 + (part == 0 ? 14400 - w : 60000); at += 480)
                {
                    std::complex<double> z;
                    for (int i = 0; i < w; ++i) z += (double) s[(size_t) (at + i)] * (0.5 - 0.5 * std::cos (MathConstants<double>::twoPi * i / w)) * std::polar (1.0, -MathConstants<double>::twoPi * f * std::pow (2.0, st / 12.0) * i / sr);
                    lo = jmin (lo, std::abs (z)); hi = jmax (hi, std::abs (z));
                }
                wobble[part] = jmax (wobble[part], 20 * std::log10 (hi / lo));
            }
        std::cout << "Ackord " << st << ": vobbel vid anslaget " << String (wobble[0], 2) << " dB, klingande " << String (wobble[1], 2) << " dB\n";
        check (wobble[0] < 1.5 && wobble[1] < 2.0, "vobbel i ackord " + String (st));
    }
    // Noise gate: brus bort, toner kvar
    {
        Random rnd (1); NoiseGate g; g.prepare (48000); std::vector<float> s (96000);
        for (size_t i = 0; i < s.size(); ++i) s[i] = 0.0002f * (rnd.nextFloat() - 0.5f) + (i > 24000 && i < 48000 ? 0.05f * std::sin ((float) i * 0.02f) : 0.0f);
        const auto in = s; g.process (s.data(), (int) s.size(), 3.0f);
        auto rms = [] (const std::vector<float>& v, size_t a, size_t b) { double e = 0; for (auto i = a; i < b; ++i) e += v[i] * v[i]; return std::sqrt (e / (double) (b - a)); };
        check (rms (s, 80000, 96000) < 0.01 * rms (in, 80000, 96000), "gate stanger");
        check (rms (s, 24500, 47000) > 0.99 * rms (in, 24500, 47000), "gate slapper igenom");
    }
    // Pedaler: var och en ska märkas, vara stabil och inte knäppa på och av
    p = std::make_unique<AmpProcessor>();
    {
        const double sr = 48000; auto di = readWav (wav, sr); di.applyGain (0.35f / di.getMagnitude (0, di.getNumSamples()));
        set (*p, "mode", 1); set (*p, "gate", 0);
        const auto ref = run (*p, di, sr, 128);
        const char* ids[] = { "comp_on", "wah_on", "drv_on", "bst_on", "dbl_on", "cho_on", "dly_on", "rev_on" };
        for (auto* id : ids)
        {
            set (*p, id, 1);
            const auto r = run (*p, di, sr, 128); set (*p, id, 0);
            double e = 0, d = 0, w = 0, a = 0;
            for (int i = 0; i < di.getNumSamples(); ++i) { const double x = ref.audio.getSample (0, i), y = r.audio.getSample (0, i), z = r.right.getSample (0, i); e += x * x; d += (x - y) * (x - y); w += (y - z) * (y - z); a += y * y; }
            std::cout << "Pedal " << String (id).paddedRight (' ', 8) << " rms" << db (r.rms) << " (utan" << db (ref.rms) << ") peak" << db (r.peak) << "  andring " << String (std::sqrt (d / e), 2) << "  stereo " << String (std::sqrt (w / a), 2) << "  cpu " << String (r.cpu, 1) << "%\n";
            check (r.finite && std::sqrt (d / e) + std::sqrt (w / a) > 0.05, id);
        }
        // Extralägena
        for (auto [on, id, value] : { std::tuple { "wah_on", "wah_mode", 1.0f }, std::tuple { "wah_on", "wah_mode", 2.0f }, std::tuple { "dly_on", "dly_tape", 1.0f }, std::tuple { "dly_on", "dly_ping", 1.0f }, std::tuple { "comp_on", "mst_comp", 8.0f }, std::tuple { "comp_on", "mst_loud", 12.0f } })
        {
            set (*p, on, 1); set (*p, id, value);
            const auto r = run (*p, di, sr, 128); double w = 0, a = 0;
            for (int i = 0; i < di.getNumSamples(); ++i) { const double y = r.audio.getSample (0, i), z = r.right.getSample (0, i); w += (y - z) * (y - z); a += y * y; }
            std::cout << "Lage " << String (id).paddedRight (' ', 9) << value << " rms" << db (r.rms) << " peak" << db (r.peak) << "  stereo " << String (std::sqrt (w / a), 2) << "\n";
            check (r.finite && r.peak <= 1 && r.rms > 0.01f, id); if (String (id) == "dly_ping") check (std::sqrt (w / a) > 0.05, "delay i stereo");
            set (*p, on, 0); set (*p, id, 0);
        }
        for (auto* q : p->getParameters()) if (auto* z = dynamic_cast<RangedAudioParameter*> (q); z->paramID.containsChar ('_')) z->setValueNotifyingHost (1.0f);
        const auto all = run (*p, di, sr, 128);
        std::cout << "Alla pedaler pa max: peak" << db (all.peak) << "  cpu " << String (all.cpu, 1) << "%\n";
        check (all.finite && all.peak <= 1, "alla pedaler pa max");
        // Tystnad efteråt: klingar det ut i stället för att skena?
        AudioBuffer<float> b (2, 128); MidiBuffer m; for (auto* id : ids) set (*p, id, 0); set (*p, "dly_time", 300); set (*p, "dly_fb", 5); set (*p, "rev_size", 5); set (*p, "mst_loud", 0); set (*p, "mst_comp", 0);
        for (int k = 0; k < 48000 * 14 / 128; ++k) { b.clear(); p->processBlock (b, m); }
        check (b.getMagnitude (0, 128) < 1e-3f, "ekot dor ut " + String (b.getMagnitude (0, 128)));
        // Knäpp-test: trampa pedaler medan en mjuk ton ligger på
        p->loadFactoryPreset (0); set (*p, "mode", 0); p->prepareToPlay (sr, 128); double ph = 0; float last = 0, jumpMax = 0;
        for (int k = 0; k < 1500; ++k)
        {
            if (k > 100 && k % 100 == 0) { auto* id = ids[(k / 100) % 8]; set (*p, id, *p->params.getRawParameterValue (id) > 0.5f ? 0.0f : 1.0f); }
            for (int i = 0; i < 128; ++i) { ph += MathConstants<double>::twoPi * 110 / sr; b.setSample (0, i, (float) (0.05 * std::sin (ph))); b.setSample (1, i, 0); }
            p->processBlock (b, m);
            for (int i = 0; i < 128; ++i) { const float y = b.getSample (0, i); if (k > 20) jumpMax = jmax (jumpMax, std::abs (y - last)); last = y; }
        }
        std::cout << "Storsta hopp nar pedaler trampas: " << jumpMax << "\n";
        check (jumpMax < 0.03f, "pedal knapper");
    }
    // BPM-synk: första ekot ska komma exakt på notvärdet, från BPM-rutan och från musikprogrammet
    {
        struct Head : AudioPlayHead { double bpm; Optional<PositionInfo> getPosition() const override { PositionInfo i; i.setBpm (bpm); return i; } } head;
        for (auto [manual, host, note, beats] : { std::tuple { 100.0f, 0.0, 2, 0.5 }, std::tuple { 80.0f, 0.0, 6, 1.5 }, std::tuple { 100.0f, 150.0, 5, 1.0 } })
        {
            AmpProcessor q; q.loadFactoryPreset (0); set (q, "mode", 0); set (q, "bpm", manual); set (q, "dly_on", 1); set (q, "dly_sync", 1); set (q, "dly_mix", 10);
            q.params.getParameter ("dly_time")->setValueNotifyingHost ((float) note / 7);
            head.bpm = host; if (host > 0) q.setPlayHead (&head);
            q.setPlayConfigDetails (2, 2, 48000, 128); q.prepareToPlay (48000, 128); AudioBuffer<float> b (2, 128); MidiBuffer m; std::vector<float> y;
            for (int k = 0; k < 1500; ++k) { b.clear(); if (k == 400) b.setSample (0, 0, 0.5f); q.processBlock (b, m); for (int i = 0; i < 128; ++i) y.push_back (std::abs (b.getSample (0, i))); }
            const double want = 60.0 / (host > 0 ? host : manual) * beats; size_t best = 0; const size_t start = 400 * 128 + 2400; for (size_t i = start; i < y.size(); ++i) if (y[i] > y[best] || best == 0) best = i;
            const double got = (double) (best - 400 * 128) / 48000; std::cout << "BPM-synk: ekot kom efter " << got << " s, ska vara " << want << "\n";
            check (std::abs (got - want) < 0.002, "bpm-synk"); q.setPlayHead (nullptr);
        }
        AmpProcessor q; set (q, "transpose", -2); set (q, "bpm", 90); q.loadFactoryPreset (3);
        check ((int) *q.params.getRawParameterValue ("transpose") == -2 && std::abs (q.params.getRawParameterValue ("bpm")->load() - 90) < 0.1f, "startljud ska inte andra stamning eller tempo");
    }
    // Presets: spara, ändra, ladda tillbaka, och flytta till "en annan dator"
    {
        const String name ("Test Å Ö " + String (Random::getSystemRandom().nextInt (99999)));
        const auto file = AmpProcessor::userFolder ("Presets").getChildFile (name + ".xml");
        const auto amp = File::getSpecialLocation (File::tempDirectory).getChildFile ("fas test amp.nam"); namFile.copyFileTo (amp);
        check (p->loadNam (amp).isEmpty(), "preset nam");
        set (*p, "mode", 3); set (*p, "gain", 8.2f); set (*p, "dly_on", 1); set (*p, "dly_time", 512); set (*p, "transpose", -2);
        check (p->presetChanged(), "andring syns");
        check (p->savePreset (name).isEmpty() && file.existsAsFile() && ! p->presetChanged(), "spara preset");
        amp.deleteFile();       // originalet försvinner, kopian ska användas
        file.replaceWithText (file.loadFileAsString().replace (AmpProcessor::userFolder ("Amps").getFullPathName() + File::getSeparatorString(), "C:\\Users\\bror\\Amps\\"));
        AmpProcessor q;
        const auto e = q.loadUserPreset (name);
        auto get = [&] (const char* id) { return q.params.getRawParameterValue (id)->load(); };
        check (e.isEmpty() && q.fileName ("nam") == "fas test amp", "preset pa annan dator: " + e);
        check (std::abs (get ("gain") - 8.2f) < 0.02f && std::abs (get ("dly_time") - 512) < 2 && get ("dly_on") > 0.5f && (int) get ("mode") == 3 && get ("source") > 0.5f && get ("transpose") == -2, "preset varden");
        check (q.presetName() == name && ! q.presetChanged(), "preset namn");
        for (int i = 0; i < 8; ++i) { q.loadFactoryPreset (i); auto di = readWav (wav, 48000); di.applyGain (0.35f / di.getMagnitude (0, di.getNumSamples())); const auto r = run (q, di, 48000, 128); std::cout << "Preset " << q.presetName().paddedRight (' ', 16) << " rms" << db (r.rms) << " peak" << db (r.peak) << "\n"; check (r.finite && r.rms > 0.01f, "fabrikspreset"); }
        file.deleteFile(); AmpProcessor::userFolder ("Amps").getChildFile ("fas test amp.nam").deleteFile();
    }
    // Kloning genom hela programmet: spela in, klona, och kontrollera att motorn låter som förhandslyssningen
    if (argc > 4)
    {
        const bool made = String (argv[4]) == "riff";
        const File refFile = made ? fakeRiff (1, true) : File::getCurrentWorkingDirectory().getChildFile (argv[4]), diFile = made ? fakeRiff (2, false) : File::getCurrentWorkingDirectory().getChildFile (argv[5]);
        AmpProcessor q; const int B = 128; q.setPlayConfigDetails (2, 2, 48000, B); q.prepareToPlay (48000, B); AudioBuffer<float> b (2, B); MidiBuffer m;
        check (q.clone.loadReference (refFile).isEmpty(), "lasa referens");
        auto di = readWav (diFile, 48000);
        q.clone.startRecording (true);
        for (int pos = 0; pos + B <= di.getNumSamples(); pos += B) { for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, di, 0, pos, B); q.processBlock (b, m); }
        q.clone.stopRecording();
        double e = 0; for (size_t i = 0; i < q.clone.take.size(); ++i) e = jmax (e, (double) std::abs (q.clone.take[i] - di.getSample (0, (int) i)));
        check (e < 1e-6, "inspelningen ar torr och exakt");
        q.startClone(); while (q.clone.isRunning()) Thread::sleep (50);
        check (q.clone.takeFinished() && q.clone.versions.size() >= 2, "flera versioner");
        if (made && ! q.clone.versions.empty()) check (q.clone.versions[0].setting.mode != AmpMode::clean, "distat ljud ska inte bli clean");
        if (argc > 6)      // bild av varje vy
        {
            std::unique_ptr<AudioProcessorEditor> ed (q.createEditor());
            std::function<void (Component&, const String&)> press = [&] (Component& c, const String& t) { if (auto* b = dynamic_cast<TextButton*> (&c); b && b->getButtonText() == t) b->setToggleState (true, sendNotificationSync); for (auto* k : c.getChildren()) press (*k, t); };
            for (String v : { "MASTER", "CLONE", "Tuner" }) { press (*ed, v); File o (File::getCurrentWorkingDirectory().getChildFile ("view_" + v + ".png")); o.deleteFile(); FileOutputStream s (o); PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds()), s); }
        }
        for (int v = 0; v < (int) q.clone.versions.size(); ++v)
        {
            check (q.useVersion (v).isEmpty(), "anvand version"); set (q, "gate", 0);
            const auto r = run (q, di, 48000, B);
            Cloner::Audio x ((size_t) di.getNumSamples()); for (size_t i = 0; i < x.size(); ++i) x[i] = 0.5f * (r.audio.getSample (0, (int) i) + r.right.getSample (0, (int) i));
            const auto f = Cloner::describe (x), g = Cloner::describe (q.clone.versions[(size_t) v].preview), t = Cloner::describe (q.clone.reference);
            auto diff = [] (const Cloner::Features& a, const Cloner::Features& c) { double s = 0; int n = 0; for (int k = 9; k < 76; ++k) { const double d = a.ltas[(size_t) k] - a.mean - c.ltas[(size_t) k] + c.mean; s += d * d; ++n; } return std::sqrt (s / n); };
            const auto& c = q.clone.versions[(size_t) v].setting;
            std::cout << "Klon " << v + 1 << ": " << c.label << " " << c.name() << " gain " << c.gain << " comp " << c.comp << " reverb " << c.reverbMix << " master " << c.master << "  klangfel mot lat " << String (diff (f, t), 2) << " dB, mot forhandslyssning " << String (diff (f, g), 2) << " dB\n";
            check (diff (f, t) < 2.0, "klonen matchar i pluginet");
            if (argc > 6) { File o (File::getCurrentWorkingDirectory().getChildFile (String (argv[6]) + String (v + 1) + String (".wav"))); o.deleteFile(); AudioBuffer<float> st (2, di.getNumSamples()); st.copyFrom (0, 0, r.audio, 0, 0, st.getNumSamples()); st.copyFrom (1, 0, r.right, 0, 0, st.getNumSamples()); st.applyGain (0.13f / jmax (1e-5f, r.rms)); WavAudioFormat wf; std::unique_ptr<AudioFormatWriter> w (wf.createWriterFor (new FileOutputStream (o), 48000, 2, 24, {}, 0)); w->writeFromAudioSampleBuffer (st, 0, st.getNumSamples()); }
        }
    }
    std::cout << (fails ? "TEST MISSLYCKADES\n" : "ALLA TESTER OK\n");
    p.reset();
    return fails;
}
