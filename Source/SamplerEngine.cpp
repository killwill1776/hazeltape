#include "SamplerEngine.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace hz
{
//==============================================================================
float SampleVoice::hermite (const float* d, int len, double pos) noexcept
{
    const int i1 = (int) pos;
    const float t = (float) (pos - (double) i1);
    const int i0 = juce::jmax (0, i1 - 1);
    const int i2 = juce::jmin (len - 1, i1 + 1);
    const int i3 = juce::jmin (len - 1, i1 + 2);
    const int c1 = juce::jlimit (0, len - 1, i1);

    const float y0 = d[i0], y1 = d[c1], y2 = d[i2], y3 = d[i3];
    const float c0v = y1;
    const float c1v = 0.5f * (y2 - y0);
    const float c2v = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3v = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3v * t + c2v) * t + c1v) * t + c0v;
}

void SampleVoice::regionBounds (const SampleSound& s, double& lo, double& hi) const
{
    const double len = (double) s.getBuffer().getNumSamples();
    double a = juce::jlimit (0.0, 1.0, (double) params.start) * len;
    double b = juce::jlimit (0.0, 1.0, (double) params.end) * len;
    if (b < a) std::swap (a, b);
    if (b - a < 16.0) b = juce::jmin (len, a + 16.0);   // never a zero-length region
    lo = a;
    hi = juce::jmax (a + 1.0, b - 1.0);
}

void SampleVoice::updateIncrement()
{
    auto* s = dynamic_cast<SampleSound*> (getCurrentlyPlayingSound().get());
    if (s == nullptr) return;

    const double semis = (double) (note - params.rootNote) + params.tuneSemis + bendSemis;
    increment = std::pow (2.0, semis / 12.0) * (s->getSourceRate() / getSampleRate());
}

void SampleVoice::startNote (int midiNote, float velocity, juce::SynthesiserSound* sound, int pitchWheel)
{
    auto* s = dynamic_cast<SampleSound*> (sound);
    if (s == nullptr || s->getBuffer().getNumSamples() < 2) { clearCurrentNote(); return; }

    note = midiNote;
    pitchWheelMoved (pitchWheel);
    playingReverse = params.reverse;

    double lo, hi;
    regionBounds (*s, lo, hi);
    position = playingReverse ? hi : lo;
    fadeRemaining = -1;

    gain = juce::jmap (params.velSens, 1.0f, velocity);

    env.setSampleRate (getSampleRate());
    env.setParameters ({ juce::jmax (0.0005f, params.attack), params.decay, params.sustain,
                         juce::jmax (0.002f, params.release) });
    env.reset();
    env.noteOn();
    updateIncrement();
}

void SampleVoice::stopNote (float, bool allowTailOff)
{
    if (allowTailOff)
        env.noteOff();
    else
    {
        env.reset();
        clearCurrentNote();
    }
}

void SampleVoice::pitchWheelMoved (int v)
{
    bendSemis = 2.0f * ((float) v - 8192.0f) / 8192.0f;   // +/-2 semitones
}

void SampleVoice::renderNextBlock (juce::AudioBuffer<float>& out, int startSample, int numSamples)
{
    auto* s = dynamic_cast<SampleSound*> (getCurrentlyPlayingSound().get());
    if (s == nullptr) return;

    // Envelope settings can change while a note rings; keep it live.
    env.setParameters ({ juce::jmax (0.0005f, params.attack), params.decay, params.sustain,
                         juce::jmax (0.002f, params.release) });
    updateIncrement();

    const auto& buf = s->getBuffer();
    const int len = buf.getNumSamples();
    const float* srcL = buf.getReadPointer (0);
    const float* srcR = buf.getReadPointer (buf.getNumChannels() > 1 ? 1 : 0);
    float* outL = out.getWritePointer (0);
    float* outR = out.getNumChannels() > 1 ? out.getWritePointer (1) : nullptr;

    double lo, hi;
    regionBounds (*s, lo, hi);
    const double span = hi - lo;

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
        const float l = hermite (srcL, len, p) * e;
        const float r = hermite (srcR, len, p) * e;

        outL[startSample + i] += l;
        if (outR != nullptr) outR[startSample + i] += r;

        position += playingReverse ? -increment : increment;

        if (! env.isActive())
        {
            clearCurrentNote();
            break;
        }
    }
}

//==============================================================================
SamplerEngine::SamplerEngine()
{
    formats.registerBasicFormats();   // WAV, AIFF, FLAC, Ogg (+ CoreAudio formats on Mac)
    for (int i = 0; i < numVoices; ++i)
        synth.addVoice (new SampleVoice (params));
    synth.setNoteStealingEnabled (true);
}

void SamplerEngine::prepare (double sampleRate, int)
{
    synth.setCurrentPlaybackSampleRate (sampleRate);
}

void SamplerEngine::render (juce::AudioBuffer<float>& out, juce::MidiBuffer& midi)
{
    synth.renderNextBlock (out, midi, 0, out.getNumSamples());
}

SampleSound::Ptr SamplerEngine::getCurrentSound() const
{
    if (synth.getNumSounds() == 0) return nullptr;
    return dynamic_cast<SampleSound*> (synth.getSound (0).get());
}

void SamplerEngine::loadBuffer (juce::AudioBuffer<float>&& data, double rate, const juce::String& name)
{
    juce::SynthesiserSound::Ptr snd (new SampleSound (std::move (data), rate, name));
    synth.clearSounds();      // both calls take the synth's lock: safe against the audio thread
    synth.addSound (snd);
}

juce::String SamplerEngine::loadFile (const juce::File& file)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr)
        return "Can't read " + file.getFileName();

    const auto maxLen = (juce::int64) (maxSeconds * reader->sampleRate);
    const int len = (int) juce::jmin (reader->lengthInSamples, maxLen);
    if (len < 2)
        return file.getFileName() + " is empty";

    const int chans = juce::jlimit (1, 2, (int) reader->numChannels);
    juce::AudioBuffer<float> data (chans, len);
    reader->read (&data, 0, len, 0, true, chans > 1);

    loadBuffer (std::move (data), reader->sampleRate, file.getFileNameWithoutExtension());
    currentFile = file;
    return {};
}
}
