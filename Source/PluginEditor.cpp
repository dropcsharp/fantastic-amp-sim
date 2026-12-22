#include "PluginEditor.h"
#include "Presets.h"
#if JucePlugin_Build_Standalone && ! AMP_TEST
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
 #define HAS_STANDALONE 1
#endif

using namespace juce;

static const Colour ink (0xff141210), plate (0xffe9dfc8), plateText (0xff2b2621), dim (0xff9a9082), box (0xff26221e);
static const Colour accents[] = { Colour (0xffc99a4b), Colour (0xff3fa796), Colour (0xffe8823a), Colour (0xffd6453d) };
static Font font (float size, bool bold = false) { return Font (FontOptions (size, bold ? Font::bold : Font::plain)); }

// ---------------------------------------------------------------- utseende
AmpLook::AmpLook()
{
    setColour (ComboBox::textColourId, plate);
    setColour (PopupMenu::backgroundColourId, box);
    setColour (PopupMenu::textColourId, plate);
    setColour (PopupMenu::highlightedBackgroundColourId, Colour (0xff4a4138));
    setColour (PopupMenu::highlightedTextColourId, Colours::white);
}

void AmpLook::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float start, float end, Slider&)
{
    auto r = Rectangle<int> (x, y, w, h).toFloat();
    r = r.withSizeKeepingCentre (jmin (r.getWidth(), r.getHeight()), jmin (r.getWidth(), r.getHeight())).reduced (r.getWidth() < 60 ? 1.0f : 4.0f);
    const bool small = r.getWidth() < 60;
    const auto c = r.getCentre();
    const float rad = r.getWidth() / 2, ang = start + pos * (end - start);
    for (int i = 0; i <= 10; ++i)       // skalstreck
    {
        const float a = start + (float) i / 10 * (end - start);
        g.setColour (i <= roundToInt (pos * 10) ? accent : dim.withAlpha (0.5f));
        g.drawLine (Line<float> (c.getPointOnCircumference (rad - (small ? 3 : 5), a), c.getPointOnCircumference (rad, a)), small ? 1.5f : 2.0f);
    }
    auto body = r.reduced (small ? 5.0f : 9.0f);
    g.setColour (Colours::black.withAlpha (0.3f));
    g.fillEllipse (body.translated (0, 3));
    g.setGradientFill (ColourGradient (Colour (0xff423b34), c.x, body.getY(), Colour (0xff1a1714), c.x, body.getBottom(), false));
    g.fillEllipse (body);
    g.setColour (Colour (0xff5b5248));
    g.drawEllipse (body.reduced (0.75f), 1.5f);
    const float br = body.getWidth() / 2;
    g.setColour (Colours::white);
    g.drawLine (Line<float> (c.getPointOnCircumference (br * 0.45f, ang), c.getPointOnCircumference (br - (small ? 2 : 4), ang)), small ? 2.5f : 3.5f);
}

void AmpLook::drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (1);
    const bool on = b.getToggleState();
    g.setColour (on ? accent : (over || down ? box.brighter (0.15f) : box));
    g.fillRoundedRectangle (r, 5);
    if (! on) { g.setColour (Colour (0xff4a4138)); g.drawRoundedRectangle (r, 5, 1); }
}

void AmpLook::drawButtonText (Graphics& g, TextButton& b, bool, bool)
{
    g.setColour (b.getToggleState() ? ink : plate);
    g.setFont (font (b.getWidth() < 50 && b.getClickingTogglesState() ? 10.0f : b.getHeight() < 26 ? 11.5f : b.getHeight() < 30 ? 13.5f : b.getClickingTogglesState() ? 17.0f : 14.5f, b.getClickingTogglesState()));
    g.drawText (b.getButtonText(), b.getLocalBounds(), Justification::centred);
}

void AmpLook::drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox&)
{
    auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (1);
    g.setColour (box); g.fillRoundedRectangle (r, 5);
    g.setColour (Colour (0xff4a4138)); g.drawRoundedRectangle (r, 5, 1);
    Path p; p.addTriangle (w - 21.0f, h / 2 - 3.0f, w - 11.0f, h / 2 - 3.0f, w - 16.0f, h / 2 + 4.0f);
    g.setColour (accent); g.fillPath (p);
}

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
        k.setNumDecimalPlacesToDisplay (1);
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
            updateMode();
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
    struct P { const char* name; const char* id; uint32 colour; std::vector<K> knobs; };
    const std::vector<P> board {
        { "COMP",   "comp_on", 0xff5b8fd6, { {"comp_amt","AMOUNT"}, {"comp_lvl","LEVEL"} } },
        { "WAH",    "wah_on",  0xffa57bd8, { {"wah_sens","SENS"}, {"wah_q","PEAK"} } },
        { "DRIVE",  "drv_on",  0xff7fb85a, { {"drv_gain","DRIVE"}, {"drv_tone","TONE"}, {"drv_lvl","LEVEL"} } },
        { "BOOST",  "bst_on",  0xffe05a4f, { {"bst_db","BOOST"} } },
        { "DOUBLER","dbl_on",  0xffc98bb0, { {"dbl_spread","SPREAD"}, {"dbl_loose","LOOSE"} } },
        { "CHORUS", "cho_on",  0xff45b5c4, { {"cho_rate","RATE"}, {"cho_depth","DEPTH"}, {"cho_mix","MIX"} } },
        { "DELAY",  "dly_on",  0xffd9a441, { {"dly_time","TIME"}, {"dly_fb","REPEATS"}, {"dly_mix","MIX"} } },
        { "REVERB", "rev_on",  0xffb9b3a6, { {"rev_size","SIZE"}, {"rev_tone","TONE"}, {"rev_mix","MIX"} } } };
    for (auto& b : board)
    {
        auto d = std::make_unique<Pedal>();
        d->colour = Colour (b.colour);
        d->look.accent = d->colour;
        d->button.setButtonText (b.name);
        d->button.setClickingTogglesState (true);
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
            k->setNumDecimalPlacesToDisplay (id == "dly_time" ? 0 : 1);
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
    wahMode.setLookAndFeel (&pedals[1]->look);
    for (auto* b : { &tapeButton, &stereoButton }) { b->setClickingTogglesState (true); b->setLookAndFeel (&pedals[6]->look); }
    tapeLink = std::make_unique<APVTS::ButtonAttachment> (proc.params, "dly_tape", tapeButton);
    stereoLink = std::make_unique<APVTS::ButtonAttachment> (proc.params, "dly_ping", stereoButton);
    for (auto* b : { &wahMode, &tapeButton, &stereoButton }) addAndMakeVisible (b);

    // Master
    const char* mids[] = { "mst_comp", "mst_low", "mst_mid", "mst_high", "mst_loud" };
    const char* mnames[] = { "COMP", "LOW", "MID", "HIGH", "LOUDNESS" };
    for (size_t i = 0; i < 5; ++i)
    {
        auto& k = masterKnobs[i]; k.name = mnames[i]; k.setTitle (String ("Master ") + mnames[i]);
        k.link = std::make_unique<APVTS::SliderAttachment> (proc.params, mids[i], k);
        k.setDoubleClickReturnValue (true, 0); k.setPopupDisplayEnabled (true, false, this); k.setNumDecimalPlacesToDisplay (1);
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
    presetName.setColour (TextEditor::backgroundColourId, plate);
    presetName.setColour (TextEditor::textColourId, ink);
    presetName.setColour (TextEditor::highlightColourId, accents[2].withAlpha (0.5f));
    presetName.setFont (font (15));
    presetName.setInputRestrictions (60);
    presetName.setTextToShowWhenEmpty ("Name your sound", dim);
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
    }
   #endif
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
    for (auto* b : { &wahMode, &tapeButton, &stereoButton }) b->setLookAndFeel (nullptr);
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
    showNotice ("Saved in Documents/Dropcsharp Amp Sim/Presets");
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
    for (auto* b : { &wahMode, &tapeButton, &stereoButton }) b->setVisible (v != View::clone);
    clonePanel.setVisible (v == View::clone);
    updateMode();
}

void AmpPanel::stepTranspose (int d)     // 0 = tillbaka till normal
{
    auto* p = proc.params.getParameter ("transpose");
    p->setValueNotifyingHost (p->convertTo0to1 ((float) (d == 0 ? 0 : jlimit (-12, 12, transpose() + d))));
    repaint();
}

void AmpPanel::drawTuner (Graphics& g, Rectangle<float> r)
{
    static const char* notes[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const bool show = reading.valid || tunerAge < 30;
    const bool ok = show && std::abs (needle) < 4;
    const auto c = r.getCentreX();
    g.setColour (show ? (ok ? accents[1].darker (0.2f) : plateText) : dim);
    g.setFont (font (76, true));
    g.drawText (show ? notes[(reading.midi % 12 + 12) % 12] : "-", Rectangle<float> (c - 120, r.getY() + 8, 240, 76), Justification::centred);
    const Rectangle<float> bar (c - 260, r.getY() + 106, 520, 6);
    g.setColour (plateText.withAlpha (0.25f)); g.fillRoundedRectangle (bar, 3);
    for (int i = -5; i <= 5; ++i) g.fillRect (c + i * 52 - 1.0f, bar.getY() - (i == 0 ? 16.0f : 7.0f), 2.0f, i == 0 ? 38.0f : 20.0f);
    if (show)
    {
        g.setColour (ok ? accents[1] : accents[3]);
        g.fillEllipse (Rectangle<float> (22, 22).withCentre ({ c + needle * 5.2f, bar.getCentreY() }));
    }
    g.setColour (plateText); g.setFont (font (17, true));
    g.drawText (! show ? "Play one string" : ok ? "In tune" : needle < 0 ? "Too low, tighten the string" : "Too high, loosen the string",
                Rectangle<float> (c - 200, r.getY() + 130, 400, 24), Justification::centred);
    g.setFont (font (14));
    g.drawText ("Sound is muted while the tuner is open", Rectangle<float> (c - 200, r.getY() + 155, 400, 20), Justification::centred);
}

void AmpPanel::updateMode()
{
    const int m = mode();
    shownMode = m;
    modeButtons[(size_t) m].setToggleState (true, dontSendNotification);
    look.accent = accents[m];
    // Piezo är för akustisk gitarr: ingen amp och inget gitarrkabinett.
    cab.setVisible (m != 0);
    source.setVisible (m != 0);
    loadNam.setVisible (m != 0);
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
    repaint();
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

void AmpPanel::meter (Graphics& g, Rectangle<float> r, float level) const
{
    const float db = Decibels::gainToDecibels (level, -60.0f), fill = jlimit (0.0f, 1.0f, (db + 60) / 60);
    g.setColour (ink); g.fillRoundedRectangle (r, 3);
    g.setColour (db > -1 ? accents[3] : db > -8 ? accents[2] : accents[1]);
    g.fillRoundedRectangle (r.withWidth (r.getWidth() * fill), 3);
}

void AmpPanel::paint (Graphics& g)
{
    g.fillAll (ink);
    g.setColour (plate);
    g.setFont (font (22, true));
    g.drawText ("Dropcsharp's Fantastic Amp Sim", 28, 16, 340, 36, Justification::centredLeft);

    // Frontpanelen
    const Rectangle<float> front (28, 112, W - 56, 184);
    g.setGradientFill (ColourGradient (plate, 0, front.getY(), plate.darker (0.12f), 0, front.getBottom(), false));
    if (view != View::clone)
    {
        g.fillRoundedRectangle (front, 10);
        g.setColour (look.accent);
        g.fillRect (front.withHeight (5).reduced (12, 0));
    }

    g.setFont (font (14.5f, true));
    g.setColour (plateText);
    if (view == View::tuner) drawTuner (g, front);
    auto names = [&] (auto& list) { for (auto& k : list) if (k.isVisible()) g.drawText (k.name, k.getBounds().withY (k.getBottom() + 2).withHeight (20).expanded (14, 0), Justification::centred); };
    names (knobs); names (masterKnobs);
    if (view == View::master)
    { g.setFont (font (13)); g.drawText ("The final polish, after everything else. Zero means off.", 28, 266, W - 56, 20, Justification::centred); }
    auto under = [] (const Component& c) { return Rectangle<float> ((float) c.getX(), (float) c.getBottom() + 25, (float) c.getWidth(), 8); };
    if (view == View::amp) { meter (g, under (knobs[0]), inLevel); meter (g, under (knobs[6]), outLevel); }

    // Pedalbrädan
    if (view != View::clone) for (auto& d : pedals)
    {
        const bool on = d->button.getToggleState();
        const auto r = d->area.toFloat();
        g.setColour (on ? d->colour.withMultipliedSaturation (0.8f).withMultipliedBrightness (0.38f) : box);
        g.fillRoundedRectangle (r, 8);
        g.setColour (on ? d->colour : Colour (0xff4a4138));
        g.drawRoundedRectangle (r.reduced (0.75f), 8, 1.5f);
        g.setColour (on ? plate : dim); g.setFont (font (10.5f, true));
        for (auto& k : d->knobs)
            g.drawText (k->name, k->getBounds().withY (k->getBottom()).withHeight (14).expanded (6, 0), Justification::centred);
    }

    // Nedre raden
    auto label = [&] (const String& t, int x) { g.setColour (dim); g.setFont (font (14)); g.drawText (t, x, 498, 200, 20, Justification::centredLeft); };
    auto info  = [&] (const String& t, int x) { g.setColour (plate); g.setFont (font (14)); g.drawFittedText (t, x, 554, 232, 20, Justification::centredLeft, 1, 0.8f); };
    auto info2 = [&] (const String& t) { g.setColour (plate); g.setFont (font (14)); g.drawFittedText (t, 676, 554, 224, 20, Justification::centredLeft, 1, 0.75f); };
    label ("Guitar plugged into", 28);

    // Transponering
    const int st = transpose();
    g.setColour (dim); g.setFont (font (14));
    g.drawText ("Transpose", 676, 498, 160, 20, Justification::centredLeft);
    g.setColour (box); g.fillRoundedRectangle (716, 521, 56, 30, 5);
    g.setColour (st == 0 ? plate : look.accent); g.setFont (font (18, true));
    g.drawText (st > 0 ? "+" + String (st) : String (st), 716, 521, 56, 30, Justification::centred);
    static const char* tunings[] = { "E", "F", "F#", "G", "G#", "A", "A#", "B", "C", "C#", "D", "D#" };
    info2 (st == 0 ? String ("Off")
                   : "E standard sounds like " + String (tunings[(st + 12) % 12]) + " standard" + (st == 12 ? ", one octave up" : st == -12 ? ", one octave down" : ""));
    if (mode() == 0)
    {
        label ("Acoustic IR", 164);
        const auto n = proc.fileName ("acousticIR");
        info (n.isEmpty() ? "No IR loaded" : n, 164);
    }
    else
    {
        label ("Cab", 164);
        label ("Amp", 412);
        if (cab.getSelectedId() == AmpProcessor::customCab + 1)
            info (proc.fileName ("cabIR").isEmpty() ? "No IR loaded, using 4x12 Modern" : proc.fileName ("cabIR"), 164);
        if (source.getSelectedId() == 2)
            info (proc.fileName ("nam").isEmpty() ? "No NAM loaded, using built-in" : proc.fileName ("nam"), 412);
    }
    if (message.isNotEmpty())
    {
        g.setColour (messageIsError ? accents[3] : accents[1].brighter (0.3f)); g.setFont (font (15, true));
        g.drawFittedText (message, 28, 586, W - 56, 24, Justification::centredLeft, 1, 0.8f);
    }
    g.setColour (dim); g.setFont (font (13));
    g.drawText ("Made by Lindberg Digital", W - 328, H - 34, 300, 20, Justification::centredRight);
    g.drawText ("v" JucePlugin_VersionString, 28, H - 34, 200, 20, Justification::centredLeft);
}

void AmpPanel::resized()
{
    audio.setBounds (W - 28 - 118, 18, 118, 32);
    tune.setBounds (audio.isVisible() ? W - 28 - 118 - 6 - 72 : W - 28 - 72, 18, 72, 32);
    prevPreset.setBounds (376, 18, 28, 32); presets.setBounds (408, 18, 186, 32); presetName.setBounds (408, 18, 186, 32);
    nextPreset.setBounds (598, 18, 28, 32); save.setBounds (630, 18, 52, 32);
    for (int i = 0; i < (int) pedals.size(); ++i)
    {
        auto& d = *pedals[(size_t) i];
        d.area = { 28 + i * 109, 308, 101, 178 };
        d.button.setBounds (d.area.getX() + 7, d.area.getBottom() - 33, 87, 26);
        const int n = (int) d.knobs.size(), s = 44;
        for (int k = 0; k < n; ++k)
        {
            const bool lower = k == 2, one = n == 1;
            const int size = one ? 72 : s;
            const int cx = d.area.getX() + (one ? 50 : lower ? (i == 6 ? 26 : 50) : k == 0 ? 26 : 75);
            const int y = n < 3 ? d.area.getY() + (one ? 28 : i == 1 ? 16 : 40) : d.area.getY() + (lower ? 74 : 8);
            d.knobs[(size_t) k]->setBounds (cx - size / 2, y, size, size);
        }
    }
    down.setBounds (676, 520, 36, 32); up.setBounds (776, 520, 36, 32); reset.setBounds (820, 520, 72, 32);
    for (int i = 0; i < 4; ++i) modeButtons[(size_t) i].setBounds (28 + i * 152, 62, 146, 40);
    masterButton.setBounds (660, 62, 112, 40); cloneButton.setBounds (780, 62, 112, 40);
    for (int i = 0; i < 5; ++i) masterKnobs[(size_t) i].setBounds (118 + i * 146, 132, 100, 100);
    { const auto w = pedals[1]->area; wahMode.setBounds (w.getX() + 14, w.getY() + 96, 73, 24); }
    { const auto d = pedals[6]->area; tapeButton.setBounds (d.getX() + 50, d.getY() + 78, 46, 24); stereoButton.setBounds (d.getX() + 50, d.getY() + 106, 46, 24); }
    clonePanel.setBounds (28, 112, W - 56, 374);
    knobs[0].setBounds (42, 146, 84, 84);
    knobs[7].setBounds (134, 146, 84, 84);
    knobs[6].setBounds (W - 42 - 84, 146, 84, 84);
    for (int i = 0; i < 5; ++i) knobs[(size_t) i + 1].setBounds (232 + i * 108, 134, 104, 104);
    channel.setBounds (28, 520, 122, 32);
    cab.setBounds (164, 520, 142, 32);
    source.setBounds (412, 520, 126, 32);
    loadNam.setBounds (544, 520, 112, 32);
    loadIR.setBounds (312, 520, 84, 32);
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
    along.setColour (ToggleButton::textColourId, plate); along.setColour (ToggleButton::tickColourId, accents[2]); along.setColour (ToggleButton::tickDisabledColourId, dim);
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
    for (Component* b : std::initializer_list<Component*> { &loadRef, &playRef, &record, &loadTake, &playTake, &go }) b->setAlpha (b->isEnabled() ? 1.0f : 0.4f);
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
        g.setColour (box); g.fillRoundedRectangle (0, (float) y, (float) getWidth(), (float) h, 10);
        g.setColour (accents[2]); g.fillEllipse (18, (float) y + 18, 34, 34);
        g.setColour (ink); g.setFont (font (18, true)); g.drawText (String (n), 18, y + 18, 34, 34, Justification::centred);
        g.setColour (plate); g.setFont (font (17, true)); g.drawText (title, 68, y + 12, 330, 24, Justification::centredLeft);
        g.setColour (dim); g.setFont (font (13.5f)); g.drawFittedText (text, 68, y + 36, 350, 36, Justification::topLeft, 2, 0.9f);
    };
    step (1, 0, 88, "The sound you want", c.referenceName.isNotEmpty() ? c.referenceName : "5 to 12 seconds of guitar only. No drums, bass or vocals.");
    const auto seconds = [] (double s) { return String (s, 1) + " s"; };
    step (2, 96, 116, "You, playing the same thing", c.isRecording() ? "Recording " + seconds (c.recordedSeconds())
          : c.takeName.isNotEmpty() ? c.takeName + ", " + seconds ((double) c.take.size() / Cloner::rate) : "Play the same riff. It's recorded dry, whatever amp you hear.");
    step (3, 220, 154, "Clone", c.isRunning() ? c.status() : c.versions.empty() ? "Tries every amp here, and the NAM files in your Amps folder." : "Same tone, different amounts of dirt. Trust your ears.");
    if (c.isRecording())
    {
        const float db = Decibels::gainToDecibels (inputLevel, -60.0f);
        g.setColour (ink); g.fillRoundedRectangle (68, 186, 330, 8, 3);
        g.setColour (db > -1 ? accents[3] : db > -8 ? accents[2] : accents[1]); g.fillRoundedRectangle (68, 186, 330 * jlimit (0.0f, 1.0f, (db + 60) / 60), 8, 3);
    }
    if (c.isRunning())
    {
        g.setColour (ink); g.fillRoundedRectangle (68, 312, (float) getWidth() - 88, 12, 5);
        g.setColour (accents[2]); g.fillRoundedRectangle (68, 312, ((float) getWidth() - 88) * jlimit (0.02f, 1.0f, c.progress()), 12, 5);
    }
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
