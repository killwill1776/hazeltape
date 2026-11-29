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
    const bool chromatic = voiceMode == Mode::sampler || voiceMode == Mode::grain;
    const double keySemis = chromatic ? (double) (note - params.rootNote) : 0.0;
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
    else if (voiceMode == Mode::grain)
    {
        startGrains (*s);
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

    if (voiceMode == Mode::grain)
    {
        renderGrains (*s, out, startSample, numSamples);
        return;
    }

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
// Grain mode. Each voice runs its own cloud over the main sound: a playhead that can scan or
// freeze, and up to 64 Hann-windowed grains with random offset, pitch, direction and pan.
namespace
{
    struct HannTable
    {
        static constexpr int size = 1024;
        std::array<float, size + 1> t {};
        HannTable() { for (int i = 0; i <= size; ++i) t[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / size); }
        float at (float phase01) const noexcept
        {
            const float x = juce::jlimit (0.0f, 1.0f, phase01) * size;
            const int i = (int) x;
            const float f = x - (float) i;
            return t[(size_t) i] + f * (t[(size_t) juce::jmin (size, i + 1)] - t[(size_t) i]);
        }
    };
    const HannTable hann;
}

float SampleVoice::nextRandom() noexcept
{
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return (float) (rng & 0xffffff) / (float) 0xffffff;
}

void SampleVoice::startGrains (const SampleSound& s)
{
    numActive = 0;
    playhead = juce::jlimit (0.0, 1.0, (double) params.grainPos) * (double) (s.getBuffer().getNumSamples() - 1);
    spawnAccum = 1.0;   // first grain fires immediately
    rng ^= (juce::uint32) (note * 2654435761u) + (juce::uint32) juce::Time::getHighResolutionTicks();
}

void SampleVoice::renderGrains (const SampleSound& s, juce::AudioBuffer<float>& out, int startSample, int numSamples)
{
    const auto& buf = s.getBuffer();
    const int len = buf.getNumSamples();
    const float* srcL = buf.getReadPointer (0);
    const float* srcR = buf.getReadPointer (buf.getNumChannels() > 1 ? 1 : 0);
    float* outL = out.getWritePointer (0);
    float* outR = out.getNumChannels() > 1 ? out.getWritePointer (1) : nullptr;

    const double hostRate = getSampleRate();
    const double srcPerHost = s.getSourceRate() / hostRate;
    const int grainLen = juce::jmax (16, (int) (params.grainSizeMs * 0.001 * hostRate));
    const double spawnPerSample = juce::jlimit (0.5, 400.0, (double) params.grainDensity) / hostRate;
    // Normalise by expected overlap so density doesn't change loudness much.
    const float overlap = juce::jmax (1.0f, (float) (spawnPerSample * grainLen));
    const float norm = 1.0f / std::sqrt (overlap) * 1.4f;

    // The playhead follows the Position knob when it isn't scanning, so the knob scrubs live.
    const double target = juce::jlimit (0.0, 1.0, (double) params.grainPos) * (double) (len - 1);
    const bool scanning = std::abs (params.grainScan) > 0.001f && ! params.grainFreeze;
    if (! scanning && ! params.grainFreeze) playhead = target;

    for (int i = 0; i < numSamples; ++i)
    {
        spawnAccum += spawnPerSample;
        while (spawnAccum >= 1.0)
        {
            spawnAccum -= 1.0;
            if (numActive >= maxGrains) continue;   // pool full: skip this grain
            auto& g = grains[(size_t) numActive++];
            const double spray = (nextRandom() * 2.0 - 1.0) * params.grainSpray * (double) len;
            const float scatter = (nextRandom() * 2.0f - 1.0f) * params.grainPitchScatter;
            const bool rev = nextRandom() < params.grainReverse;
            g.inc = increment * (double) std::exp2 (scatter / 12.0f) * (rev ? -1.0 : 1.0);
            g.pos = juce::jlimit (0.0, (double) (len - 1), playhead + spray);
            g.phase = 0.0f;
            g.phaseInc = 1.0f / (float) grainLen;
            const float pan = 0.5f + (nextRandom() - 0.5f) * params.grainSpread;
            g.gainL = std::sqrt (1.0f - pan);
            g.gainR = std::sqrt (pan);
        }

        const float e = env.getNextSample() * gain * norm;
        float l = 0.0f, r = 0.0f;
        const double wrapLen = (double) (len - 1);
        for (int k = 0; k < numActive;)
        {
            auto& g = grains[(size_t) k];
            const float w = hann.at (g.phase);
            const int i0 = (int) g.pos;
            const int i1 = i0 + 1 < len ? i0 + 1 : 0;
            const float f = (float) (g.pos - (double) i0);
            l += (srcL[i0] + f * (srcL[i1] - srcL[i0])) * w * g.gainL;
            r += (srcR[i0] + f * (srcR[i1] - srcR[i0])) * w * g.gainR;

            g.pos += g.inc;
            if (g.pos >= wrapLen) g.pos -= wrapLen;
            else if (g.pos < 0.0) g.pos += wrapLen;
            g.phase += g.phaseInc;

            if (g.phase >= 1.0f) grains[(size_t) k] = grains[(size_t) --numActive];   // swap-remove
            else ++k;
        }

        outL[startSample + i] += l * e;
        if (outR != nullptr) outR[startSample + i] += r * e;
        else outL[startSample + i] += r * e;

        if (scanning)
        {
            playhead += params.grainScan * srcPerHost;
            if (playhead >= (double) (len - 1)) playhead -= (double) (len - 1);
            if (playhead < 0.0) playhead += (double) (len - 1);
        }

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
    if (panicRequested.exchange (false))
        synth.allNotesOff (0, false);

    synth.renderNextBlock (out, midi, 0, out.getNumSamples());

    int active = 0;
    double pos = -1.0;
    for (int i = 0; i < synth.getNumVoices(); ++i)
        if (auto* v = dynamic_cast<SampleVoice*> (synth.getVoice (i)))
            if (v->isVoiceActive())
            {
                ++active;
                if (pos < 0.0)
                    if (auto* s = dynamic_cast<SampleSound*> (v->getCurrentlyPlayingSound().get()))
                        pos = v->getPlayPositionSamples() / s->getSourceRate();
            }
    activeVoices.store (active);
    playheadSeconds.store (pos);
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
