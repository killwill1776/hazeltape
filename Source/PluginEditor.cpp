#include "PluginEditor.h"

using namespace hz;
namespace col = hz::skin::col;
using hz::skin::Fonts;

static const char* audioExts = "wav;aif;aiff;flac;ogg;mp3;m4a;caf";

//==============================================================================
// WaveView
WaveView::WaveView (HazeltapeProcessor& p) : proc (p)
{
    setMouseCursor (juce::MouseCursor::IBeamCursor);
}

void WaveView::refresh()
{
    peaks.clear();
    name.clear();
    sampleLength = 0;

    if (auto snd = proc.getSound())
    {
        const auto& buf = snd->getBuffer();
        const int cols = juce::jmax (1, getWidth());
        const int len = buf.getNumSamples();
        if (len > 0)
        {
            peaks.resize ((size_t) cols, 0.0f);
            for (int c = 0; c < cols; ++c)
            {
                const int a = juce::jmin (len - 1, (int) ((juce::int64) c * len / cols));
                const int b = juce::jlimit (a + 1, len, (int) ((juce::int64) (c + 1) * len / cols));
                float m = 0.0f;
                for (int ch = 0; ch < buf.getNumChannels(); ++ch)
                    m = juce::jmax (m, buf.getMagnitude (ch, a, b - a));
                peaks[(size_t) c] = m;
            }
            // Normalise the drawing so quiet sounds still read clearly.
            const float mx = *std::max_element (peaks.begin(), peaks.end());
            if (mx > 0.0f) for (auto& v : peaks) v /= mx;
        }
        name = snd->getName();
        sampleLength = len;
        sampleRate = snd->getSourceRate();
    }
    repaint();
}

juce::RangedAudioParameter* WaveView::paramForMarker (bool startMarker) const
{
    return proc.apvts.getParameter (startMarker ? "start" : "end");
}

float WaveView::xToNorm (float x) const
{
    return juce::jlimit (0.0f, 1.0f, x / (float) juce::jmax (1, getWidth()));
}

void WaveView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();

    // Faint grid
    g.setColour (col::amber.withAlpha (0.06f));
    for (int i = 1; i < 16; ++i)
        g.drawVerticalLine (juce::roundToInt (r.getWidth() * (float) i / 16.0f), r.getY(), r.getBottom());
    g.drawHorizontalLine (juce::roundToInt (r.getCentreY()), r.getX(), r.getRight());

    if (dragHover)
    {
        g.setColour (col::amber.withAlpha (0.12f));
        g.fillRect (r);
        g.setColour (col::amber);
        g.drawRect (r, 2.0f);
    }

    if (peaks.empty())
    {
        g.setColour (col::amber.withAlpha (0.55f));
        g.setFont (Fonts::labelBold (20.0f));
        g.drawText ("DROP A SOUND HERE  /  HIT LOAD", getLocalBounds(), juce::Justification::centred);
        return;
    }

    const int modeNow = (int) proc.apvts.getRawParameterValue ("mode")->load();
    const float s = paramForMarker (true)->getValue();
    const float e = paramForMarker (false)->getValue();
    const float xs = s * r.getWidth(), xe = e * r.getWidth();
    const float mid = r.getCentreY(), half = r.getHeight() * 0.40f;

    // Glowing amber waveform
    juce::Path wavePath;
    wavePath.startNewSubPath (0.0f, mid);
    for (size_t c = 0; c < peaks.size(); ++c) wavePath.lineTo ((float) c, mid - peaks[c] * half);
    for (size_t c = peaks.size(); c-- > 0;)    wavePath.lineTo ((float) c, mid + peaks[c] * half);
    wavePath.closeSubPath();

    juce::ColourGradient wg (col::orange.withAlpha (0.55f), 0, mid, col::gold.withAlpha (0.15f), 0, mid - half, true);
    g.setGradientFill (wg);
    g.fillPath (wavePath);
    skin::glowStroke (g, wavePath, col::amber, 1.2f, 0.7f);

    if (modeNow == (int) Mode::sampler)
    {
        // Dim what's outside the region
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillRect (juce::Rectangle<float> (0.0f, 0.0f, juce::jmin (xs, xe), r.getHeight()));
        g.fillRect (juce::Rectangle<float> (juce::jmax (xs, xe), 0.0f, r.getWidth() - juce::jmax (xs, xe), r.getHeight()));
        g.setColour (col::amber.withAlpha (0.08f));
        g.fillRect (juce::Rectangle<float> (juce::jmin (xs, xe), 0.0f, std::abs (xe - xs), r.getHeight()));

        const std::pair<float, const char*> markers[2] = { { xs, "START" }, { xe, "END" } };
        for (const auto& [x, lbl] : markers)
        {
            juce::Path line;
            line.startNewSubPath (x, 14.0f);
            line.lineTo (x, r.getHeight());
            skin::glowStroke (g, line, col::amber, 1.6f, 0.8f);
            auto tag = juce::Rectangle<float> (juce::jlimit (0.0f, r.getWidth() - 52.0f, x - 26.0f), 0.0f, 52.0f, 14.0f);
            g.setColour (juce::Colours::black.withAlpha (0.7f));
            g.fillRoundedRectangle (tag, 3.0f);
            g.setColour (col::amber);
            g.drawRoundedRectangle (tag, 3.0f, 1.0f);
            g.setFont (Fonts::labelBold (11.0f));
            g.drawText (lbl, tag, juce::Justification::centred);
        }
    }
    else if (modeNow == (int) Mode::grain)
    {
        const float gx = r.getWidth() * proc.apvts.getRawParameterValue ("gpos")->load();
        const float sw = r.getWidth() * proc.apvts.getRawParameterValue ("gspray")->load();
        g.setColour (col::cyan.withAlpha (0.16f));
        g.fillRect (juce::Rectangle<float> (gx - sw, 0.0f, sw * 2.0f, r.getHeight()).getIntersection (r));
        juce::Path line;
        line.startNewSubPath (gx, 0.0f);
        line.lineTo (gx, r.getHeight());
        skin::glowStroke (g, line, col::cyan, 1.8f);
    }
    else if (modeNow == (int) Mode::slice)
    {
        if (auto snd = proc.getSound())
        {
            std::array<int, hz::maxSlices + 1> b {};
            const int n = snd->computeSlices ((int) proc.apvts.getRawParameterValue ("slices")->load(),
                                              proc.apvts.getRawParameterValue ("chop")->load() > 0.5f, b);
            g.setFont (Fonts::labelBold (11.0f));
            for (int i = 0; i < n; ++i)
            {
                const float x = r.getWidth() * (float) b[(size_t) i] / (float) juce::jmax (1, sampleLength);
                g.setColour (col::pink.withAlpha (0.85f));
                g.fillRect (x, 0.0f, 1.2f, r.getHeight());
                const float next = r.getWidth() * (float) b[(size_t) i + 1] / (float) juce::jmax (1, sampleLength);
                if (next - x > 30.0f)
                    g.drawText (juce::MidiMessage::getMidiNoteName (HazeltapeProcessor::firstKey + i, true, true, 3),
                                juce::Rectangle<float> (x + 3.0f, r.getBottom() - 16.0f, 40.0f, 14.0f),
                                juce::Justification::left);
            }
        }
    }

    // Live playhead
    if (playheadSeconds >= 0.0 && sampleLength > 0 && modeNow != (int) Mode::multi)
    {
        const float px = r.getWidth() * (float) (playheadSeconds * sampleRate / (double) sampleLength);
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.fillRect (px - 0.75f, 0.0f, 1.5f, r.getHeight());
    }
}

void WaveView::mouseDown (const juce::MouseEvent& e)
{
    if (peaks.empty()) return;
    const int modeNow = (int) proc.apvts.getRawParameterValue ("mode")->load();
    if (modeNow == (int) Mode::grain)
    {
        dragging = 3;
        auto* p = proc.apvts.getParameter ("gpos");
        p->beginChangeGesture();
        p->setValueNotifyingHost (xToNorm ((float) e.x));
        repaint();
        return;
    }
    if (modeNow != (int) Mode::sampler) return;

    const float n = xToNorm ((float) e.x);
    const float s = paramForMarker (true)->getValue();
    const float en = paramForMarker (false)->getValue();
    dragging = std::abs (n - s) <= std::abs (n - en) ? 1 : 2;
    auto* p = paramForMarker (dragging == 1);
    p->beginChangeGesture();
    p->setValueNotifyingHost (n);
    repaint();
}

void WaveView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging == 0) return;
    auto* p = dragging == 3 ? proc.apvts.getParameter ("gpos") : paramForMarker (dragging == 1);
    p->setValueNotifyingHost (xToNorm ((float) e.x));
    repaint();
}

void WaveView::mouseUp (const juce::MouseEvent&)
{
    if (dragging != 0)
        (dragging == 3 ? proc.apvts.getParameter ("gpos") : paramForMarker (dragging == 1))->endChangeGesture();
    dragging = 0;
}

bool WaveView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (juce::File (f).hasFileExtension (audioExts)) return true;
    return false;
}

void WaveView::filesDropped (const juce::StringArray& files, int, int)
{
    dragHover = false;
    for (auto& f : files)
    {
        const juce::File file (f);
        if (! file.hasFileExtension (audioExts)) continue;
        auto err = proc.loadSample (file);
        if (onMessage) onMessage (err.isEmpty() ? "Loaded " + file.getFileName() : err);
        break;
    }
    repaint();
}

//==============================================================================
// KeyStrip
int KeyStrip::keyAt (int x) const
{
    return juce::jlimit (0, HazeltapeProcessor::numKeys - 1, x * HazeltapeProcessor::numKeys / juce::jmax (1, getWidth()));
}

void KeyStrip::paint (juce::Graphics& g)
{
    const float w = (float) getWidth() / (float) HazeltapeProcessor::numKeys;
    for (int k = 0; k < HazeltapeProcessor::numKeys; ++k)
    {
        const int note = HazeltapeProcessor::firstKey + k;
        const bool black = juce::MidiMessage::isMidiNoteBlack (note);
        auto cell = juce::Rectangle<float> ((float) k * w, 0.0f, w, (float) getHeight()).reduced (1.5f);
        auto snd = proc.getKeySound (note);

        g.setColour (k == hoverKey ? col::cyan.withAlpha (0.35f) : (black ? juce::Colour (0xff0b0806) : juce::Colour (0xff1e1510)));
        g.fillRoundedRectangle (cell, 4.0f);
        g.setColour ((snd != nullptr ? col::cyan : col::amber).withAlpha (snd != nullptr ? 0.9f : 0.18f));
        g.drawRoundedRectangle (cell, 4.0f, snd != nullptr ? 1.5f : 1.0f);

        g.setColour (col::amber.withAlpha (0.8f));
        g.setFont (Fonts::labelBold (11.0f));
        g.drawText (juce::MidiMessage::getMidiNoteName (note, true, true, 3),
                    juce::Rectangle<float> ((float) k * w, 4.0f, w, 14.0f), juce::Justification::centred);

        if (snd != nullptr)
        {
            g.setColour (col::cream);
            g.saveState();
            g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi,
                                                             (float) k * w + w * 0.5f, (float) getHeight() * 0.55f));
            g.drawText (snd->getName(),
                        juce::Rectangle<float> ((float) k * w + w * 0.5f - (float) getHeight() * 0.35f,
                                                (float) getHeight() * 0.55f - 7.0f, (float) getHeight() * 0.7f, 14.0f),
                        juce::Justification::centred);
            g.restoreState();
        }
    }
}

void KeyStrip::filesDropped (const juce::StringArray& files, int x, int)
{
    hoverKey = -1;
    int k = keyAt (x), loaded = 0;
    for (auto& f : files)
    {
        if (k >= HazeltapeProcessor::numKeys) break;
        const juce::File file (f);
        if (! file.hasFileExtension (audioExts)) continue;
        auto err = proc.loadKeySample (HazeltapeProcessor::firstKey + k, file);
        if (err.isNotEmpty()) { if (onMessage) onMessage (err); continue; }
        ++k; ++loaded;
    }
    if (onMessage && loaded > 0) onMessage ("Loaded " + juce::String (loaded) + (loaded == 1 ? " sound" : " sounds"));
    repaint();
}

void KeyStrip::mouseUp (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu()) return;
    const int note = HazeltapeProcessor::firstKey + keyAt (e.x);
    if (proc.getKeySound (note) != nullptr)
    {
        proc.clearKeySample (note);
        if (onMessage) onMessage ("Cleared " + juce::MidiMessage::getMidiNoteName (note, true, true, 3));
        repaint();
    }
}

//==============================================================================
// Faceplate
namespace
{
    const juce::Colour heroColours[4] = { col::pink, col::cyan, col::gold, col::violet };

    struct PageInfo { const char* name; const char* hero[4]; const char* heroLabels[4]; };
    // Hero encoders follow the page, OP-1 style. Pages not built yet have none.
    const PageInfo pageInfo[9] = {
        { "SOUND",   { "tune", "start", "end", "velsens" },       { "TUNE", "START", "END", "VELOCITY" } },
        { "ENV",     { "attack", "decay", "sustain", "release" }, { "ATTACK", "DECAY", "SUSTAIN", "RELEASE" } },
        { "GRAIN",   { "gpos", "gsize", "gdensity", "gspray" },   { "POSITION", "SIZE", "DENSITY", "SPRAY" } },
        { "TAPE",    { nullptr, nullptr, nullptr, nullptr }, { nullptr, nullptr, nullptr, nullptr } },
        { "FILTER",  { nullptr, nullptr, nullptr, nullptr }, { nullptr, nullptr, nullptr, nullptr } },
        { "FX",      { nullptr, nullptr, nullptr, nullptr }, { nullptr, nullptr, nullptr, nullptr } },
        { "MOD",     { nullptr, nullptr, nullptr, nullptr }, { nullptr, nullptr, nullptr, nullptr } },
        { "CAPTURE", { nullptr, nullptr, nullptr, nullptr }, { nullptr, nullptr, nullptr, nullptr } },
        { "PERFORM", { nullptr, nullptr, nullptr, nullptr }, { nullptr, nullptr, nullptr, nullptr } },
    };
    const char* comingSoon[9] = {
        "", "", "",
        "4-track tape, varispeed,\ntape styles and tape tricks.",
        "Ladder, SVF and diode filters\nwith drive and analog drift.",
        "",
        "4 LFOs, envelope follower\nand a mod matrix.",
        "Record your mic or track in,\nwith 30 s skip-back.",
        "Chop repeats, memo snapshots,\nXY pad and macros.",
    };
    const juce::Colour pageColours[9] = { col::orange, col::violet, col::cyan, col::gold, col::pink,
                                          col::violet, col::pink, col::cyan, col::gold };
    const char* modeNames[4] = { "SAMPLER", "SLICE", "MULTI", "GRAIN" };
    const char* fxTabNames[3] = { "WARP", "PITCH", "SMASH" };
    const juce::Colour fxTabCols[3] = { col::violet, col::cyan, col::pink };
    // Hero encoders on the FX page follow the open tab.
    const char* fxHero[3][4]   = { { "wshift", "wblend", "wtone", "wwobble" },
                                   { "p1", "p2", "pdelay", "pmix" },
                                   { "smash", "sdrive", "srelease", nullptr } };
    const char* fxHeroLbl[3][4] = { { "SHIFT", "BLEND", "TONE", "WOBBLE" },
                                    { "HEAD 1", "HEAD 2", "DELAY", "MIX" },
                                    { "SMASH", "DRIVE", "RELEASE", nullptr } };
    const juce::Colour modeCols[4] = { col::orange, col::pink, col::violet, col::cyan };

    juce::String formatTime (double secs)
    {
        if (secs < 0.0) secs = 0.0;
        const int m = (int) (secs / 60.0);
        const double s = secs - m * 60.0;
        return juce::String (m).paddedLeft ('0', 2) + ":" + juce::String (s, 3).paddedLeft ('0', 6);
    }
}

juce::String Faceplate::pageName (Page p) const { return pageInfo[(int) p].name; }

void Faceplate::setupKnob (Knob& k, const juce::String& paramId, const juce::String& label, juce::Colour accent, bool big)
{
    k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    if (big) k.slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    else     k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 15);
    k.slider.setRotaryParameters (juce::degreesToRadians (225.0f), juce::degreesToRadians (495.0f), true);
    k.slider.setColour (juce::Slider::textBoxTextColourId, col::cream);
    k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    k.slider.setPopupDisplayEnabled (big, false, this);
    skin::setAccent (k.slider, accent);
    k.label.setJustificationType (juce::Justification::centred);
    k.label.setFont (Fonts::labelBold (big ? 17.0f : 13.0f));
    k.label.setColour (juce::Label::textColourId, big ? accent : col::cream.withAlpha (0.85f));
    k.label.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (k.slider);
    addAndMakeVisible (k.label);
    attachKnob (k, paramId, label);
}

void Faceplate::attachKnob (Knob& k, const juce::String& paramId, const juce::String& label)
{
    k.attach.reset();
    k.label.setText (label, juce::dontSendNotification);
    if (paramId.isNotEmpty())
        k.attach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, paramId, k.slider);
}

Faceplate::Faceplate (HazeltapeProcessor& p)
    : processor (p), wave (p), keys (p), piano (p.keyboardState)
{
    // Header
    skin::setAccent (loadButton, col::amber);
    loadButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Load a sound", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.m4a;*.caf");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this] (const juce::FileChooser& fc)
            {
                const auto f = fc.getResult();
                if (f == juce::File()) return;
                auto err = processor.loadSample (f);
                showMessage (err.isEmpty() ? "Loaded " + f.getFileName() : err);
            });
    };
    addAndMakeVisible (loadButton);
    skin::setAccent (loopToggle, col::gold);
    skin::setAccent (reverseToggle, col::violet);
    addAndMakeVisible (loopToggle);
    addAndMakeVisible (reverseToggle);
    loopAttach    = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "loop", loopToggle);
    reverseAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "reverse", reverseToggle);

    for (int i = 0; i < 4; ++i)
    {
        auto& b = modeButtons[(size_t) i];
        b.setButtonText (modeNames[i]);
        skin::setAccent (b, modeCols[i]);
        b.onClick = [this, i] { processor.apvts.getParameter ("mode")->setValueNotifyingHost ((float) i / 3.0f); };
        addAndMakeVisible (b);
    }

    // Deck
    for (auto* r : { &reelL, &reelR, &miniL, &miniR }) addAndMakeVisible (*r);
    addAndMakeVisible (vu);
    setupKnob (master, "output", "OUTPUT", col::amber);

    // Screen
    addAndMakeVisible (wave);
    addChildComponent (keys);
    wave.onMessage = [this] (const juce::String& m) { showMessage (m); };
    keys.onMessage = [this] (const juce::String& m) { showMessage (m); };

    // Hero encoders
    for (int i = 0; i < 4; ++i) setupKnob (hero[(size_t) i], {}, "", heroColours[i], true);

    // Page panel controls
    setupKnob (sTune, "tune", "TUNE", col::pink);
    setupKnob (sFine, "fine", "FINE", col::cyan);
    setupKnob (sRoot, "root", "ROOT", col::gold);
    setupKnob (sVel, "velsens", "VELOCITY", col::violet);
    setupKnob (sStart, "start", "START", col::cyan);
    setupKnob (sEnd, "end", "END", col::pink);
    setupKnob (eA, "attack", "ATTACK", col::pink);
    setupKnob (eD, "decay", "DECAY", col::cyan);
    setupKnob (eS, "sustain", "SUSTAIN", col::gold);
    setupKnob (eR, "release", "RELEASE", col::violet);
    const std::pair<const char*, const char*> gp[8] = {
        { "gpos", "POSITION" }, { "gscan", "SCAN" }, { "gsize", "SIZE" }, { "gdensity", "DENSITY" },
        { "gspray", "SPRAY" }, { "gpitch", "SCATTER" }, { "greverse", "REVERSE" }, { "gspread", "SPREAD" } };
    for (int i = 0; i < 8; ++i) setupKnob (gKnobs[(size_t) i], gp[i].first, gp[i].second, heroColours[i % 4]);
    skin::setAccent (freezeToggle, col::cyan);
    addAndMakeVisible (freezeToggle);
    freezeAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "gfreeze", freezeToggle);

    slicesSlider.setSliderStyle (juce::Slider::IncDecButtons);
    slicesSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 34, 26);
    slicesSlider.setColour (juce::Slider::textBoxTextColourId, col::cream);
    slicesSlider.setColour (juce::Slider::textBoxOutlineColourId, col::pink.withAlpha (0.5f));
    skin::setAccent (slicesSlider, col::pink);
    slicesLabel.setText ("SLICES", juce::dontSendNotification);
    slicesLabel.setFont (Fonts::labelBold (14.0f));
    slicesLabel.setColour (juce::Label::textColourId, col::pink);
    addAndMakeVisible (slicesSlider);
    addAndMakeVisible (slicesLabel);
    slicesAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.apvts, "slices", slicesSlider);
    chopBox.addItemList ({ "Equal", "Transient" }, 1);
    chopBox.setColour (juce::ComboBox::textColourId, col::cream);
    skin::setAccent (chopBox, col::pink);
    addAndMakeVisible (chopBox);
    chopAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, "chop", chopBox);

    auto setupCombo = [this] (juce::ComboBox& box, const char* paramId, juce::Colour accent)
    {
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (processor.apvts.getParameter (paramId)))
            box.addItemList (c->choices, 1);
        box.setColour (juce::ComboBox::textColourId, col::cream);
        skin::setAccent (box, accent);
        addAndMakeVisible (box);
        return std::make_unique<ComboAttach> (processor.apvts, paramId, box);
    };
    auto setupSmallLabel = [this] (juce::Label& l, const juce::String& text, juce::Colour c)
    {
        l.setText (text, juce::dontSendNotification);
        l.setFont (Fonts::labelBold (13.0f));
        l.setColour (juce::Label::textColourId, c);
        l.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (l);
    };

    // SOUND page: tempo warp
    warpAttach = setupCombo (warpBox, "warp", col::orange);
    setupSmallLabel (warpLabel, "WARP", col::orange);
    setupSmallLabel (bpmLabel, "LOOP BPM", col::gold);
    skin::setAccent (bpmAuto, col::gold);
    addAndMakeVisible (bpmAuto);
    bpmAutoAttach = std::make_unique<ButtonAttach> (p.apvts, "bpmauto", bpmAuto);
    bpmSlider.setSliderStyle (juce::Slider::LinearBar);
    bpmSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 60, 22);
    bpmSlider.setColour (juce::Slider::textBoxTextColourId, col::cream);
    bpmSlider.setColour (juce::Slider::trackColourId, col::gold.withAlpha (0.35f));
    skin::setAccent (bpmSlider, col::gold);
    addAndMakeVisible (bpmSlider);
    bpmAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.apvts, "srcbpm", bpmSlider);
    bpmSlider.textFromValueFunction = [] (double v) { return juce::String (v, 1); };
    auto scaleBpm = [this] (double k)
    {
        const double now = processor.getSourceBpm();
        processor.apvts.getParameter ("bpmauto")->setValueNotifyingHost (0.0f);
        auto* bp = processor.apvts.getParameter ("srcbpm");
        bp->setValueNotifyingHost (bp->convertTo0to1 ((float) juce::jlimit (40.0, 240.0, now * k)));
    };
    for (auto* b : { &bpmHalf, &bpmDouble }) { skin::setAccent (*b, col::gold); addAndMakeVisible (*b); }
    bpmHalf.onClick   = [scaleBpm] { scaleBpm (0.5); };
    bpmDouble.onClick = [scaleBpm] { scaleBpm (2.0); };

    // FX page
    for (int i = 0; i < 3; ++i)
    {
        auto& b = fxTabs[(size_t) i];
        b.setButtonText (fxTabNames[i]);
        skin::setAccent (b, fxTabCols[i]);
        b.onClick = [this, i] { setFxTab (i); };
        addAndMakeVisible (b);
    }
    setupKnob (wShift, "wshift", "SHIFT", col::violet);
    setupKnob (wBlend, "wblend", "BLEND", col::pink);
    setupKnob (wWidth, "wwidth", "WIDTH", col::cyan);
    setupKnob (wTone, "wtone", "TONE", col::gold);
    setupKnob (wWobble, "wwobble", "WOBBLE", col::orange);
    setupKnob (wEcho, "wdelay", "ECHO", col::cyan);
    setupKnob (wFeed, "wfeed", "REPEATS", col::violet);
    wOctAttach = setupCombo (wOct, "woct", col::violet);
    wDivAttach = setupCombo (wDiv, "wdiv", col::cyan);
    setupSmallLabel (wOctLabel, "OCTAVE", col::violet);
    setupSmallLabel (wDivLabel, "ECHO TIME", col::cyan);
    skin::setAccent (wRev, col::pink);
    addAndMakeVisible (wRev);
    wRevAttach = std::make_unique<ButtonAttach> (p.apvts, "wreverse", wRev);
    for (int i = 0; i < 2; ++i)
    {
        auto& b = i == 0 ? abA : abB;
        skin::setAccent (b, i == 0 ? col::gold : col::pink);
        b.setTooltip ("Snapshot " + juce::String (i == 0 ? "A" : "B") + ": flip between two WARP settings");
        b.onClick = [this, i]
        {
            processor.selectWarpSlot (i);
            abA.setToggleState (processor.getWarpSlot() == 0, juce::dontSendNotification);
            abB.setToggleState (processor.getWarpSlot() == 1, juce::dontSendNotification);
            showMessage (juce::String ("WARP snapshot ") + (i == 0 ? "A" : "B"));
        };
        addAndMakeVisible (b);
    }
    abA.setToggleState (processor.getWarpSlot() == 0, juce::dontSendNotification);
    abB.setToggleState (processor.getWarpSlot() == 1, juce::dontSendNotification);
    fxTabs[0].setToggleState (true, juce::dontSendNotification);

    setupKnob (p1, "p1", "HEAD 1", col::cyan);
    setupKnob (p2, "p2", "HEAD 2", col::pink);
    setupKnob (pMix, "pmix", "MIX", col::gold);
    setupKnob (pDelay, "pdelay", "DELAY", col::violet);
    setupKnob (pFeed, "pfeed", "FEEDBACK", col::cyan);
    setupKnob (pRand, "prandom", "RANDOM", col::pink);
    skin::setAccent (pRev, col::cyan);
    addAndMakeVisible (pRev);
    pRevAttach = std::make_unique<ButtonAttach> (p.apvts, "preverse", pRev);

    auto setupBar = [this] (juce::Slider& sl, const char* id, juce::Colour c)
    {
        sl.setSliderStyle (juce::Slider::LinearBar);
        sl.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 60, 22);
        sl.setColour (juce::Slider::textBoxTextColourId, col::cream);
        sl.setColour (juce::Slider::trackColourId, c.withAlpha (0.35f));
        skin::setAccent (sl, c);
        addAndMakeVisible (sl);
        return std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, id, sl);
    };
    skin::setAccent (wSync, col::cyan);
    skin::setAccent (pSync, col::cyan);
    wSync.setTooltip ("On: echo follows the song tempo. Off: set the echo time in ms.");
    pSync.setTooltip ("On: random jumps every 1/8 note. Off: set the jump rate in ms.");
    addAndMakeVisible (wSync);
    addAndMakeVisible (pSync);
    wSyncAttach = std::make_unique<ButtonAttach> (p.apvts, "wsync", wSync);
    pSyncAttach = std::make_unique<ButtonAttach> (p.apvts, "psync", pSync);
    wTimeAttach = setupBar (wTime, "wtime", col::cyan);
    pRateAttach = setupBar (pRate, "prate", col::pink);
    setupSmallLabel (pRateLabel, "JUMP EVERY", col::pink);

    setupKnob (smMix, "smash", "SMASH", col::pink);
    setupKnob (smDrive, "sdrive", "DRIVE", col::orange);
    setupKnob (smRel, "srelease", "RELEASE", col::gold);

    for (auto* b : { &pagePrev, &pageNext })
    {
        skin::setAccent (*b, col::orange);
        addAndMakeVisible (*b);
    }
    pagePrev.onClick = [this] { setPage ((Page) (((int) page + 8) % 9)); };
    pageNext.onClick = [this] { setPage ((Page) (((int) page + 1) % 9)); };

    for (int i = 0; i < 9; ++i)
    {
        auto& b = pageButtons[(size_t) i];
        b.setButtonText (pageInfo[i].name);
        skin::setAccent (b, pageColours[i]);
        b.onClick = [this, i] { setPage ((Page) i); };
        addAndMakeVisible (b);
    }

    // Perform pads
    const char* padNames[8] = { "LOOP", "STOP", "REV", "1/4", "1/8", "1/16", "MEMO 1", "MEMO 2" };
    const juce::Colour padCols[8] = { col::orange, col::violet, col::violet, col::pink, col::pink, col::pink, col::cyan, col::cyan };
    for (int i = 0; i < 8; ++i)
    {
        auto& b = pads[(size_t) i];
        b.setButtonText (padNames[i]);
        skin::setAccent (b, padCols[i]);
        addAndMakeVisible (b);
        if (i >= 3) { b.setEnabled (false); b.setTooltip ("Coming with the Perform page"); }
    }
    pads[0].setClickingTogglesState (true);
    pads[2].setClickingTogglesState (true);
    padLoopAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "loop", pads[0]);
    padRevAttach  = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "reverse", pads[2]);
    pads[1].onClick = [this] { processor.panic(); showMessage ("Stopped all voices"); };

    // Piano: tint keys that hold slices (Slice) or sounds (Multi)
    piano.keyTint = [this] (int note) -> juce::Colour
    {
        const int m = (int) processor.apvts.getRawParameterValue ("mode")->load();
        if (m == (int) Mode::multi)
            return processor.getKeySound (note) != nullptr ? col::cyan : juce::Colours::transparentBlack;
        if (m == (int) Mode::slice && processor.getSound() != nullptr)
        {
            const int n = (int) processor.apvts.getRawParameterValue ("slices")->load();
            return note >= HazeltapeProcessor::firstKey && note < HazeltapeProcessor::firstKey + n ? col::pink
                                                                                                   : juce::Colours::transparentBlack;
        }
        return juce::Colours::transparentBlack;
    };
    addAndMakeVisible (piano);

    processor.addChangeListener (this);
    for (auto* id : { "start", "end", "mode", "slices", "chop", "gpos", "gspray", "wsync", "psync", "bpmauto" })
        processor.apvts.addParameterListener (id, this);

    message = "Drop a sound on the screen or hit LOAD.";
    setSize (W, H);
    setPage (Page::sound);
    updateModeView();
    wave.refresh();
    startTimerHz (30);
}

Faceplate::~Faceplate()
{
    stopTimer();
    processor.removeChangeListener (this);
    for (auto* id : { "start", "end", "mode", "slices", "chop", "gpos", "gspray", "wsync", "psync", "bpmauto" })
        processor.apvts.removeParameterListener (id, this);
}

void Faceplate::changeListenerCallback (juce::ChangeBroadcaster*)
{
    wave.refresh();
    keys.repaint();
    piano.repaint();
    repaint (screenArea);
}

void Faceplate::parameterChanged (const juce::String&, float)
{
    juce::Component::SafePointer<Faceplate> self (this);
    juce::MessageManager::callAsync ([self] { if (self != nullptr) self->updateModeView(); });
}

void Faceplate::setPage (Page p)
{
    page = p;
    const auto& info = pageInfo[(int) p];
    const bool fxPage = p == Page::fx;
    for (int i = 0; i < 4; ++i)
    {
        auto& k = hero[(size_t) i];
        const char* id  = fxPage ? fxHero[fxTab][i]    : info.hero[i];
        const char* lbl = fxPage ? fxHeroLbl[fxTab][i] : info.heroLabels[i];
        const bool has = id != nullptr;
        attachKnob (k, has ? juce::String (id) : juce::String(), has ? juce::String (lbl) : juce::String ("--"));
        k.slider.setEnabled (has);
        k.label.setAlpha (has ? 1.0f : 0.35f);
    }
    for (int i = 0; i < 9; ++i) pageButtons[(size_t) i].setToggleState (i == (int) p, juce::dontSendNotification);
    for (int i = 0; i < 3; ++i) fxTabs[(size_t) i].setToggleState (i == fxTab, juce::dontSendNotification);
    lastMode = -1;   // re-apply per-mode enables to the new hero set
    updateModeView();
    repaint();
}

void Faceplate::setFxTab (int t)
{
    fxTab = juce::jlimit (0, 2, t);
    for (int i = 0; i < 3; ++i) fxTabs[(size_t) i].setToggleState (i == fxTab, juce::dontSendNotification);
    setPage (Page::fx);
}

void Faceplate::updateModeView()
{
    const int m = juce::jlimit (0, 3, (int) processor.apvts.getRawParameterValue ("mode")->load());
    const bool modeChanged = m != lastMode;

    for (int i = 0; i < 4; ++i) modeButtons[(size_t) i].setToggleState (i == m, juce::dontSendNotification);
    wave.setVisible (m != (int) Mode::multi);
    keys.setVisible (m == (int) Mode::multi);

    const bool sampler = m == (int) Mode::sampler;
    for (auto* k : { &sStart, &sEnd }) k->slider.setEnabled (sampler);
    sRoot.slider.setEnabled (m == (int) Mode::sampler || m == (int) Mode::grain);
    if (page == Page::sound)
        for (int i : { 1, 2 }) hero[(size_t) i].slider.setEnabled (sampler);

    if (modeChanged)
    {
        const int prev = lastMode;
        lastMode = m;
        if (m == (int) Mode::grain && page != Page::grain && prev != -1) { setPage (Page::grain); return; }
        if (prev == (int) Mode::grain && page == Page::grain)            { setPage (Page::sound); return; }
        if (prev != -1)
        {
            if (m == (int) Mode::multi) showMessage ("MULTI: drop sounds on the keys (several at once). Right-click a key to clear.");
            else if (m == (int) Mode::slice) showMessage ("SLICE: one slice per key from C2. Set the count and chop type on SOUND.");
            else showMessage (juce::String (modeNames[m]) + " mode");
        }
    }

    layoutPanel();
    wave.repaint();
    piano.repaint();
}

void Faceplate::timerCallback()
{
    const double ph = processor.getPlayheadSeconds();
    if (ph >= 0.0) reelAngle += 0.12f;
    reelL.setAngle (reelAngle);
    reelR.setAngle (reelAngle * 0.93f);
    miniL.setAngle (reelAngle * 1.6f);
    miniR.setAngle (reelAngle * 1.5f);
    vu.setLevel (processor.outputLevel.load());
    const bool changed = (ph >= 0.0) != (wave.playheadSeconds >= 0.0) || ph >= 0.0;
    wave.playheadSeconds = ph;
    if (changed) wave.repaint();
    repaint (timeArea);
    repaint (statusArea);
    if (page == Page::fx && fxTab == 2) repaint (grMeterArea);
    repaint (screenArea.withHeight (34));
    const bool manual = processor.apvts.getRawParameterValue ("bpmauto")->load() < 0.5f;
    if (bpmAuto.isVisible() && bpmSlider.isVisible() != manual) bpmSlider.setVisible (manual);
    if (page == Page::sound) repaint (panelArea);
}

//==============================================================================
void Faceplate::paint (juce::Graphics& g)
{
    // Nebula backdrop with a dark vignette
    g.drawImage (skin::nebula(), getLocalBounds().toFloat(), juce::RectanglePlacement::fillDestination);
    juce::ColourGradient vig (juce::Colours::transparentBlack, (float) W * 0.5f, (float) H * 0.3f,
                              juce::Colours::black.withAlpha (0.65f), 0.0f, (float) H, true);
    g.setGradientFill (vig);
    g.fillRect (getLocalBounds());

    // Reel emblem plate behind the logo
    skin::drawPlate (g, juce::Rectangle<float> (16.0f, 12.0f, 160.0f, 58.0f), 10.0f, false);
    {
        // two tiny reels painted inline so the emblem reads as a tape machine
        for (float cx : { 58.0f, 134.0f })
        {
            g.setColour (col::rim);
            g.drawEllipse (cx - 20.0f, 21.0f, 40.0f, 40.0f, 2.0f);
            g.setColour (col::amber.withAlpha (0.8f));
            g.fillEllipse (cx - 5.0f, 36.0f, 10.0f, 10.0f);
        }
        g.setColour (col::rim);
        g.drawLine (58.0f, 61.0f, 134.0f, 61.0f, 1.5f);
    }

    // Logo: brush caps, slight slant, hot gradient and glow
    {
        juce::GlyphArrangement ga;
        ga.addLineOfText (Fonts::logo (54.0f), "HAZELTAPE", 0.0f, 0.0f);
        juce::Path logo;
        ga.createPath (logo);
        logo.applyTransform (juce::AffineTransform::shear (-0.12f, 0.0f).translated (194.0f, 54.0f));
        for (int i = 4; i >= 1; --i)
        {
            g.setColour (col::orange.withAlpha (0.07f * (float) (5 - i)));
            g.strokePath (logo, juce::PathStrokeType ((float) i * 3.0f));
        }
        juce::ColourGradient lg (col::gold, 0.0f, 14.0f, col::pink, 0.0f, 58.0f, false);
        lg.addColour (0.55, col::orange);
        g.setGradientFill (lg);
        g.fillPath (logo);

        g.setColour (col::cream.withAlpha (0.85f));
        g.setFont (Fonts::labelBold (14.0f).withExtraKerningFactor (0.4f));
        g.drawText ("by PHANTOMWAVS", juce::Rectangle<int> (198, 52, 220, 18), juce::Justification::centredLeft);

        g.setColour (col::cream.withAlpha (0.5f));
        g.setFont (Fonts::mono (13.0f));
        g.drawText ("v" + juce::String (JucePlugin_VersionString), juce::Rectangle<int> (420, 52, 70, 18), juce::Justification::centredLeft);
    }

    // Main faceplate
    skin::drawPlate (g, juce::Rectangle<float> (8.0f, 116.0f, 984.0f, 436.0f), 16.0f, true);
    skin::drawPlate (g, deckArea.toFloat(), 10.0f, false);

    // Screen: dark glass with a glowing amber frame
    {
        auto s = screenArea.toFloat();
        for (int i = 3; i >= 1; --i)
        {
            g.setColour (col::orange.withAlpha (0.10f * (float) (4 - i)));
            g.drawRoundedRectangle (s.expanded ((float) i * 2.0f), 10.0f, 2.0f);
        }
        g.setColour (col::screen);
        g.fillRoundedRectangle (s, 10.0f);
        g.setColour (col::orange.withAlpha (0.85f));
        g.drawRoundedRectangle (s, 10.0f, 1.6f);

        auto head = s.reduced (12.0f, 6.0f).removeFromTop (20.0f);
        g.setFont (Fonts::mono (14.0f));
        g.setColour (col::amber);
        juce::String sampleName = "NO SAMPLE";
        juce::String info;
        if (auto snd = processor.getSound())
        {
            sampleName = snd->getName().toUpperCase();
            info = juce::String (snd->getSourceRate() / 1000.0, 1) + " kHz  "
                 + (snd->getBuffer().getNumChannels() > 1 ? "STEREO" : "MONO");
        }
        const int m = juce::jlimit (0, 3, (int) processor.apvts.getRawParameterValue ("mode")->load());
        if (m == (int) Mode::multi) { sampleName = "KEY MAP  C2-B3"; info = {}; }
        const int w = (int) processor.apvts.getRawParameterValue ("warp")->load();
        if (w > 0 && (m == (int) Mode::sampler || m == (int) Mode::multi))
        {
            static const char* wn[4] = { "", "REPITCH", "STRETCH", "BEATS" };
            info = juce::String ("WARP ") + wn[w] + "  " + juce::String (processor.getSourceBpm(), 1)
                 + " > " + juce::String (processor.getHostBpm(), 1) + " BPM";
        }
        g.drawText ("SAMPLE:  " + sampleName, head, juce::Justification::centredLeft);
        g.setColour (col::amber.withAlpha (0.7f));
        g.drawText (info, head, juce::Justification::centredRight);

        g.setColour (col::orange.withAlpha (0.35f));
        g.drawHorizontalLine (timeArea.getY() - 2, s.getX() + 10.0f, s.getRight() - 10.0f);
    }

    // Transport readout
    {
        auto t = timeArea.toFloat();
        const double ph = processor.getPlayheadSeconds();
        double len = 0.0;
        if (auto snd = processor.getSound()) len = snd->getBuffer().getNumSamples() / juce::jmax (1.0, snd->getSourceRate());

        auto left = t.removeFromLeft (190.0f);
        g.setColour (ph >= 0.0 ? col::gold : col::amber.withAlpha (0.6f));
        g.setFont (Fonts::mono (30.0f));
        g.drawText (formatTime (ph >= 0.0 ? ph : 0.0), left, juce::Justification::centredLeft);

        auto right = t.reduced (4.0f, 8.0f);
        auto row1 = right.removeFromTop (right.getHeight() * 0.5f);
        g.setFont (Fonts::labelBold (13.0f));
        g.setColour (col::cream.withAlpha (0.6f));
        g.drawText ("LENGTH", row1.removeFromLeft (60.0f), juce::Justification::centredLeft);
        g.setColour (col::amber);
        g.setFont (Fonts::mono (15.0f));
        g.drawText (formatTime (len), row1, juce::Justification::centredLeft);

        const bool looping = processor.apvts.getRawParameterValue ("loop")->load() > 0.5f;
        const bool rev = processor.apvts.getRawParameterValue ("reverse")->load() > 0.5f;
        g.setFont (Fonts::labelBold (13.0f));
        auto tagLoop = right.removeFromLeft (56.0f).reduced (2.0f, 3.0f);
        auto tagRev  = right.removeFromLeft (76.0f).reduced (2.0f, 3.0f);
        for (auto [rect, on, txt, c] : { std::tuple<juce::Rectangle<float>, bool, const char*, juce::Colour> { tagLoop, looping, "LOOP", col::gold },
                                         { tagRev, rev, "REVERSE", col::violet } })
        {
            g.setColour (on ? c.withAlpha (0.25f) : juce::Colours::transparentBlack);
            g.fillRoundedRectangle (rect, 3.0f);
            g.setColour (on ? c : col::cream.withAlpha (0.25f));
            g.drawRoundedRectangle (rect, 3.0f, 1.0f);
            g.drawText (txt, rect, juce::Justification::centred);
        }

        // level bars
        const float lvl = juce::jlimit (0.0f, 1.0f, processor.outputLevel.load());
        auto bars = right.reduced (6.0f, 2.0f);
        const int nb = 14;
        const float bw = bars.getWidth() / (float) nb;
        for (int i = 0; i < nb; ++i)
        {
            const float th = (float) (i + 1) / (float) nb;
            const auto c = i < 9 ? col::amber : (i < 12 ? col::gold : col::pink);
            g.setColour (lvl >= th * 0.9f ? c : c.withAlpha (0.12f));
            g.fillRoundedRectangle (bars.getX() + (float) i * bw + 1.0f, bars.getY(), bw - 2.0f, bars.getHeight(), 1.5f);
        }
    }

    // Page panel
    {
        auto pr = panelArea.toFloat();
        const auto pc = pageColours[(int) page];
        for (int i = 3; i >= 1; --i)
        {
            g.setColour (pc.withAlpha (0.08f * (float) (4 - i)));
            g.drawRoundedRectangle (pr.expanded ((float) i * 2.0f), 12.0f, 2.0f);
        }
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRoundedRectangle (pr, 12.0f);
        g.setColour (pc.withAlpha (0.8f));
        g.drawRoundedRectangle (pr, 12.0f, 1.5f);

        g.setColour (pc);
        g.setFont (Fonts::labelBold (22.0f).withExtraKerningFactor (0.3f));
        g.drawText (pageName (page), pr.removeFromTop (42.0f).reduced (40.0f, 0.0f), juce::Justification::centred);

        if (page == Page::sound && bpmAuto.isVisible() && ! bpmSlider.isVisible())
        {
            g.setFont (Fonts::mono (15.0f));
            g.setColour (col::gold);
            g.drawText (juce::String (processor.getSourceBpm(), 1), bpmSlider.getBounds().toFloat(), juce::Justification::centredLeft);
        }
        if (page == Page::fx && fxTab == 2 && ! grMeterArea.isEmpty())
        {
            auto m = grMeterArea.toFloat();
            g.setFont (Fonts::labelBold (12.0f));
            g.setColour (col::cream.withAlpha (0.6f));
            g.drawText ("GAIN REDUCTION", m.removeFromTop (14.0f), juce::Justification::centredLeft);
            auto bar = m.removeFromTop (14.0f);
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.fillRoundedRectangle (bar, 3.0f);
            const float gr = juce::jlimit (0.0f, 30.0f, processor.getSmashReduction());
            g.setColour (col::pink);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * gr / 30.0f), 3.0f);
            g.setFont (Fonts::mono (13.0f));
            g.setColour (col::cream.withAlpha (0.8f));
            g.drawText (juce::String (gr, 1) + " dB", m, juce::Justification::centredLeft);
            g.setFont (Fonts::label (14.0f));
            g.setColour (col::cream.withAlpha (0.5f));
            g.drawFittedText ("Parallel: the smashed copy sits\nunder your dry sound.",
                              grMeterArea.translated (0, 56).withHeight (40), juce::Justification::centredLeft, 2);
        }
        if (page == Page::fx && fxTab == 1 && pSync.isVisible() && ! pRate.isVisible())
        {
            g.setFont (Fonts::mono (15.0f));
            g.setColour (col::pink);
            g.drawText ("1/8 NOTE", pRate.getBounds().toFloat(), juce::Justification::centredLeft);
        }
        if (comingSoon[(int) page][0] != 0)
        {
            g.setColour (col::cream.withAlpha (0.7f));
            g.setFont (Fonts::labelBold (16.0f));
            g.drawText ("COMING NEXT", pr.removeFromTop (60.0f), juce::Justification::centredBottom);
            g.setFont (Fonts::label (15.0f));
            g.setColour (col::cream.withAlpha (0.55f));
            g.drawFittedText (comingSoon[(int) page], pr.removeFromTop (80.0f).toNearestInt().reduced (10, 4),
                              juce::Justification::centredTop, 4);
        }
    }

    // Hero encoder separators
    g.setColour (col::rim.withAlpha (0.5f));
    for (int i = 1; i < 4; ++i)
    {
        const int x = heroArea.getX() + heroArea.getWidth() * i / 4;
        g.drawVerticalLine (x, (float) heroArea.getY() + 14.0f, (float) heroArea.getBottom() - 14.0f);
    }

    // Section labels
    g.setFont (Fonts::labelBold (12.0f).withExtraKerningFactor (0.3f));
    g.setColour (col::cream.withAlpha (0.45f));
    g.drawText ("PERFORM", juce::Rectangle<int> (22, 554, 200, 12), juce::Justification::centredLeft);
    g.drawText ("CHOP REPEAT", juce::Rectangle<int> (268, 554, 200, 12), juce::Justification::centredLeft);
    g.drawText ("MEMORY", juce::Rectangle<int> (524, 554, 160, 12), juce::Justification::centredLeft);

    // Status box
    {
        auto st = statusArea.toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillRoundedRectangle (st, 10.0f);
        g.setColour (col::gold.withAlpha (0.6f));
        g.drawRoundedRectangle (st, 10.0f, 1.2f);

        const int m = juce::jlimit (0, 3, (int) processor.apvts.getRawParameterValue ("mode")->load());
        auto inner = st.reduced (10.0f, 5.0f);
        auto top = inner.removeFromTop (20.0f);
        const float cw = top.getWidth() / 4.0f;
        auto cell = [&] (const juce::String& k, const juce::String& v, juce::Colour c)
        {
            auto r = top.removeFromLeft (cw);
            g.setFont (Fonts::labelBold (11.0f));
            g.setColour (col::cream.withAlpha (0.5f));
            g.drawText (k, r.removeFromLeft (r.getWidth() * 0.42f), juce::Justification::centredLeft);
            g.setFont (Fonts::mono (13.0f));
            g.setColour (c);
            g.drawText (v, r, juce::Justification::centredLeft);
        };
        int loadedKeys = 0;
        for (int n = HazeltapeProcessor::firstKey; n < HazeltapeProcessor::firstKey + HazeltapeProcessor::numKeys; ++n)
            if (processor.getKeySound (n) != nullptr) ++loadedKeys;
        cell ("MODE", juce::String (modeNames[m]).substring (0, 4), modeCols[m]);
        cell ("SRC", m == (int) Mode::multi ? juce::String (loadedKeys) + "/24" : (processor.getSound() != nullptr ? "FILE" : "--"), col::cyan);
        cell ("VOX", juce::String (processor.getActiveVoices()) + "/12", col::gold);
        cell ("CPU", juce::String (juce::roundToInt (processor.getCpuLoad() * 100.0f)) + "%", col::pink);

        g.setFont (Fonts::label (14.0f));
        g.setColour (col::amber.withAlpha (0.85f));
        g.drawFittedText (message, inner.toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
    }

    // Piano bed
    skin::drawPlate (g, piano.getBounds().toFloat().expanded (6.0f, 6.0f), 10.0f, true);
}

void Faceplate::resized()
{
    // Header
    loadButton.setBounds (640, 18, 100, 38);
    loopToggle.setBounds (754, 20, 96, 34);
    reverseToggle.setBounds (856, 20, 128, 34);
    for (int i = 0; i < 4; ++i) modeButtons[(size_t) i].setBounds (198 + i * 134, 76, 126, 32);

    // Deck (left)
    deckArea = { 20, 128, 166, 346 };
    reelL.setBounds (26, 138, 78, 78);
    reelR.setBounds (102, 138, 78, 78);
    vu.setBounds (30, 226, 146, 90);
    master.slider.setBounds (53, 340, 100, 100);
    master.label.setBounds (33, 322, 140, 18);

    // Screen (centre)
    screenArea = { 198, 128, 530, 262 };
    auto inner = screenArea.reduced (12, 6);
    inner.removeFromTop (24);
    auto transport = inner.removeFromBottom (56);
    wave.setBounds (inner.reduced (0, 4));
    keys.setBounds (inner.reduced (0, 4));
    miniL.setBounds (transport.getX(), transport.getY() + 6, 44, 44);
    miniR.setBounds (transport.getX() + 46, transport.getY() + 6, 44, 44);
    timeArea = transport.withTrimmedLeft (100);

    // Hero encoders (under the screen)
    heroArea = { 198, 394, 530, 82 };
    for (int i = 0; i < 4; ++i)
    {
        auto cell = juce::Rectangle<int> (heroArea.getX() + i * heroArea.getWidth() / 4, heroArea.getY(),
                                          heroArea.getWidth() / 4, heroArea.getHeight());
        hero[(size_t) i].label.setBounds (cell.removeFromBottom (20));
        hero[(size_t) i].slider.setBounds (cell.withSizeKeepingCentre (62, 62));
    }

    // Page panel (right)
    panelArea = { 740, 128, 240, 348 };
    pagePrev.setBounds (panelArea.getX() + 8, panelArea.getY() + 8, 30, 26);
    pageNext.setBounds (panelArea.getRight() - 38, panelArea.getY() + 8, 30, 26);
    layoutPanel();

    // Page keys
    for (int i = 0; i < 9; ++i) pageButtons[(size_t) i].setBounds (20 + i * 107, 486, 101, 54);

    // Perform pads + status
    for (int i = 0; i < 8; ++i)
    {
        const int gap = (i >= 3 ? 10 : 0) + (i >= 6 ? 10 : 0);
        pads[(size_t) i].setBounds (20 + i * 82 + gap, 568, 76, 48);
    }
    statusArea = { 708, 566, 272, 52 };

    // Piano: C1..C5 = 29 white keys, real layout
    piano.setBounds (22, 632, 956, 70);
    piano.setKeyWidth ((float) piano.getWidth() / 29.0f);
    piano.setBlackNoteLengthProportion (0.62f);
}

void Faceplate::layoutPanel()
{
    for (auto* k : { &sTune, &sFine, &sRoot, &sVel, &sStart, &sEnd, &eA, &eD, &eS, &eR })
    { k->slider.setVisible (false); k->label.setVisible (false); }
    for (auto& k : gKnobs) { k.slider.setVisible (false); k.label.setVisible (false); }
    freezeToggle.setVisible (false);
    for (auto* k : { &wShift, &wBlend, &wWidth, &wTone, &wWobble, &wEcho, &wFeed, &p1, &p2, &pDelay, &pFeed, &pMix, &pRand,
                     &smMix, &smDrive, &smRel })
    { k->slider.setVisible (false); k->label.setVisible (false); }
    for (juce::Component* c : std::initializer_list<juce::Component*> { &warpBox, &bpmAuto, &bpmSlider, &bpmHalf, &bpmDouble, &warpLabel, &bpmLabel,
                                &fxTabs[0], &fxTabs[1], &fxTabs[2], &wOct, &wDiv, &wOctLabel, &wDivLabel, &wRev,
                                &abA, &abB, &pRev, &wSync, &pSync, &wTime, &pRate, &pRateLabel })
        c->setVisible (false);
    grMeterArea = {};
    slicesSlider.setVisible (false);
    slicesLabel.setVisible (false);
    chopBox.setVisible (false);

    auto area = panelArea.reduced (8).withTrimmedTop (36);
    auto place = [] (Knob& k, juce::Rectangle<int> cell)
    {
        k.label.setBounds (cell.removeFromTop (16));
        k.slider.setBounds (cell.reduced (4, 0));
        k.slider.setVisible (true);
        k.label.setVisible (true);
    };
    auto grid = [&] (std::initializer_list<Knob*> ks, int cols, int rowH)
    {
        int i = 0;
        const int cw = area.getWidth() / cols;
        for (auto* k : ks)
        {
            place (*k, { area.getX() + (i % cols) * cw, area.getY() + (i / cols) * rowH, cw, rowH - 4 });
            ++i;
        }
    };

    if (page == Page::sound)
    {
        grid ({ &sTune, &sFine, &sRoot, &sVel, &sStart, &sEnd }, 3, 96);
        const int m = (int) processor.apvts.getRawParameterValue ("mode")->load();
        if (m == (int) Mode::slice)
        {
            auto row = area.withTrimmedTop (200).removeFromTop (28);
            slicesLabel.setBounds (row.removeFromLeft (60));
            slicesSlider.setBounds (row.removeFromLeft (130));
            auto row2 = area.withTrimmedTop (236).removeFromTop (28);
            row2.removeFromLeft (60);
            chopBox.setBounds (row2.removeFromLeft (130));
            slicesLabel.setVisible (true);
            slicesSlider.setVisible (true);
            chopBox.setVisible (true);
        }
        else if (m == (int) Mode::sampler || m == (int) Mode::multi)
        {
            auto row = area.withTrimmedTop (196).removeFromTop (28);
            warpLabel.setBounds (row.removeFromLeft (46));
            warpBox.setBounds (row.removeFromLeft (118));
            row.removeFromLeft (4);
            bpmHalf.setBounds (row.removeFromLeft (30));
            row.removeFromLeft (2);
            bpmDouble.setBounds (row.removeFromLeft (30));
            auto row2 = area.withTrimmedTop (230).removeFromTop (26);
            bpmLabel.setBounds (row2.removeFromLeft (66));
            bpmAuto.setBounds (row2.removeFromLeft (68));
            bpmSlider.setBounds (row2.reduced (2, 0));
            for (juce::Component* c : std::initializer_list<juce::Component*> { &warpLabel, &warpBox, &bpmHalf, &bpmDouble, &bpmLabel, &bpmAuto })
                c->setVisible (true);
            bpmSlider.setVisible (processor.apvts.getRawParameterValue ("bpmauto")->load() < 0.5f);
        }
    }
    else if (page == Page::fx)
    {
        auto tabs = area.removeFromTop (28);
        for (int i = 0; i < 3; ++i)
        {
            fxTabs[(size_t) i].setBounds (tabs.removeFromLeft (area.getWidth() / 3).reduced (2, 0));
            fxTabs[(size_t) i].setVisible (true);
        }
        area.removeFromTop (6);
        if (fxTab == 0)
        {
            grid ({ &wShift, &wBlend, &wWidth, &wTone, &wWobble, &wEcho }, 3, 78);
            auto rest = area.withTrimmedTop (156);
            const int cw = rest.getWidth() / 3;
            place (wFeed, rest.removeFromLeft (cw).removeFromTop (74));
            auto combos = rest.removeFromTop (74).reduced (3, 8);
            auto c1 = combos.removeFromLeft (combos.getWidth() / 2).reduced (2, 0);
            auto c2 = combos.reduced (2, 0);
            wOctLabel.setBounds (c1.removeFromTop (16));
            wOct.setBounds (c1.removeFromTop (28));
            wSync.setBounds (c2.removeFromTop (18));
            wDiv.setBounds (c2.removeFromTop (28));
            wTime.setBounds (wDiv.getBounds());
            const bool echoSynced = processor.apvts.getRawParameterValue ("wsync")->load() > 0.5f;
            auto bottom = area.withTrimmedTop (234).removeFromTop (28);
            wRev.setBounds (bottom.removeFromLeft (110));
            abB.setBounds (bottom.removeFromRight (40));
            bottom.removeFromRight (4);
            abA.setBounds (bottom.removeFromRight (40));
            for (juce::Component* c : std::initializer_list<juce::Component*> { &wOct, &wOctLabel, &wSync, &wRev, &abA, &abB })
                c->setVisible (true);
            wDiv.setVisible (echoSynced);
            wTime.setVisible (! echoSynced);
        }
        else if (fxTab == 1)
        {
            grid ({ &p1, &p2, &pMix, &pDelay, &pFeed, &pRand }, 3, 96);
            auto row = area.withTrimmedTop (200).removeFromTop (28);
            pRev.setBounds (row.removeFromLeft (112));
            pSync.setBounds (row.removeFromLeft (80));
            auto row2 = area.withTrimmedTop (234).removeFromTop (26);
            pRateLabel.setBounds (row2.removeFromLeft (84));
            pRate.setBounds (row2.reduced (2, 0));
            const bool jumpSynced = processor.apvts.getRawParameterValue ("psync")->load() > 0.5f;
            for (juce::Component* c : std::initializer_list<juce::Component*> { &pRev, &pSync, &pRateLabel })
                c->setVisible (true);
            pRate.setVisible (! jumpSynced);
        }
        else
        {
            grid ({ &smMix, &smDrive, &smRel }, 3, 100);
            grMeterArea = area.withTrimmedTop (120).removeFromTop (48).reduced (6, 4);
        }
    }
    else if (page == Page::env)
    {
        grid ({ &eA, &eD, &eS, &eR }, 2, 130);
    }
    else if (page == Page::grain)
    {
        grid ({ &gKnobs[0], &gKnobs[1], &gKnobs[2], &gKnobs[3], &gKnobs[4], &gKnobs[5], &gKnobs[6], &gKnobs[7] }, 3, 96);
        const int cw = area.getWidth() / 3;
        freezeToggle.setBounds (area.getX() + 2 * cw - 10, area.getY() + 2 * 96 + 30, cw + 10, 30);
        freezeToggle.setVisible (true);
    }
}

//==============================================================================
HazeltapeEditor::HazeltapeEditor (HazeltapeProcessor& p)
    : AudioProcessorEditor (&p), face (p)
{
    face.setLookAndFeel (&lnf);
    addAndMakeVisible (face);

    setResizable (true, true);
    if (auto* c = getConstrainer())
    {
        c->setFixedAspectRatio ((double) Faceplate::W / (double) Faceplate::H);
        c->setSizeLimits (Faceplate::W * 6 / 10, Faceplate::H * 6 / 10, Faceplate::W * 2, Faceplate::H * 2);
    }
    setSize (Faceplate::W, Faceplate::H);
}

HazeltapeEditor::~HazeltapeEditor()
{
    face.setLookAndFeel (nullptr);
}

void HazeltapeEditor::resized()
{
    const float scale = (float) getWidth() / (float) Faceplate::W;
    face.setBounds (0, 0, Faceplate::W, Faceplate::H);
    face.setTransform (juce::AffineTransform::scale (scale));
}
