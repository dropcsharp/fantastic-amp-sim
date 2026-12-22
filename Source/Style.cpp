#include "Style.h"
#include "BinaryData.h"
using namespace juce;

static Typeface::Ptr face (ui::Type t)
{
    static const Typeface::Ptr medium = Typeface::createSystemTypefaceFor (BinaryData::InterMedium_ttf, BinaryData::InterMedium_ttfSize),
                               semi   = Typeface::createSystemTypefaceFor (BinaryData::InterSemiBold_ttf, BinaryData::InterSemiBold_ttfSize),
                               mono   = Typeface::createSystemTypefaceFor (BinaryData::IBMPlexMonoMedium_ttf, BinaryData::IBMPlexMonoMedium_ttfSize);
    return t == ui::Type::mono ? mono : t == ui::Type::semibold ? semi : medium;
}

Font ui::font (float size, Type t) { return Font (FontOptions (face (t)).withHeight (size * (t == Type::mono ? 1.15f : 1.12f))); }
Font ui::label (float size) { return font (size, Type::semibold).withExtraKerningFactor (0.045f); }

void ui::brushedPanel (Graphics& g, Rectangle<float> r)
{
    static const Image metal = []       // vågräta borstdrag, dubbel upplösning för skarpa skärmar
    {
        const int w = 1728, h = 380; Image im (Image::RGB, w, h, true); Image::BitmapData d (im, Image::BitmapData::writeOnly); Random rnd (4);
        for (int y = 0; y < h; ++y)
        {
            const float line = rnd.nextFloat() - 0.5f; float run = 0;
            for (int x = 0; x < w; ++x)
            {
                run += 0.035f * (rnd.nextFloat() - 0.5f - run);
                const float v = (float) y / h, light = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * (0.15f + 0.7f * (float) x / w));
                const float b = 36 - 12 * v + 6 * light + line * 3.4f + run * 20;
                d.setPixelColour (x, y, Colour ((uint8) jlimit (0.0f, 255.0f, b), (uint8) jlimit (0.0f, 255.0f, b + 1), (uint8) jlimit (0.0f, 255.0f, b + 4)));
            }
        }
        return im;
    }();
    Graphics::ScopedSaveState s (g);
    Path p; p.addRoundedRectangle (r, panelRadius);
    g.reduceClipRegion (p);
    g.setImageResamplingQuality (Graphics::highResamplingQuality);
    g.drawImage (metal, r);
    g.setColour (border.brighter (0.1f)); g.drawRoundedRectangle (r.reduced (0.5f), panelRadius, 1);
    g.setColour (Colours::white.withAlpha (0.05f)); g.fillRect (r.withHeight (1).translated (0, 1).reduced (panelRadius, 0));
}

void ui::smoothImage (Graphics& g, const Image& source, Rectangle<float> r)
{
    static std::map<int, Image> ready;
    const float scale = jmin (r.getWidth() / (float) source.getWidth(), r.getHeight() / (float) source.getHeight()), screen = g.getInternalContext().getPhysicalPixelScaleFactor();
    const int w = jlimit (8, source.getWidth(), roundToInt ((float) source.getWidth() * scale * screen)), h = jmax (1, roundToInt ((float) w * (float) source.getHeight() / (float) source.getWidth()));
    auto& im = ready[w];
    if (! im.isValid())
    {
        im = source;            // halvera flera gånger, då räknas alla pixlar med
        while (im.getWidth() / 2 > w) im = im.rescaled (im.getWidth() / 2, im.getHeight() / 2, Graphics::highResamplingQuality);
        im = im.rescaled (w, h, Graphics::highResamplingQuality);
    }
    const float dw = (float) source.getWidth() * scale, dh = (float) source.getHeight() * scale;
    g.setImageResamplingQuality (Graphics::highResamplingQuality);
    g.drawImage (im, { r.getRight() - dw, r.getCentreY() - dh / 2, dw, dh });
}

void ui::card (Graphics& g, Rectangle<float> r, bool active)
{
    g.setColour (panel); g.fillRoundedRectangle (r, panelRadius);
    g.setColour (active ? ui::accent : border); g.drawRoundedRectangle (r.reduced (0.75f), panelRadius, active ? 1.5f : 1.0f);
}

RigLook::RigLook()
{
    setColourScheme ({ ui::background, ui::surface, ui::surface, ui::border, ui::text, ui::accent, ui::background, ui::accent, ui::text });
    setColour (ResizableWindow::backgroundColourId, ui::background);
    setColour (DocumentWindow::textColourId, ui::text);
    setColour (ComboBox::textColourId, ui::text);
    setColour (ComboBox::backgroundColourId, ui::surface);
    setColour (ComboBox::outlineColourId, ui::border);
    setColour (ComboBox::arrowColourId, ui::accent);
    setColour (TextButton::buttonColourId, ui::surface);
    setColour (TextButton::textColourOffId, ui::text);
    setColour (PopupMenu::backgroundColourId, ui::surface);
    setColour (PopupMenu::textColourId, ui::text);
    setColour (PopupMenu::headerTextColourId, ui::secondary);
    setColour (PopupMenu::highlightedBackgroundColourId, ui::accent);
    setColour (PopupMenu::highlightedTextColourId, ui::background);
    setColour (TextEditor::backgroundColourId, ui::surface);
    setColour (TextEditor::textColourId, ui::text);
    setColour (TextEditor::outlineColourId, ui::border);
    setColour (TextEditor::focusedOutlineColourId, ui::accent);
    setColour (TextEditor::highlightColourId, ui::accent.withAlpha (0.4f));
    setColour (TextEditor::highlightedTextColourId, ui::text);
    setColour (CaretComponent::caretColourId, ui::accent);
    setColour (Label::textColourId, ui::text);
    setColour (ToggleButton::textColourId, ui::text);
    setColour (ToggleButton::tickColourId, ui::accent);
    setColour (ToggleButton::tickDisabledColourId, ui::secondary);
    setColour (ListBox::backgroundColourId, ui::panel);
    setColour (ListBox::outlineColourId, ui::border);
    setColour (ListBox::textColourId, ui::text);
    setColour (TooltipWindow::backgroundColourId, ui::surface);
    setColour (TooltipWindow::textColourId, ui::text);
    setColour (TooltipWindow::outlineColourId, ui::border);
    setColour (BubbleComponent::backgroundColourId, ui::surface);
    setColour (BubbleComponent::outlineColourId, ui::accent);
    setColour (AlertWindow::backgroundColourId, ui::panel);
    setColour (AlertWindow::textColourId, ui::text);
    setColour (AlertWindow::outlineColourId, ui::border);
}

// Standardtypsnittet i dialogrutor och menyer blir också Inter
Typeface::Ptr RigLook::getTypefaceForFont (const Font& f)
{
    if (f.getTypefaceName() == Font::getDefaultSansSerifFontName()) return face (f.isBold() ? ui::Type::semibold : ui::Type::medium);
    return LookAndFeel_V4::getTypefaceForFont (f);
}

const Image& RigLook::knobBody (int size)
{
    auto& im = bodies[size];
    if (im.isValid()) return im;
    const int n = size;
    im = Image (Image::ARGB, n, n, true);
    Image::BitmapData d (im, Image::BitmapData::writeOnly);
    Random rnd (9); std::vector<float> ring ((size_t) n + 2); for (auto& v : ring) v = rnd.nextFloat() - 0.5f;
    const float c = (float) n / 2, outer = c - 1, cap = outer * 0.86f, unit = (float) n / 80; const int teeth = size > 70 ? 60 : 36;
    for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x)
    {
        const float dx = (float) x + 0.5f - c, dy = (float) y + 0.5f - c, r = std::sqrt (dx * dx + dy * dy), a = std::atan2 (dy, dx);
        if (r > outer + 1) continue;
        const float top = 0.5f - 0.5f * dy / outer;          // ljuset kommer uppifrån
        // Kanten är räfflad, locket är svarvat: ljuset delar sig i två svaga kilar.
        const float grip = 14 + 16 * top + 8 * std::cos (a * (float) teeth) * jlimit (0.0f, 1.0f, (r - cap) / jmax (1.0f, unit));
        const float sheen = std::pow (std::abs (std::cos (a - 0.9f)), 7.0f) * 26 + std::pow (std::abs (std::cos (a + 0.75f)), 9.0f) * 12;
        float lid = 33 + 14 * top + sheen * jmin (1.0f, r / (cap * 0.5f)) + ring[(size_t) (r / jmax (1.0f, unit * 0.5f))] * 5;
        lid += 34 * top * jlimit (0.0f, 1.0f, 1 - std::abs (r - cap + unit) / jmax (1.0f, unit));          // tunn ljus fas runt locket
        const float t = jlimit (0.0f, 1.0f, cap - r + 0.5f), v = grip + t * (lid - grip), alpha = jlimit (0.0f, 1.0f, outer - r + 0.5f);
        d.setPixelColour (x, y, Colour::fromRGBA ((uint8) jlimit (0.0f, 255.0f, v), (uint8) jlimit (0.0f, 255.0f, v + 0.5f), (uint8) jlimit (0.0f, 255.0f, v + 3), (uint8) (alpha * 255)));
    }
    return im;
}

void RigLook::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float start, float end, Slider& s)
{
    const float side = (float) jmin (w, h); const bool small = side < 60, hot = s.isMouseOverOrDragging() && s.isEnabled();
    const auto c = Rectangle<int> (x, y, w, h).toFloat().getCentre();
    const float rad = side / 2 - 1, tick = small ? 2.5f : 5, arc = rad - tick - (small ? 2 : 4), body = arc - (small ? 2.5f : 5);
    const auto colour = hot && accent == ui::accent ? ui::accentHover : accent;
    const float now = start + pos * (end - start);

    g.setColour (ui::disabled.withAlpha (0.8f));
    for (int i = 0; i <= 10; ++i)
    { const float a = start + (float) i / 10 * (end - start); g.drawLine (Line<float> (c.getPointOnCircumference (rad - tick, a), c.getPointOnCircumference (rad, a)), small ? 1.0f : 1.4f); }

    const float width = small ? 2.0f : 3.0f; Path track, value;
    track.addCentredArc (c.x, c.y, arc, arc, 0, start, end, true);
    g.setColour (ui::background.withAlpha (0.8f)); g.strokePath (track, PathStrokeType (width, PathStrokeType::curved, PathStrokeType::rounded));
    // Rattar med noll i mitten (t.ex. EQ i dB) fylls från mitten
    const float zero = s.getMinimum() < 0 && s.getMaximum() > 0 && approximatelyEqual (s.getMinimum(), -s.getMaximum()) ? (start + end) / 2 : start;
    value.addCentredArc (c.x, c.y, arc, arc, 0, jmin (zero, now), jmax (zero, now), true);
    g.setColour (colour); g.strokePath (value, PathStrokeType (width, PathStrokeType::curved, PathStrokeType::rounded));

    const auto disc = Rectangle<float> (body * 2, body * 2).withCentre (c);
    g.setGradientFill (ColourGradient (Colours::black.withAlpha (0.55f), c.x, c.y + body * 0.25f, Colours::transparentBlack, c.x, c.y + body * 1.3f, true));
    g.fillEllipse (disc.translated (0, body * 0.12f).expanded (body * 0.06f));
    g.setImageResamplingQuality (Graphics::highResamplingQuality);
    g.drawImage (knobBody (jlimit (8, 600, roundToInt (body * 2 * g.getInternalContext().getPhysicalPixelScaleFactor()))), disc);
    if (hot) { g.setColour (Colours::white.withAlpha (s.isMouseButtonDown() ? 0.09f : 0.045f)); g.fillEllipse (disc); }

    g.setColour (accent == ui::accent ? Colours::white : ui::secondary);
    g.drawLine (Line<float> (c.getPointOnCircumference (body * 0.46f, now), c.getPointOnCircumference (body * 0.82f, now)), small ? 2.2f : 3.2f);
}

// BPM-rutan: dra i sidled eller dubbelklicka och skriv
void RigLook::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float p, float lo, float hi, Slider::SliderStyle style, Slider& s)
{
    if (style != Slider::LinearBar) { LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, p, lo, hi, style, s); return; }
    const auto r = Rectangle<int> (x, y, w, h).toFloat().reduced (0.5f);
    g.setColour (s.isEnabled() && s.isMouseOverOrDragging (true) ? ui::surface.brighter (0.06f) : ui::surface); g.fillRoundedRectangle (r, ui::buttonRadius);
    g.setColour (ui::border); g.drawRoundedRectangle (r, ui::buttonRadius, 1);
}

Label* RigLook::createSliderTextBox (Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setFont (ui::font (14, ui::Type::mono));
    l->setColour (Label::textColourId, ui::text); l->setColour (Label::outlineColourId, Colours::transparentBlack);
    l->setColour (Label::textWhenEditingColourId, ui::text);
    return l;
}

void RigLook::drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down)
{
    const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = b.getToggleState(), live = b.isEnabled();
    if (on && b.getProperties().contains ("soft"))      // vald, men en annan vy visas just nu
    { g.setColour (over ? ui::surface.brighter (0.07f) : ui::surface); g.fillRoundedRectangle (r, ui::buttonRadius); g.setColour (ui::accent); g.drawRoundedRectangle (r.reduced (0.25f), ui::buttonRadius, 1.3f); return; }
    auto fill = on ? (over ? ui::accentHover : ui::accent) : ui::surface;
    if (live && ! on && over) fill = fill.brighter (0.07f);
    if (live && down) fill = fill.darker (0.12f);
    g.setColour (fill); g.fillRoundedRectangle (r, ui::buttonRadius);
    if (! on) { g.setColour (over && live ? ui::disabled : ui::border); g.drawRoundedRectangle (r, ui::buttonRadius, 1); }
    if (b.hasKeyboardFocus (true)) { g.setColour (ui::accentHover.withAlpha (0.8f)); g.drawRoundedRectangle (r.reduced (1.5f), ui::buttonRadius - 1, 1); }
}

void RigLook::drawButtonText (Graphics& g, TextButton& b, bool, bool)
{
    const bool on = b.getToggleState();
    const float size = (float) b.getProperties().getWithDefault ("size", 13.5);
    const bool caps = b.getProperties().contains ("caps");
    const auto f = caps ? ui::label (size) : ui::font (size, on ? ui::Type::semibold : ui::Type::medium);
    g.setColour (! b.isEnabled() ? ui::disabled : on ? (b.getProperties().contains ("soft") ? ui::accent : ui::background) : ui::text);
    g.setFont (f);
    auto r = b.getLocalBounds().toFloat();
    if (on && b.getProperties().contains ("lamp"))       // liten lampa på aktiva pedaler
    {
        const float tw = GlyphArrangement::getStringWidth (f, b.getButtonText()), left = r.getCentreX() - tw / 2 - 5;
        g.fillEllipse (Rectangle<float> (6, 6).withCentre ({ left - 1, r.getCentreY() })); r.translate (5, 0);
    }
    g.drawFittedText (b.getButtonText(), r.toNearestInt().reduced (3, 0), Justification::centred, 1, 0.8f);
}

void RigLook::drawToggleButton (Graphics& g, ToggleButton& b, bool over, bool)
{
    const auto box = Rectangle<float> (1, (float) b.getHeight() / 2 - 8, 16, 16);
    const bool on = b.getToggleState();
    g.setColour (on ? (over ? ui::accentHover : ui::accent) : ui::surface); g.fillRoundedRectangle (box, 4);
    if (! on) { g.setColour (over ? ui::disabled : ui::border.brighter (0.3f)); g.drawRoundedRectangle (box.reduced (0.5f), 4, 1); }
    if (on)
    { Path p; p.startNewSubPath (box.getX() + 4, box.getCentreY()); p.lineTo (box.getX() + 7, box.getCentreY() + 3); p.lineTo (box.getX() + 12, box.getCentreY() - 3.5f);
      g.setColour (ui::background); g.strokePath (p, PathStrokeType (2, PathStrokeType::curved, PathStrokeType::rounded)); }
    g.setColour (b.isEnabled() ? ui::text : ui::disabled); g.setFont (ui::font (13.5f));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft (25), Justification::centredLeft, 2, 0.9f);
}

void RigLook::drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& c)
{
    const auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f); const bool over = c.isMouseOver (true) && c.isEnabled();
    g.setColour (over ? ui::surface.brighter (0.07f) : ui::surface); g.fillRoundedRectangle (r, ui::buttonRadius);
    g.setColour (c.isPopupActive() ? ui::accent : over ? ui::disabled : ui::border); g.drawRoundedRectangle (r, ui::buttonRadius, 1);
    Path p; const float cx = (float) w - 15, cy = (float) h / 2; p.startNewSubPath (cx - 4, cy - 2); p.lineTo (cx, cy + 2.5f); p.lineTo (cx + 4, cy - 2);
    g.setColour (c.isEnabled() ? ui::accent : ui::disabled); g.strokePath (p, PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));
}

void RigLook::positionComboBoxText (ComboBox& c, Label& l) { l.setBounds (6, 1, c.getWidth() - 30, c.getHeight() - 2); l.setFont (getComboBoxFont (c)); l.setMinimumHorizontalScale (0.8f); }

void RigLook::drawPopupMenuBackground (Graphics& g, int w, int h)
{ g.fillAll (ui::surface); g.setColour (ui::border.brighter (0.15f)); g.drawRect (0, 0, w, h); }

void RigLook::drawPopupMenuSectionHeader (Graphics& g, const Rectangle<int>& r, const String& t)
{ g.setColour (ui::secondary); g.setFont (ui::label (11)); g.drawFittedText (t.toUpperCase(), r.reduced (12, 0), Justification::centredLeft, 1); }

void RigLook::fillTextEditorBackground (Graphics& g, int w, int h, TextEditor& e)
{ g.setColour (e.findColour (TextEditor::backgroundColourId)); g.fillRoundedRectangle (Rectangle<int> (w, h).toFloat().reduced (0.5f), ui::buttonRadius); }

void RigLook::drawTextEditorOutline (Graphics& g, int w, int h, TextEditor& e)
{ g.setColour (e.hasKeyboardFocus (true) ? ui::accent : ui::border); g.drawRoundedRectangle (Rectangle<int> (w, h).toFloat().reduced (0.5f), ui::buttonRadius, 1); }
