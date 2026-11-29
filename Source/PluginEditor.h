#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

class HazeltapeEditor final : public juce::AudioProcessorEditor
{
public:
    explicit HazeltapeEditor (HazeltapeProcessor&);
    ~HazeltapeEditor() override = default;

    void paint (juce::Graphics&) override;
    void resized() override {}

private:
    HazeltapeProcessor& processor;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HazeltapeEditor)
};
