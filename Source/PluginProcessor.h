#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "SamplerEngine.h"

// Hazeltape by PHANTOMWAVS
class HazeltapeProcessor final : public juce::AudioProcessor,
                                 public juce::ChangeBroadcaster
{
public:
    HazeltapeProcessor();
    ~HazeltapeProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // Message thread. Empty string = success, otherwise a message for the UI.
    juce::String loadSample (const juce::File& file);
    hz::SampleSound::Ptr getSound() const { return engine.getCurrentSound(); }

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

private:
    hz::SamplerParams readParams() const;

    hz::SamplerEngine engine;
    juce::SmoothedValue<float> outGain;

    struct Raw
    {
        std::atomic<float>* start {}, *end {}, *loop {}, *reverse {}, *tune {}, *fine {}, *root {},
                           *attack {}, *decay {}, *sustain {}, *release {}, *velSens {}, *output {};
    } raw;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HazeltapeProcessor)
};
