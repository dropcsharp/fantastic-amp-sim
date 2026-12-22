#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Presets.h"

using APVTS = juce::AudioProcessorValueTreeState;

struct PedalParam { const char* id; const char* name; float lo, hi, def; };
static const std::vector<PedalParam>& pedalParams()      // samma ordning som i pedalSettings() nedan
{
    static const std::vector<PedalParam> p {
        {"comp_on","Compressor",0,1,0}, {"comp_amt","Comp Amount",0,10,5}, {"comp_lvl","Comp Level",0,10,5},
        {"wah_on","Auto-Wah",0,1,0}, {"wah_sens","Wah Sens",0,10,5}, {"wah_q","Wah Peak",0,10,5},
        {"drv_on","Overdrive",0,1,0}, {"drv_gain","Overdrive Drive",0,10,4}, {"drv_tone","Overdrive Tone",0,10,5}, {"drv_lvl","Overdrive Level",0,10,5},
        {"bst_on","Boost",0,1,0}, {"bst_db","Boost dB",0,20,6},
        {"cho_on","Chorus",0,1,0}, {"cho_rate","Chorus Rate",0,10,3}, {"cho_depth","Chorus Depth",0,10,5}, {"cho_mix","Chorus Mix",0,10,5},
        {"dly_on","Delay",0,1,0}, {"dly_time","Delay Time ms",40,1200,380}, {"dly_fb","Delay Repeats",0,10,4}, {"dly_mix","Delay Mix",0,10,3},
        {"rev_on","Reverb",0,1,0}, {"rev_size","Reverb Size",0,10,5}, {"rev_tone","Reverb Tone",0,10,5}, {"rev_mix","Reverb Mix",0,10,3},
        {"wah_mode","Wah Mode",0,2,0}, {"dly_tape","Delay Tape",0,1,0}, {"dly_ping","Delay Stereo",0,1,0},
        {"dbl_on","Doubler",0,1,0}, {"dbl_spread","Doubler Spread",0,10,7}, {"dbl_loose","Doubler Loose",0,10,4},
        {"wah_sync","Wah Sync",0,1,0}, {"cho_sync","Chorus Sync",0,1,0}, {"dly_sync","Delay Sync",0,1,0},
        {"mst_comp","Master Comp",0,10,0}, {"mst_low","Master Low",-12,12,0}, {"mst_mid","Master Mid",-12,12,0}, {"mst_high","Master High",-12,12,0}, {"mst_loud","Master Loudness",0,12,0} };
    return p;
}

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
    l.add (std::make_unique<F> (id ("bpm"), "Tempo", juce::NormalisableRange<float> (40, 240, 0.1f), 120.0f));
    l.add (std::make_unique<juce::AudioParameterBool> (id ("host_sync"), "Follow host tempo", true));
    // Pedalerna: "_on" är fotknappen, resten är rattar.
    for (auto& d : pedalParams())
        if (juce::String (d.id) == "wah_mode") l.add (std::make_unique<C> (id (d.id), d.name, juce::StringArray { "Touch", "Auto", "Fixed" }, 0));
        else if (d.hi == 1) l.add (std::make_unique<juce::AudioParameterBool> (id (d.id), d.name, false));
        else
        {
            juce::NormalisableRange<float> r (d.lo, d.hi, d.hi > 100 ? 1.0f : 0.01f);
            if (d.hi > 100) r.setSkewForCentre (350);
            l.add (std::make_unique<F> (id (d.id), d.name, r, d.def));
        }
    return l;
}

static const char* const reloadIds[] = { "cab", "source", "mode" };

AmpProcessor::AmpProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo()).withOutput ("Output", juce::AudioChannelSet::stereo())),
      params (*this, nullptr, "FantasticAmpSim", makeParams())
{
    auto p = [this] (const char* id) { return params.getRawParameterValue (id); };
    mode = p ("mode"); gain = p ("gain"); bass = p ("bass"); mid = p ("mid"); treble = p ("treble"); presence = p ("presence");
    input = p ("input"); output = p ("output"); channel = p ("channel"); cab = p ("cab"); source = p ("source"); gate = p ("gate"); transpose = p ("transpose"); bpm = p ("bpm"); hostSync = p ("host_sync");
    wahSync = p ("wah_sync"); choSync = p ("cho_sync"); dlySync = p ("dly_sync"); wahSens = p ("wah_sens"); choRate = p ("cho_rate"); dlyTime = params.getParameter ("dly_time");
    for (auto& d : pedalParams()) pedal.push_back (p (d.id));
    for (auto* id : reloadIds) params.addParameterListener (id, this);
    params.state.setProperty ("preset", "Default", nullptr);
    clean = currentValues();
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
    right.setSize (1, juce::jmax (16, maxBlock));
    post.prepare (sampleRate);
    master.prepare (sampleRate);
    clone.prepare (sampleRate);
    outGain.reset (sampleRate, 0.03);
    engine.prepare (sampleRate, maxBlock);
    tuner.prepare (sampleRate);
    loadedCab = -1;
    refresh();
}

void AmpProcessor::processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buf.getNumSamples(), ins = getTotalNumInputChannels();

    if (auto* head = getPlayHead())         // musikprogrammet berättar vilket tempo låten har
        if (const auto where = head->getPosition(); where && where->getBpm() && *where->getBpm() > 1 && wrapperType != wrapperType_Standalone) hostBpm = (float) *where->getBpm();

    AmpSettings s;
    s.mode = (AmpMode) (int) mode->load();
    s.gain = *gain; s.bass = *bass; s.mid = *mid; s.treble = *treble; s.presence = *presence;
    s.inputDb = *input; 
    s.pedals = pedalSettings();
    outGain.setTargetValue (juce::Decibels::decibelsToGain (output->load()));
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

        const float level = mono.getMagnitude (0, 0, n);
        inPeak = juce::jmax (inPeak.load(), level);
        deadSeconds = level > 0 ? 0.0f : deadSeconds.load() + (float) (n / juce::jmax (1.0, getSampleRate()));
        tuner.push (mono.getReadPointer (0), n);
        clone.record (mono.getReadPointer (0), n);
        engine.process (mono.getWritePointer (0), n, s);
        // Från och med här är ljudet i stereo.
        right.copyFrom (0, 0, mono, 0, 0, n);
        auto *L = mono.getWritePointer (0), *R = right.getWritePointer (0);
        post.process (L, R, n, s.pedals);
        master.process (L, R, n, masterSettings());
        const float target = tunerOn || clone.replacesGuitar() ? 0.0f : 1.0f, step = (target - mute) / (float) n;
        for (int i = 0; i < n; ++i)
        {
            mute += step;
            const float g = outGain.getNextValue() * mute;
            L[i] = AmpEngine::safety (L[i] * g);
            R[i] = AmpEngine::safety (R[i] * g);
        }
        clone.play (L, R, n);
        for (int i = 0; i < n; ++i) { L[i] = AmpEngine::safety (L[i]); R[i] = AmpEngine::safety (R[i]); }
        mute = target;
        outPeak = juce::jmax (outPeak.load(), mono.getMagnitude (0, 0, n));
        if (buf.getNumChannels() == 1)      // monospår: blanda ihop båda sidorna
        { buf.copyFrom (0, pos, mono.getReadPointer (0), n, 0.5f); buf.addFrom (0, pos, right, 0, 0, n, 0.5f); }
        else
            for (int c = 0; c < buf.getNumChannels(); ++c) buf.copyFrom (c, pos, c == 1 ? right : mono, 0, 0, n);
    }
}

// ---------------------------------------------------------------- filer
juce::File AmpProcessor::userFolder (const juce::String& sub)
{
    auto f = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("RIGFORM");
    // Första starten: ta med presets, IR och ampar från den gamla mappen. Originalen lämnas orörda.
    if (const auto old = f.getSiblingFile ("Dropcsharp Amp Sim"); ! f.exists() && old.isDirectory()) old.copyDirectoryTo (f);
    f = f.getChildFile (sub);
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

    // Hela riggar har redan ett kabinett inspelat. Två kabinett i rad låter burkigt.
    const auto gear = engine.nam.gearType().toLowerCase();
    auto* c = params.getParameter ("cab");
    if (gear.contains ("cab") || gear.contains ("rig") || gear.contains ("combo"))
    {
        if ((int) cab->load() != noCab)
        {
            c->setValueNotifyingHost (c->convertTo0to1 ((float) noCab));
            cabTurnedOffByNam = true;
            notice = "This file already includes a cab, so Cab was set to No cab.";
        }
    }
    else
    {
        if (cabTurnedOffByNam && (int) cab->load() == noCab) c->setValueNotifyingHost (c->convertTo0to1 (0.0f));
        cabTurnedOffByNam = false;
        if (gear == "pedal") notice = "This is a pedal, not an amp, so it sounds close to your dry guitar.";
    }
    refresh();
    return {};
}

// ---------------------------------------------------------------- pedaler och presets
PedalSettings AmpProcessor::pedalSettings() const
{
    PedalSettings s; size_t k = 0;
    auto on = [&] { return pedal[k++]->load() > 0.5f; };
    auto v = [&] { return pedal[k++]->load(); };
    s.comp = on(); s.compAmount = v(); s.compLevel = v();
    s.wah = on(); s.wahSens = v(); s.wahPeak = v();
    s.drive = on(); s.driveGain = v(); s.driveTone = v(); s.driveLevel = v();
    s.boost = on(); s.boostDb = v();
    s.chorus = on(); s.chorusRate = v(); s.chorusDepth = v(); s.chorusMix = v();
    s.delay = on(); s.delayMs = v(); s.delayRepeats = v(); s.delayMix = v();
    s.reverb = on(); s.reverbSize = v(); s.reverbTone = v(); s.reverbMix = v();
    s.wahMode = (int) v(); s.delayTape = on(); s.delayPing = on();
    s.doubler = on(); s.doubleSpread = v(); s.doubleLoose = v();
    // Synkat till tempot: ratten väljer notvärde i stället för tid
    const float beat = 60.0f / tempo();
    if (*dlySync > 0.5f) s.delayMs = juce::jmin (3000.0f, 1000 * beat * noteFor (delayNotes, dlyTime->getValue()).beats);
    if (*choSync > 0.5f) s.chorusHz = 1 / (beat * noteFor (sweepNotes, *choRate / 10).beats);
    if (*wahSync > 0.5f) s.wahHz = 1 / (beat * noteFor (sweepNotes, *wahSens / 10).beats);
    return s;
}

MasterSettings AmpProcessor::masterSettings() const
{
    MasterSettings m; size_t k = pedal.size() - 5;
    m.comp = *pedal[k]; m.low = *pedal[k + 1]; m.mid = *pedal[k + 2]; m.high = *pedal[k + 3]; m.loud = *pedal[k + 4];
    return m;
}

// ---------------------------------------------------------------- kloning
void AmpProcessor::startClone()
{
    auto nams = userFolder ("Amps").findChildFiles (juce::File::findFiles, false, "*.nam");
    if (engine.nam.isLoaded() && ! nams.contains (engine.nam.file())) nams.insert (0, engine.nam.file());
    clone.start (*input, juce::roundToInt (transpose->load()), nams);
}

juce::String AmpProcessor::useVersion (int index)
{
    if (index < 0 || index >= (int) clone.versions.size()) return {};
    clone.chosen = index;
    const auto& v = clone.versions[(size_t) index];
    const auto label = juce::File::createLegalFileName ("Clone " + clone.referenceName.substring (0, 40) + " " + juce::String (index + 1));
    const auto file = userFolder ("IRs").getNonexistentChildFile (label, ".wav");
    {
        juce::WavAudioFormat wav;
        auto stream = std::make_unique<juce::FileOutputStream> (file);
        if (! stream->openedOk()) return "Couldn't save the IR.";
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (stream.get(), Cloner::rate, 1, 24, {}, 0));
        if (w == nullptr) return "Couldn't save the IR.";
        stream.release();
        juce::AudioBuffer<float> ir (v.ir); ir.applyGain (0.9f / juce::jmax (1e-6f, ir.getMagnitude (0, ir.getNumSamples())));
        w->writeFromAudioSampleBuffer (ir, 0, ir.getNumSamples());
    }
    // Städa bort förra lyssningens IR, om inget sparat preset kan peka på den.
    if (lastCloneIR != juce::File() && lastCloneIR != file && ! lastCloneSaved) lastCloneIR.deleteFile();
    lastCloneIR = file; lastCloneSaved = false;

    const auto& c = v.setting;
    if (c.nam != juce::File()) if (auto e = loadNam (c.nam); e.isNotEmpty()) return e;
    if (auto e = loadCabIR (file); e.isNotEmpty()) return e;
    applyValues ({ { "mode", (float) (int) c.mode }, { "gain", c.gain }, { "cab", (float) customCab }, { "source", c.nam != juce::File() ? 1.0f : 0.0f },
                   { "comp_on", c.comp > 0 ? 1.0f : 0.0f }, { "comp_amt", c.comp > 0 ? c.comp : 5.0f },
                   { "rev_on", c.reverbMix > 0 ? 1.0f : 0.0f }, { "rev_mix", c.reverbMix > 0 ? c.reverbMix : 3.0f }, { "rev_size", c.reverbSize },
                   { "mst_comp", c.master }, { "gate", 2.0f }, { "transpose", transpose->load() } });
    notice.clear();
    params.state.setProperty ("preset", "Clone " + clone.referenceName.substring (0, 30) + " " + juce::String (index + 1), nullptr);
    return {};
}

// Uttag och ingångsnivå hör till gitarren och ljudkortet, inte till ljudet.
static bool belongsToPreset (const juce::String& id) { return id != "channel" && id != "input" && id != "bpm" && id != "host_sync"; }

AmpProcessor::Values AmpProcessor::currentValues() const
{
    Values v;
    for (auto* p : getParameters())
        if (auto* q = dynamic_cast<juce::RangedAudioParameter*> (p); q != nullptr && belongsToPreset (q->paramID))
            v.push_back ({ q->paramID, q->convertFrom0to1 (q->getValue()) });
    return v;
}

void AmpProcessor::applyValues (const Values& values)
{
    for (auto* p : getParameters())
        if (auto* q = dynamic_cast<juce::RangedAudioParameter*> (p); q != nullptr && belongsToPreset (q->paramID))
        {
            float v = q->getDefaultValue();
            for (auto& [id, value] : values) if (id == q->paramID) v = q->convertTo0to1 (value);
            q->setValueNotifyingHost (v);
        }
    cabTurnedOffByNam = false;
    loadedCab = -1;
    refresh();
    clean = currentValues();
}

bool AmpProcessor::presetChanged() const
{
    const auto now = currentValues();
    for (size_t i = 0; i < now.size() && i < clean.size(); ++i)
        if (std::abs (now[i].second - clean[i].second) > 0.006f) return true;
    return false;
}

void AmpProcessor::loadFactoryPreset (int index)
{
    const auto& f = factoryPresets()[(size_t) index];
    Values v;
    for (auto& [id, value] : f.values) v.push_back ({ id, value });
    v.push_back ({ "transpose", transpose->load() });      // stämningen hör till gitarren, så den får vara kvar
    applyValues (v);
    params.state.setProperty ("preset", f.name, nullptr);
}

juce::StringArray AmpProcessor::userPresets() const
{
    juce::StringArray names;
    for (auto& f : userFolder ("Presets").findChildFiles (juce::File::findFiles, false, "*.xml")) names.add (f.getFileNameWithoutExtension());
    names.sortNatural();
    return names;
}

// Lägger en kopia av IR/NAM-filen i vår mapp, så att ljudet funkar även om originalet flyttas.
juce::File AmpProcessor::keepCopy (const juce::String& path, const char* folder) const
{
    const juce::File from (path);
    const auto to = userFolder (folder).getChildFile (from.getFileName());
    if (to == from || ! from.existsAsFile()) return from;
    if (to.existsAsFile()) return to.hasIdenticalContentTo (from) ? to : from;     // skriv aldrig över någon annans fil
    return from.copyFileTo (to) ? to : from;
}

// Hittar filen även om presetet kommer från en annan dator.
juce::File AmpProcessor::findFile (const juce::String& path, const char* folder)
{
    if (juce::File::isAbsolutePath (path) && juce::File (path).existsAsFile()) return juce::File (path);
    return userFolder (folder).getChildFile (path.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false));
}

struct FileSlot { const char* key; const char* folder; };
static const FileSlot fileSlots[] = { { "cabIR", "IRs" }, { "acousticIR", "IRs" }, { "nam", "Amps" } };

juce::String AmpProcessor::savePreset (const juce::String& wanted)
{
    const auto name = juce::File::createLegalFileName (wanted.trim()).substring (0, 60).trim();
    if (name.isEmpty()) return "Give the preset a name first.";
    juce::XmlElement xml ("PRESET");
    for (auto& [id, value] : currentValues()) xml.setAttribute (juce::Identifier (id), (double) value);
    for (auto& slot : fileSlots)
        if (const auto path = params.state.getProperty (slot.key).toString(); path.isNotEmpty())
        {
            const auto f = keepCopy (path, slot.folder);
            params.state.setProperty (slot.key, f.getFullPathName(), nullptr);
            xml.setAttribute (juce::Identifier (juce::String ("file_") + slot.key), f.getFullPathName());
        }
    lastCloneSaved = true;
    if (! xml.writeTo (userFolder ("Presets").getChildFile (name + ".xml"))) return "Couldn't save the preset.";
    params.state.setProperty ("preset", name, nullptr);
    clean = currentValues();
    return {};
}

juce::String AmpProcessor::loadUserPreset (const juce::String& name)
{
    const auto xml = juce::parseXML (userFolder ("Presets").getChildFile (name + ".xml"));
    if (xml == nullptr || ! xml->hasTagName ("PRESET")) return "Couldn't read this preset.";
    juce::StringArray missing;
    // Filerna först, rattarna sist. Då bestämmer presetet, inte filerna.
    for (auto& slot : fileSlots)
    {
        const auto path = xml->getStringAttribute (juce::String ("file_") + slot.key);
        if (path.isEmpty()) continue;
        const auto f = findFile (path, slot.folder);
        const juce::String key (slot.key);
        if (key == "nam" && engine.nam.isLoaded() && engine.nam.file() == f) continue;
        const auto e = key == "nam" ? loadNam (f) : key == "cabIR" ? loadCabIR (f) : loadAcousticIR (f);
        if (e.isNotEmpty()) missing.add (f.getFileName());
    }
    Values v;
    for (int i = 0; i < xml->getNumAttributes(); ++i)
        if (! xml->getAttributeName (i).startsWith ("file_")) v.push_back ({ xml->getAttributeName (i), (float) xml->getAttributeValue (i).getDoubleValue() });
    applyValues (v);
    notice.clear();
    params.state.setProperty ("preset", name, nullptr);
    return missing.isEmpty() ? juce::String() : "Missing file: " + missing.joinIntoString (", ");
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
        const juce::File custom (want == customCab ? findFile (params.state.getProperty ("cabIR").toString(), "IRs") : juce::File());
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
    const auto wanted = currentValues();
    if (auto p = params.state.getProperty ("acousticIR").toString(); p.isNotEmpty()) loadAcousticIR (findFile (p, "IRs"));
    if (auto p = params.state.getProperty ("nam").toString(); p.isNotEmpty())
    {
        loadNam (findFile (p, "Amps"));
        applyValues (wanted);
        notice.clear();
    }
    loadedCab = -1;
    refresh();
    clean = currentValues();
}

juce::AudioProcessorEditor* AmpProcessor::createEditor() { return new AmpEditor (*this); }
#if ! AMP_TEST
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AmpProcessor(); }
#endif
