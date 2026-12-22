#pragma once
#include "PluginProcessor.h"
#include "Style.h"

// Kloningen: tre steg, uppifrån och ner.
class ClonePanel : public juce::Component
{
public:
    explicit ClonePanel (AmpProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();                                    // uppdateras av fönstrets klocka
    void drop (const juce::File&, int y);
    float inputLevel = 0;
    std::function<void (const juce::String&, bool)> say;    // meddelande, är det ett fel?
private:
    void pick (bool reference);
    void load (const juce::File&, bool reference);
    void toggle (CloneSession::Deck);
    AmpProcessor& proc;
    CloneSession& c;
    juce::TextButton loadRef { "Load song clip..." }, playRef { "Play" }, record { "Record" }, loadTake { "Load take..." }, playTake { "Play" },
                     go { "Clone it" }, hearRef { "Hear original" }, hearClone { "Hear clone" };
    juce::ToggleButton along { "Play the clip while I record" };
    std::array<juce::TextButton, 3> version;
    std::unique_ptr<juce::FileChooser> chooser;
};

// Själva panelen. Ritas alltid i 920x640 och skalas sedan till fönstret.
class AmpPanel : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    static constexpr int W = 920, H = 640;
    explicit AmpPanel (AmpProcessor&);
    ~AmpPanel() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    using APVTS = juce::AudioProcessorValueTreeState;
    struct Knob : juce::Slider
    {
        Knob() : juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox) {}
        juce::String name;
        std::unique_ptr<APVTS::SliderAttachment> link;
    };
    void timerCallback() override;
    void tapTempo();
    std::vector<juce::TextButton*> extras() { return { &wahMode, &wahSync, &choSync, &tapeButton, &stereoButton, &dlySync }; }
    juce::String drawnState;
    void updateMode();
    void drawTuner (juce::Graphics&, juce::Rectangle<float>);
    void stepTranspose (int);
    enum class View { amp, tuner, master, clone };
    void show (View);
    View view = View::amp;
    void refreshPresets();
    void choosePreset (int id);
    void nudgePreset (int);
    void savePreset (bool confirm);
    void showNotice (const juce::String&);
    int transpose() const { return juce::roundToInt (proc.params.getRawParameterValue ("transpose")->load()); }
    bool checkInput();
    void inputHelp();
    bool inputMuted = false;
    void browse (const juce::String& title, const juce::String& folder, const juce::String& types, std::function<juce::String (const juce::File&)>);
    void showResult (const juce::String& error);
    void meter (juce::Graphics&, juce::Rectangle<float>, float level) const;
    int mode() const { return (int) proc.params.getRawParameterValue ("mode")->load(); }

    AmpProcessor& proc;
    RigLook look;
    std::array<Knob, 8> knobs;
    std::array<juce::TextButton, 4> modeButtons;

    // En pedal: fotknapp med namnet på, plus en till tre rattar.
    struct Pedal
    {
        juce::Rectangle<int> area;
        RigLook look;
        juce::TextButton button;
        std::unique_ptr<APVTS::ButtonAttachment> link;
        std::vector<std::unique_ptr<Knob>> knobs;
    };
    std::vector<std::unique_ptr<Pedal>> pedals;
    juce::TextButton wahMode, tapeButton { "TAPE" }, stereoButton { "STEREO" }, wahSync { "SYNC" }, choSync { "SYNC" }, dlySync { "SYNC" };
    std::unique_ptr<APVTS::ButtonAttachment> tapeLink, stereoLink, wahSyncLink, choSyncLink, dlySyncLink, followLink;
    juce::Slider tempo { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
    std::unique_ptr<APVTS::SliderAttachment> tempoLink;
    juce::TextButton tap { "Tap" }, follow { "Host" };
    std::vector<double> taps;
    std::unique_ptr<juce::Drawable> logo; juce::Image developer;
    juce::TooltipWindow tips { this, 700 };
    std::array<Knob, 5> masterKnobs;
    juce::TextButton masterButton { "MASTER" }, cloneButton { "CLONE" };
    ClonePanel clonePanel;
    juce::ComboBox presets;
    juce::TextEditor presetName;
    juce::TextButton prevPreset { "<" }, nextPreset { ">" }, save { "Save" };
    juce::StringArray userNames;
    juce::String shownPreset;
    juce::ComboBox channel, cab, source;
    std::unique_ptr<APVTS::ComboBoxAttachment> channelLink, cabLink, sourceLink;
    juce::TextButton loadIR { "Load IR..." }, loadNam { "Load NAM..." }, audio { "Audio settings" }, report { "Copy report" },
                     tune { "Tuner" }, down { "-" }, up { "+" }, reset { "Reset" };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String message;
    bool messageIsError = true;
    juce::uint32 messageUntil = 0;
    int shownMode = -1, tunerAge = 99;
    Tuner::Reading reading;
    float needle = 0;
    float inLevel = 0, outLevel = 0;
};

class AmpEditor : public juce::AudioProcessorEditor
{
public:
    explicit AmpEditor (AmpProcessor& p) : AudioProcessorEditor (p), panel (p)
    {
        // I det fristående programmet får även Audio settings, Options och namnlisten vår stil.
        if (p.wrapperType == juce::AudioProcessor::wrapperType_Standalone) juce::LookAndFeel::setDefaultLookAndFeel (&*windowLook);
        addAndMakeVisible (panel);
        panel.setSize (AmpPanel::W, AmpPanel::H);
        setResizable (true, true);
        getConstrainer()->setFixedAspectRatio ((double) AmpPanel::W / AmpPanel::H);
        setResizeLimits (AmpPanel::W * 7 / 10, AmpPanel::H * 7 / 10, AmpPanel::W * 2, AmpPanel::H * 2);
        setSize (AmpPanel::W, AmpPanel::H);
    }
    ~AmpEditor() override { if (processor.wrapperType == juce::AudioProcessor::wrapperType_Standalone) juce::LookAndFeel::setDefaultLookAndFeel (nullptr); }
    // JUCE:s gula varningsrad ("input is muted") får våra färger
    void parentHierarchyChanged() override
    {
        if (processor.wrapperType != juce::AudioProcessor::wrapperType_Standalone || getParentComponent() == nullptr || strip.getParentComponent() != nullptr) return;
        for (auto* area : getParentComponent()->getChildren())
            if (area != this)
                for (auto* child : area->getChildren())
                    if (auto* l = dynamic_cast<juce::Label*> (child))
                    { l->setColour (juce::Label::textColourId, ui::text); area->addAndMakeVisible (strip, 0); strip.setBounds (0, 0, 4000, 200); return; }
    }
    void paint (juce::Graphics& g) override { g.fillAll (ui::background); }
    void resized() override { panel.setTransform (juce::AffineTransform::scale ((float) getWidth() / AmpPanel::W)); }
private:
    struct Strip : juce::Component
    {
        Strip() { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override { g.fillAll (ui::panel); g.setColour (ui::accent); g.fillRect (0, 0, 3, getHeight()); g.setColour (ui::border); g.fillRect (0, getParentHeight() - 1, getWidth(), 1); }
    } strip;
    juce::SharedResourcePointer<RigLook> windowLook;
    AmpPanel panel;
};
