#include "PluginEditor.h"
#include "Presets.h"
#include "BinaryData.h"
#if JucePlugin_Build_Standalone && ! AMP_TEST
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
 #define HAS_STANDALONE 1
#endif

using namespace juce;

// ---------------------------------------------------------------- panelen
AmpPanel::AmpPanel (AmpProcessor& p) : proc (p), clonePanel (p)
{
    setLookAndFeel (&look);
    const char* ids[]   = { "input", "gain", "bass", "mid", "treble", "presence", "output", "gate" };
    const char* names[] = { "INPUT", "GAIN", "BASS", "MID", "TREBLE", "PRESENCE", "OUTPUT", "GATE" };
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        auto& k = knobs[i];
        k.name = names[i];
        k.setTitle (names[i]);
        k.link = std::make_unique<APVTS::SliderAttachment> (proc.params, ids[i], k);
        k.setDoubleClickReturnValue (true, proc.params.getParameterRange (ids[i]).convertFrom0to1 (proc.params.getParameter (ids[i])->getDefaultValue()));
        k.setPopupDisplayEnabled (true, false, this);
        k.setNumDecimalPlacesToDisplay (1); k.setRepaintsOnMouseActivity (true);
        addAndMakeVisible (k);
    }
    const char* modes[] = { "PIEZO", "CLEAN", "RHYTHM", "LEAD" };
    for (int i = 0; i < 4; ++i)
    {
        auto& b = modeButtons[(size_t) i];
        b.setButtonText (modes[i]);
        b.setClickingTogglesState (true);
        b.setRadioGroupId (1);
        b.onClick = [this, i]
        {
            if (! modeButtons[(size_t) i].getToggleState()) return;
            auto* m = proc.params.getParameter ("mode");
            m->setValueNotifyingHost (m->convertTo0to1 ((float) i));
            show (View::amp);
        };
        addAndMakeVisible (b);
    }
    auto combo = [this] (ComboBox& c, const char* id)
    {
        c.addItemList (proc.params.getParameter (id)->getAllValueStrings(), 1);
        addAndMakeVisible (c);
        return std::make_unique<APVTS::ComboBoxAttachment> (proc.params, id, c);
    };
    channelLink = combo (channel, "channel");
    cabLink = combo (cab, "cab");
    sourceLink = combo (source, "source");

    loadIR.onClick = [this]
    {
        const bool piezo = mode() == 0;
        browse (piezo ? "Choose an acoustic IR" : "Choose a cab IR", "IRs", "*.wav;*.aif;*.aiff;*.flac",
                [this, piezo] (const File& f) { return piezo ? proc.loadAcousticIR (f) : proc.loadCabIR (f); });
    };
    loadNam.onClick = [this] { browse ("Choose a NAM amp", "Amps", "*.nam", [this] (const File& f) { return proc.loadNam (f); }); };
    addAndMakeVisible (loadIR);
    addAndMakeVisible (loadNam);
    // Pedalerna, i samma ordning som signalen går
    struct K { const char* id; const char* name; };
    struct P { const char* name; const char* id; std::vector<K> knobs; };
    const std::vector<P> board {
        { "COMP",   "comp_on", { {"comp_amt","AMOUNT"}, {"comp_lvl","LEVEL"} } },
        { "WAH",    "wah_on", { {"wah_sens","SENS"}, {"wah_q","PEAK"} } },
        { "DRIVE",  "drv_on", { {"drv_gain","DRIVE"}, {"drv_tone","TONE"}, {"drv_lvl","LEVEL"} } },
        { "BOOST",  "bst_on", { {"bst_db","BOOST"} } },
        { "DOUBLER","dbl_on", { {"dbl_spread","SPREAD"}, {"dbl_loose","LOOSE"} } },
        { "CHORUS", "cho_on", { {"cho_rate","RATE"}, {"cho_depth","DEPTH"}, {"cho_mix","MIX"} } },
        { "DELAY",  "dly_on", { {"dly_time","TIME"}, {"dly_fb","REPEATS"}, {"dly_mix","MIX"} } },
        { "REVERB", "rev_on", { {"rev_size","SIZE"}, {"rev_tone","TONE"}, {"rev_mix","MIX"} } } };
    for (auto& b : board)
    {
        auto d = std::make_unique<Pedal>();
        d->button.setButtonText (b.name);
        d->button.setClickingTogglesState (true);
        d->button.getProperties().set ("caps", true); d->button.getProperties().set ("lamp", true); d->button.getProperties().set ("size", 12.5);
        d->button.setLookAndFeel (&d->look);
        d->link = std::make_unique<APVTS::ButtonAttachment> (proc.params, b.id, d->button);
        addAndMakeVisible (d->button);
        for (auto& kn : b.knobs)
        {
            auto k = std::make_unique<Knob>();
            k->name = kn.name;
            k->setTitle (String (b.name) + " " + kn.name);
            k->setLookAndFeel (&d->look);
            const String id (kn.id);
            k->link = std::make_unique<APVTS::SliderAttachment> (proc.params, id, *k);
            auto* q = proc.params.getParameter (id);
            k->setDoubleClickReturnValue (true, q->convertFrom0to1 (q->getDefaultValue()));
            k->setPopupDisplayEnabled (true, false, this);
            k->setNumDecimalPlacesToDisplay (id == "dly_time" ? 0 : 1); k->setRepaintsOnMouseActivity (true);
            if (id == "dly_time") k->setTextValueSuffix (" ms");
            if (id == "bst_db") k->setTextValueSuffix (" dB");
            addAndMakeVisible (*k);
            d->knobs.push_back (std::move (k));
        }
        pedals.push_back (std::move (d));
    }

    // Extraval på pedalerna
    wahMode.onClick = [this] { auto* q = proc.params.getParameter ("wah_mode"); const int m = ((int) *proc.params.getRawParameterValue ("wah_mode") + 1) % 3; q->setValueNotifyingHost (q->convertTo0to1 ((float) m)); };
    wahMode.setTooltip ("Touch: follows your picking. Auto: sweeps by itself. Fixed: stays where you put it.");
    tapeButton.setTooltip ("Off: clean digital repeats. On: warm, wobbly tape."); stereoButton.setTooltip ("Repeats bounce between left and right.");
    auto toggle = [this] (TextButton& b, const char* id) { b.setClickingTogglesState (true); return std::make_unique<APVTS::ButtonAttachment> (proc.params, id, b); };
    tapeLink = toggle (tapeButton, "dly_tape"); stereoLink = toggle (stereoButton, "dly_ping");
    wahSyncLink = toggle (wahSync, "wah_sync"); choSyncLink = toggle (choSync, "cho_sync"); dlySyncLink = toggle (dlySync, "dly_sync");
    for (auto* b : extras()) { b->getProperties().set ("caps", true); b->getProperties().set ("size", 10); addAndMakeVisible (b); }
    for (auto* b : { &wahSync, &choSync, &dlySync }) b->setTooltip ("Lock to the tempo. The knob then picks a note value.");

    // Synkade rattar visar notvärde i stället för tid
    auto notes = [this] (Slider& k, const char* sync, auto name)
    {
        auto normal = k.textFromValueFunction;
        k.textFromValueFunction = [this, sync, name, normal, &k] (double v) { return *proc.params.getRawParameterValue (sync) > 0.5f ? String (name ((float) k.valueToProportionOfLength (v))) : normal ? normal (v) : String (v, 1); };
    };
    notes (*pedals[1]->knobs[0], "wah_sync", [] (float p) { return noteFor (sweepNotes, p).name; });
    notes (*pedals[5]->knobs[0], "cho_sync", [] (float p) { return noteFor (sweepNotes, p).name; });
    notes (*pedals[6]->knobs[0], "dly_sync", [] (float p) { return noteFor (delayNotes, p).name; });

    // Tempo
    tempo.setTitle ("Tempo"); tempo.setTooltip ("Drag, or double-click to type."); tempo.setRepaintsOnMouseActivity (true);
    tempoLink = std::make_unique<APVTS::SliderAttachment> (proc.params, "bpm", tempo);
    tempo.setNumDecimalPlacesToDisplay (1);
    tempo.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack); tempo.setColour (Slider::textBoxTextColourId, ui::text);
    tap.onClick = [this] { tapTempo(); }; tap.setTooltip ("Tap in time with the song.");
    followLink = toggle (follow, "host_sync"); follow.setTooltip ("Use the project's tempo.");
    for (Component* c : std::initializer_list<Component*> { &tempo, &tap }) addAndMakeVisible (c);
    if (proc.wrapperType != AudioProcessor::wrapperType_Standalone) addAndMakeVisible (follow);

    // Loggor
    logo = Drawable::createFromImageData (BinaryData::rigformlogo_svg, BinaryData::rigformlogo_svgSize);
    developer = ImageCache::getFromMemory (BinaryData::lindbergdigital_png, BinaryData::lindbergdigital_pngSize);
    setBufferedToImage (false); setOpaque (true);

    // Master
    const char* mids[] = { "mst_comp", "mst_low", "mst_mid", "mst_high", "mst_loud" };
    const char* mnames[] = { "COMP", "LOW", "MID", "HIGH", "LOUDNESS" };
    for (size_t i = 0; i < 5; ++i)
    {
        auto& k = masterKnobs[i]; k.name = mnames[i]; k.setTitle (String ("Master ") + mnames[i]);
        k.link = std::make_unique<APVTS::SliderAttachment> (proc.params, mids[i], k);
        k.setDoubleClickReturnValue (true, 0); k.setPopupDisplayEnabled (true, false, this); k.setNumDecimalPlacesToDisplay (1); k.setRepaintsOnMouseActivity (true);
        if (i > 0) k.setTextValueSuffix (" dB");
        addChildComponent (k);
    }
    for (auto* b : { &masterButton, &cloneButton }) { b->setClickingTogglesState (true); addAndMakeVisible (b); }
    masterButton.onClick = [this] { show (masterButton.getToggleState() ? View::master : View::amp); };
    cloneButton.onClick = [this] { show (cloneButton.getToggleState() ? View::clone : View::amp); };
    clonePanel.say = [this] (const String& t, bool error) { showResult (t); messageIsError = error; };
    addChildComponent (clonePanel);

    // Presets
    presets.onChange = [this] { if (presets.getSelectedId() > 0) choosePreset (presets.getSelectedId()); };
    prevPreset.onClick = [this] { nudgePreset (-1); };
    nextPreset.onClick = [this] { nudgePreset (1); };
    prevPreset.setTitle ("Previous preset"); nextPreset.setTitle ("Next preset"); presets.setTitle ("Preset");
    save.onClick = [this] { savePreset (presetName.isVisible()); };
    presetName.onReturnKey = [this] { savePreset (true); };
    presetName.onEscapeKey = [this] { presetName.setVisible (false); save.setButtonText ("Save"); };
    presetName.setFont (ui::font (14)); presetName.setIndents (8, 0); presetName.setJustification (Justification::centredLeft);
    presetName.setInputRestrictions (60);
    presetName.setTextToShowWhenEmpty ("Name your sound", ui::disabled);
    for (Component* c : std::initializer_list<Component*> { &presets, &prevPreset, &nextPreset, &save }) addAndMakeVisible (c);
    addChildComponent (presetName);
    refreshPresets();

    tune.setClickingTogglesState (true);
    tune.onClick = [this] { show (tune.getToggleState() ? View::tuner : View::amp); };
    down.onClick = [this] { stepTranspose (-1); };
    up.onClick = [this] { stepTranspose (1); };
    reset.onClick = [this] { stepTranspose (0); };
    for (auto* b : { &tune, &down, &up, &reset }) addAndMakeVisible (b);
    down.setTitle ("Transpose down"); up.setTitle ("Transpose up"); reset.setTitle ("Reset transpose");
   #if HAS_STANDALONE
    if (proc.wrapperType == AudioProcessor::wrapperType_Standalone)
    {
        audio.onClick = [] { if (auto* h = StandalonePluginHolder::getInstance()) h->showAudioSettingsDialog(); };
        addAndMakeVisible (audio);
        report.onClick = [this] { inputHelp(); };
        addChildComponent (report);
    }
   #endif
    for (auto& b : modeButtons) { b.getProperties().set ("caps", true); b.getProperties().set ("size", 13.5); }
    for (auto* b : { &masterButton, &cloneButton }) { b->getProperties().set ("caps", true); b->getProperties().set ("size", 13.5); }
    updateMode();
    startTimerHz (30);
}

AmpPanel::~AmpPanel()
{
    proc.tunerOn = false;       // annars är det tyst när fönstret stängs
    for (auto& d : pedals)
    {
        d->button.setLookAndFeel (nullptr);
        for (auto& k : d->knobs) k->setLookAndFeel (nullptr);
    }
    setLookAndFeel (nullptr);
}

void AmpPanel::refreshPresets()
{
    userNames = proc.userPresets();
    presets.clear (dontSendNotification);
    presets.addSectionHeading ("Starters");
    int id = 1;
    for (auto& f : factoryPresets()) presets.addItem (f.name, id++);
    presets.addSectionHeading (userNames.isEmpty() ? "Your sounds: press Save to add one" : "Your sounds");
    for (auto& n : userNames) presets.addItem (n, 100 + userNames.indexOf (n));
    presets.setText (shownPreset, dontSendNotification);
}

void AmpPanel::choosePreset (int id)
{
    String error;
    if (id >= 100 && id - 100 < userNames.size()) error = proc.loadUserPreset (userNames[id - 100]);
    else if (id >= 1 && id <= (int) factoryPresets().size()) proc.loadFactoryPreset (id - 1);
    showResult (error);
    presets.setSelectedId (0, dontSendNotification);     // så att man kan välja samma igen och ångra ändringar
    shownPreset.clear();
}

void AmpPanel::nudgePreset (int d)
{
    std::vector<int> ids; int at = -1;
    const auto now = proc.presetName();
    const int factory = (int) factoryPresets().size();
    for (int i = 0; i < factory; ++i) { if (now == factoryPresets()[(size_t) i].name) at = (int) ids.size(); ids.push_back (i + 1); }
    for (int i = 0; i < userNames.size(); ++i) { if (now == userNames[i]) at = (int) ids.size(); ids.push_back (100 + i); }
    const int n = (int) ids.size();
    choosePreset (ids[(size_t) (at < 0 ? 0 : (at + d + n) % n)]);
}

void AmpPanel::savePreset (bool confirm)
{
    if (! confirm)      // första klicket: skriv namnet
    {
        presetName.setText (userNames.contains (proc.presetName()) ? proc.presetName() : String(), false);
        presetName.setVisible (true);
        presetName.toFront (true);
        presetName.grabKeyboardFocus();
        presetName.selectAll();
        save.setButtonText ("OK");
        return;
    }
    const auto error = proc.savePreset (presetName.getText());
    if (error.isNotEmpty()) { showResult (error); return; }
    presetName.setVisible (false);
    save.setButtonText ("Save");
    shownPreset.clear();
    refreshPresets();
    showNotice ("Saved in Documents/RIGFORM/Presets");
}

void AmpPanel::showNotice (const String& t) { showResult (t); messageIsError = false; }

// Byter vad som visas i mitten av fönstret
void AmpPanel::show (View v)
{
    if (view == View::clone && v != View::clone) proc.clone.startDeck (CloneSession::Deck::none);
    view = v;
    proc.tunerOn = v == View::tuner;
    tune.setToggleState (v == View::tuner, dontSendNotification);
    masterButton.setToggleState (v == View::master, dontSendNotification);
    cloneButton.setToggleState (v == View::clone, dontSendNotification);
    for (auto& k : knobs) k.setVisible (v == View::amp);
    for (auto& k : masterKnobs) k.setVisible (v == View::master);
    for (auto& d : pedals) { d->button.setVisible (v != View::clone); for (auto& k : d->knobs) k->setVisible (v != View::clone); }
    for (auto* b : extras()) b->setVisible (v != View::clone);
    clonePanel.setVisible (v == View::clone);
    for (auto& b : modeButtons) { if (v == View::amp) b.getProperties().remove ("soft"); else b.getProperties().set ("soft", true); b.repaint(); }
    updateMode();
}

void AmpPanel::stepTranspose (int d)     // 0 = tillbaka till normal
{
    auto* p = proc.params.getParameter ("transpose");
    p->setValueNotifyingHost (p->convertTo0to1 ((float) (d == 0 ? 0 : jlimit (-12, 12, transpose() + d))));
    repaint();
}

// Tar medelvärdet av de senaste slagen
void AmpPanel::tapTempo()
{
    const double now = Time::getMillisecondCounterHiRes();
    if (! taps.empty() && now - taps.back() > 2000) taps.clear();
    taps.push_back (now); if (taps.size() > 6) taps.erase (taps.begin());
    if (taps.size() < 2) return;
    auto* q = proc.params.getParameter ("bpm");
    q->setValueNotifyingHost (q->convertTo0to1 ((float) (60000.0 * (double) (taps.size() - 1) / (taps.back() - taps.front()))));
}

void AmpPanel::drawTuner (Graphics& g, Rectangle<float> r)
{
    static const char* notes[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const bool show = reading.valid || tunerAge < 30, ok = show && std::abs (needle) < 4;
    const auto c = r.getCentreX(); const auto colour = ok ? ui::success : ui::accent;
    g.setColour (show ? (ok ? ui::success : ui::text) : ui::disabled);
    g.setFont (ui::font (68, ui::Type::semibold));
    g.drawText (show ? notes[(reading.midi % 12 + 12) % 12] : "-", Rectangle<float> (c - 120, r.getY() + 14, 240, 72), Justification::centred);
    const float y = r.getY() + 112;
    for (int i = -25; i <= 25; ++i)
    {
        const bool centre = i == 0, big = i % 5 == 0; const float h = centre ? 30.0f : big ? 16.0f : 8.0f;
        g.setColour (centre ? (ok ? ui::success : ui::text) : ui::disabled.withAlpha (big ? 1.0f : 0.55f)); g.fillRoundedRectangle (c + (float) i * 10.4f - 0.75f, y - h / 2, 1.5f, h, 0.75f);
    }
    if (show) { g.setColour (colour); g.fillRoundedRectangle (Rectangle<float> (6, 34).withCentre ({ c + needle * 5.2f, y }), 3); }
    g.setColour (show ? colour : ui::text); g.setFont (ui::font (15, ui::Type::semibold));
    g.drawText (! show ? "Play one string" : ok ? "In tune" : needle < 0 ? "Too low, tighten the string" : "Too high, loosen the string", Rectangle<float> (c - 200, y + 24, 400, 22), Justification::centred);
    g.setColour (ui::secondary); g.setFont (ui::font (12.5f));
    g.drawText ("Sound is muted while the tuner is open", Rectangle<float> (c - 200, y + 47, 400, 18), Justification::centred);
    if (show)
    {
        g.setFont (ui::font (13, ui::Type::mono));
        g.drawText (String (reading.hz, 1) + " Hz", Rectangle<float> (c - 280, y - 58, 120, 20), Justification::centredLeft);
        g.drawText ((needle >= 0 ? "+" : "") + String (needle, 0) + " cents", Rectangle<float> (c + 160, y - 58, 120, 20), Justification::centredRight);
    }
}

void AmpPanel::updateMode()
{
    const int m = mode();
    shownMode = m;
    modeButtons[(size_t) m].setToggleState (true, dontSendNotification);
    // Piezo är för akustisk gitarr: ingen amp och inget gitarrkabinett.
    cab.setVisible (m != 0);
    source.setVisible (m != 0);
    loadNam.setVisible (m != 0);
    loadIR.setBounds (m == 0 ? 164 : 312, 513, 84, 32);
    knobs[7].setVisible (m != 0 && view == View::amp);     // gaten är för dist, inte akustiskt
    knobs[1].name = m == 0 ? "LEVEL" : "GAIN";
    repaint();
}

void AmpPanel::timerCallback()
{
    if (mode() != shownMode) updateMode();
    clonePanel.inputLevel = inLevel;
    clonePanel.tick();
    const int wm = (int) *proc.params.getRawParameterValue ("wah_mode");
    const char* wahNames[] = { "TOUCH", "AUTO", "FIXED" }; const char* wahKnob[] = { "SENS", "SPEED", "POSITION" };
    wahMode.setButtonText (wahNames[wm]); pedals[1]->knobs[0]->name = wahKnob[wm];
    if (const auto name = proc.presetName() + (proc.presetChanged() ? " *" : ""); name != shownPreset)
    {
        shownPreset = name;
        if (! userNames.contains (proc.presetName())) refreshPresets();
        presets.setText (name, dontSendNotification);
    }
    // Notvärden på synkade rattar, och nedtonade rattar på avstängda pedaler
    const bool syncW = *proc.params.getRawParameterValue ("wah_sync") > 0.5f && wm == 1, syncC = *proc.params.getRawParameterValue ("cho_sync") > 0.5f, syncD = *proc.params.getRawParameterValue ("dly_sync") > 0.5f;
    wahSync.setVisible (wm == 1 && view != View::clone);
    if (syncW) pedals[1]->knobs[0]->name = pedals[1]->knobs[0]->getTextFromValue (pedals[1]->knobs[0]->getValue());
    pedals[5]->knobs[0]->name = syncC ? pedals[5]->knobs[0]->getTextFromValue (pedals[5]->knobs[0]->getValue()) : String ("RATE");
    pedals[6]->knobs[0]->name = syncD ? pedals[6]->knobs[0]->getTextFromValue (pedals[6]->knobs[0]->getValue()) : String ("TIME");
    for (auto& d : pedals)
        if (const auto want = d->button.getToggleState() ? ui::accent : ui::disabled; want != d->look.accent) { d->look.accent = want; for (auto& k : d->knobs) k->repaint(); }
    const bool host = proc.followsHost();
    tempo.setEnabled (! host); tap.setEnabled (! host);
    if (host) tempo.setValue (proc.tempo(), dontSendNotification);
    else if (auto* q = proc.params.getParameter ("bpm"); ! tempo.isMouseButtonDown()) tempo.setValue (q->convertFrom0to1 (q->getValue()), dontSendNotification);

    inLevel  = jmax (proc.inPeak.exchange (0),  inLevel * 0.85f);
    outLevel = jmax (proc.outPeak.exchange (0), outLevel * 0.85f);
    if (proc.tunerOn)
    {
        const auto now = proc.tuner.analyse();
        if (now.valid)
        {
            const bool same = reading.midi == now.midi && tunerAge < 30;
            needle = same ? needle + 0.3f * (now.cents - needle) : now.cents;
            reading = now; tunerAge = 0;
        }
        else { reading.valid = false; ++tunerAge; }
    }
    if (message.isNotEmpty() && Time::getMillisecondCounter() > messageUntil) message.clear();

    const bool dead = checkInput();
    if (dead != report.isVisible()) { report.setVisible (dead); repaint(); }

    // Rita bara om det som faktiskt ändrats: mätarna alltid, resten när något hänt.
    String state (message + "|" + String (transpose()) + String (cab.getSelectedId()) + String (source.getSelectedId()) + proc.fileName ("cabIR") + proc.fileName ("nam") + proc.fileName ("acousticIR") + String ((int) proc.tempo()));
    for (auto& d : pedals) { state << (int) d->button.getToggleState(); for (auto& k : d->knobs) state << k->name; }
    if (state != drawnState) { drawnState = state; repaint(); }
    else if (view == View::tuner) repaint (28, 108, W - 56, 188);
    else if (view == View::amp) for (size_t i : { (size_t) 0, (size_t) 6 }) repaint (knobs[i].getX(), knobs[i].getBottom() + 20, knobs[i].getWidth(), 20);
}

// Kommer det inget alls från ljudkortet? Då syns en rad med hjälp i stället för att det bara är tyst.
bool AmpPanel::checkInput()
{
   #if HAS_STANDALONE
    if (auto* h = proc.wrapperType == AudioProcessor::wrapperType_Standalone ? StandalonePluginHolder::getInstance() : nullptr)
    {
        inputMuted = (bool) h->getMuteInputValue().getValue();
        report.setButtonText (inputMuted ? "Unmute" : "Copy report");
        return proc.deadSeconds > 3.0f && h->deviceManager.getCurrentAudioDevice() != nullptr;
    }
   #endif
    return false;
}

void AmpPanel::inputHelp()
{
   #if HAS_STANDALONE
    auto* h = StandalonePluginHolder::getInstance();
    if (h == nullptr) return;
    if (inputMuted) { h->getMuteInputValue().setValue (false); proc.deadSeconds = 0; return; }

    auto& m = h->deviceManager; const auto s = m.getAudioDeviceSetup();
    String t; t << "RIGFORM " << JucePlugin_VersionString << ", " << SystemStats::getOperatingSystemName() << newLine
                << "Type: " << m.getCurrentAudioDeviceType() << newLine;
    if (auto* d = m.getCurrentAudioDevice())
    {
        String sizes, rates;
        for (int b : d->getAvailableBufferSizes()) sizes << b << " ";
        for (double r : d->getAvailableSampleRates()) rates << r << " ";
        t << "Device: " << d->getName() << newLine
          << "Inputs: " << d->getInputChannelNames().joinIntoString (", ") << newLine
          << "Active inputs: " << d->getActiveInputChannels().toString (2) << " (chosen " << s.inputChannels.toString (2) << ")" << newLine
          << "Outputs: " << d->getOutputChannelNames().joinIntoString (", ") << newLine
          << "Active outputs: " << d->getActiveOutputChannels().toString (2) << newLine
          << "Rate: " << d->getCurrentSampleRate() << " of " << rates << newLine
          << "Buffer: " << d->getCurrentBufferSizeSamples() << " of " << sizes << newLine
          << "Bits: " << d->getCurrentBitDepth() << ", dropouts: " << d->getXRunCount() << newLine
          << "Last error: " << d->getLastError() << newLine;
    }
    for (auto* type : m.getAvailableDeviceTypes())
        t << type->getTypeName() << ": " << type->getDeviceNames (true).joinIntoString (", ") << newLine;
    t << "Input silent for " << String (proc.deadSeconds.load(), 0) << " s, guitar input setting " << (int) proc.params.getRawParameterValue ("channel")->load() << newLine;
    SystemClipboard::copyTextToClipboard (t);
    showNotice ("Report copied. Paste it in a message.");
   #endif
}

void AmpPanel::browse (const String& title, const String& folder, const String& types, std::function<String (const File&)> load)
{
    chooser = std::make_unique<FileChooser> (title, AmpProcessor::userFolder (folder), types);
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
        [safe = Component::SafePointer<AmpPanel> (this), load] (const FileChooser& c)
        { if (safe != nullptr && c.getResult() != File()) safe->showResult (load (c.getResult())); });
}

void AmpPanel::showResult (const String& error)
{
    message = error;
    messageIsError = true;
    if (error.isEmpty())
        if (const auto n = proc.takeNotice(); n.isNotEmpty()) { message = n; messageIsError = false; }
    messageUntil = Time::getMillisecondCounter() + 6000;
    repaint();
}

bool AmpPanel::isInterestedInFileDrag (const StringArray& f)
{ return f.size() == 1 && File (f[0]).hasFileExtension ("wav;aif;aiff;flac;nam;mp3;m4a;ogg"); }

void AmpPanel::filesDropped (const StringArray& files, int, int y)
{
    const File f (files[0]);
    if (view == View::clone && ! f.hasFileExtension ("nam")) { clonePanel.drop (f, y - clonePanel.getY()); return; }
    showResult (f.hasFileExtension ("nam") ? proc.loadNam (f) : mode() == 0 ? proc.loadAcousticIR (f) : proc.loadCabIR (f));
}

// Tolv segment. Sista blir rött när ljudet är på väg att slå i taket.
void AmpPanel::meter (Graphics& g, Rectangle<float> r, float level) const
{
    const float db = Decibels::gainToDecibels (level, -60.0f); const int lit = db <= -48 ? 0 : jlimit (0, 12, roundToInt ((db + 48) / 4));
    g.setColour (ui::background); g.fillRoundedRectangle (r, 3);
    const auto in = r.reduced (3, 2.5f); const float w = in.getWidth() / 12;
    for (int i = 0; i < 12; ++i)
    {
        g.setColour (i < lit ? (i == 11 || db > -1 ? ui::error : ui::accent) : ui::border);
        g.fillRect (in.getX() + (float) i * w, in.getY(), w - 1.5f, in.getHeight());
    }
}

void AmpPanel::paint (Graphics& g)
{
    g.fillAll (ui::background);
    if (logo) logo->drawWithin (g, { 28, 18, 236, 28 }, RectanglePlacement::xLeft | RectanglePlacement::yMid, 1);

    const Rectangle<float> front (28, 108, W - 56, 188);
    if (view != View::clone) ui::brushedPanel (g, front);
    if (view == View::tuner) drawTuner (g, front);
    auto names = [&] (auto& list, float size) { g.setFont (ui::label (size)); g.setColour (ui::text); for (auto& k : list) if (k.isVisible()) g.drawText (k.name, k.getBounds().withY (k.getBottom() + 1).withHeight (18).expanded (14, 0), Justification::centred); };
    names (knobs, 12.5f); names (masterKnobs, 12.5f);
    if (view == View::master)
    { g.setColour (ui::secondary); g.setFont (ui::font (12.5f)); g.drawText ("The final polish, after everything else", 28, 268, W - 56, 18, Justification::centred); }
    if (view == View::amp) for (size_t i : { (size_t) 0, (size_t) 6 })
        meter (g, knobs[i].getBounds().toFloat().withY ((float) knobs[i].getBottom() + 24).withHeight (12), i == 0 ? inLevel : outLevel);

    if (view != View::clone) for (auto& d : pedals)
    {
        const bool on = d->button.getToggleState();
        ui::card (g, d->area.toFloat(), on);
        g.setColour (on ? ui::text : ui::secondary); g.setFont (ui::label (10));
        for (auto& k : d->knobs) g.drawText (k->name.toUpperCase(), k->getBounds().withY (k->getBottom()).withHeight (13).expanded (7, 0), Justification::centred);
    }

    // Uttag, kabinett, amp och transponering
    auto label = [&] (const String& t, int x) { g.setColour (ui::secondary); g.setFont (ui::label (11)); g.drawText (t, x, 494, 200, 16, Justification::centredLeft); };
    auto info  = [&] (const String& t, int x, int w = 232) { g.setColour (ui::secondary); g.setFont (ui::font (12.5f)); g.drawFittedText (t, x, 548, w, 18, Justification::centredLeft, 1, 0.8f); };
    label ("GUITAR INPUT", 28); label ("TRANSPOSE", 676);
    const int st = transpose();
    g.setColour (ui::panel); g.fillRoundedRectangle (716, 513, 56, 32, ui::buttonRadius);
    g.setColour (st == 0 ? ui::text : ui::accent); g.setFont (ui::font (16, ui::Type::mono));
    g.drawText (st > 0 ? "+" + String (st) : String (st), 716, 513, 56, 32, Justification::centred);
    static const char* tunings[] = { "E", "F", "F#", "G", "G#", "A", "A#", "B", "C", "C#", "D", "D#" };
    info (st == 0 ? String ("Off") : "E standard sounds like " + String (tunings[(st + 12) % 12]) + (st == 12 ? ", octave up" : st == -12 ? ", octave down" : ""), 676, 216);
    if (mode() == 0)
    {
        label ("ACOUSTIC IR", 164);
        const auto n = proc.fileName ("acousticIR"); info (n.isEmpty() ? "No IR loaded" : n, 164);
    }
    else
    {
        label ("CAB", 164); label ("AMP", 412);
        if (cab.getSelectedId() == AmpProcessor::customCab + 1) info (proc.fileName ("cabIR").isEmpty() ? "No IR loaded, using 4x12 Modern" : proc.fileName ("cabIR"), 164);
        if (source.getSelectedId() == 2) info (proc.fileName ("nam").isEmpty() ? "No NAM loaded, using built-in" : proc.fileName ("nam"), 412);
    }

    // Foten: tempo, meddelanden, version och utvecklare
    g.setColour (ui::border); g.fillRect (28, 576, W - 56, 1);
    g.setColour (ui::secondary); g.setFont (ui::label (11)); g.drawText ("TEMPO", 28, 590, 60, 32, Justification::centredLeft);
    const int left = follow.isVisible() ? 300 : 242;
    if (message.isEmpty() && report.isVisible())
    {
        g.setColour (ui::error); g.setFont (ui::font (13, ui::Type::semibold));
        g.drawFittedText (inputMuted ? "The guitar input is muted." : "No signal from the sound card. Check Audio settings and close other music programs.",
                          left, 586, 580 - left, 40, Justification::centredLeft, 2, 0.85f);
    }
    if (message.isNotEmpty())
    {
        g.setColour (messageIsError ? ui::error : ui::success); g.setFont (ui::font (13, ui::Type::semibold));
        g.drawFittedText (message, left, 586, 690 - left, 40, Justification::centredLeft, 2, 0.85f);
    }
    g.setColour (ui::disabled); g.setFont (ui::font (12, ui::Type::mono));
    g.drawText ("v" JucePlugin_VersionString, 690, 590, 76, 32, Justification::centredRight);
    ui::smoothImage (g, developer, { 782, 582, 110, 49 });
}

void AmpPanel::resized()
{
    audio.setBounds (W - 28 - 112, 16, 112, 32);
    report.setBounds (588, 590, 98, 32);
    tune.setBounds (audio.isVisible() ? W - 28 - 112 - 8 - 68 : W - 28 - 68, 16, 68, 32);
    const int x = tune.getX() - 16;
    save.setBounds (x - 56, 16, 56, 32); nextPreset.setBounds (x - 56 - 8 - 30, 16, 30, 32);
    prevPreset.setBounds (288, 16, 30, 32); presets.setBounds (322, 16, nextPreset.getX() - 4 - 322, 32); presetName.setBounds (presets.getBounds());

    for (int i = 0; i < 4; ++i) modeButtons[(size_t) i].setBounds (28 + i * 152, 60, 144, 36);
    masterButton.setBounds (652, 60, 116, 36); cloneButton.setBounds (776, 60, 116, 36);

    knobs[0].setBounds (42, 149, 84, 84); knobs[7].setBounds (134, 149, 84, 84); knobs[6].setBounds (W - 42 - 84, 149, 84, 84);
    for (int i = 0; i < 5; ++i) { knobs[(size_t) i + 1].setBounds (228 + i * 109, 131, 116, 116); masterKnobs[(size_t) i].setBounds (112 + i * 146, 124, 112, 112); }

    for (int i = 0; i < (int) pedals.size(); ++i)
    {
        auto& d = *pedals[(size_t) i];
        d.area = { 28 + i * 109, 308, 101, 176 };
        d.button.setBounds (d.area.getX() + 8, d.area.getBottom() - 34, 85, 26);
        const int n = (int) d.knobs.size(); const bool side = i == 5 || i == 6;      // plats för knappar bredvid tredje ratten
        for (int k = 0; k < n; ++k)
        {
            const bool lower = k == 2, one = n == 1; const int size = one ? 76 : 46;
            const int cx = d.area.getX() + (one ? 50 : lower ? (side ? 26 : 50) : k == 0 ? 26 : 75);
            const int y = d.area.getY() + (one ? 28 : n == 2 ? (i == 1 ? 14 : 38) : lower ? 75 : 9);
            d.knobs[(size_t) k]->setBounds (cx - size / 2, y, size, size);
        }
    }
    { const auto a = pedals[1]->area; wahMode.setBounds (a.getX() + 16, a.getY() + 86, 69, 22); wahSync.setBounds (a.getX() + 16, a.getY() + 112, 69, 22); }
    { const auto a = pedals[5]->area; choSync.setBounds (a.getX() + 50, a.getY() + 90, 46, 20); }
    { const auto a = pedals[6]->area; int y = a.getY() + 75; for (auto* b : { &tapeButton, &stereoButton, &dlySync }) { b->setBounds (a.getX() + 50, y, 46, 20); y += 22; } }

    channel.setBounds (28, 513, 122, 32); cab.setBounds (164, 513, 142, 32); loadIR.setBounds (312, 513, 84, 32);
    source.setBounds (412, 513, 126, 32); loadNam.setBounds (544, 513, 112, 32);
    down.setBounds (676, 513, 36, 32); up.setBounds (776, 513, 36, 32); reset.setBounds (820, 513, 72, 32);
    tempo.setBounds (80, 590, 92, 32); tap.setBounds (178, 590, 48, 32); follow.setBounds (232, 590, 54, 32);
    clonePanel.setBounds (28, 108, W - 56, 376);
}

// ---------------------------------------------------------------- kloning
ClonePanel::ClonePanel (AmpProcessor& p) : proc (p), c (p.clone)
{
    using D = CloneSession::Deck;
    loadRef.onClick = [this] { pick (true); };
    loadTake.onClick = [this] { pick (false); };
    playRef.onClick = [this] { toggle (D::reference); };
    playTake.onClick = [this] { toggle (D::take); };
    hearRef.onClick = [this] { toggle (D::reference); };
    hearClone.onClick = [this] { toggle (D::result); };
    record.onClick = [this] { if (c.isRecording()) c.stopRecording(); else { c.versions.clear(); c.startRecording (along.getToggleState()); } };
    go.onClick = [this] { if (c.isRunning()) c.cancel(); else { c.versions.clear(); proc.startClone(); } };
    along.setToggleState (true, dontSendNotification);
    for (int i = 0; i < 3; ++i)
    {
        auto& v = version[(size_t) i];
        v.setClickingTogglesState (true); v.setRadioGroupId (77);
        v.onClick = [this, i] { if (! version[(size_t) i].getToggleState()) return; c.startDeck (CloneSession::Deck::none); if (auto e = proc.useVersion (i); e.isNotEmpty()) say (e, true); };
        addChildComponent (v);
    }
    for (Component* b : std::initializer_list<Component*> { &loadRef, &playRef, &record, &loadTake, &playTake, &go, &hearRef, &hearClone, &along }) addAndMakeVisible (b);
    if (! c.versions.empty()) version[(size_t) c.chosen].setToggleState (true, dontSendNotification);
    tick();
}

void ClonePanel::toggle (CloneSession::Deck d) { c.startDeck (c.nowPlaying() == d ? CloneSession::Deck::none : d); }

void ClonePanel::pick (bool reference)
{
    chooser = std::make_unique<FileChooser> (reference ? "Choose a clip with the sound you want" : "Choose your dry take", File::getSpecialLocation (File::userMusicDirectory), CloneSession::formats());
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
        [safe = Component::SafePointer<ClonePanel> (this), reference] (const FileChooser& f) { if (safe != nullptr && f.getResult() != File()) safe->load (f.getResult(), reference); });
}

void ClonePanel::load (const File& f, bool reference)
{
    if (c.isRunning()) return;
    c.versions.clear();
    const auto e = reference ? c.loadReference (f) : c.loadTake (f);
    say (e, true);
}

void ClonePanel::drop (const File& f, int y) { load (f, y < 96); }

void ClonePanel::tick()
{
    using D = CloneSession::Deck;
    if (c.takeWaiting()) c.stopRecording();          // bandet tog slut
    if (c.takeFinished())
    {
        if (c.versions.empty()) { if (c.error != "Cancelled") say (c.error, true); }
        else { version[0].setToggleState (true, dontSendNotification); const auto e = proc.useVersion (0); say (e.isEmpty() ? "Done! Play your guitar, compare the versions, and press Save to keep one." : e, e.isNotEmpty()); }
    }
    const bool busy = c.isRunning(), rec = c.isRecording(), done = ! c.versions.empty() && ! busy;
    const auto now = c.nowPlaying();
    playRef.setButtonText (now == D::reference && ! rec ? "Stop" : "Play");
    playTake.setButtonText (now == D::take ? "Stop" : "Play");
    hearRef.setButtonText (now == D::reference ? "Stop" : "Hear original");
    hearClone.setButtonText (now == D::result ? "Stop" : "Hear clone");
    record.setButtonText (rec ? "Stop" : "Record");
    record.setToggleState (rec, dontSendNotification);
    go.setButtonText (busy ? "Cancel" : "Clone it");
    loadRef.setEnabled (! busy && ! rec); loadTake.setEnabled (! busy && ! rec);
    record.setEnabled (! busy); along.setVisible (! c.reference.empty());
    playRef.setEnabled (! c.reference.empty() && ! rec && ! busy); playTake.setEnabled (! c.take.empty() && ! rec && ! busy);
    go.setEnabled (busy || (! c.reference.empty() && ! c.take.empty() && ! rec));
    go.setToggleState (go.isEnabled() && ! busy && ! done, dontSendNotification);
    for (Component* b : std::initializer_list<Component*> { &loadRef, &playRef, &record, &loadTake, &playTake, &go }) b->setAlpha (b->isEnabled() ? 1.0f : 0.6f);
    hearRef.setVisible (done); hearClone.setVisible (done);
    for (int i = 0; i < 3; ++i)
    {
        auto& v = version[(size_t) i]; v.setVisible (done && i < (int) c.versions.size());
        if (v.isVisible())
        {
            const auto& s = c.versions[(size_t) i].setting;
            v.setButtonText (s.label + ": " + s.name().substring (0, 14) + " " + String (s.gain, 1));
        }
    }
    if (isVisible()) repaint();
}

void ClonePanel::paint (Graphics& g)
{
    auto step = [&] (int n, int y, int h, const String& title, const String& text)
    {
        ui::card (g, { 0, (float) y, (float) getWidth(), (float) h });
        g.setColour (ui::accent); g.drawEllipse (18.75f, (float) y + 18.75f, 30.5f, 30.5f, 1.5f);
        g.setFont (ui::font (14, ui::Type::mono)); g.drawText (String (n), 18, y + 18, 32, 32, Justification::centred);
        g.setColour (ui::text); g.setFont (ui::font (15.5f, ui::Type::semibold)); g.drawText (title, 66, y + 13, 340, 22, Justification::centredLeft);
        g.setColour (ui::secondary); g.setFont (ui::font (13)); g.drawFittedText (text, 66, y + 36, 345, 36, Justification::topLeft, 2, 0.9f);
    };
    const auto seconds = [] (double t) { return String (t, 1) + " s"; };
    step (1, 0, 88, "The sound you want", c.referenceName.isNotEmpty() ? c.referenceName : "5 to 12 seconds of guitar only. No drums, bass or vocals.");
    step (2, 96, 116, "You, playing the same thing", c.isRecording() ? "Recording " + seconds (c.recordedSeconds())
          : c.takeName.isNotEmpty() ? c.takeName + ", " + seconds ((double) c.take.size() / Cloner::rate) : "Play the same riff. It's recorded dry, whatever amp you hear.");
    step (3, 220, 156, "Clone", c.isRunning() ? c.status() : c.versions.empty() ? "Tries every amp here, and the NAM files in your Amps folder." : "Same tone, different amounts of dirt. Trust your ears.");
    auto bar = [&] (Rectangle<float> r, float v, Colour colour)
    { g.setColour (ui::background); g.fillRoundedRectangle (r, 3); g.setColour (colour); g.fillRoundedRectangle (r.withWidth (r.getWidth() * jlimit (0.0f, 1.0f, v)), 3); };
    if (c.isRecording()) { const float db = Decibels::gainToDecibels (inputLevel, -60.0f); bar ({ 66, 186, 330, 8 }, (db + 60) / 60, db > -1 ? ui::error : ui::accent); }
    if (c.isRunning()) bar ({ 66, 314, (float) getWidth() - 86, 10 }, jmax (0.02f, c.progress()), ui::accent);
}

void ClonePanel::resized()
{
    loadRef.setBounds (430, 26, 150, 36); playRef.setBounds (588, 26, 80, 36);
    record.setBounds (430, 116, 110, 36); loadTake.setBounds (548, 116, 120, 36); playTake.setBounds (676, 116, 80, 36);
    along.setBounds (426, 160, 260, 30);
    go.setBounds (430, 238, 150, 40);
    hearRef.setBounds (588, 240, 126, 36); hearClone.setBounds (722, 240, 122, 36);
    for (int i = 0; i < 3; ++i) version[(size_t) i].setBounds (68 + i * 260, 304, 252, 44);
}
