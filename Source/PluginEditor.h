#pragma once
#include "PluginProcessor.h"

// Utseendet på rattar, knappar och menyer.
class AmpLook : public juce::LookAndFeel_V4
{
public:
    AmpLook();
    juce::Colour accent { 0xffe8823a };
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
    void drawComboBox (juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return juce::Font (juce::FontOptions (15.0f)); }
};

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

// Själva panelen. Ritas alltid i 920x650 och skalas sedan till fönstret.
class AmpPanel : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    static constexpr int W = 920, H = 650;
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
    void browse (const juce::String& title, const juce::String& folder, const juce::String& types, std::function<juce::String (const juce::File&)>);
    void showResult (const juce::String& error);
    void meter (juce::Graphics&, juce::Rectangle<float>, float level) const;
    int mode() const { return (int) proc.params.getRawParameterValue ("mode")->load(); }

    AmpProcessor& proc;
    AmpLook look;
    std::array<Knob, 8> knobs;
    std::array<juce::TextButton, 4> modeButtons;

    // En pedal: fotknapp med namnet på, plus en till tre rattar.
    struct Pedal
    {
        juce::Rectangle<int> area; juce::Colour colour;
        AmpLook look;
        juce::TextButton button;
        std::unique_ptr<APVTS::ButtonAttachment> link;
        std::vector<std::unique_ptr<Knob>> knobs;
    };
    std::vector<std::unique_ptr<Pedal>> pedals;
    juce::TextButton wahMode, tapeButton { "TAPE" }, stereoButton { "STEREO" };
    std::unique_ptr<APVTS::ButtonAttachment> tapeLink, stereoLink;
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
    juce::TextButton loadIR { "Load IR..." }, loadNam { "Load NAM..." }, audio { "Audio settings" },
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
        addAndMakeVisible (panel);
        panel.setSize (AmpPanel::W, AmpPanel::H);
        setResizable (true, true);
        getConstrainer()->setFixedAspectRatio ((double) AmpPanel::W / AmpPanel::H);
        setResizeLimits (AmpPanel::W * 7 / 10, AmpPanel::H * 7 / 10, AmpPanel::W * 2, AmpPanel::H * 2);
        setSize (AmpPanel::W, AmpPanel::H);
    }
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff141210)); }
    void resized() override { panel.setTransform (juce::AffineTransform::scale ((float) getWidth() / AmpPanel::W)); }
private:
    AmpPanel panel;
};
