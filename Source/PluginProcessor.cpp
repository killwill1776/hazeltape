#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    using NRange = juce::NormalisableRange<float>;

    NRange timeRange (float lo, float hi)
    {
        NRange r (lo, hi);
        r.setSkewForCentre (juce::jmin (hi, lo + (hi - lo) * 0.08f));
        return r;
    }

    juce::String msLabel (float v, int)
    {
        return v < 1.0f ? juce::String (juce::roundToInt (v * 1000.0f)) + " ms"
                        : juce::String (v, 2) + " s";
    }
}

HazeltapeProcessor::HazeltapeProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "HAZELTAPE", createLayout())
{
    auto p = [this] (const char* id) { return apvts.getRawParameterValue (id); };
    raw = { p ("start"), p ("end"), p ("loop"), p ("reverse"), p ("tune"), p ("fine"), p ("root"),
            p ("attack"), p ("decay"), p ("sustain"), p ("release"), p ("velsens"), p ("output"),
            p ("mode"), p ("slices"), p ("chop"),
            p ("gpos"), p ("gscan"), p ("gsize"), p ("gdensity"), p ("gspray"), p ("gpitch"),
            p ("greverse"), p ("gspread"), p ("gfreeze") };
}

juce::AudioProcessorValueTreeState::ParameterLayout HazeltapeProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto pct = AudioParameterFloatAttributes().withStringFromValueFunction (
        [] (float v, int) { return String (roundToInt (v * 100.0f)) + "%"; });
    auto time = AudioParameterFloatAttributes().withStringFromValueFunction (msLabel);

    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "start", 1 }, "Start", NRange (0.0f, 1.0f), 0.0f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "end", 1 },   "End",   NRange (0.0f, 1.0f), 1.0f, pct));
    l.add (std::make_unique<AudioParameterBool>  (ParameterID { "loop", 1 },    "Loop", false));
    l.add (std::make_unique<AudioParameterBool>  (ParameterID { "reverse", 1 }, "Reverse", false));
    l.add (std::make_unique<AudioParameterInt>   (ParameterID { "tune", 1 }, "Tune", -24, 24, 0,
                                                  AudioParameterIntAttributes().withLabel ("st")));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "fine", 1 }, "Fine", NRange (-100.0f, 100.0f, 1.0f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)) + " ct"; })));
    l.add (std::make_unique<AudioParameterInt>   (ParameterID { "root", 1 }, "Root Note", 0, 127, 60,
        AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int)
            { return MidiMessage::getMidiNoteName (v, true, true, 3); })));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "attack", 1 },  "Attack",  timeRange (0.0005f, 5.0f), 0.002f, time));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "decay", 1 },   "Decay",   timeRange (0.001f, 5.0f), 0.3f, time));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "sustain", 1 }, "Sustain", NRange (0.0f, 1.0f), 1.0f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "release", 1 }, "Release", timeRange (0.002f, 8.0f), 0.25f, time));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "velsens", 1 }, "Velocity", NRange (0.0f, 1.0f), 0.8f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "output", 1 }, "Output",
                                                  NRange (-60.0f, 6.0f, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " dB"; })));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "mode", 1 }, "Mode",
                                                   StringArray { "Sampler", "Slice", "Multi", "Grain" }, 0));
    l.add (std::make_unique<AudioParameterInt>    (ParameterID { "slices", 1 }, "Slices", 2, hz::maxSlices, 24));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "chop", 1 }, "Chop",
                                                   StringArray { "Equal", "Transient" }, 0));

    // Grain
    auto ms = AudioParameterFloatAttributes().withStringFromValueFunction (
        [] (float v, int) { return String (roundToInt (v)) + " ms"; });
    auto times = AudioParameterFloatAttributes().withStringFromValueFunction (
        [] (float v, int) { return String (v, 2) + "x"; });
    NRange size (5.0f, 1000.0f); size.setSkewForCentre (120.0f);
    NRange dens (1.0f, 200.0f);  dens.setSkewForCentre (20.0f);
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "gpos", 1 },     "Grain Position", NRange (0.0f, 1.0f), 0.0f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "gscan", 1 },    "Grain Scan", NRange (-2.0f, 2.0f), 0.0f, times));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "gsize", 1 },    "Grain Size", size, 120.0f, ms));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "gdensity", 1 }, "Grain Density", dens, 20.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, v < 10.0f ? 1 : 0) + " /s"; })));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "gspray", 1 },   "Grain Spray", NRange (0.0f, 1.0f), 0.05f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "gpitch", 1 },   "Grain Pitch Scatter", NRange (0.0f, 24.0f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " st"; })));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "greverse", 1 }, "Grain Reverse", NRange (0.0f, 1.0f), 0.0f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "gspread", 1 },  "Grain Spread", NRange (0.0f, 1.0f), 0.5f, pct));
    l.add (std::make_unique<AudioParameterBool>  (ParameterID { "gfreeze", 1 },  "Grain Freeze", false));
    return l;
}

hz::SamplerParams HazeltapeProcessor::readParams() const
{
    hz::SamplerParams s;
    s.start     = raw.start->load();
    s.end       = raw.end->load();
    s.loop      = raw.loop->load() > 0.5f;
    s.reverse   = raw.reverse->load() > 0.5f;
    s.tuneSemis = raw.tune->load() + raw.fine->load() / 100.0f;
    s.rootNote  = (int) raw.root->load();
    s.attack    = raw.attack->load();
    s.decay     = raw.decay->load();
    s.sustain   = raw.sustain->load();
    s.release   = raw.release->load();
    s.velSens   = raw.velSens->load();
    s.mode      = (hz::Mode) juce::jlimit (0, 3, (int) raw.mode->load());
    s.sliceCount = (int) raw.slices->load();
    s.sliceTransient = raw.chop->load() > 0.5f;
    s.sliceBaseNote = firstKey;
    s.grainPos = raw.gpos->load();
    s.grainScan = raw.gscan->load();
    s.grainSizeMs = raw.gsize->load();
    s.grainDensity = raw.gdensity->load();
    s.grainSpray = raw.gspray->load();
    s.grainPitchScatter = raw.gpitch->load();
    s.grainReverse = raw.greverse->load();
    s.grainSpread = raw.gspread->load();
    s.grainFreeze = raw.gfreeze->load() > 0.5f;
    return s;
}

void HazeltapeProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock);
    loadMeasurer.reset (sampleRate, samplesPerBlock);
    outGain.reset (sampleRate, 0.02);
    outGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (raw.output->load(), -60.0f));
}

bool HazeltapeProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

void HazeltapeProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    juce::AudioProcessLoadMeasurer::ScopedTimer timer (loadMeasurer, buffer.getNumSamples());
    buffer.clear();

    keyboardState.processNextMidiBuffer (midi, 0, buffer.getNumSamples(), true);   // on-screen keys
    engine.setParams (readParams());
    engine.render (buffer, midi);

    outGain.setTargetValue (juce::Decibels::decibelsToGain (raw.output->load(), -60.0f));
    if (outGain.isSmoothing())
        outGain.applyGain (buffer, buffer.getNumSamples());
    else
        buffer.applyGain (outGain.getTargetValue());

    float peak = 0.0f;
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        peak = juce::jmax (peak, buffer.getMagnitude (ch, 0, buffer.getNumSamples()));
    const float prev = outputLevel.load();
    outputLevel.store (peak > prev ? peak : prev * 0.92f);
}

juce::String HazeltapeProcessor::loadSample (const juce::File& file)
{
    auto err = engine.loadFile (file);
    if (err.isEmpty())
    {
        apvts.state.setProperty ("samplePath", file.getFullPathName(), nullptr);
        sendChangeMessage();
    }
    return err;
}

static juce::Identifier keyId (int note) { return "key" + juce::String (note); }

juce::String HazeltapeProcessor::loadKeySample (int midiNote, const juce::File& file)
{
    auto err = engine.loadKeyFile (midiNote, file);
    if (err.isEmpty())
    {
        apvts.state.getOrCreateChildWithName ("Keys", nullptr)
             .setProperty (keyId (midiNote), file.getFullPathName(), nullptr);
        sendChangeMessage();
    }
    return err;
}

void HazeltapeProcessor::clearKeySample (int midiNote)
{
    engine.clearKey (midiNote);
    apvts.state.getOrCreateChildWithName ("Keys", nullptr).removeProperty (keyId (midiNote), nullptr);
    sendChangeMessage();
}

juce::AudioProcessorEditor* HazeltapeProcessor::createEditor()
{
    return new HazeltapeEditor (*this);
}

void HazeltapeProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void HazeltapeProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));

            const juce::File f (apvts.state.getProperty ("samplePath").toString());
            if (f.existsAsFile())
                engine.loadFile (f);

            for (int n = 0; n < 128; ++n) engine.clearKey (n);
            const auto keys = apvts.state.getChildWithName ("Keys");
            for (int i = 0; i < keys.getNumProperties(); ++i)
            {
                const auto name = keys.getPropertyName (i).toString();
                const juce::File kf (keys.getProperty (name).toString());
                if (name.startsWith ("key") && kf.existsAsFile())
                    engine.loadKeyFile (name.substring (3).getIntValue(), kf);
            }
            sendChangeMessage();
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new HazeltapeProcessor();
}
