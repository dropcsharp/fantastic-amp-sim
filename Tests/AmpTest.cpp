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

struct RunResult { float peak, rms; bool finite; double cpu; AudioBuffer<float> audio; };
static RunResult run (AmpProcessor& p, const AudioBuffer<float>& di, double sr, int block)
{
    p.setPlayConfigDetails (2, 2, sr, block);
    p.prepareToPlay (sr, block);
    Thread::sleep (120);        // IR:en laddas i bakgrunden
    MidiBuffer m; AudioBuffer<float> b (2, block);
    for (int i = 0; i < 40; ++i) { b.clear(); p.processBlock (b, m); }
    RunResult r { 0, 0, true, 0, AudioBuffer<float> (1, di.getNumSamples()) };
    r.audio.clear();
    const auto t0 = Time::getMillisecondCounterHiRes();
    for (int pos = 0; pos + block <= di.getNumSamples(); pos += block)
    {
        for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, di, 0, pos, block);
        p.processBlock (b, m);
        r.audio.copyFrom (0, pos, b, 0, 0, block);
    }
    r.cpu = (Time::getMillisecondCounterHiRes() - t0) / (1000.0 * di.getNumSamples() / sr) * 100;
    for (int i = 0; i < di.getNumSamples(); ++i) r.finite &= std::isfinite (r.audio.getSample (0, i));
    r.peak = r.audio.getMagnitude (0, di.getNumSamples()); r.rms = r.audio.getRMSLevel (0, 0, di.getNumSamples());
    return r;
}
static String db (float x) { return String (Decibels::gainToDecibels (x, -120.0f), 1).paddedLeft (' ', 7); }

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    const File wav (File::getCurrentWorkingDirectory().getChildFile (argv[1])), namFile (File::getCurrentWorkingDirectory().getChildFile (argv[2]));
    const char* names[] = { "Piezo", "Clean", "Rhythm", "Lead" };
    auto p = std::make_unique<AmpProcessor>();
    set (*p, "output", 0);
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
            const auto r = e.isEmpty() ? run (*p, di, 48000, 128) : RunResult { 0, 0, false, 0, {} };
            check (e.isEmpty() && r.finite && r.rms > 1e-5f, f.getFileName() + ": " + e);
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
    std::cout << (fails ? "TEST MISSLYCKADES\n" : "ALLA TESTER OK\n");
    p.reset();
    return fails;
}
