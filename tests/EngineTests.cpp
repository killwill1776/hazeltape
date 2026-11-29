// Headless checks for the Hazeltape sampler engine.
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "SamplerEngine.h"
#include <cstdio>

static int failures = 0;
#define CHECK(cond, msg) do { if (cond) std::printf ("PASS  %s\n", msg); \
                              else { std::printf ("FAIL  %s\n", msg); ++failures; } } while (0)

static constexpr double hostRate = 48000.0;
static constexpr double srcRate  = 44100.0;
static constexpr double toneHz   = 441.0;

// 1 second sine at 441 Hz, sampled at 44.1k, with a ramp-up marker so reverse is detectable.
static juce::AudioBuffer<float> makeTone (double seconds = 1.0)
{
    const int n = (int) (srcRate * seconds);
    juce::AudioBuffer<float> b (1, n);
    for (int i = 0; i < n; ++i)
        b.setSample (0, i, 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * toneHz * i / srcRate)
                               * (float) i / (float) n);   // amplitude rises over time
    return b;
}

static juce::AudioBuffer<float> play (hz::SamplerEngine& eng, int note, int samples, int noteOffAt = -1)
{
    juce::AudioBuffer<float> out (2, samples);
    out.clear();
    const int block = 256;
    for (int pos = 0; pos < samples; pos += block)
    {
        const int n = juce::jmin (block, samples - pos);
        juce::AudioBuffer<float> chunk (2, n);
        chunk.clear();
        juce::MidiBuffer midi;
        if (pos == 0) midi.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 127), 0);
        if (noteOffAt >= pos && noteOffAt < pos + n)
            midi.addEvent (juce::MidiMessage::noteOff (1, note), noteOffAt - pos);
        eng.render (chunk, midi);
        for (int ch = 0; ch < 2; ++ch)
            out.copyFrom (ch, pos, chunk, ch, 0, n);
    }
    return out;
}

static double estimateHz (const juce::AudioBuffer<float>& b, int from, int to)
{
    int crossings = 0;
    const float* d = b.getReadPointer (0);
    for (int i = from + 1; i < to; ++i)
        if (d[i - 1] <= 0.0f && d[i] > 0.0f) ++crossings;
    return crossings * hostRate / (double) (to - from);
}

static float rms (const juce::AudioBuffer<float>& b, int from, int to)
{
    return b.getRMSLevel (0, from, to - from);
}

int main()
{
    hz::SamplerParams p;
    p.velSens = 0.0f;

    {
        hz::SamplerEngine eng;
        eng.prepare (hostRate, 256);
        eng.loadBuffer (makeTone(), srcRate, "tone");
        eng.setParams (p);
        auto out = play (eng, 60, 24000);
        const double hz = estimateHz (out, 2000, 22000);
        std::printf ("      root note: %.1f Hz (expect ~441)\n", hz);
        CHECK (std::abs (hz - 441.0) < 6.0, "root note plays at original pitch (sample-rate corrected)");
    }
    {
        hz::SamplerEngine eng;
        eng.prepare (hostRate, 256);
        eng.loadBuffer (makeTone(), srcRate, "tone");
        eng.setParams (p);
        auto out = play (eng, 72, 12000);
        const double hz = estimateHz (out, 1000, 11000);
        std::printf ("      +12: %.1f Hz (expect ~882)\n", hz);
        CHECK (std::abs (hz - 882.0) < 10.0, "octave up doubles pitch (warp-off, OP-1 style)");

        // An octave up also plays twice as fast: 1 s sample ends after ~0.5 s.
        auto longer = play (eng, 72, 48000);
        CHECK (rms (longer, 30000, 48000) < 1.0e-4f, "octave up finishes in half the time and goes silent");
    }
    {
        hz::SamplerEngine eng;
        eng.prepare (hostRate, 256);
        eng.loadBuffer (makeTone(), srcRate, "tone");
        auto rp = p; rp.reverse = true;
        eng.setParams (rp);
        auto out = play (eng, 60, 40000);
        // Forward the tone gets louder; reversed it must get quieter.
        CHECK (rms (out, 1000, 6000) > rms (out, 34000, 39000), "reverse plays the sample backwards");
    }
    {
        hz::SamplerEngine eng;
        eng.prepare (hostRate, 256);
        eng.loadBuffer (makeTone (0.1), srcRate, "short");
        auto lp = p; lp.loop = true;
        eng.setParams (lp);
        auto out = play (eng, 60, 48000);
        CHECK (rms (out, 40000, 48000) > 0.05f, "loop keeps a 0.1 s sample sounding for 1 s");
    }
    {
        hz::SamplerEngine eng;
        eng.prepare (hostRate, 256);
        eng.loadBuffer (makeTone(), srcRate, "tone");
        auto tp = p; tp.start = 0.5f; tp.end = 0.75f;
        eng.setParams (tp);
        auto out = play (eng, 60, 24000);
        // Region is 0.25 s of source (~0.272 s at 48k); must be silent after ~0.3 s.
        CHECK (rms (out, 1000, 10000) > 0.05f && rms (out, 16000, 24000) < 1.0e-4f,
               "start/end trim plays only the selected region");
    }
    {
        hz::SamplerEngine eng;
        eng.prepare (hostRate, 256);
        eng.loadBuffer (makeTone(), srcRate, "tone");
        auto ep = p; ep.release = 0.05f;
        eng.setParams (ep);
        auto out = play (eng, 60, 24000, 4800);
        CHECK (rms (out, 12000, 24000) < 1.0e-4f, "note-off releases the voice");

        float maxStep = 0.0f;
        const float* d = out.getReadPointer (0);
        for (int i = 1; i < 24000; ++i) maxStep = juce::jmax (maxStep, std::abs (d[i] - d[i - 1]));
        CHECK (maxStep < 0.1f, "no clicks (no sample-to-sample jump > 0.1)");
    }
    {
        // 12 voices, chord of 12 notes, no crash, no clipping beyond sum bounds.
        hz::SamplerEngine eng;
        eng.prepare (hostRate, 256);
        eng.loadBuffer (makeTone(), srcRate, "tone");
        eng.setParams (p);
        juce::AudioBuffer<float> out (2, 4096);
        out.clear();
        juce::MidiBuffer midi;
        for (int n = 48; n < 60; ++n) midi.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 100), 0);
        eng.render (out, midi);
        CHECK (out.getMagnitude (0, 0, 4096) > 0.0f && std::isfinite (out.getSample (0, 4000)),
               "12-note chord renders");
    }

    std::printf ("\n%s (%d failures)\n", failures == 0 ? "ALL PASSED" : "FAILURES", failures);
    return failures == 0 ? 0 : 1;
}
