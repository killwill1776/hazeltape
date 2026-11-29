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

    g.setColour (colours::glow);
    g.fillRect (xs - 1.0f, 0.0f, 2.0f, r.getHeight());
    g.fillRect (xe - 1.0f, 0.0f, 2.0f, r.getHeight());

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
HazeltapeEditor::HazeltapeEditor (HazeltapeProcessor& p)
    : AudioProcessorEditor (&p), processor (p), wave (p)
{
    addAndMakeVisible (wave);
    wave.onMessage = [this] (const juce::String& m) { showMessage (m); };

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
    {
        auto& k = knobs[i];
        k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 72, 16);
        k.slider.setColour (juce::Slider::rotarySliderFillColourId, colours::glow);
        k.slider.setColour (juce::Slider::rotarySliderOutlineColourId, colours::panel);
        k.slider.setColour (juce::Slider::thumbColourId, colours::cream);
        k.slider.setColour (juce::Slider::textBoxTextColourId, colours::cream);
        k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        k.label.setText (ids[i].second, juce::dontSendNotification);
        k.label.setJustificationType (juce::Justification::centred);
        k.label.setColour (juce::Label::textColourId, colours::hazel);
        addAndMakeVisible (k.slider);
        addAndMakeVisible (k.label);
        k.attach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.apvts, ids[i].first, k.slider);
    }

    status.setColour (juce::Label::textColourId, colours::dim);
    status.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (status);

    processor.addChangeListener (this);
    processor.apvts.addParameterListener ("start", this);
    processor.apvts.addParameterListener ("end", this);

    setResizable (true, true);
    setResizeLimits (640, 420, 1600, 1000);
    setSize (820, 480);
    wave.refresh();
}

HazeltapeEditor::~HazeltapeEditor()
{
    processor.removeChangeListener (this);
    processor.apvts.removeParameterListener ("start", this);
    processor.apvts.removeParameterListener ("end", this);
}

void HazeltapeEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    wave.refresh();
}

void HazeltapeEditor::parameterChanged (const juce::String&, float)
{
    juce::Component::SafePointer<hz::WaveView> w (&wave);
    juce::MessageManager::callAsync ([w] { if (w != nullptr) w->repaint(); });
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

    status.setBounds (area.removeFromBottom (20));
    area.removeFromBottom (6);

    auto knobArea = area.removeFromBottom (juce::jmin (220, area.getHeight() / 2));
    area.removeFromBottom (12);
    wave.setBounds (area);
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
