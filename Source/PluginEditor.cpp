#include "PluginEditor.h"

using namespace hz;

//==============================================================================
WaveView::WaveView (HazeltapeProcessor& p) : proc (p)
{
    setMouseCursor (juce::MouseCursor::IBeamCursor);
}

void WaveView::refresh()
{
    peaks.clear();
    name.clear();

    if (auto snd = proc.getSound())
    {
        const auto& buf = snd->getBuffer();
        const int cols = juce::jmax (1, getWidth());
        const int len = buf.getNumSamples();
        peaks.resize ((size_t) cols, 0.0f);

        for (int c = 0; c < cols; ++c)
        {
            const int a = (int) ((juce::int64) c * len / cols);
            const int b = juce::jmax (a + 1, (int) ((juce::int64) (c + 1) * len / cols));
            float m = 0.0f;
            for (int ch = 0; ch < buf.getNumChannels(); ++ch)
                m = juce::jmax (m, buf.getMagnitude (ch, a, juce::jmin (b, len) - a));
            peaks[(size_t) c] = m;
        }
        name = snd->getName();
        sampleLength = len;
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
    g.setColour (colours::panel);
    g.fillRoundedRectangle (r, 8.0f);

    if (dragHover)
    {
        g.setColour (colours::glow);
        g.drawRoundedRectangle (r.reduced (1.0f), 8.0f, 2.0f);
    }

    if (peaks.empty())
    {
        g.setColour (colours::dim);
        g.setFont (juce::FontOptions (18.0f));
        g.drawText ("Drop a sound here, or hit Load", getLocalBounds(), juce::Justification::centred);
        return;
    }

    const float s = paramForMarker (true)->getValue();
    const float e = paramForMarker (false)->getValue();
    const float xs = s * r.getWidth(), xe = e * r.getWidth();
    const float mid = r.getCentreY(), half = r.getHeight() * 0.42f;

    for (size_t c = 0; c < peaks.size(); ++c)
    {
        const float x = (float) c;
        const bool inside = x >= juce::jmin (xs, xe) && x <= juce::jmax (xs, xe);
        g.setColour (inside ? colours::cream : colours::dim);
        const float h = juce::jmax (0.5f, peaks[c] * half);
        g.drawVerticalLine ((int) c, mid - h, mid + h);
    }

    const int modeNow = (int) proc.apvts.getRawParameterValue ("mode")->load();
    const bool sliceMode = modeNow == (int) hz::Mode::slice;
    if (modeNow == (int) hz::Mode::grain)
    {
        const float gx = r.getWidth() * proc.apvts.getRawParameterValue ("gpos")->load();
        const float sw = r.getWidth() * proc.apvts.getRawParameterValue ("gspray")->load();
        g.setColour (colours::glow.withAlpha (0.18f));
        g.fillRect (juce::Rectangle<float> (gx - sw, 0.0f, sw * 2.0f, r.getHeight()).getIntersection (r));
        g.setColour (colours::glow);
        g.fillRect (gx - 1.0f, 0.0f, 2.0f, r.getHeight());
    }
    else if (sliceMode)
    {
        if (auto snd = proc.getSound())
        {
            std::array<int, hz::maxSlices + 1> b {};
            const int n = snd->computeSlices ((int) proc.apvts.getRawParameterValue ("slices")->load(),
                                              proc.apvts.getRawParameterValue ("chop")->load() > 0.5f, b);
            g.setFont (juce::FontOptions (11.0f));
            for (int i = 0; i < n; ++i)
            {
                const float x = r.getWidth() * (float) b[(size_t) i] / (float) juce::jmax (1, sampleLength);
                g.setColour (colours::glow.withAlpha (0.8f));
                g.fillRect (x, 0.0f, 1.0f, r.getHeight());
                g.setColour (colours::hazel);
                g.drawText (juce::MidiMessage::getMidiNoteName (HazeltapeProcessor::firstKey + i, true, true, 3),
                            juce::Rectangle<float> (x + 3.0f, r.getBottom() - 18.0f, 40.0f, 14.0f),
                            juce::Justification::left);
            }
        }
    }
    else
    {
        g.setColour (colours::glow);
        g.fillRect (xs - 1.0f, 0.0f, 2.0f, r.getHeight());
        g.fillRect (xe - 1.0f, 0.0f, 2.0f, r.getHeight());
    }

    g.setColour (colours::hazel);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (name, getLocalBounds().reduced (10, 6), juce::Justification::topLeft);
}

void WaveView::mouseDown (const juce::MouseEvent& e)
{
    if (peaks.empty()) return;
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
    paramForMarker (dragging == 1)->setValueNotifyingHost (xToNorm ((float) e.x));
    repaint();
}

void WaveView::mouseUp (const juce::MouseEvent&)
{
    if (dragging != 0)
        paramForMarker (dragging == 1)->endChangeGesture();
    dragging = 0;
}

bool WaveView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3;m4a;caf"))
            return true;
    return false;
}

void WaveView::filesDropped (const juce::StringArray& files, int, int)
{
    dragHover = false;
    for (auto& f : files)
    {
        const juce::File file (f);
        if (! file.hasFileExtension ("wav;aif;aiff;flac;ogg;mp3;m4a;caf")) continue;
        auto err = proc.loadSample (file);
        if (onMessage) onMessage (err.isEmpty() ? "Loaded " + file.getFileName() : err);
        break;
    }
    repaint();
}

//==============================================================================
int KeyStrip::keyAt (int x) const
{
    const int k = x * HazeltapeProcessor::numKeys / juce::jmax (1, getWidth());
    return juce::jlimit (0, HazeltapeProcessor::numKeys - 1, k);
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

        g.setColour (k == hoverKey ? colours::glow.withAlpha (0.5f)
                                   : (black ? colours::panel.darker (0.4f) : colours::panel));
        g.fillRoundedRectangle (cell, 4.0f);
        if (snd != nullptr)
        {
            g.setColour (colours::glow);
            g.fillRoundedRectangle (cell.removeFromBottom (5.0f), 2.0f);
        }

        g.setColour (colours::hazel);
        g.setFont (juce::FontOptions (11.0f));
        auto label = juce::Rectangle<float> ((float) k * w, 4.0f, w, 14.0f);
        g.drawText (juce::MidiMessage::getMidiNoteName (note, true, true, 3), label, juce::Justification::centred);

        if (snd != nullptr)
        {
            g.setColour (colours::cream);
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
    // Several files: fill consecutive keys starting where they were dropped.
    int k = keyAt (x);
    int loaded = 0;
    for (auto& f : files)
    {
        if (k >= HazeltapeProcessor::numKeys) break;
        const juce::File file (f);
        if (! file.hasFileExtension ("wav;aif;aiff;flac;ogg;mp3;m4a;caf")) continue;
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
HazeltapeEditor::HazeltapeEditor (HazeltapeProcessor& p)
    : AudioProcessorEditor (&p), processor (p), wave (p), keys (p)
{
    addAndMakeVisible (wave);
    addChildComponent (keys);
    wave.onMessage = [this] (const juce::String& m) { showMessage (m); };
    keys.onMessage = [this] (const juce::String& m) { showMessage (m); };

    for (auto* box : { &modeBox, &chopBox })
    {
        box->setColour (juce::ComboBox::backgroundColourId, colours::panel);
        box->setColour (juce::ComboBox::textColourId, colours::cream);
        box->setColour (juce::ComboBox::outlineColourId, colours::hazel.withAlpha (0.4f));
        box->setColour (juce::ComboBox::arrowColourId, colours::glow);
        addAndMakeVisible (*box);
    }
    modeBox.addItemList ({ "Sampler", "Slice", "Multi", "Grain" }, 1);
    chopBox.addItemList ({ "Equal", "Transient" }, 1);
    modeAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, "mode", modeBox);
    chopAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, "chop", chopBox);

    slicesSlider.setSliderStyle (juce::Slider::IncDecButtons);
    slicesSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 40, 22);
    slicesSlider.setColour (juce::Slider::textBoxTextColourId, colours::cream);
    slicesSlider.setColour (juce::Slider::textBoxOutlineColourId, colours::hazel.withAlpha (0.4f));
    slicesLabel.setText ("Slices", juce::dontSendNotification);
    slicesLabel.setColour (juce::Label::textColourId, colours::hazel);
    addAndMakeVisible (slicesSlider);
    addAndMakeVisible (slicesLabel);
    slicesAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.apvts, "slices", slicesSlider);

    loadButton.setColour (juce::TextButton::buttonColourId, colours::panel);
    loadButton.setColour (juce::TextButton::textColourOffId, colours::cream);
    loadButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Load a sound", juce::File(),
                                                       "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.m4a;*.caf");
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

    for (auto* b : { &loopButton, &reverseButton })
    {
        b->setColour (juce::ToggleButton::textColourId, colours::cream);
        b->setColour (juce::ToggleButton::tickColourId, colours::glow);
        addAndMakeVisible (*b);
    }
    loopAttach    = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "loop", loopButton);
    reverseAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "reverse", reverseButton);

    const std::array<std::pair<const char*, const char*>, 11> ids {{
        { "tune", "Tune" }, { "fine", "Fine" }, { "root", "Root" },
        { "attack", "Attack" }, { "decay", "Decay" }, { "sustain", "Sustain" }, { "release", "Release" },
        { "velsens", "Velocity" }, { "start", "Start" }, { "end", "End" }, { "output", "Output" } }};

    for (size_t i = 0; i < knobs.size(); ++i)
        setupKnob (knobs[i], ids[i].first, ids[i].second);

    const std::array<std::pair<const char*, const char*>, 8> gids {{
        { "gpos", "Position" }, { "gscan", "Scan" }, { "gsize", "Size" }, { "gdensity", "Density" },
        { "gspray", "Spray" }, { "gpitch", "Scatter" }, { "greverse", "Reverse %" }, { "gspread", "Spread" } }};
    for (size_t i = 0; i < grainKnobs.size(); ++i)
        setupKnob (grainKnobs[i], gids[i].first, gids[i].second);

    freezeButton.setColour (juce::ToggleButton::textColourId, colours::cream);
    freezeButton.setColour (juce::ToggleButton::tickColourId, colours::glow);
    addChildComponent (freezeButton);
    freezeAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "gfreeze", freezeButton);

    status.setColour (juce::Label::textColourId, colours::dim);
    status.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (status);

    processor.addChangeListener (this);
    for (auto* id : { "start", "end", "mode", "slices", "chop", "gpos", "gspray" })
        processor.apvts.addParameterListener (id, this);

    setResizable (true, true);
    setResizeLimits (700, 560, 1600, 1100);
    setSize (900, 640);
    wave.refresh();
    updateModeView();
}

void HazeltapeEditor::setupKnob (Knob& k, const char* paramId, const char* label)
{
    k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 72, 16);
    k.slider.setColour (juce::Slider::rotarySliderFillColourId, colours::glow);
    k.slider.setColour (juce::Slider::rotarySliderOutlineColourId, colours::panel);
    k.slider.setColour (juce::Slider::thumbColourId, colours::cream);
    k.slider.setColour (juce::Slider::textBoxTextColourId, colours::cream);
    k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    k.label.setText (label, juce::dontSendNotification);
    k.label.setJustificationType (juce::Justification::centred);
    k.label.setColour (juce::Label::textColourId, colours::hazel);
    addAndMakeVisible (k.slider);
    addAndMakeVisible (k.label);
    k.attach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, paramId, k.slider);
}

HazeltapeEditor::~HazeltapeEditor()
{
    processor.removeChangeListener (this);
    for (auto* id : { "start", "end", "mode", "slices", "chop", "gpos", "gspray" })
        processor.apvts.removeParameterListener (id, this);
}

void HazeltapeEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    wave.refresh();
    keys.repaint();
}

void HazeltapeEditor::parameterChanged (const juce::String&, float)
{
    juce::Component::SafePointer<HazeltapeEditor> self (this);
    juce::MessageManager::callAsync ([self] { if (self != nullptr) self->updateModeView(); });
}

void HazeltapeEditor::updateModeView()
{
    const auto mode = (hz::Mode) juce::jlimit (0, 3, (int) processor.apvts.getRawParameterValue ("mode")->load());
    const bool multi = mode == hz::Mode::multi, slice = mode == hz::Mode::slice, grain = mode == hz::Mode::grain;
    for (auto& k : grainKnobs) { k.slider.setVisible (grain); k.label.setVisible (grain); }
    freezeButton.setVisible (grain);
    if (grain != grainLayout) { grainLayout = grain; resized(); }

    wave.setVisible (! multi);
    keys.setVisible (multi);
    chopBox.setVisible (slice);
    slicesSlider.setVisible (slice);
    slicesLabel.setVisible (slice);

    // Start/End only steer Sampler mode; Root only matters when playing chromatically.
    for (auto& k : knobs)
    {
        const auto t = k.label.getText();
        const bool chromatic = mode == hz::Mode::sampler || mode == hz::Mode::grain;
        const bool relevant = ! (((t == "Start" || t == "End") && mode != hz::Mode::sampler)
                                 || (t == "Root" && ! chromatic));
        k.slider.setEnabled (relevant);
        k.slider.setAlpha (relevant ? 1.0f : 0.35f);
    }

    if (multi && ! keysHintShown)
    {
        showMessage ("Multi: drop a sound on each key (or several at once). Right-click a key to clear it.");
        keysHintShown = true;
    }
    wave.repaint();
    keys.repaint();
}

void HazeltapeEditor::showMessage (const juce::String& m)
{
    status.setText (m, juce::dontSendNotification);
}

void HazeltapeEditor::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg);

    auto top = getLocalBounds().reduced (20).removeFromTop (44);
    g.setColour (colours::cream);
    g.setFont (juce::FontOptions (32.0f, juce::Font::bold));
    g.drawText ("Hazeltape", top, juce::Justification::centredLeft);

    g.setColour (colours::hazel);
    g.setFont (juce::FontOptions (14.0f));
    g.drawText ("by PHANTOMWAVS  v" + juce::String (JucePlugin_VersionString),
                top.withTrimmedLeft (190), juce::Justification::centredLeft);
}

void HazeltapeEditor::resized()
{
    auto area = getLocalBounds().reduced (20);
    auto top = area.removeFromTop (44);
    loadButton.setBounds (top.removeFromRight (90).reduced (0, 6));
    top.removeFromRight (10);
    reverseButton.setBounds (top.removeFromRight (100));
    loopButton.setBounds (top.removeFromRight (80));

    area.removeFromTop (6);
    auto modeRow = area.removeFromTop (28);
    modeBox.setBounds (modeRow.removeFromLeft (130));
    modeRow.removeFromLeft (16);
    chopBox.setBounds (modeRow.removeFromLeft (120));
    modeRow.removeFromLeft (16);
    slicesLabel.setBounds (modeRow.removeFromLeft (50));
    slicesSlider.setBounds (modeRow.removeFromLeft (110));
    area.removeFromTop (8);

    status.setBounds (area.removeFromBottom (20));
    area.removeFromBottom (6);

    if (grainLayout)
    {
        auto grainArea = area.removeFromBottom (110);
        freezeButton.setBounds (grainArea.removeFromRight (90).withSizeKeepingCentre (90, 28));
        const int gw = grainArea.getWidth() / (int) grainKnobs.size();
        for (size_t i = 0; i < grainKnobs.size(); ++i)
        {
            juce::Rectangle<int> cell (grainArea.getX() + (int) i * gw, grainArea.getY(), gw, grainArea.getHeight());
            grainKnobs[i].label.setBounds (cell.removeFromTop (16));
            grainKnobs[i].slider.setBounds (cell.reduced (6, 2));
        }
        area.removeFromBottom (8);
    }
    auto knobArea = area.removeFromBottom (juce::jmin (220, area.getHeight() / 2));
    area.removeFromBottom (12);
    wave.setBounds (area);
    keys.setBounds (area);
    wave.refresh();

    // Two rows: pitch + envelope on top, the rest below.
    const int perRow = 6;
    auto rowH = knobArea.getHeight() / 2;
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        const int row = (int) i / perRow, col = (int) i % perRow;
        const int w = knobArea.getWidth() / perRow;
        juce::Rectangle<int> cell (knobArea.getX() + col * w, knobArea.getY() + row * rowH, w, rowH);
        knobs[i].label.setBounds (cell.removeFromTop (16));
        knobs[i].slider.setBounds (cell.reduced (6, 2));
    }
}
