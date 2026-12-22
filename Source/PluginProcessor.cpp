#include "PluginProcessor.h"
#include "PluginEditor.h"

using APVTS = juce::AudioProcessorValueTreeState;

static APVTS::ParameterLayout makeParams()
{
    using F = juce::AudioParameterFloat;
    using C = juce::AudioParameterChoice;
    auto id = [] (const char* s) { return juce::ParameterID (s, 1); };
    auto knob = [&] (const char* i, const char* name) { return std::make_unique<F> (id (i), name, juce::NormalisableRange<float> (0, 10, 0.01f), 5.0f); };
    APVTS::ParameterLayout l;
    l.add (std::make_unique<C> (id ("mode"), "Amp", juce::StringArray { "Piezo", "Clean", "Rhythm", "Lead" }, 2));
    l.add (knob ("gain", "Gain"), knob ("bass", "Bass"), knob ("mid", "Mid"), knob ("treble", "Treble"), knob ("presence", "Presence"));
    l.add (std::make_unique<F> (id ("input"), "Input", juce::NormalisableRange<float> (-24, 24, 0.1f), 0.0f));
    l.add (std::make_unique<F> (id ("output"), "Output", juce::NormalisableRange<float> (-40, 12, 0.1f), 0.0f));
    l.add (std::make_unique<C> (id ("channel"), "Guitar input", juce::StringArray { "Input 1", "Input 2", "Input 1+2" }, 0));
    l.add (std::make_unique<C> (id ("cab"), "Cab", juce::StringArray { "4x12 Modern", "4x12 Vintage", "2x12 Combo", "1x12 Small", "Custom IR", "No cab" }, 0));
    l.add (std::make_unique<C> (id ("source"), "Amp source", juce::StringArray { "Built-in", "NAM file" }, 0));
    l.add (std::make_unique<F> (id ("gate"), "Gate", juce::NormalisableRange<float> (0, 10, 0.01f), 3.0f));
    l.add (std::make_unique<juce::AudioParameterInt> (id ("transpose"), "Transpose", -12, 12, 0));
    return l;
}

static const char* const reloadIds[] = { "cab", "source", "mode" };

AmpProcessor::AmpProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo()).withOutput ("Output", juce::AudioChannelSet::stereo())),
      params (*this, nullptr, "FantasticAmpSim", makeParams())
{
    auto p = [this] (const char* id) { return params.getRawParameterValue (id); };
    mode = p ("mode"); gain = p ("gain"); bass = p ("bass"); mid = p ("mid"); treble = p ("treble"); presence = p ("presence");
    input = p ("input"); output = p ("output"); channel = p ("channel"); cab = p ("cab"); source = p ("source"); gate = p ("gate"); transpose = p ("transpose");
    for (auto* id : reloadIds) params.addParameterListener (id, this);
}

AmpProcessor::~AmpProcessor()
{
    for (auto* id : reloadIds) params.removeParameterListener (id, this);
    cancelPendingUpdate();
}

bool AmpProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    const auto m = juce::AudioChannelSet::mono(), s = juce::AudioChannelSet::stereo();
    return (in == m || in == s) && (out == m || out == s) && ! (in == s && out == m);
}

void AmpProcessor::prepareToPlay (double sampleRate, int maxBlock)
{
    mono.setSize (1, juce::jmax (16, maxBlock));
    engine.prepare (sampleRate, maxBlock);
    tuner.prepare (sampleRate);
    loadedCab = -1;
    refresh();
}

void AmpProcessor::processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buf.getNumSamples(), ins = getTotalNumInputChannels();

    AmpSettings s;
    s.mode = (AmpMode) (int) mode->load();
    s.gain = *gain; s.bass = *bass; s.mid = *mid; s.treble = *treble; s.presence = *presence;
    s.inputDb = *input; s.outputDb = *output;
    s.cabOn = (int) cab->load() != noCab;
    s.useNam = *source > 0.5f;
    s.gate = *gate;
    s.transpose = juce::roundToInt (transpose->load());

    for (int pos = 0; pos < total; pos += mono.getNumSamples())
    {
        const int n = juce::jmin (mono.getNumSamples(), total - pos);
        // Plocka ut gitarren från rätt uttag på ljudkortet.
        const int ch = (int) channel->load();
        if (ins > 1 && ch == 2)
        {
            mono.copyFrom (0, 0, buf, 0, pos, n);
            mono.addFrom (0, 0, buf, 1, pos, n);
        }
        else mono.copyFrom (0, 0, buf, ins > 1 ? juce::jmin (ch, 1) : 0, pos, n);

        inPeak = juce::jmax (inPeak.load(), mono.getMagnitude (0, 0, n));
        tuner.push (mono.getReadPointer (0), n);
        engine.process (mono.getWritePointer (0), n, s);
        const float target = tunerOn ? 0.0f : 1.0f;
        mono.applyGainRamp (0, 0, n, mute, target);
        mute = target;
        outPeak = juce::jmax (outPeak.load(), mono.getMagnitude (0, 0, n));
        for (int c = 0; c < buf.getNumChannels(); ++c) buf.copyFrom (c, pos, mono, 0, 0, n);
    }
}

// ---------------------------------------------------------------- filer
juce::File AmpProcessor::userFolder (const juce::String& sub)
{
    auto f = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Dropcsharp Amp Sim").getChildFile (sub);
    f.createDirectory();
    return f;
}

juce::String AmpProcessor::checkIR (const juce::File& f) const
{
    if (! f.existsAsFile()) return "File not found: " + f.getFileName();
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr || r->lengthInSamples < 1) return "Can't read this file. Use a .wav IR.";
    if (r->lengthInSamples > r->sampleRate * 10) return "That's a recording, not an IR (over 10 seconds).";
    return {};
}

juce::String AmpProcessor::loadCabIR (const juce::File& f)
{
    if (auto e = checkIR (f); e.isNotEmpty()) return e;
    params.state.setProperty ("cabIR", f.getFullPathName(), nullptr);
    loadedCab = -1;
    auto* p = params.getParameter ("cab");
    p->setValueNotifyingHost (p->convertTo0to1 ((float) customCab));
    refresh();
    return {};
}

juce::String AmpProcessor::loadAcousticIR (const juce::File& f)
{
    if (auto e = checkIR (f); e.isNotEmpty()) return e;
    params.state.setProperty ("acousticIR", f.getFullPathName(), nullptr);
    using C = juce::dsp::Convolution;
    engine.acoustic.loadImpulseResponse (f, C::Stereo::no, C::Trim::yes, 0, C::Normalise::yes);
    engine.acousticLoaded = true;
    return {};
}

juce::String AmpProcessor::loadNam (const juce::File& f)
{
    if (! f.existsAsFile()) return "File not found: " + f.getFileName();
    if (auto e = engine.nam.load (f); e.isNotEmpty()) return "Can't load this amp: " + e;
    params.state.setProperty ("nam", f.getFullPathName(), nullptr);
    auto* p = params.getParameter ("source");
    p->setValueNotifyingHost (1.0f);
    refresh();
    return {};
}

juce::String AmpProcessor::fileName (const char* key) const
{
    const auto path = params.state.getProperty (key).toString();
    return path.isEmpty() ? juce::String() : juce::File (path).getFileNameWithoutExtension();
}

void AmpProcessor::refresh()
{
    using C = juce::dsp::Convolution;
    const int want = (int) cab->load();
    if (want != loadedCab && want != noCab)
    {
        const juce::File custom (want == customCab ? params.state.getProperty ("cabIR").toString() : juce::String());
        if (want == customCab && custom.existsAsFile())
            engine.cab.loadImpulseResponse (custom, C::Stereo::no, C::Trim::yes, 0, C::Normalise::yes);
        else
        {
            const double r = getSampleRate() > 0 ? getSampleRate() : 48000.0;
            engine.cab.loadImpulseResponse (makeCabIR (want == customCab ? 0 : want, r), r, C::Stereo::no, C::Trim::no, C::Normalise::yes);
        }
        loadedCab = want;
    }
    const bool piezo = (int) mode->load() == 0, nam = *source > 0.5f && engine.nam.isLoaded();
    setLatencySamples (piezo ? 0 : nam ? engine.nam.latencySamples() : engine.latencySamples());
}

// ---------------------------------------------------------------- kom ihåg allt till nästa gång
void AmpProcessor::getStateInformation (juce::MemoryBlock& d)
{
    if (auto xml = params.copyState().createXml()) copyXmlToBinary (*xml, d);
}

void AmpProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (params.state.getType())) return;
    params.replaceState (juce::ValueTree::fromXml (*xml));
    const float wantedSource = *source;
    if (auto p = params.state.getProperty ("acousticIR").toString(); p.isNotEmpty()) loadAcousticIR (p);
    if (auto p = params.state.getProperty ("nam").toString(); p.isNotEmpty())
    {
        loadNam (p);
        params.getParameter ("source")->setValueNotifyingHost (wantedSource);
    }
    loadedCab = -1;
    refresh();
}

juce::AudioProcessorEditor* AmpProcessor::createEditor() { return new AmpEditor (*this); }
#if ! AMP_TEST
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AmpProcessor(); }
#endif
