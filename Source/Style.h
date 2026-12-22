#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

// ============================================================================
//  RIGFORM-STILEN
//  Alla färger, typsnitt och mått bor här. Ändras något här ändras det överallt.
// ============================================================================
namespace ui
{
    const juce::Colour background { 0xff0b0b0d }, panel { 0xff141518 }, surface { 0xff1c1e23 }, border { 0xff2a2c32 },
                       accent { 0xff7095f4 }, accentHover { 0xff8aa8ff }, text { 0xffedeef2 }, secondary { 0xff90949f },
                       disabled { 0xff62656e }, error { 0xffe5484d }, success { 0xff65b88a };
    constexpr float buttonRadius = 5, panelRadius = 8;

    enum class Type { medium, semibold, mono };
    juce::Font font (float size, Type = Type::medium);
    juce::Font label (float size);                       // små versaler med lite luft mellan bokstäverna

    // Borstad metall, ritas en gång och sparas som bild
    void brushedPanel (juce::Graphics&, juce::Rectangle<float>);
    // Skalar ner en bild mjukt, så att små loggor inte blir kantiga
    void smoothImage (juce::Graphics&, const juce::Image&, juce::Rectangle<float>);
    void card (juce::Graphics&, juce::Rectangle<float>, bool active = false);
}

class RigLook : public juce::LookAndFeel_V4
{
public:
    RigLook();
    juce::Colour accent { ui::accent };                  // grått på avstängda pedaler

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
    juce::Font getSliderPopupFont (juce::Slider&) override { return ui::font (14, ui::Type::mono); }
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    void drawComboBox (juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return ui::font (14); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return ui::font (14); }
    juce::Font getLabelFont (juce::Label& l) override { return l.getFont(); }
    juce::Font getPopupMenuFont() override { return ui::font (14); }
    void drawPopupMenuBackground (juce::Graphics&, int, int) override;
    void drawPopupMenuSectionHeader (juce::Graphics&, const juce::Rectangle<int>&, const juce::String&) override;
    void fillTextEditorBackground (juce::Graphics&, int, int, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int, int, juce::TextEditor&) override;

private:
    const juce::Image& knobBody (int size);              // rattens metallyta, en bild per storlek på skärmen
    std::map<int, juce::Image> bodies;
};
