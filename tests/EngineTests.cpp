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

// JUCE's all-notes-off lets voices release, so flush a full second of silence between plays.
static void flush (hz::SamplerEngine& eng)
{
    juce::AudioBuffer<float> junk (2, 48000);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::allSoundOff (1), 0);
    eng.render (junk, midi);
}

static juce::AudioBuffer<float> play (hz::SamplerEngine& eng, int note, int samples, int noteOffAt = -1)
{
    flush (eng);
    juce::AudioBuffer<float> out (2, samples);
    out.clear();
    const int block = 256;
    for (int pos = 0; pos < samples; pos += block)
    {
        const int n = juce::jmin (block, samples - pos);
        juce::AudioBuffer<float> chunk (2, n);
        chunk.clear();
        juce::MidiBuffer midi;
        if (pos == 0)
        {
            midi.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 127), 0);
        }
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

    // ---------- Slice mode ----------
    {
        hz::SamplerEngine eng;
        eng.prepare (hostRate, 256);
        eng.loadBuffer (makeTone(), srcRate, "tone");
        auto sp = p; sp.mode = hz::Mode::slice; sp.sliceCount = 4;
        eng.setParams (sp);
        auto first = play (eng, 48, 9000);   // slice 1 = quietest quarter
        auto last  = play (eng, 51, 9000);   // slice 4 = loudest quarter
        CHECK (rms (last, 500, 8000) > 3.0f * rms (first, 500, 8000), "slice keys play different parts of the sound");
        const double hz = estimateHz (last, 500, 8000);
        std::printf ("      slice 4 pitch: %.1f Hz (expect ~441)\n", hz);
        CHECK (std::abs (hz - 441.0) < 12.0, "slices play at original pitch, not chromatic");
        auto wrap = play (eng, 52, 9000);    // 5th key wraps back to slice 1
        std::printf ("      wrap %g first %g\n", rms (wrap, 500, 8000), rms (first, 500, 8000));
        CHECK (std::abs (rms (wrap, 500, 8000) - rms (first, 500, 8000)) < 0.01f, "keys past the last slice wrap around");
        auto shortOut = play (eng, 48, 30000);
        CHECK (rms (shortOut, 14000, 30000) < 1.0e-4f, "a slice stops at its own end");
    }
    {
        // Four bursts at known spots; transient chop must find them.
        const int n = (int) srcRate;
        juce::AudioBuffer<float> b (1, n);
        b.clear();
        const int starts[] = { 0, 11025, 22050, 33075 };
        for (int s : starts)
            for (int i = 0; i < 4000; ++i)
                b.setSample (0, s + i, 0.6f * (float) std::sin (0.05 * i) * std::exp (-i / 1500.0f));
        hz::SamplerEngine eng;
        eng.prepare (hostRate, 256);
        eng.loadBuffer (std::move (b), srcRate, "bursts");
        auto snd = eng.getMainSound();
        std::array<int, hz::maxSlices + 1> bounds {};
        const int count = snd->computeSlices (4, true, bounds);
        bool ok = count == 4;
        for (int i = 1; i < 4 && ok; ++i) ok = std::abs (bounds[(size_t) i] - starts[i]) < 600;
        std::printf ("      transient cuts: %d %d %d %d\n", bounds[0], bounds[1], bounds[2], bounds[3]);
        CHECK (ok, "transient chop lands on the hits");
    }
    // ---------- Multi mode ----------
    {
        hz::SamplerEngine eng;
        eng.prepare (hostRate, 256);
        eng.loadBuffer (makeTone(), srcRate, "main");
        eng.loadBuffer (makeTone(), srcRate, "key50", 50);
        auto mp = p; mp.mode = hz::Mode::multi;
        eng.setParams (mp);
        auto on  = play (eng, 50, 24000);
        auto off = play (eng, 52, 24000);
        CHECK (rms (on, 2000, 22000) > 0.05f, "Multi: a loaded key plays its own sound");
        std::printf ("      empty key rms %g first %g\n", rms (off, 0, 24000), rms (off, 0, 256));
        CHECK (rms (off, 0, 24000) < 1.0e-6f, "Multi: an empty key stays silent (main sound is off)");
        const double hz = estimateHz (on, 2000, 22000);
        CHECK (std::abs (hz - 441.0) < 6.0, "Multi: keys play at original pitch");

        eng.clearKey (50);
        auto cleared = play (eng, 50, 4800);
        CHECK (rms (cleared, 0, 4800) < 1.0e-6f, "Multi: clearing a key silences it");

        auto sp = p; sp.mode = hz::Mode::sampler;
        eng.setParams (sp);
        auto back = play (eng, 60, 4800);
        CHECK (rms (back, 500, 4800) > 0.0f, "switching back to Sampler uses the main sound again");
    }

    // ---------- Grain mode ----------
    {
        hz::SamplerEngine eng;
        eng.prepare (hostRate, 256);
        eng.loadBuffer (makeTone (2.0), srcRate, "tone");
        auto gp = p; gp.mode = hz::Mode::grain; gp.grainPos = 0.5f; gp.grainSpray = 0.0f;
        gp.grainSizeMs = 80.0f; gp.grainDensity = 40.0f; gp.sustain = 1.0f;
        eng.setParams (gp);
        auto out = play (eng, 60, 48000);
        CHECK (rms (out, 4800, 48000) > 0.02f, "grain mode makes sound");
        const double hz = estimateHz (out, 4800, 48000);
        std::printf ("      grain pitch at root: %.1f Hz (expect ~441)\n", hz);
        CHECK (std::abs (hz - 441.0) < 15.0, "grains keep the source pitch at the root note");

        auto up = play (eng, 72, 48000);
        const double hzUp = estimateHz (up, 4800, 48000);
        std::printf ("      grain +12: %.1f Hz (expect ~882)\n", hzUp);
        CHECK (std::abs (hzUp - 882.0) < 25.0, "grain mode is chromatic");

        // Long sustained cloud: a 2 s source held for 4 s with scan 0 keeps sounding (time-stretch).
        auto held = play (eng, 60, 192000);
        CHECK (rms (held, 150000, 190000) > 0.02f, "a held grain note sustains past the sample length");

        // Position follows the knob: the tone gets louder over time, so pos 0.9 > pos 0.1.
        auto lo = gp; lo.grainPos = 0.1f; eng.setParams (lo);
        auto a = play (eng, 60, 24000);
        auto hi = gp; hi.grainPos = 0.9f; eng.setParams (hi);
        auto b = play (eng, 60, 24000);
        CHECK (rms (b, 4800, 24000) > 3.0f * rms (a, 4800, 24000), "Position chooses where in the sound grains come from");

        // Scan moves the playhead forward: starting at 0.1 with scan 1x, later audio is louder.
        auto sc = gp; sc.grainPos = 0.1f; sc.grainScan = 1.0f; eng.setParams (sc);
        auto scanned = play (eng, 60, 72000);
        CHECK (rms (scanned, 60000, 72000) > 2.0f * rms (scanned, 4800, 16800), "Scan moves through the sound");

        // Freeze holds still even with scan on.
        auto fz = sc; fz.grainFreeze = true; eng.setParams (fz);
        auto frozen = play (eng, 60, 72000);
        const float r1 = rms (frozen, 4800, 16800), r2 = rms (frozen, 60000, 72000);
        CHECK (std::abs (r1 - r2) < 0.3f * r1, "Freeze holds the playhead");

        float peak = 0.0f; bool finite = true;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < held.getNumSamples(); ++i)
            { const float v = held.getSample (ch, i); finite &= std::isfinite (v); peak = juce::jmax (peak, std::abs (v)); }
        std::printf ("      grain peak level: %.2f\n", peak);
        CHECK (finite && peak < 1.5f, "grain output stays finite and sane in level");
    }
    {
        // CPU: 12 voices, max density, big grains, full scatter. Must run far faster than real time.
        hz::SamplerEngine eng;
        eng.prepare (hostRate, 256);
        eng.loadBuffer (makeTone (2.0), srcRate, "tone");
        auto gp = p; gp.mode = hz::Mode::grain; gp.grainDensity = 200.0f; gp.grainSizeMs = 300.0f;
        gp.grainPitchScatter = 12.0f; gp.grainSpray = 0.3f; gp.grainScan = 0.5f;
        eng.setParams (gp);
        juce::AudioBuffer<float> blk (2, 256);
        juce::MidiBuffer midi;
        for (int n = 48; n < 60; ++n) midi.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 100), 0);
        const int blocks = (int) (10.0 * hostRate / 256);   // 10 s of audio
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        for (int b = 0; b < blocks; ++b) { blk.clear(); eng.render (blk, midi); midi.clear(); }
        const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
        const double load = ms / 10000.0 * 100.0;
        std::printf ("      worst case grain CPU: %.1f%% of one core (12 voices x up to 64 grains)\n", load);
        CHECK (load < 50.0, "absolute worst case (720+ grains at once) stays under 50% of one core");
    }

    {
        // Realistic heavy pad: 4-note chord, 60 grains/s, 200 ms grains, scatter on.
        hz::SamplerEngine eng;
        eng.prepare (hostRate, 256);
        eng.loadBuffer (makeTone (2.0), srcRate, "tone");
        auto gp = p; gp.mode = hz::Mode::grain; gp.grainDensity = 60.0f; gp.grainSizeMs = 200.0f;
        gp.grainPitchScatter = 7.0f; gp.grainSpray = 0.2f; gp.grainScan = 0.25f;
        eng.setParams (gp);
        juce::AudioBuffer<float> blk (2, 256);
        juce::MidiBuffer midi;
        for (int n : { 48, 55, 60, 64 }) midi.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 100), 0);
        const int blocks = (int) (10.0 * hostRate / 256);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        for (int b = 0; b < blocks; ++b) { blk.clear(); eng.render (blk, midi); midi.clear(); }
        const double load = (juce::Time::getMillisecondCounterHiRes() - t0) / 10000.0 * 100.0;
        std::printf ("      typical grain pad CPU: %.1f%% of one core\n", load);
        CHECK (load < 8.0, "a typical 4-note grain pad stays under 8% of one core");
    }

    std::printf ("\n%s (%d failures)\n", failures == 0 ? "ALL PASSED" : "FAILURES", failures);
    return failures == 0 ? 0 : 1;
}
