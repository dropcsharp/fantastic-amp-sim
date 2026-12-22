#include "PluginEditor.h"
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
    r = r.withSizeKeepingCentre (jmin (r.getWidth(), r.getHeight()), jmin (r.getWidth(), r.getHeight())).reduced (4);
    const auto c = r.getCentre();
    const float rad = r.getWidth() / 2, ang = start + pos * (end - start);
    for (int i = 0; i <= 10; ++i)       // skalstreck
    {
        const float a = start + (float) i / 10 * (end - start);
        g.setColour (i <= roundToInt (pos * 10) ? accent : dim.withAlpha (0.5f));
        g.drawLine (Line<float> (c.getPointOnCircumference (rad - 5, a), c.getPointOnCircumference (rad, a)), 2.0f);
    }
    auto body = r.reduced (9);
    g.setColour (Colours::black.withAlpha (0.3f));
    g.fillEllipse (body.translated (0, 3));
    g.setGradientFill (ColourGradient (Colour (0xff423b34), c.x, body.getY(), Colour (0xff1a1714), c.x, body.getBottom(), false));
    g.fillEllipse (body);
    g.setColour (Colour (0xff5b5248));
    g.drawEllipse (body.reduced (0.75f), 1.5f);
    const float br = body.getWidth() / 2;
    g.setColour (Colours::white);
    g.drawLine (Line<float> (c.getPointOnCircumference (br * 0.45f, ang), c.getPointOnCircumference (br - 4, ang)), 3.5f);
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
    g.setFont (font (b.getClickingTogglesState() ? 17.0f : 14.5f, b.getClickingTogglesState()));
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
AmpPanel::AmpPanel (AmpProcessor& p) : proc (p)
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
    tune.setClickingTogglesState (true);
    tune.onClick = [this] { showTuner (tune.getToggleState()); };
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
    setLookAndFeel (nullptr);
}

void AmpPanel::showTuner (bool on)
{
    proc.tunerOn = on;
    for (auto& k : knobs) k.setVisible (! on);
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
    g.drawText (show ? notes[(reading.midi % 12 + 12) % 12] : "-", Rectangle<float> (c - 120, r.getY() + 18, 240, 84), Justification::centred);
    const Rectangle<float> bar (c - 260, r.getY() + 128, 520, 6);
    g.setColour (plateText.withAlpha (0.25f)); g.fillRoundedRectangle (bar, 3);
    for (int i = -5; i <= 5; ++i) g.fillRect (c + i * 52 - 1.0f, bar.getY() - (i == 0 ? 16.0f : 7.0f), 2.0f, i == 0 ? 38.0f : 20.0f);
    if (show)
    {
        g.setColour (ok ? accents[1] : accents[3]);
        g.fillEllipse (Rectangle<float> (22, 22).withCentre ({ c + needle * 5.2f, bar.getCentreY() }));
    }
    g.setColour (plateText); g.setFont (font (17, true));
    g.drawText (! show ? "Play one string" : ok ? "In tune" : needle < 0 ? "Too low, tighten the string" : "Too high, loosen the string",
                Rectangle<float> (c - 200, r.getY() + 162, 400, 24), Justification::centred);
    g.setFont (font (14));
    g.drawText ("Sound is muted while the tuner is open", Rectangle<float> (c - 200, r.getY() + 194, 400, 20), Justification::centred);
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
    knobs[7].setVisible (m != 0 && ! proc.tunerOn);     // gaten är för dist, inte akustiskt
    knobs[1].name = m == 0 ? "LEVEL" : "GAIN";
    repaint();
}

void AmpPanel::timerCallback()
{
    if (mode() != shownMode) updateMode();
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
    messageUntil = Time::getMillisecondCounter() + 6000;
    repaint();
}

bool AmpPanel::isInterestedInFileDrag (const StringArray& f)
{ return f.size() == 1 && File (f[0]).hasFileExtension ("wav;aif;aiff;flac;nam"); }

void AmpPanel::filesDropped (const StringArray& files, int, int)
{
    const File f (files[0]);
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
    g.setFont (font (27, true));
    g.drawText ("Dropcsharp's Fantastic Amp Sim", 28, 16, 560, 36, Justification::centredLeft);

    // Frontpanelen
    const Rectangle<float> front (28, 122, W - 56, 232);
    g.setGradientFill (ColourGradient (plate, 0, front.getY(), plate.darker (0.12f), 0, front.getBottom(), false));
    g.fillRoundedRectangle (front, 10);
    g.setColour (look.accent);
    g.fillRect (front.withHeight (5).reduced (12, 0));

    g.setFont (font (14.5f, true));
    g.setColour (plateText);
    if (proc.tunerOn) drawTuner (g, front);
    else for (auto& k : knobs)
        if (k.isVisible()) g.drawText (k.name, k.getBounds().withY (k.getBottom() + 2).withHeight (20).expanded (14, 0), Justification::centred);
    auto under = [] (const Component& c) { return Rectangle<float> ((float) c.getX(), (float) c.getBottom() + 28, (float) c.getWidth(), 8); };
    if (! proc.tunerOn) { meter (g, under (knobs[0]), inLevel); meter (g, under (knobs[6]), outLevel); }

    // Nedre raden
    auto label = [&] (const String& t, int x) { g.setColour (dim); g.setFont (font (14)); g.drawText (t, x, 374, 260, 20, Justification::centredLeft); };
    auto info  = [&] (const String& t, int x) { g.setColour (plate); g.setFont (font (14)); g.drawFittedText (t, x, 432, 268, 20, Justification::centredLeft, 1, 0.8f); };
    auto info2 = [&] (const String& t) { g.setColour (plate); g.setFont (font (14)); g.drawText (t, 290, 485, 500, 30, Justification::centredLeft); };
    label ("Guitar plugged into", 28);

    // Transponering
    const int st = transpose();
    g.setColour (dim); g.setFont (font (14));
    g.drawText ("Transpose", 28, 462, 160, 20, Justification::centredLeft);
    g.setColour (box); g.fillRoundedRectangle (72, 485, 72, 30, 5);
    g.setColour (st == 0 ? plate : look.accent); g.setFont (font (18, true));
    g.drawText (st > 0 ? "+" + String (st) : String (st), 72, 485, 72, 30, Justification::centred);
    static const char* tunings[] = { "E", "F", "F#", "G", "G#", "A", "A#", "B", "C", "C#", "D", "D#" };
    info2 (st == 0 ? String ("Off, your guitar sounds as it's tuned")
                   : "E standard now sounds like " + String (tunings[(st + 12) % 12]) + " standard" + (st == 12 ? ", one octave up" : st == -12 ? ", one octave down" : ""));
    if (mode() == 0)
    {
        label ("Acoustic IR", 220);
        const auto n = proc.fileName ("acousticIR");
        info (n.isEmpty() ? "No IR loaded" : n, 220);
    }
    else
    {
        label ("Cab", 220);
        label ("Amp", 580);
        if (cab.getSelectedId() == AmpProcessor::customCab + 1)
            info (proc.fileName ("cabIR").isEmpty() ? "No IR loaded, using 4x12 Modern" : proc.fileName ("cabIR"), 220);
        if (source.getSelectedId() == 2)
            info (proc.fileName ("nam").isEmpty() ? "No NAM loaded, using built-in" : proc.fileName ("nam"), 580);
    }
    if (message.isNotEmpty())
    {
        g.setColour (accents[3]); g.setFont (font (15, true));
        g.drawFittedText (message, 28, 528, W - 56, 24, Justification::centredLeft, 1, 0.8f);
    }
    g.setColour (dim); g.setFont (font (13));
    g.drawText ("Made by Lindberg Digital", W - 328, H - 34, 300, 20, Justification::centredRight);
    g.drawText ("v" JucePlugin_VersionString, 28, H - 34, 200, 20, Justification::centredLeft);
}

void AmpPanel::resized()
{
    audio.setBounds (W - 28 - 140, 18, 140, 32);
    tune.setBounds (audio.isVisible() ? W - 28 - 140 - 8 - 96 : W - 28 - 96, 18, 96, 32);
    down.setBounds (28, 484, 40, 32); up.setBounds (148, 484, 40, 32); reset.setBounds (200, 484, 76, 32);
    for (int i = 0; i < 4; ++i) modeButtons[(size_t) i].setBounds (28 + i * 218, 66, 210, 42);
    knobs[0].setBounds (42, 180, 84, 84);
    knobs[7].setBounds (134, 180, 84, 84);
    knobs[6].setBounds (W - 42 - 84, 180, 84, 84);
    for (int i = 0; i < 5; ++i) knobs[(size_t) i + 1].setBounds (232 + i * 108, 170, 104, 104);
    channel.setBounds (28, 396, 160, 32);
    cab.setBounds (220, 396, 180, 32);
    source.setBounds (580, 396, 150, 32);
    loadNam.setBounds (738, 396, 154, 32);
    loadIR.setBounds (408, 396, 120, 32);
}
