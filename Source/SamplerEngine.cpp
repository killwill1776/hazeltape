#include "SamplerEngine.h"

namespace hz
{
//==============================================================================
// Onset detection (message thread, once per load). Energy-based: positive jumps in
// log RMS over 256-sample hops, peak-picked with a 40 ms minimum gap.
static std::vector<int> detectOnsets (const juce::AudioBuffer<float>& buf, double rate)
{
    constexpr int hop = 256;
    const int len = buf.getNumSamples();
    const int frames = len / hop;
    if (frames < 4) return {};

    std::vector<float> env ((size_t) frames);
    for (int f = 0; f < frames; ++f)
    {
        float sum = 0.0f;
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        {
            const float* d = buf.getReadPointer (ch, f * hop);
            for (int i = 0; i < hop; ++i) sum += d[i] * d[i];
        }
        env[(size_t) f] = std::log (1.0e-6f + sum / (float) (hop * buf.getNumChannels()));
    }

    std::vector<float> flux ((size_t) frames, 0.0f);
    for (int f = 1; f < frames; ++f)
        flux[(size_t) f] = juce::jmax (0.0f, env[(size_t) f] - env[(size_t) f - 1]);

    const int minGap = juce::jmax (1, (int) (0.04 * rate / hop));
    std::vector<std::pair<float, int>> peaks;
    for (int f = 1; f < frames - 1; ++f)
    {
        const float v = flux[(size_t) f];
        if (v > 0.5f && v >= flux[(size_t) f - 1] && v >= flux[(size_t) f + 1])
        {
            if (! peaks.empty() && f * hop - peaks.back().second < minGap * hop)
            {
                if (v > peaks.back().first) peaks.back() = { v, f * hop };
                continue;
            }
            peaks.push_back ({ v, f * hop });
        }
    }

    std::sort (peaks.begin(), peaks.end(), [] (auto& a, auto& b) { return a.first > b.first; });
    std::vector<int> out;
    const float floor = peaks.empty() ? 0.0f : peaks.front().first * 0.3f;   // ignore ripples inside decays
    for (auto& p : peaks)
        if (p.second > hop && p.first >= floor) out.push_back (p.second);   // slice 1 always starts at 0
    if (out.size() > 256) out.resize (256);
    return out;
}

//==============================================================================
SampleSound::SampleSound (juce::AudioBuffer<float>&& data, double sourceRate, juce::String sourceName,
                          int key, const std::atomic<int>& modeRef)
    : buffer (std::move (data)), rate (sourceRate), name (std::move (sourceName)), keyNote (key), mode (modeRef)
{
    if (keyNote < 0)
        onsetsByStrength = detectOnsets (buffer, rate);
}

bool SampleSound::appliesToNote (int midiNote)
{
    const bool multi = mode.load() == (int) Mode::multi;
    return keyNote < 0 ? ! multi : (multi && midiNote == keyNote);
}

int SampleSound::computeSlices (int count, bool transient, std::array<int, maxSlices + 1>& b) const noexcept
{
    const int len = buffer.getNumSamples();
    count = juce::jlimit (1, maxSlices, count);

    if (! transient || onsetsByStrength.empty())
    {
        for (int i = 0; i <= count; ++i)
            b[(size_t) i] = (int) ((juce::int64) len * i / count);
        return count;
    }

    // The strongest (count - 1) onsets become slice starts, in time order.
    const int cuts = juce::jmin (count - 1, (int) onsetsByStrength.size());
    b[0] = 0;
    for (int i = 0; i < cuts; ++i) b[(size_t) i + 1] = onsetsByStrength[(size_t) i];
    std::sort (b.begin() + 1, b.begin() + 1 + cuts);
    b[(size_t) cuts + 1] = len;
    return cuts + 1;
}

//==============================================================================
float SampleVoice::hermite (const float* d, int len, double pos) noexcept
{
    const int i1 = (int) pos;
    const float t = (float) (pos - (double) i1);
    const int i0 = juce::jmax (0, i1 - 1);
    const int c1 = juce::jlimit (0, len - 1, i1);
    const int i2 = juce::jmin (len - 1, i1 + 1);
    const int i3 = juce::jmin (len - 1, i1 + 2);

    const float y0 = d[i0], y1 = d[c1], y2 = d[i2], y3 = d[i3];
    const float a = 0.5f * (y2 - y0);
    const float b = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c * t + b) * t + a) * t + y1;
}

void SampleVoice::currentRegion (const SampleSound& s, double& lo, double& hi) const
{
    if (voiceMode != Mode::sampler) { lo = fixedLo; hi = fixedHi; return; }

    const double len = (double) s.getBuffer().getNumSamples();
    double a = juce::jlimit (0.0, 1.0, (double) params.start) * len;
    double b = juce::jlimit (0.0, 1.0, (double) params.end) * len;
    if (b < a) std::swap (a, b);
    if (b - a < 16.0) b = juce::jmin (len, a + 16.0);
    lo = a;
    hi = juce::jmax (a + 1.0, b - 1.0);
}

void SampleVoice::updateIncrement (const SampleSound& s)
{
    // Sampler mode is chromatic; Slice and Multi play each key at the sound's own pitch.
    const double keySemis = voiceMode == Mode::sampler ? (double) (note - params.rootNote) : 0.0;
    const double semis = keySemis + params.tuneSemis + bendSemis;
    increment = std::pow (2.0, semis / 12.0) * (s.getSourceRate() / getSampleRate());
}

void SampleVoice::applyEnvelopeParams()
{
    env.setParameters ({ juce::jmax (0.0005f, params.attack), params.decay, params.sustain,
                         juce::jmax (0.002f, params.release) });
}

void SampleVoice::startNote (int midiNote, float velocity, juce::SynthesiserSound* sound, int pitchWheel)
{
    auto* s = dynamic_cast<SampleSound*> (sound);
    if (s == nullptr || s->getBuffer().getNumSamples() < 2) { clearCurrentNote(); return; }

    note = midiNote;
    pitchWheelMoved (pitchWheel);
    playingReverse = params.reverse;
    voiceMode = s->getKeyNote() >= 0 ? Mode::multi : params.mode;

    const int len = s->getBuffer().getNumSamples();
    if (voiceMode == Mode::slice)
    {
        std::array<int, maxSlices + 1> b {};
        const int n = s->computeSlices (params.sliceCount, params.sliceTransient, b);
        const int idx = ((midiNote - params.sliceBaseNote) % n + n) % n;
        fixedLo = b[(size_t) idx];
        fixedHi = juce::jmax (fixedLo + 1.0, (double) b[(size_t) idx + 1] - 1.0);
    }
    else if (voiceMode == Mode::multi)
    {
        fixedLo = 0.0;
        fixedHi = (double) (len - 1);
    }

    double lo, hi;
    currentRegion (*s, lo, hi);
    position = playingReverse ? hi : lo;
    fadeRemaining = -1;
    gain = juce::jmap (params.velSens, 1.0f, velocity);

    env.setSampleRate (getSampleRate());
    applyEnvelopeParams();
    env.reset();
    env.noteOn();
    updateIncrement (*s);
}

void SampleVoice::stopNote (float, bool allowTailOff)
{
    if (allowTailOff) env.noteOff();
    else { env.reset(); clearCurrentNote(); }
}

void SampleVoice::pitchWheelMoved (int v)
{
    bendSemis = 2.0f * ((float) v - 8192.0f) / 8192.0f;   // +/-2 semitones
}

void SampleVoice::renderNextBlock (juce::AudioBuffer<float>& out, int startSample, int numSamples)
{
    auto* s = dynamic_cast<SampleSound*> (getCurrentlyPlayingSound().get());
    if (s == nullptr) return;

    applyEnvelopeParams();
    updateIncrement (*s);

    const auto& buf = s->getBuffer();
    const int len = buf.getNumSamples();
    const float* srcL = buf.getReadPointer (0);
    const float* srcR = buf.getReadPointer (buf.getNumChannels() > 1 ? 1 : 0);
    float* outL = out.getWritePointer (0);
    float* outR = out.getNumChannels() > 1 ? out.getWritePointer (1) : nullptr;

    double lo, hi;
    currentRegion (*s, lo, hi);
    const double span = juce::jmax (1.0, hi - lo);
    constexpr int fadeLen = 96;   // ~2 ms anti-click fade when a one-shot hits its end

    for (int i = 0; i < numSamples; ++i)
    {
        const bool pastEnd = playingReverse ? position <= lo : position >= hi;
        if (pastEnd)
        {
            if (params.loop)
                position = playingReverse ? hi - std::fmod (hi - position, span)
                                          : lo + std::fmod (position - lo, span);
            else if (fadeRemaining < 0)
                fadeRemaining = fadeLen;
        }

        float fade = 1.0f;
        if (fadeRemaining >= 0)
        {
            if (fadeRemaining == 0) { clearCurrentNote(); break; }
            fade = (float) fadeRemaining / (float) fadeLen;
            --fadeRemaining;
        }

        const double p = juce::jlimit (lo, hi, position);
        const float e = env.getNextSample() * gain * fade;
        outL[startSample + i] += hermite (srcL, len, p) * e;
        if (outR != nullptr) outR[startSample + i] += hermite (srcR, len, p) * e;

        position += playingReverse ? -increment : increment;

        if (! env.isActive()) { clearCurrentNote(); break; }
    }
}

//==============================================================================
SamplerEngine::SamplerEngine()
{
    formats.registerBasicFormats();
    for (int i = 0; i < numVoices; ++i)
        synth.addVoice (new SampleVoice (params));
    synth.setNoteStealingEnabled (true);
}

void SamplerEngine::prepare (double sampleRate, int)
{
    synth.setCurrentPlaybackSampleRate (sampleRate);
}

void SamplerEngine::setParams (const SamplerParams& p)
{
    params = p;
    mode.store ((int) p.mode);
}

void SamplerEngine::render (juce::AudioBuffer<float>& out, juce::MidiBuffer& midi)
{
    synth.renderNextBlock (out, midi, 0, out.getNumSamples());
}

int SamplerEngine::indexOfSound (int keyNote) const
{
    for (int i = 0; i < synth.getNumSounds(); ++i)
        if (auto* s = dynamic_cast<SampleSound*> (synth.getSound (i).get()))
            if (s->getKeyNote() == keyNote)
                return i;
    return -1;
}

SampleSound::Ptr SamplerEngine::getMainSound() const
{
    const int i = indexOfSound (-1);
    return i < 0 ? nullptr : dynamic_cast<SampleSound*> (synth.getSound (i).get());
}

SampleSound::Ptr SamplerEngine::getKeySound (int midiNote) const
{
    const int i = indexOfSound (midiNote);
    return i < 0 ? nullptr : dynamic_cast<SampleSound*> (synth.getSound (i).get());
}

void SamplerEngine::loadBuffer (juce::AudioBuffer<float>&& data, double rate, const juce::String& name, int keyNote)
{
    juce::SynthesiserSound::Ptr snd (new SampleSound (std::move (data), rate, name, keyNote, mode));
    const int existing = indexOfSound (keyNote);
    if (existing >= 0) synth.removeSound (existing);   // add/remove take the synth's lock
    synth.addSound (snd);
}

void SamplerEngine::clearKey (int midiNote)
{
    const int existing = indexOfSound (midiNote);
    if (existing >= 0) synth.removeSound (existing);
}

juce::String SamplerEngine::readFile (const juce::File& file, juce::AudioBuffer<float>& data, double& rate)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr) return "Can't read " + file.getFileName();

    const auto maxLen = (juce::int64) (maxSeconds * reader->sampleRate);
    const int len = (int) juce::jmin (reader->lengthInSamples, maxLen);
    if (len < 2) return file.getFileName() + " is empty";

    const int chans = juce::jlimit (1, 2, (int) reader->numChannels);
    data.setSize (chans, len);
    reader->read (&data, 0, len, 0, true, chans > 1);
    rate = reader->sampleRate;
    return {};
}

juce::String SamplerEngine::loadFile (const juce::File& file)
{
    juce::AudioBuffer<float> data;
    double rate = 44100.0;
    auto err = readFile (file, data, rate);
    if (err.isEmpty()) loadBuffer (std::move (data), rate, file.getFileNameWithoutExtension(), -1);
    return err;
}

juce::String SamplerEngine::loadKeyFile (int midiNote, const juce::File& file)
{
    juce::AudioBuffer<float> data;
    double rate = 44100.0;
    auto err = readFile (file, data, rate);
    if (err.isEmpty()) loadBuffer (std::move (data), rate, file.getFileNameWithoutExtension(), midiNote);
    return err;
}
}
