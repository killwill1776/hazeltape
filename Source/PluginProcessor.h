#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "SamplerEngine.h"
#include "FxChain.h"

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
    double getTailLengthSeconds() const override { return 4.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // Message thread. Empty string = success, otherwise a message for the UI.
    juce::String loadSample (const juce::File& file);
    juce::String loadKeySample (int midiNote, const juce::File& file);
    void clearKeySample (int midiNote);
    hz::SampleSound::Ptr getSound() const { return engine.getMainSound(); }
    hz::SampleSound::Ptr getKeySound (int note) const { return engine.getKeySound (note); }

    // Keys shown in Multi mode: C2..B3, the same 24 the OP-1 drum sampler uses.
    static constexpr int firstKey = 48, numKeys = 24;

    juce::AudioProcessorValueTreeState apvts;

    // UI feedback
    juce::MidiKeyboardState keyboardState;
    std::atomic<float> outputLevel { 0.0f };    // smoothed peak, linear
    float getCpuLoad() const { return (float) loadMeasurer.getLoadAsProportion(); }
    int getActiveVoices() const { return engine.activeVoices.load(); }
    double getPlayheadSeconds() const { return engine.playheadSeconds.load(); }
    double getHostBpm() const { return hostBpm.load(); }
    // The tempo the warp engine assumes for the main sound's current region.
    double getSourceBpm() const;
    void panic() { engine.panic(); keyboardState.allNotesOff (0); }
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    float getSmashReduction() const { return fx.smashReductionDb.load(); }

    // WARP A/B snapshots (message thread). Switching stores the current WARP settings in the
    // slot you're leaving and recalls the other one. A fresh slot starts as a copy.
    static const juce::StringArray& warpParamIds();
    void selectWarpSlot (int slot);
    int getWarpSlot() const { return warpSlot; }

private:
    hz::SamplerParams readParams() const;
    hz::FxParams readFxParams() const;
    hz::FxChain fx;
    std::array<std::vector<float>, 2> warpSnap;
    int warpSlot = 0;

    hz::SamplerEngine engine;
    juce::SmoothedValue<float> outGain;
    juce::AudioProcessLoadMeasurer loadMeasurer;
    std::atomic<double> hostBpm { 120.0 };

    struct Raw
    {
        std::atomic<float>* start {}, *end {}, *loop {}, *reverse {}, *tune {}, *fine {}, *root {},
                           *attack {}, *decay {}, *sustain {}, *release {}, *velSens {}, *output {},
                           *mode {}, *slices {}, *chop {},
                           *gpos {}, *gscan {}, *gsize {}, *gdensity {}, *gspray {}, *gpitch {}, *greverse {}, *gspread {}, *gfreeze {},
                           *warp {}, *bpmAuto {}, *srcBpm {},
                           *wshift {}, *wblend {}, *woct {}, *wwidth {}, *wtone {}, *wwobble {}, *wreverse {},
                           *wdelay {}, *wdiv {}, *wfeed {},
                           *p1 {}, *p2 {}, *pdelay {}, *pfeed {}, *pmix {}, *prandom {}, *preverse {},
                           *smash {}, *sdrive {}, *srelease {},
                           *wsync {}, *wtime {}, *psync {}, *prate {};
    } raw;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HazeltapeProcessor)
};
