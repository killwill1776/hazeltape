#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_utils/juce_audio_utils.h>

// Hazeltape skin: PHANTOMWAVS neon on a dark tape-machine faceplate.
namespace hz::skin
{
    namespace col
    {
        const juce::Colour ink        { 0xff0e0907 };   // deepest background
        const juce::Colour plate      { 0xff1d1410 };   // panel face
        const juce::Colour plateHi    { 0xff2e211a };
        const juce::Colour rim        { 0xff6b4a34 };   // brass/bronze edges
        const juce::Colour cream      { 0xfff4e2c4 };
        const juce::Colour dim        { 0x99f4e2c4 };
        const juce::Colour amber      { 0xffffa53a };   // waveform, readouts
        const juce::Colour orange     { 0xffff7a1a };
        const juce::Colour pink       { 0xffff2f8e };
        const juce::Colour cyan       { 0xff2fd9ff };
        const juce::Colour gold       { 0xffffc832 };
        const juce::Colour violet     { 0xffa65bff };
        const juce::Colour screen     { 0xff120c08 };
    }

    struct Fonts
    {
        static juce::Font logo (float h);     // brush marker
        static juce::Font label (float h);    // condensed caps
        static juce::Font labelBold (float h);
        static juce::Font mono (float h);     // readouts
    };

    juce::Image nebula();

    // Draws a soft neon glow behind a path.
    void glowStroke (juce::Graphics&, const juce::Path&, juce::Colour, float width, float glowAmount = 1.0f);
    void drawPlate (juce::Graphics&, juce::Rectangle<float>, float corner = 14.0f, bool screws = true);

    class LookAndFeel final : public juce::LookAndFeel_V4
    {
    public:
        LookAndFeel();
        void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                               float startAngle, float endAngle, juce::Slider&) override;
        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool hover, bool down) override;
        void drawButtonText (juce::Graphics&, juce::TextButton&, bool hover, bool down) override;
        void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool hover, bool down) override;
        void drawComboBox (juce::Graphics&, int w, int h, bool down, int, int, int, int, juce::ComboBox&) override;
        juce::Font getComboBoxFont (juce::ComboBox&) override { return Fonts::labelBold (17.0f); }
        juce::Font getLabelFont (juce::Label&) override { return Fonts::labelBold (14.0f); }
        juce::Font getPopupMenuFont() override { return Fonts::labelBold (17.0f); }
        void drawLabel (juce::Graphics&, juce::Label&) override;
    };

    // Accent colour for a control: set with setAccent, read by the look-and-feel.
    void setAccent (juce::Component&, juce::Colour);
    juce::Colour accentOf (const juce::Component&, juce::Colour fallback = col::amber);

    // Spinning tape reel.
    class Reel final : public juce::Component
    {
    public:
        void setAngle (float a) { angle = a; repaint(); }
        void paint (juce::Graphics&) override;
    private:
        float angle = 0.0f;
    };

    // Analog VU meter.
    class VuMeter final : public juce::Component
    {
    public:
        void setLevel (float linear);
        void paint (juce::Graphics&) override;
    private:
        float needle = 0.0f;   // 0..1 across the scale
    };

    // Piano with a real keyboard layout, skinned.
    class Piano final : public juce::MidiKeyboardComponent
    {
    public:
        Piano (juce::MidiKeyboardState&);
        std::function<juce::Colour (int note)> keyTint;   // optional: highlight keys that hold sounds
    protected:
        void drawWhiteNote (int note, juce::Graphics&, juce::Rectangle<float>, bool down, bool over,
                            juce::Colour, juce::Colour) override;
        void drawBlackNote (int note, juce::Graphics&, juce::Rectangle<float>, bool down, bool over,
                            juce::Colour) override;
    };
}
