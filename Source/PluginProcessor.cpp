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
            p ("greverse"), p ("gspread"), p ("gfreeze"),
            p ("warp"), p ("bpmauto"), p ("srcbpm"),
            p ("wshift"), p ("wblend"), p ("woct"), p ("wwidth"), p ("wtone"), p ("wwobble"), p ("wreverse"),
            p ("wdelay"), p ("wdiv"), p ("wfeed"),
            p ("p1"), p ("p2"), p ("pdelay"), p ("pfeed"), p ("pmix"), p ("prandom"), p ("preverse"),
            p ("smash"), p ("sdrive"), p ("srelease"),
            p ("wsync"), p ("wtime"), p ("psync"), p ("prate") };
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

    // Tempo warp
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "warp", 1 }, "Warp",
                                                   StringArray { "Off", "Repitch", "Stretch", "Beats" }, 0));
    l.add (std::make_unique<AudioParameterBool>  (ParameterID { "bpmauto", 1 }, "Loop BPM Auto", true));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "srcbpm", 1 }, "Loop BPM", NRange (40.0f, 240.0f, 0.01f), 120.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 2) + " bpm"; })));

    auto semis = AudioParameterFloatAttributes().withStringFromValueFunction (
        [] (float v, int) { return (v > 0.0f ? "+" : "") + String (roundToInt (v)) + " st"; });
    auto bip = AudioParameterFloatAttributes().withStringFromValueFunction (
        [] (float v, int) { return std::abs (v) < 0.005f ? String ("Clean")
                                   : (v < 0.0f ? "Under " : "Phone ") + String (roundToInt (std::abs (v) * 100.0f)); });

    // WARP
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "wshift", 1 }, "Warp Shift", NRange (-24.0f, 24.0f, 1.0f), 0.0f, semis));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "wblend", 1 }, "Warp Blend", NRange (0.0f, 1.0f), 0.0f, pct));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "woct", 1 }, "Warp Octave",
                                                   StringArray { "Off", "-2 Oct", "-1 Oct", "+1 Oct", "+2 Oct" }, 0));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "wwidth", 1 }, "Warp Width", NRange (0.0f, 1.0f), 0.0f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "wtone", 1 }, "Warp Tone", NRange (-1.0f, 1.0f), 0.0f, bip));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "wwobble", 1 }, "Warp Wobble", NRange (0.0f, 1.0f), 0.0f, pct));
    l.add (std::make_unique<AudioParameterBool>  (ParameterID { "wreverse", 1 }, "Warp Reverse", false));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "wdelay", 1 }, "Warp Echo", NRange (0.0f, 1.0f), 0.0f, pct));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "wdiv", 1 }, "Warp Echo Time",
                                                   StringArray { "1/2", "1/4", "1/8D", "1/8", "1/8T", "1/16" }, 1));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "wfeed", 1 }, "Warp Echo Feedback", NRange (0.0f, 0.9f), 0.35f, pct));
    l.add (std::make_unique<AudioParameterBool>  (ParameterID { "wsync", 1 }, "Warp Echo Sync", true));
    NRange wtime (10.0f, 2000.0f, 1.0f); wtime.setSkewForCentre (300.0f);
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "wtime", 1 }, "Warp Echo Time (Free)", wtime, 375.0f, ms));

    // PITCH
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "p1", 1 }, "Pitch Head 1", NRange (-24.0f, 24.0f, 1.0f), 12.0f, semis));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "p2", 1 }, "Pitch Head 2", NRange (-24.0f, 24.0f, 1.0f), -12.0f, semis));
    NRange pdel (0.0f, 1000.0f); pdel.setSkewForCentre (150.0f);
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "pdelay", 1 }, "Pitch Delay", pdel, 0.0f, ms));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "pfeed", 1 }, "Pitch Feedback", NRange (0.0f, 0.95f), 0.0f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "pmix", 1 }, "Pitch Mix", NRange (0.0f, 1.0f), 0.0f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "prandom", 1 }, "Pitch Random", NRange (0.0f, 1.0f), 0.0f, pct));
    l.add (std::make_unique<AudioParameterBool>  (ParameterID { "preverse", 1 }, "Pitch Reverse", false));
    l.add (std::make_unique<AudioParameterBool>  (ParameterID { "psync", 1 }, "Pitch Random Sync", true));
    NRange prate (30.0f, 2000.0f, 1.0f); prate.setSkewForCentre (250.0f);
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "prate", 1 }, "Pitch Random Rate (Free)", prate, 250.0f, ms));

    // SMASH
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "smash", 1 }, "Smash", NRange (0.0f, 1.0f), 0.0f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "sdrive", 1 }, "Smash Drive", NRange (0.0f, 36.0f, 0.1f), 12.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " dB"; })));
    NRange srel (10.0f, 1000.0f); srel.setSkewForCentre (120.0f);
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "srelease", 1 }, "Smash Release", srel, 120.0f, ms));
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
    s.warp = (hz::Warp) juce::jlimit (0, 3, (int) raw.warp->load());
    s.srcBpmAuto = raw.bpmAuto->load() > 0.5f;
    s.srcBpm = raw.srcBpm->load();
    s.hostBpm = hostBpm.load();
    return s;
}

hz::FxParams HazeltapeProcessor::readFxParams() const
{
    hz::FxParams f;
    f.wShift = raw.wshift->load();
    f.wBlend = raw.wblend->load();
    f.wOctave = (int) raw.woct->load();
    f.wWidth = raw.wwidth->load();
    f.wTone = raw.wtone->load();
    f.wWobble = raw.wwobble->load();
    f.wReverse = raw.wreverse->load() > 0.5f;
    f.wDelay = raw.wdelay->load();
    f.wDiv = (int) raw.wdiv->load();
    f.wFeed = raw.wfeed->load();
    f.pHead1 = raw.p1->load();
    f.pHead2 = raw.p2->load();
    f.pDelayMs = raw.pdelay->load();
    f.pFeed = raw.pfeed->load();
    f.pMix = raw.pmix->load();
    f.pRandom = raw.prandom->load();
    f.pReverse = raw.preverse->load() > 0.5f;
    f.sMix = raw.smash->load();
    f.sDrive = raw.sdrive->load();
    f.sRelease = raw.srelease->load();
    f.wSync = raw.wsync->load() > 0.5f;
    f.wTimeMs = raw.wtime->load();
    f.pSync = raw.psync->load() > 0.5f;
    f.pRateMs = raw.prate->load();
    f.bpm = hostBpm.load();
    return f;
}

const juce::StringArray& HazeltapeProcessor::warpParamIds()
{
    static const juce::StringArray ids { "wshift", "wblend", "woct", "wwidth", "wtone", "wwobble",
                                         "wreverse", "wdelay", "wdiv", "wfeed", "wsync", "wtime" };
    return ids;
}

void HazeltapeProcessor::selectWarpSlot (int slot)
{
    slot = juce::jlimit (0, 1, slot);
    if (slot == warpSlot) return;
    const auto& ids = warpParamIds();
    auto& leaving = warpSnap[(size_t) warpSlot];
    leaving.clear();
    for (auto& id : ids) leaving.push_back (apvts.getParameter (id)->getValue());
    auto& target = warpSnap[(size_t) slot];
    if (target.size() != (size_t) ids.size()) target = leaving;   // fresh slot: start from a copy
    for (int i = 0; i < ids.size(); ++i)
        apvts.getParameter (ids[i])->setValueNotifyingHost (target[(size_t) i]);
    warpSlot = slot;
    sendChangeMessage();
}

void HazeltapeProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    fx.prepare (sampleRate, samplesPerBlock);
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
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto bpm = pos->getBpm())
                if (*bpm > 1.0) hostBpm.store (*bpm);
    engine.setParams (readParams());
    engine.render (buffer, midi);
    if (buffer.getNumChannels() > 1)
        fx.process (buffer, readFxParams());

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

double HazeltapeProcessor::getSourceBpm() const
{
    if (raw.bpmAuto->load() < 0.5f) return raw.srcBpm->load();
    auto snd = getSound();
    if (snd == nullptr) return 120.0;
    const int mode = (int) raw.mode->load();
    double a = 0.0, b = 1.0;
    if (mode == (int) hz::Mode::sampler)
    {
        a = raw.start->load(); b = raw.end->load();
        if (b < a) std::swap (a, b);
    }
    return hz::guessBpm ((b - a) * snd->getBuffer().getNumSamples() / snd->getSourceRate());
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
    auto state = apvts.copyState();
    juce::ValueTree ab ("WarpAB");
    ab.setProperty ("slot", warpSlot, nullptr);
    for (int s = 0; s < 2; ++s)
    {
        juce::StringArray v;
        for (auto f : warpSnap[(size_t) s]) v.add (juce::String (f));
        ab.setProperty ("s" + juce::String (s), v.joinIntoString (","), nullptr);
    }
    state.removeChild (state.getChildWithName ("WarpAB"), nullptr);
    state.appendChild (ab, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void HazeltapeProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));

            const auto ab = apvts.state.getChildWithName ("WarpAB");
            warpSlot = juce::jlimit (0, 1, (int) ab.getProperty ("slot", 0));
            for (int s = 0; s < 2; ++s)
            {
                warpSnap[(size_t) s].clear();
                juce::StringArray v;
                v.addTokens (ab.getProperty ("s" + juce::String (s)).toString(), ",", {});
                if (v.size() == warpParamIds().size())
                    for (auto& t : v) warpSnap[(size_t) s].push_back (t.getFloatValue());
            }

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
