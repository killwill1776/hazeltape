#include "PluginEditor.h"

HazeltapeEditor::HazeltapeEditor (HazeltapeProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setSize (720, 420);
}

void HazeltapeEditor::paint (juce::Graphics& g)
{
    // Warm hazel-brown tape tones.
    g.fillAll (juce::Colour (0xff2a1e16));

    auto area = getLocalBounds().reduced (24);

    g.setColour (juce::Colour (0xffe8d5b5));
    g.setFont (juce::FontOptions (40.0f, juce::Font::bold));
    g.drawText ("Hazeltape", area.removeFromTop (56), juce::Justification::centredLeft);

    g.setColour (juce::Colour (0xffb08a5e));
    g.setFont (juce::FontOptions (16.0f));
    g.drawText ("by PHANTOMWAVS", area.removeFromTop (24), juce::Justification::centredLeft);

    g.setColour (juce::Colour (0x66e8d5b5));
    g.setFont (juce::FontOptions (13.0f));
    g.drawText ("v" + juce::String (JucePlugin_VersionString) + "  scaffold build",
                getLocalBounds().reduced (24).removeFromBottom (20),
                juce::Justification::bottomRight);
}
