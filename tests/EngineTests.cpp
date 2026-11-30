// Headless checks for the Hazeltape sampler engine.
#include "PageFx.h"
#include "VoxLibrary.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "SamplerEngine.h"
#include "FxChain.h"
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

// Steady 441 Hz tone, 2 s = 4 beats at 120 BPM.
static juce::AudioBuffer<float> makeLoop (double seconds = 2.0)
{
    const int n = (int) (srcRate * seconds);
    juce::AudioBuffer<float> b (1, n);
    for (int i = 0; i < n; ++i)
        b.setSample (0, i, 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * toneHz * i / srcRate));
    return b;
}

// 8 hits (8th notes at 120 BPM), each a 441 Hz burst that decays fast. Like a drum loop.
static juce::AudioBuffer<float> makeBeatLoop()
{
    const int n = (int) (srcRate * 2.0), hit = n / 8;
    juce::AudioBuffer<float> b (1, n);
    for (int i = 0; i < n; ++i)
    {
        const int t = i % hit;
        b.setSample (0, i, 0.6f * (float) std::exp (-t / (srcRate * 0.05))
                              * (float) std::sin (2.0 * juce::MathConstants<double>::pi * toneHz * t / srcRate));
    }
    return b;
}

// Last sample (in the left channel) above the threshold.
static int lastSound (const juce::AudioBuffer<float>& b, float threshold = 1.0e-3f)
{
    const float* d = b.getReadPointer (0);
    for (int i = b.getNumSamples(); --i >= 0;)
        if (std::abs (d[i]) > threshold) return i;
    return -1;
}

// Energy at one frequency (Goertzel), normalised.
static double toneEnergy (const float* d, int from, int to, double hz)
{
    const double w = 2.0 * juce::MathConstants<double>::pi * hz / hostRate, c = 2.0 * std::cos (w);
    double s1 = 0.0, s2 = 0.0;
    for (int i = from; i < to; ++i) { const double s0 = d[i] + c * s1 - s2; s2 = s1; s1 = s0; }
    return (s1 * s1 + s2 * s2 - c * s1 * s2) / (double) (to - from);
}

static juce::AudioBuffer<float> sine (double hz, int samples, float amp = 0.5f)
{
    juce::AudioBuffer<float> b (2, samples);
    for (int i = 0; i < samples; ++i)
    {
        const float v = amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / hostRate);
        b.setSample (0, i, v); b.setSample (1, i, v);
    }
    return b;
}

static void runFx (hz::FxChain& fx, juce::AudioBuffer<float>& b, const hz::FxParams& fp)
{
    for (int pos = 0; pos < b.getNumSamples(); pos += 256)
    {
        const int n = juce::jmin (256, b.getNumSamples() - pos);
        juce::AudioBuffer<float> view (b.getArrayOfWritePointers(), 2, pos, n);
        fx.process (view, fp);
    }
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


    // ---------------------------------------------------------------- tempo warp
    {
        auto wp = p;
        wp.srcBpmAuto = false;
        wp.srcBpm = 120.0;

        hz::SamplerEngine eng;
        eng.prepare (hostRate, 256);
        eng.loadBuffer (makeLoop(), srcRate, "loop");

        // Auto BPM: a 2 s loop reads as 120 BPM (4 beats).
        CHECK (std::abs (hz::guessBpm (2.0) - 120.0) < 0.01, "auto BPM: 2 s loop guessed as 120 BPM");
        CHECK (std::abs (hz::guessBpm (3.2) - 150.0) < 0.01, "auto BPM: 3.2 s loop guessed as 150 BPM (8 beats)");

        wp.warp = hz::Warp::repitch; wp.hostBpm = 240.0;
        eng.setParams (wp);
        auto rep = play (eng, 60, 4 * 48000);
        const double repHz = estimateHz (rep, 2000, 40000);
        const double repLen = lastSound (rep) / hostRate;
        std::printf ("      repitch 120->240: %.1f Hz, %.2f s (expect ~882 Hz, ~1.0 s)\n", repHz, repLen);
        CHECK (std::abs (repHz - 882.0) < 12.0 && std::abs (repLen - 1.0) < 0.05, "Repitch: double tempo = double speed and an octave up");

        wp.warp = hz::Warp::stretch; wp.hostBpm = 60.0;
        eng.setParams (wp);
        auto st = play (eng, 60, 5 * 48000);
        const double stHz = estimateHz (st, 4800, 4 * 48000 - 4800);
        const double stLen = lastSound (st) / hostRate;
        std::printf ("      stretch 120->60: %.1f Hz, %.2f s (expect ~441 Hz, ~4.0 s)\n", stHz, stLen);
        CHECK (std::abs (stHz - 441.0) < 6.0, "Stretch: half tempo keeps the pitch");
        CHECK (std::abs (stLen - 4.0) < 0.1, "Stretch: half tempo doubles the length");
        // Steady tone in, steady level out: no grain flutter.
        float lo = 1.0f, hi = 0.0f;
        for (int w = 1; w < 30; ++w)
        {
            const float r = rms (st, w * 4800, w * 4800 + 2400);
            lo = juce::jmin (lo, r); hi = juce::jmax (hi, r);
        }
        std::printf ("      stretch level wobble: %.2f dB\n", juce::Decibels::gainToDecibels (hi / lo));
        CHECK (hi / lo < juce::Decibels::decibelsToGain (1.5f), "Stretch: level stays steady (< 1.5 dB wobble)");

        wp.hostBpm = 180.0;
        eng.setParams (wp);
        auto fast = play (eng, 72, 3 * 48000);
        const double fastHz = estimateHz (fast, 2400, 48000);
        const double fastLen = lastSound (fast) / hostRate;
        std::printf ("      stretch 120->180, +12: %.1f Hz, %.2f s (expect ~882 Hz, ~1.33 s)\n", fastHz, fastLen);
        CHECK (std::abs (fastHz - 882.0) < 12.0 && std::abs (fastLen - 1.333) < 0.08, "Stretch: tempo and key pitch are independent");

        wp.loop = true; wp.hostBpm = 90.0;
        eng.setParams (wp);
        auto lp = play (eng, 60, 6 * 48000);
        CHECK (rms (lp, 5 * 48000, 6 * 48000) > 0.2f, "Stretch: looped loop keeps playing");
    }
    {
        auto wp = p;
        wp.srcBpmAuto = true;
        wp.warp = hz::Warp::beats;
        wp.hostBpm = 60.0;

        hz::SamplerEngine eng;
        eng.prepare (hostRate, 256);
        eng.loadBuffer (makeBeatLoop(), srcRate, "beats");
        eng.setParams (wp);
        auto out = play (eng, 60, 5 * 48000);
        // Hits now land every 0.5 s (was 0.25 s), each at its original pitch.
        const double hitHz = estimateHz (out, 200, 4000);
        const double len = lastSound (out, 1.0e-2f) / hostRate;
        std::printf ("      beats 120->60: hit %.1f Hz, last hit ends %.2f s\n", hitHz, len);
        CHECK (std::abs (hitHz - 441.0) < 15.0, "Beats: hits keep their pitch");
        const float gapEarly = rms (out, (int) (0.30 * hostRate), (int) (0.45 * hostRate));
        const float hit2 = rms (out, (int) (0.50 * hostRate), (int) (0.55 * hostRate));
        CHECK (hit2 > 0.1f && gapEarly < hit2 * 0.25f, "Beats: second hit moved to 0.5 s with a gap before it");
        CHECK (len > 3.5 && len < 4.1, "Beats: loop spans 4 s at half tempo");
    }
    {
        // Warp CPU: 12 stretched voices.
        auto wp = p;
        wp.warp = hz::Warp::stretch; wp.hostBpm = 97.0; wp.loop = true; wp.srcBpmAuto = true;
        hz::SamplerEngine eng;
        eng.prepare (hostRate, 256);
        eng.loadBuffer (makeLoop(), srcRate, "loop");
        eng.setParams (wp);
        juce::AudioBuffer<float> chunk (2, 256);
        juce::MidiBuffer on;
        for (int n = 0; n < 12; ++n) on.addEvent (juce::MidiMessage::noteOn (1, 48 + n, (juce::uint8) 100), 0);
        chunk.clear(); eng.render (chunk, on);
        const auto t0 = juce::Time::getHighResolutionTicks();
        const int blocks = (int) (10.0 * hostRate / 256);
        for (int b = 0; b < blocks; ++b) { juce::MidiBuffer none; chunk.clear(); eng.render (chunk, none); }
        const double secs = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
        const double load = 100.0 * secs / 10.0;
        std::printf ("      stretch CPU, 12 voices: %.1f%% of one core\n", load);
        CHECK (load < 25.0, "Stretch: 12 voices under 25% of one core");
    }

    // ---------------------------------------------------------------- FX chain
    {
        hz::FxChain fx;
        fx.prepare (hostRate, 256);
        hz::FxParams fp;   // defaults: everything off
        auto in = sine (441.0, 48000);
        auto out = in;
        runFx (fx, out, fp);
        float diff = 0.0f;
        for (int i = 0; i < 48000; ++i) diff = juce::jmax (diff, std::abs (out.getSample (0, i) - in.getSample (0, i)));
        CHECK (diff < 1.0e-6f, "FX: all off is bit-transparent");
    }
    {
        hz::FxChain fx; fx.prepare (hostRate, 256);
        hz::FxParams fp; fp.wShift = 12.0f; fp.wBlend = 1.0f;
        auto out = sine (441.0, 48000);
        runFx (fx, out, fp);
        const double up = toneEnergy (out.getReadPointer (0), 12000, 48000, 882.0);
        const double orig = toneEnergy (out.getReadPointer (0), 12000, 48000, 441.0);
        std::printf ("      WARP +12 full blend: 882 Hz vs 441 Hz energy ratio %.1f\n", up / juce::jmax (1.0e-12, orig));
        CHECK (up > orig * 20.0, "WARP shift +12 at full blend moves the voice up an octave");
    }
    {
        hz::FxChain fx; fx.prepare (hostRate, 256);
        hz::FxParams fp; fp.wOctave = 2; // -1 oct layered
        auto out = sine (441.0, 48000);
        runFx (fx, out, fp);
        const double low = toneEnergy (out.getReadPointer (0), 12000, 48000, 220.5);
        const double orig = toneEnergy (out.getReadPointer (0), 12000, 48000, 441.0);
        CHECK (low > orig * 0.15 && orig > 0.01, "WARP octave layer adds -1 oct under the original");
    }
    {
        hz::FxChain fx; fx.prepare (hostRate, 256);
        hz::FxParams fp; fp.wWidth = 1.0f;
        auto in = sine (441.0, 48000);
        auto out = in;
        runFx (fx, out, fp);
        float monoDiff = 0.0f, sideLevel = 0.0f;
        for (int i = 0; i < 48000; ++i)
        {
            monoDiff = juce::jmax (monoDiff, std::abs ((out.getSample (0, i) + out.getSample (1, i)) - 2.0f * in.getSample (0, i)));
            sideLevel = juce::jmax (sideLevel, std::abs (out.getSample (0, i) - out.getSample (1, i)));
        }
        std::printf ("      WIDTH: side peak %.2f, mono-sum error %.2g\n", sideLevel, monoDiff);
        CHECK (sideLevel > 0.3f && monoDiff < 1.0e-5f, "WARP width adds stereo and the mono sum is untouched");
    }
    {
        hz::FxParams fp; fp.wTone = -1.0f;
        hz::FxChain fx; fx.prepare (hostRate, 256);
        auto hi = sine (5000.0, 48000);
        runFx (fx, hi, fp);
        const float under = juce::Decibels::gainToDecibels (hi.getRMSLevel (0, 24000, 24000) / 0.3535f);
        fp.wTone = 1.0f;
        hz::FxChain fx2; fx2.prepare (hostRate, 256);
        auto lo = sine (60.0, 48000);
        runFx (fx2, lo, fp);
        const float phone = juce::Decibels::gainToDecibels (lo.getRMSLevel (0, 24000, 24000) / 0.3535f);
        std::printf ("      underwater on 5 kHz: %.1f dB, telephone on 60 Hz: %.1f dB\n", under, phone);
        CHECK (under < -20.0f, "WARP tone: underwater kills the highs");
        CHECK (phone < -15.0f, "WARP tone: telephone kills the lows");
    }
    {
        hz::FxChain fx; fx.prepare (hostRate, 256);
        hz::FxParams fp; fp.wDelay = 1.0f; fp.wDiv = 1; fp.bpm = 120.0; fp.wFeed = 0.0f;
        juce::AudioBuffer<float> b (2, 48000); b.clear();
        b.setSample (0, 100, 1.0f); b.setSample (1, 100, 1.0f);
        runFx (fx, b, fp);
        int peakAt = 0; float peak = 0.0f;
        for (int i = 1000; i < 48000; ++i)
            if (std::abs (b.getSample (0, i)) > peak) { peak = std::abs (b.getSample (0, i)); peakAt = i; }
        std::printf ("      WARP echo 1/4 at 120 BPM lands at %.3f s after the hit\n", (peakAt - 100) / hostRate);
        CHECK (std::abs ((peakAt - 100) / hostRate - 0.5) < 0.005, "WARP echo is tempo-synced");
    }
    {
        hz::FxChain fx; fx.prepare (hostRate, 256);
        hz::FxParams fp; fp.wDelay = 1.0f; fp.wFeed = 0.0f; fp.bpm = 120.0;
        fp.wSync = false; fp.wTimeMs = 230.0f;
        juce::AudioBuffer<float> b (2, 72000); b.clear();   // let the time glide settle first
        b.setSample (0, 30000, 1.0f); b.setSample (1, 30000, 1.0f);
        runFx (fx, b, fp);
        int peakAt = 0; float peak = 0.0f;
        for (int i = 31000; i < 72000; ++i)
            if (std::abs (b.getSample (0, i)) > peak) { peak = std::abs (b.getSample (0, i)); peakAt = i; }
        std::printf ("      WARP echo, sync off at 230 ms, tempo 120: lands at %.3f s\n", (peakAt - 30000) / hostRate);
        CHECK (std::abs ((peakAt - 30000) / hostRate - 0.230) < 0.002, "WARP echo with sync off ignores tempo and uses ms");
    }
    {
        hz::FxChain fx; fx.prepare (hostRate, 256);
        hz::FxParams fp; fp.wWobble = 1.0f;
        auto out = sine (441.0, 96000);
        runFx (fx, out, fp);
        double lo = 1e9, hi = 0;
        for (int w = 0; w < 16; ++w)
        {
            const double f = estimateHz (out, 4800 + w * 5400, 4800 + w * 5400 + 4800);
            lo = juce::jmin (lo, f); hi = juce::jmax (hi, f);
        }
        std::printf ("      WARP wobble: pitch swings %.1f..%.1f Hz\n", lo, hi);
        CHECK (hi - lo > 2.0 && hi - lo < 40.0, "WARP wobble bends the pitch like a warped record");
    }
    {
        hz::FxChain fx; fx.prepare (hostRate, 256);
        hz::FxParams fp; fp.wReverse = true;
        juce::AudioBuffer<float> b (2, 48000);
        for (int i = 0; i < 48000; ++i)   // rising ramp of 441 Hz: reversed chunks fall
        {
            const float v = 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 441.0 * i / hostRate) * (float) (i % 14400) / 14400.0f;
            b.setSample (0, i, v); b.setSample (1, i, v);
        }
        runFx (fx, b, fp);
        CHECK (b.getRMSLevel (0, 24000, 48000 - 24000) > 0.05f, "WARP reverse produces sound");
    }
    {
        hz::FxChain fx; fx.prepare (hostRate, 256);
        hz::FxParams fp; fp.pMix = 1.0f; fp.pHead1 = 7.0f; fp.pHead2 = 7.0f;
        auto out = sine (441.0, 48000);
        runFx (fx, out, fp);
        const double fifth = toneEnergy (out.getReadPointer (0), 12000, 48000, 441.0 * std::pow (2.0, 7.0 / 12.0));
        const double orig = toneEnergy (out.getReadPointer (0), 12000, 48000, 441.0);
        std::printf ("      PITCH +7 heads: fifth %.4f original %.4f\n", fifth, orig);
        CHECK (fifth > orig * 0.3 && orig > 0.03, "PITCH adds a fifth on top of the dry voice (parallel)");
    }
    {
        // The old fixed-offset shifter cancelled itself on some notes. Check a spread of notes.
        double worst = 1e9;
        for (double f : { 147.0, 196.0, 263.0, 330.0, 441.0, 587.0, 777.0, 1046.0 })
        {
            hz::FxChain fx; fx.prepare (hostRate, 256);
            hz::FxParams fp; fp.pMix = 1.0f; fp.pHead1 = 7.0f; fp.pHead2 = 7.0f;
            auto out = sine (f, 48000);
            runFx (fx, out, fp);
            const double fifth = toneEnergy (out.getReadPointer (0), 12000, 48000, f * std::pow (2.0, 7.0 / 12.0));
            const double orig = toneEnergy (out.getReadPointer (0), 12000, 48000, f);
            worst = juce::jmin (worst, fifth / orig);
        }
        std::printf ("      PITCH +7 across 147..1046 Hz: weakest fifth/original %.2f\n", worst);
        CHECK (worst > 0.3, "PITCH heads stay strong on every note (no tap cancellation)");
    }
    {
        hz::FxChain fx; fx.prepare (hostRate, 256);
        hz::FxParams fp; fp.pMix = 1.0f; fp.pHead1 = 0.0f; fp.pHead2 = 0.0f; fp.pDelayMs = 250.0f;
        juce::AudioBuffer<float> b (2, 48000); b.clear();
        for (int i = 0; i < 480; ++i) { const float v = (float) std::sin (i * 0.3); b.setSample (0, i, v); b.setSample (1, i, v); }
        runFx (fx, b, fp);
        const float early = b.getRMSLevel (0, 2000, 10000), at = b.getRMSLevel (0, 12000, 16000);
        CHECK (at > 0.05f && early < 1.0e-4f, "PITCH delay holds the head back by the delay time");
    }
    {
        hz::FxChain fx; fx.prepare (hostRate, 256);
        hz::FxParams fp; fp.pMix = 1.0f; fp.pFeed = 0.95f; fp.pDelayMs = 100.0f; fp.pRandom = 1.0f;
        juce::AudioBuffer<float> b (2, 10 * 48000); b.clear();
        for (int i = 0; i < 48000; ++i) { const float v = (float) std::sin (i * 0.05); b.setSample (0, i, v); b.setSample (1, i, v); }
        runFx (fx, b, fp);
        bool finite = true; float peak = 0.0f;
        for (int i = 0; i < b.getNumSamples(); ++i) { const float v = b.getSample (0, i); finite &= std::isfinite (v); peak = juce::jmax (peak, std::abs (v)); }
        std::printf ("      PITCH max feedback + random, 10 s: peak %.2f\n", peak);
        CHECK (finite && peak < 4.0f, "PITCH max feedback stays bounded");
    }
    {
        hz::FxParams fp; fp.sMix = 1.0f; fp.sDrive = 12.0f;
        hz::FxChain fx; fx.prepare (hostRate, 256);
        auto quiet = sine (441.0, 48000, 0.03f);
        runFx (fx, quiet, fp);
        const float lift = juce::Decibels::gainToDecibels (quiet.getRMSLevel (0, 24000, 24000) / (0.03f * 0.7071f));
        hz::FxChain fx2; fx2.prepare (hostRate, 256);
        auto loud = sine (441.0, 48000, 0.9f);
        runFx (fx2, loud, fp);
        const float peak = loud.getMagnitude (0, 24000, 24000);
        std::printf ("      SMASH: quiet lifted %.1f dB, loud peak %.2f, GR %.1f dB\n", lift, peak, fx2.smashReductionDb.load());
        CHECK (lift > 6.0f, "SMASH lifts quiet detail");
        CHECK (peak < 1.65f, "SMASH keeps loud peaks in check (parallel, not stacked)");
    }
    {
        hz::FxChain fx; fx.prepare (hostRate, 256);
        hz::FxParams fp;
        fp.wShift = 5.0f; fp.wBlend = 0.5f; fp.wOctave = 3; fp.wWidth = 0.6f; fp.wTone = -0.4f; fp.wWobble = 0.5f;
        fp.wReverse = true; fp.wDelay = 0.4f; fp.pMix = 0.6f; fp.pFeed = 0.5f; fp.pDelayMs = 200.0f; fp.pRandom = 0.3f;
        fp.sMix = 0.5f;
        auto b = sine (441.0, 10 * 48000);
        const auto t0 = juce::Time::getHighResolutionTicks();
        runFx (fx, b, fp);
        const double load = 100.0 * juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) / 10.0;
        std::printf ("      FX chain, everything on: %.1f%% of one core\n", load);
        CHECK (load < 6.0, "FX chain with everything on stays under 6% of one core");
    }

    // ---------- TAPE / FILTER / REPEAT / LFO / VOX ----------
    {
        auto runBlocks = [] (auto&& fn, juce::AudioBuffer<float>& b)
        {
            for (int pos = 0; pos < b.getNumSamples(); pos += 256)
            {
                const int n = juce::jmin (256, b.getNumSamples() - pos);
                juce::AudioBuffer<float> blk (b.getArrayOfWritePointers(), 2, pos, n);
                fn (blk);
            }
        };
        hz::TapeStage tape; tape.prepare (hostRate);
        {
            auto b = sine (441.0, 48000); auto ref = b;
            hz::TapeParams tp;   // all zero
            runBlocks ([&] (auto& blk) { tape.process (blk, tp); }, b);
            float diff = 0; for (int i = 0; i < b.getNumSamples(); ++i) diff = std::max (diff, std::abs (b.getSample (0, i) - ref.getSample (0, i)));
            CHECK (diff == 0.0f, "TAPE at zero is bit-transparent");
        }
        {
            auto b = sine (441.0, 4 * 48000);
            hz::TapeParams tp; tp.wow = 1.0f;
            runBlocks ([&] (auto& blk) { tape.process (blk, tp); }, b);
            double lo = 1e9, hi = 0;
            for (int s0 = 24000; s0 + 9600 < b.getNumSamples(); s0 += 4800)
            { const double h = estimateHz (b, s0, s0 + 9600); lo = std::min (lo, h); hi = std::max (hi, h); }
            std::printf ("      tape wow pitch swing: %.1f .. %.1f Hz\n", lo, hi);
            CHECK (hi - lo > 3.0 && hi - lo < 40.0, "TAPE wow bends the pitch audibly but not wildly");
        }
        {
            tape.reset();
            auto b = sine (441.0, 3 * 48000);
            hz::TapeParams tp; tp.stop = true; tp.stopMs = 500.0f;
            runBlocks ([&] (auto& blk) { tape.process (blk, tp); }, b);
            CHECK (rms (b, 48000 + 24000, 3 * 48000) < 1.0e-3f, "TAPE STOP comes to a halt (silence after the stop time)");
            const double early = estimateHz (b, 2400, 9600);
            std::printf ("      tape stop: first 150 ms at %.1f Hz (slowing from 441)\n", early);
            CHECK (early < 435.0, "TAPE STOP pitch falls as the tape slows");
        }
        {
            auto b = sine (441.0, 48000, 0.3f);
            hz::TapeParams tp; tp.drive = 1.0f; tp.age = 0.5f; tp.hiss = 1.0f;
            hz::TapeStage t2; t2.prepare (hostRate);
            runBlocks ([&] (auto& blk) { t2.process (blk, tp); }, b);
            bool finite = true; float pk = 0;
            for (int i = 0; i < b.getNumSamples(); ++i) { finite = finite && std::isfinite (b.getSample (0, i)); pk = std::max (pk, std::abs (b.getSample (0, i))); }
            CHECK (finite && pk < 1.2f && rms (b, 4800, 48000) > 0.05f, "TAPE drive + age + hiss stays sane in level");
        }

        hz::FilterStage flt; flt.prepare (hostRate);
        for (int type : { 1, 2 })
        {
            flt.reset();
            auto lo = sine (200.0, 48000), hi = sine (8000.0, 48000);
            hz::FilterParams fp; fp.type = type; fp.cutoff = 1000.0f; fp.reso = 0.2f;
            runBlocks ([&] (auto& blk) { flt.process (blk, fp); }, lo);
            flt.reset();
            runBlocks ([&] (auto& blk) { flt.process (blk, fp); }, hi);
            const float a = rms (lo, 9600, 48000), c = rms (hi, 9600, 48000);
            std::printf ("      filter type %d @1k: 200 Hz %.3f, 8 kHz %.4f\n", type, a, c);
            CHECK (a > 0.2f && c < 0.03f, type == 1 ? "FILTER ladder low-pass passes lows, cuts highs" : "FILTER SVF low-pass passes lows, cuts highs");
        }
        {
            flt.reset();
            auto lo = sine (100.0, 48000);
            hz::FilterParams fp; fp.type = 4; fp.cutoff = 2000.0f;
            runBlocks ([&] (auto& blk) { flt.process (blk, fp); }, lo);
            CHECK (rms (lo, 9600, 48000) < 0.02f, "FILTER high-pass removes the lows");
        }
        {
            flt.reset();
            auto b = sine (441.0, 48000);
            hz::FilterParams fp; fp.type = 1; fp.cutoff = 441.0f; fp.reso = 1.0f; fp.drive = 1.0f;
            runBlocks ([&] (auto& blk) { flt.process (blk, fp); }, b);
            bool finite = true; for (int i = 0; i < b.getNumSamples(); ++i) finite = finite && std::isfinite (b.getSample (0, i)) && std::abs (b.getSample (0, i)) < 4.0f;
            CHECK (finite, "FILTER at full resonance + drive stays bounded");
        }

        {
            hz::RepeatStage rp; rp.prepare (hostRate);
            juce::AudioBuffer<float> b (2, 48000 * 2);
            for (int i = 0; i < b.getNumSamples(); ++i) { const float v = (float) i / (float) b.getNumSamples(); b.setSample (0, i, v); b.setSample (1, i, v); }
            runBlocks ([&] (auto& blk) { rp.process (blk, 3, 120.0); }, b);   // 1/16 at 120 = 6000 samples
            const float a = b.getSample (0, 6000 + 3000 + 2000), c = b.getSample (0, 2 * 6000 + 3000 + 2000);
            CHECK (std::abs (a - c) < 1.0e-4f, "CHOP REPEAT 1/16 loops the same slice at song tempo");
        }
        {
            hz::Lfo l; float mn = 1, mx = -1;
            for (int i = 0; i < 1000; ++i) { const float v = l.advance (0, 2.0, 0.001); mn = std::min (mn, v); mx = std::max (mx, v); }
            CHECK (mn < -0.95f && mx > 0.95f, "LFO sine swings the full range");
        }
        {
            const juce::File root ("/Users/x");
            auto f = juce::File ("/Users/x/Splice packs/Cymatics - MIRAGE - Vocal Collection/One Shots/Cymatics - Anthem Vocal One Shot 6 - C.wav");
            CHECK (hz::looksVocal (f.getRelativePathFrom (root).toLowerCase()), "VOX finds files inside a vocal pack");
            CHECK (hz::classifyVox (f, root) == hz::VoxCat::OneShot, "VOX sorts one shots");
            CHECK (hz::packFor (f, root) == "Cymatics - MIRAGE - Vocal Collection", "VOX names the pack");
            auto ad = juce::File ("/Users/x/Splice packs/Cymatics - MIRAGE - Vocal Collection/Ad Libs/Yeah 3.wav");
            CHECK (hz::classifyVox (ad, root) == hz::VoxCat::AdLib, "VOX sorts ad libs by folder");
            auto lp = juce::File ("/Users/x/Splice packs/Some Pack/Vocal Loops/Hook 140 BPM F#.wav");
            CHECK (hz::classifyVox (lp, root) == hz::VoxCat::Phrase, "VOX: a hook named in the file beats its loop folder");
            CHECK (! hz::looksVocal (juce::String ("splice packs/drums/kick 1.wav")), "VOX skips drums");
            hz::VoxCat vc;
            auto bass = juce::File ("/Users/x/Splice packs/Big Vocal Bundle/01 Polyglo Perc Bass/KF_BS_81p6percbass_01.wav");
            CHECK (! hz::classifyAny (bass, root, vc), "LIBRARY leaves out bass even inside a vocal bundle");
            auto kick = juce::File ("/Users/x/Splice packs/Trap Pack/Kicks/Kick 4.wav");
            CHECK (! hz::classifyAny (kick, root, vc), "LIBRARY leaves out kicks");
            auto riser = juce::File ("/Users/x/Splice packs/Trap Pack/FX/Riser 2.wav");
            CHECK (hz::classifyAny (riser, root, vc) && vc == hz::VoxCat::FxRiser, "LIBRARY files risers as ear candy");
            auto keys = juce::File ("/Users/x/Splice packs/Lofi Pack/Loops/Rhodes Loop 90 BPM C.wav");
            CHECK (hz::classifyAny (keys, root, vc) && vc == hz::VoxCat::MelodicLoop, "LIBRARY files melodic loops");
            auto tex = juce::File ("/Users/x/Splice packs/Ambient/Textures/Vinyl Crackle.wav");
            CHECK (hz::classifyAny (tex, root, vc) && vc == hz::VoxCat::Texture, "LIBRARY files textures");
            auto vox808 = juce::File ("/Users/x/Splice packs/Trap Pack/808s/Vocal 808 Chop.wav");
            CHECK (hz::classifyAny (vox808, root, vc) && hz::isVocalCat (vc), "LIBRARY keeps a file named vocal even in an 808 folder");
            auto oneshot = juce::File ("/Users/x/Splice packs/Cymatics - MIRAGE - Vocal Collection/One Shots/Cymatics - Anthem Vocal One Shot 6 - C.wav");
            CHECK (hz::classifyAny (oneshot, root, vc) && vc == hz::VoxCat::OneShot, "LIBRARY still sorts vocal one shots");
            auto mel = juce::File ("/Users/x/X8/Cymatics - Fuego Trap Melody Loops/Fuego 7 - 140.wav");
            CHECK (hz::classifyAny (mel, root, vc) && vc == hz::VoxCat::MelodicLoop, "LIBRARY takes everything in a melody pack");
            CHECK (hz::packFor (mel, root) == "Cymatics - Fuego Trap Melody Loops", "LIBRARY names the melody pack");
            auto guit = juce::File ("/Users/x/X8/Cymatics - Heartbreak - Hip Hop Guitars/Heartbreak 12 - A min.wav");
            CHECK (hz::classifyAny (guit, root, vc), "LIBRARY takes a guitar pack");
            auto drm = juce::File ("/Users/x/X8/Cymatics - Syndicate Drum Loops/Loop 3.wav");
            CHECK (! hz::classifyAny (drm, root, vc), "LIBRARY skips drum-loop packs");
        }
    }

    // ---------- MONO / LEGATO / GLIDE ----------
    {
        auto run = [&] (hz::SamplerEngine& eng, std::vector<std::pair<int, juce::MidiMessage>> ev, int samples)
        {
            juce::AudioBuffer<float> out (2, samples); out.clear();
            int maxVoices = 0;
            for (int pos = 0; pos < samples; pos += 256)
            {
                const int n = juce::jmin (256, samples - pos);
                juce::AudioBuffer<float> chunk (2, n); chunk.clear();
                juce::MidiBuffer midi;
                for (auto& [t, m] : ev) if (t >= pos && t < pos + n) midi.addEvent (m, t - pos);
                eng.render (chunk, midi);
                maxVoices = std::max (maxVoices, eng.activeVoices.load());
                for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, pos, chunk, ch, 0, n);
            }
            return std::make_pair (out, maxVoices);
        };
        auto mp = p; mp.mono = true; mp.legato = true; mp.glideMs = 50.0f; mp.sustain = 1.0f; mp.loop = true;
        {
            hz::SamplerEngine eng; eng.prepare (hostRate, 256);
            eng.loadBuffer (makeTone (2.0), srcRate, "tone"); eng.setParams (mp);
            auto [out, mv] = run (eng, { { 0, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) },
                                         { 24000, juce::MidiMessage::noteOn (1, 72, (juce::uint8) 100) } }, 72000);
            const double a = estimateHz (out, 4000, 20000), b = estimateHz (out, 36000, 70000);
            std::printf ("      mono legato: %.1f Hz -> %.1f Hz, max voices %d\n", a, b, mv);
            CHECK (mv == 1, "MONO legato: the second key bends the same voice (one voice)");
            CHECK (std::abs (b - 882.0) < 12.0, "MONO legato: glides to the new key's pitch");
        }
        {
            hz::SamplerEngine eng; eng.prepare (hostRate, 256);
            eng.loadBuffer (makeTone (2.0), srcRate, "tone"); eng.setParams (mp);
            auto [out, mv] = run (eng, { { 0, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) },
                                         { 12000, juce::MidiMessage::noteOn (1, 72, (juce::uint8) 100) },
                                         { 36000, juce::MidiMessage::noteOff (1, 72) } }, 72000);
            const double back = estimateHz (out, 52000, 70000);
            std::printf ("      mono release top key: back to %.1f Hz\n", back);
            CHECK (std::abs (back - 441.0) < 8.0, "MONO: letting go of the top key returns to the key still held");
        }
        {
            auto pp = mp; pp.mono = false;
            hz::SamplerEngine eng; eng.prepare (hostRate, 256);
            eng.loadBuffer (makeTone (2.0), srcRate, "tone"); eng.setParams (pp);
            auto [out, mv] = run (eng, { { 0, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) },
                                         { 12000, juce::MidiMessage::noteOn (1, 72, (juce::uint8) 100) } }, 30000);
            CHECK (mv == 2, "POLY (mono off) still plays chords");
        }
    }
    std::printf ("\n%s (%d failures)\n", failures == 0 ? "ALL PASSED" : "FAILURES", failures);
    return failures == 0 ? 0 : 1;
}
