#include "Skin.h"
#include "BinaryData.h"

namespace hz::skin
{
//==============================================================================
namespace
{
    juce::Typeface::Ptr load (const void* data, int size)
    {
        return juce::Typeface::createSystemTypefaceFor (data, (size_t) size);
    }

    juce::Typeface::Ptr tfLogo()  { static auto t = load (BinaryData::PermanentMarkerRegular_ttf, BinaryData::PermanentMarkerRegular_ttfSize); return t; }
    juce::Typeface::Ptr tfLabel() { static auto t = load (BinaryData::RajdhaniSemiBold_ttf, BinaryData::RajdhaniSemiBold_ttfSize); return t; }
    juce::Typeface::Ptr tfBold()  { static auto t = load (BinaryData::RajdhaniBold_ttf, BinaryData::RajdhaniBold_ttfSize); return t; }
    juce::Typeface::Ptr tfMono()  { static auto t = load (BinaryData::ShareTechMonoRegular_ttf, BinaryData::ShareTechMonoRegular_ttfSize); return t; }
}

// House style: the stock fonts are reshaped at draw time (tracking, slant, width) so the
// look is PHANTOMWAVS' own without modifying the font files themselves.
juce::Font Fonts::logo (float h)      { return juce::Font (juce::FontOptions (tfLogo()).withHeight (h)).withExtraKerningFactor (-0.02f).withHorizontalScale (1.08f); }
juce::Font Fonts::label (float h)     { return juce::Font (juce::FontOptions (tfLabel()).withHeight (h)).withExtraKerningFactor (0.10f); }
juce::Font Fonts::labelBold (float h) { return juce::Font (juce::FontOptions (tfBold()).withHeight (h)).withExtraKerningFactor (0.12f); }
juce::Font Fonts::mono (float h)      { return juce::Font (juce::FontOptions (tfMono()).withHeight (h)).withExtraKerningFactor (0.04f).withHorizontalScale (0.94f); }

juce::Image nebula()
{
    static juce::Image img = juce::ImageCache::getFromMemory (BinaryData::nebula_jpg, BinaryData::nebula_jpgSize);
    return img;
}

void setAccent (juce::Component& c, juce::Colour a) { c.getProperties().set ("accent", (juce::int64) a.getARGB()); }

juce::Colour accentOf (const juce::Component& c, juce::Colour fallback)
{
    const auto v = c.getProperties()["accent"];
    return v.isVoid() ? fallback : juce::Colour ((juce::uint32) (juce::int64) v);
}

void glowStroke (juce::Graphics& g, const juce::Path& p, juce::Colour c, float width, float amount)
{
    for (int i = 4; i >= 1; --i)
    {
        g.setColour (c.withAlpha (0.07f * amount * (float) (5 - i)));
        g.strokePath (p, juce::PathStrokeType (width + (float) i * 3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setColour (c);
    g.strokePath (p, juce::PathStrokeType (width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (juce::Colours::white.withAlpha (0.35f * amount));
    g.strokePath (p, juce::PathStrokeType (width * 0.35f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void drawPlate (juce::Graphics& g, juce::Rectangle<float> r, float corner, bool screws)
{
    // Drop shadow
    juce::DropShadow (juce::Colours::black.withAlpha (0.7f), 14, { 0, 5 }).drawForRectangle (g, r.toNearestInt());

    juce::ColourGradient face (col::plateHi, r.getX(), r.getY(), col::plate.darker (0.3f), r.getX(), r.getBottom(), false);
    g.setGradientFill (face);
    g.fillRoundedRectangle (r, corner);

    // Worn bronze rim
    juce::ColourGradient rim (col::rim.brighter (0.4f), r.getX(), r.getY(), col::rim.darker (0.7f), r.getRight(), r.getBottom(), false);
    g.setGradientFill (rim);
    g.drawRoundedRectangle (r.reduced (0.75f), corner, 1.6f);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawRoundedRectangle (r.reduced (2.5f), corner - 2.0f, 1.0f);

    if (screws)
    {
        auto screw = [&] (float x, float y)
        {
            juce::ColourGradient sg (juce::Colour (0xff8a7462), x - 3, y - 3, juce::Colour (0xff2a1f18), x + 3, y + 3, false);
            g.setGradientFill (sg);
            g.fillEllipse (x - 4.0f, y - 4.0f, 8.0f, 8.0f);
            g.setColour (juce::Colours::black.withAlpha (0.7f));
            g.drawLine (x - 2.6f, y - 1.0f, x + 2.6f, y + 1.0f, 1.1f);
        };
        const float in = 9.0f;
        screw (r.getX() + in, r.getY() + in);
        screw (r.getRight() - in, r.getY() + in);
        screw (r.getX() + in, r.getBottom() - in);
        screw (r.getRight() - in, r.getBottom() - in);
    }
}

//==============================================================================
LookAndFeel::LookAndFeel()
{
    setColour (juce::PopupMenu::backgroundColourId, col::plate);
    setColour (juce::PopupMenu::textColourId, col::cream);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, col::orange.withAlpha (0.35f));
    setColour (juce::PopupMenu::highlightedTextColourId, col::cream);
    setColour (juce::Label::textColourId, col::cream);
    setColour (juce::Slider::textBoxTextColourId, col::cream);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::TextButton::textColourOffId, col::cream);
    setColour (juce::TextButton::textColourOnId, col::cream);
    setDefaultSansSerifTypeface (tfLabel());
}

void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                    float start, float end, juce::Slider& s)
{
    const auto accent = accentOf (s, col::amber);
    const bool on = s.isEnabled();
    const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat();
    const float size = juce::jmin (bounds.getWidth(), bounds.getHeight());
    const auto c = bounds.getCentre();
    const float rOuter = size * 0.5f - 4.0f;
    const float arcR = rOuter - 3.0f;
    const float angle = start + pos * (end - start);

    // Track
    juce::Path track;
    track.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, start, end, true);
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.strokePath (track, juce::PathStrokeType (size * 0.085f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Glowing value arc (bipolar knobs fill from the centre)
    const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
    const float from = bipolar ? (start + end) * 0.5f : start;
    if (std::abs (angle - from) > 0.01f)
    {
        juce::Path arc;
        arc.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, juce::jmin (from, angle), juce::jmax (from, angle), true);
        glowStroke (g, arc, on ? accent : accent.withSaturation (0.0f).withAlpha (0.4f), size * 0.07f, on ? 1.0f : 0.2f);
    }

    // Knob body: dark machined cap with a soft highlight
    const float bodyR = arcR - size * 0.11f;
    juce::DropShadow (juce::Colours::black.withAlpha (0.8f), (int) (size * 0.12f), { 0, (int) (size * 0.04f) })
        .drawForPath (g, [&] { juce::Path p; p.addEllipse (c.x - bodyR, c.y - bodyR, bodyR * 2, bodyR * 2); return p; }());
    juce::ColourGradient cap (juce::Colour (0xff3a302b), c.x - bodyR * 0.6f, c.y - bodyR * 0.8f,
                              juce::Colour (0xff0d0a09), c.x + bodyR * 0.6f, c.y + bodyR, true);
    g.setGradientFill (cap);
    g.fillEllipse (c.x - bodyR, c.y - bodyR, bodyR * 2, bodyR * 2);
    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.drawEllipse (c.x - bodyR, c.y - bodyR, bodyR * 2, bodyR * 2, 1.0f);

    // Pointer
    juce::Path ptr;
    const float pw = juce::jmax (2.0f, size * 0.04f);
    ptr.addRoundedRectangle (-pw * 0.5f, -bodyR * 0.92f, pw, bodyR * 0.45f, pw * 0.5f);
    ptr.applyTransform (juce::AffineTransform::rotation (angle).translated (c));
    g.setColour (on ? col::cream : col::dim);
    g.fillPath (ptr);
}

void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool hover, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (2.0f);
    const auto accent = accentOf (b, col::amber);
    const bool lit = b.getToggleState();
    const bool on = b.isEnabled();
    const float corner = juce::jmin (10.0f, r.getHeight() * 0.25f);

    // Lit buttons glow from inside, like the mockup's keys.
    if (lit && on)
        for (int i = 3; i >= 1; --i)
        {
            g.setColour (accent.withAlpha (0.10f * (float) (4 - i)));
            g.fillRoundedRectangle (r.expanded ((float) i * 2.5f), corner + (float) i * 2.5f);
        }

    juce::ColourGradient body (lit ? accent.withMultipliedBrightness (0.55f) : juce::Colour (0xff3b2f2a),
                               r.getX(), r.getY(),
                               lit ? accent.withMultipliedBrightness (0.25f) : juce::Colour (0xff17110e),
                               r.getX(), r.getBottom(), false);
    g.setGradientFill (body);
    g.fillRoundedRectangle (r, corner);

    if (lit) { g.setColour (accent.withAlpha (0.35f)); g.fillRoundedRectangle (r.reduced (3.0f), corner); }

    g.setColour (juce::Colours::white.withAlpha (down ? 0.02f : 0.10f));   // top bevel
    g.fillRoundedRectangle (r.withHeight (r.getHeight() * 0.45f).reduced (2.0f, 1.0f), corner);

    g.setColour (on ? accent.withAlpha (lit ? 1.0f : (hover ? 0.85f : 0.55f)) : accent.withAlpha (0.2f));
    g.drawRoundedRectangle (r, corner, lit ? 2.0f : 1.4f);
}

void LookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    const bool on = b.isEnabled();
    g.setFont (Fonts::labelBold (juce::jlimit (12.0f, 20.0f, (float) b.getHeight() * 0.42f)));
    g.setColour (on ? (b.getToggleState() ? juce::Colours::white : col::cream) : col::dim.withAlpha (0.35f));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (4, 2), juce::Justification::centred, 2);
}

void LookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool hover, bool)
{
    const auto accent = accentOf (b, col::gold);
    const float box = juce::jmin (20.0f, (float) b.getHeight() - 6.0f);
    auto r = juce::Rectangle<float> (3.0f, ((float) b.getHeight() - box) * 0.5f, box, box);
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillRoundedRectangle (r, 4.0f);
    if (b.getToggleState())
    {
        for (int i = 3; i >= 1; --i)
        {
            g.setColour (accent.withAlpha (0.12f * (float) (4 - i)));
            g.fillRoundedRectangle (r.expanded ((float) i * 2.0f), 4.0f + (float) i * 2.0f);
        }
        g.setColour (accent);
        g.fillRoundedRectangle (r.reduced (3.0f), 3.0f);
    }
    g.setColour (accent.withAlpha (hover ? 0.9f : 0.6f));
    g.drawRoundedRectangle (r, 4.0f, 1.4f);

    g.setColour (col::cream);
    g.setFont (Fonts::labelBold (17.0f));
    g.drawText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft ((int) box + 10), juce::Justification::centredLeft);
}

void LookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto accent = accentOf (box, col::amber);
    auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (1.0f);
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (accent.withAlpha (0.7f));
    g.drawRoundedRectangle (r, 8.0f, 1.3f);
    juce::Path arrow;
    const float ax = (float) w - 16.0f, ay = (float) h * 0.5f;
    arrow.addTriangle (ax - 5.0f, ay - 2.5f, ax + 5.0f, ay - 2.5f, ax, ay + 3.5f);
    g.setColour (accent);
    g.fillPath (arrow);
}

void LookAndFeel::drawLabel (juce::Graphics& g, juce::Label& l)
{
    g.setColour (l.findColour (juce::Label::textColourId).withMultipliedAlpha (l.isEnabled() ? 1.0f : 0.4f));
    g.setFont (l.getFont());
    g.drawFittedText (l.getText(), l.getLocalBounds(), l.getJustificationType(), 1, 1.0f);
}

//==============================================================================
void Reel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (2.0f);
    const float d = juce::jmin (r.getWidth(), r.getHeight());
    r = r.withSizeKeepingCentre (d, d);
    const auto c = r.getCentre();
    const float R = d * 0.5f;

    // Tape pack (dark brown, glossy)
    juce::ColourGradient pack (juce::Colour (0xff3a2418), c.x, c.y, juce::Colour (0xff120b07), c.x + R, c.y + R, true);
    g.setGradientFill (pack);
    g.fillEllipse (r.reduced (R * 0.08f));

    // Copper flange
    juce::ColourGradient flange (juce::Colour (0xffe0a070), c.x - R, c.y - R, juce::Colour (0xff6a3a1c), c.x + R, c.y + R, false);
    g.setGradientFill (flange);
    juce::Path ring;
    ring.addEllipse (r);
    ring.addEllipse (r.reduced (R * 0.08f));
    ring.setUsingNonZeroWinding (false);
    g.fillPath (ring);

    // Spokes: three cut-outs that rotate
    juce::Path hub;
    hub.addEllipse (c.x - R * 0.62f, c.y - R * 0.62f, R * 1.24f, R * 1.24f);
    for (int i = 0; i < 3; ++i)
    {
        juce::Path hole;
        hole.addEllipse (-R * 0.17f, -R * 0.50f, R * 0.34f, R * 0.30f);
        hole.applyTransform (juce::AffineTransform::rotation (angle + (float) i * juce::MathConstants<float>::twoPi / 3.0f).translated (c));
        hub.addPath (hole);
    }
    hub.setUsingNonZeroWinding (false);
    juce::ColourGradient hubG (juce::Colour (0xfff0c090), c.x - R * 0.5f, c.y - R * 0.5f, juce::Colour (0xff7a4422), c.x + R * 0.5f, c.y + R * 0.5f, false);
    g.setGradientFill (hubG);
    g.fillPath (hub);

    g.setColour (juce::Colour (0xff1a110b));
    g.fillEllipse (c.x - R * 0.12f, c.y - R * 0.12f, R * 0.24f, R * 0.24f);
    g.setColour (juce::Colours::white.withAlpha (0.25f));
    g.drawEllipse (r.reduced (1.0f), 1.0f);
}

void VuMeter::setLevel (float linear)
{
    const float db = juce::Decibels::gainToDecibels (linear, -40.0f);
    const float target = juce::jlimit (0.0f, 1.0f, (db + 20.0f) / 23.0f);   // -20 .. +3 dB
    needle += (target - needle) * (target > needle ? 0.5f : 0.15f);
    repaint();
}

void VuMeter::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    drawPlate (g, r, 10.0f, false);
    auto face = r.reduced (8.0f);
    juce::ColourGradient fg (juce::Colour (0xfff6d7a0), face.getCentreX(), face.getY(), juce::Colour (0xffc98a43), face.getCentreX(), face.getBottom(), false);
    g.setGradientFill (fg);
    g.fillRoundedRectangle (face, 6.0f);

    const juce::Point<float> pivot (face.getCentreX(), face.getBottom() + face.getHeight() * 0.35f);
    const float R = face.getHeight() * 1.05f;
    const float a0 = -0.85f, a1 = 0.85f;

    g.setFont (Fonts::labelBold (juce::jmax (9.0f, face.getHeight() * 0.18f)));
    const std::pair<float, const char*> marks[] = { { -20, "-20" }, { -10, "-10" }, { -7, "-7" }, { -5, "-5" }, { -3, "-3" }, { 0, "0" }, { 3, "+3" } };
    for (auto& [db, txt] : marks)
    {
        const float t = (db + 20.0f) / 23.0f;
        const float a = a0 + t * (a1 - a0);
        const auto p1 = pivot.getPointOnCircumference (R * 0.78f, a);
        const auto p2 = pivot.getPointOnCircumference (R * 0.86f, a);
        g.setColour (db >= 0 ? juce::Colour (0xffc0201a) : juce::Colour (0xff3a2010));
        g.drawLine ({ p1, p2 }, 1.3f);
        const auto tp = pivot.getPointOnCircumference (R * 0.97f, a);
        g.drawText (txt, juce::Rectangle<float> (26, 12).withCentre (tp), juce::Justification::centred);
    }
    juce::Path redArc;
    redArc.addCentredArc (pivot.x, pivot.y, R * 0.82f, R * 0.82f, 0.0f, a0 + (20.0f / 23.0f) * (a1 - a0), a1, true);
    g.setColour (juce::Colour (0xffc0201a));
    g.strokePath (redArc, juce::PathStrokeType (3.0f));

    g.setColour (juce::Colour (0xffc0201a));
    g.setFont (Fonts::labelBold (face.getHeight() * 0.24f));
    g.drawText ("VU", face.withTrimmedTop (face.getHeight() * 0.45f), juce::Justification::centredTop);

    const float a = a0 + needle * (a1 - a0);
    g.saveState();
    g.reduceClipRegion (face.toNearestInt());
    g.setColour (juce::Colour (0xff1a0e08));
    g.drawLine ({ pivot, pivot.getPointOnCircumference (R * 0.92f, a) }, 1.8f);
    g.restoreState();

    // Glass sheen
    g.setColour (juce::Colours::white.withAlpha (0.12f));
    g.fillRoundedRectangle (face.withHeight (face.getHeight() * 0.35f).reduced (2.0f, 1.0f), 5.0f);
}

//==============================================================================
Piano::Piano (juce::MidiKeyboardState& s) : juce::MidiKeyboardComponent (s, horizontalKeyboard)
{
    setOctaveForMiddleC (3);           // Live naming: C3 = 60
    setAvailableRange (36, 84);        // C1 .. C5
    setScrollButtonsVisible (false);
    setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, juce::Colours::transparentBlack);
    setColour (juce::MidiKeyboardComponent::shadowColourId, juce::Colours::transparentBlack);
    setColour (juce::MidiKeyboardComponent::upDownButtonBackgroundColourId, col::plate);
    setMouseClickGrabsKeyboardFocus (false);
    setWantsKeyboardFocus (false);
}

void Piano::drawWhiteNote (int note, juce::Graphics& g, juce::Rectangle<float> area, bool down, bool over,
                           juce::Colour, juce::Colour)
{
    auto r = area.reduced (1.5f, 0.0f).withTrimmedBottom (2.0f);
    const auto tint = keyTint ? keyTint (note) : juce::Colours::transparentBlack;

    juce::ColourGradient ivory (juce::Colour (0xfff6e6cc), r.getX(), r.getY(), juce::Colour (0xffd9bf99), r.getX(), r.getBottom(), false);
    if (down) ivory = juce::ColourGradient (col::amber.brighter (0.3f), r.getX(), r.getY(), col::orange, r.getX(), r.getBottom(), false);
    g.setGradientFill (ivory);
    g.fillRoundedRectangle (r, 4.0f);

    if (! tint.isTransparent() && ! down)
    {
        g.setColour (tint.withAlpha (0.35f));
        g.fillRoundedRectangle (r.withTrimmedTop (r.getHeight() * 0.55f), 4.0f);
    }
    if (down)
    {
        g.setColour (col::amber.withAlpha (0.5f));
        g.drawRoundedRectangle (r.expanded (1.0f), 4.0f, 2.0f);
    }
    if (over) { g.setColour (juce::Colours::white.withAlpha (0.15f)); g.fillRoundedRectangle (r, 4.0f); }

    g.setColour (juce::Colours::black.withAlpha (0.25f));
    g.fillRect (r.removeFromBottom (3.0f));

    if (note % 12 == 0)
    {
        g.setColour (juce::Colour (0xff6a4a30));
        g.setFont (Fonts::labelBold (11.0f));
        g.drawText (getWhiteNoteText (note), area.withTrimmedBottom (6.0f), juce::Justification::centredBottom);
    }
}

void Piano::drawBlackNote (int note, juce::Graphics& g, juce::Rectangle<float> area, bool down, bool over, juce::Colour)
{
    auto r = area.reduced (1.0f, 0.0f).withTrimmedBottom (1.0f);
    const auto tint = keyTint ? keyTint (note) : juce::Colours::transparentBlack;
    juce::ColourGradient ebony (juce::Colour (0xff3a2d27), r.getX(), r.getY(), juce::Colour (0xff0b0807), r.getX(), r.getBottom(), false);
    if (down) ebony = juce::ColourGradient (col::orange, r.getX(), r.getY(), col::orange.darker (0.6f), r.getX(), r.getBottom(), false);
    g.setGradientFill (ebony);
    g.fillRoundedRectangle (r, 3.0f);
    if (! tint.isTransparent() && ! down)
    {
        g.setColour (tint.withAlpha (0.55f));
        g.fillRoundedRectangle (r.withTrimmedTop (r.getHeight() * 0.7f).reduced (2.0f, 2.0f), 2.0f);
    }
    g.setColour (juce::Colours::white.withAlpha (over ? 0.25f : 0.12f));
    g.fillRoundedRectangle (r.reduced (r.getWidth() * 0.2f, 2.0f).withHeight (r.getHeight() * 0.6f), 2.0f);
}
}
