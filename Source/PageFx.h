#pragma once
// Hazeltape by PHANTOMWAVS - TAPE, FILTER and PERFORM (chop repeat / tape stop) stages.
// In-house DSP. Order in the processor: engine -> TAPE -> FILTER -> FX chain -> REPEAT -> out.

#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

namespace hz
{
    struct TapeParams
    {
        float drive = 0.0f;    // 0..1 saturation
        float wow = 0.0f;      // 0..1 slow pitch drift
        float flutter = 0.0f;  // 0..1 fast pitch shimmer
        float age = 0.0f;      // 0..1 worn tape: top and bottom roll off
        float hiss = 0.0f;     // 0..1 noise floor
        bool  stop = false;    // tape stop: slows to a halt while held/on
        float stopMs = 600.0f; // time to stop (and to spin back up)
    };

    class TapeStage
    {
    public:
        void prepare (double sampleRate);
        void reset();
        void process (juce::AudioBuffer<float>&, const TapeParams&);
        static bool isActive (const TapeParams& p)
        { return p.drive > 0.001f || p.wow > 0.001f || p.flutter > 0.001f || p.age > 0.001f || p.hiss > 0.001f || p.stop; }
    private:
        double sr = 48000.0;
        std::vector<float> buf[2];
        int mask = 0, write = 0;
        double wowPh = 0.0, flPh = 0.0, readPos = 0.0;
        float drift = 0.0f, driftTarget = 0.0f, speed = 1.0f, lp[2] {}, hp[2] {}, hissLp = 0.0f;
        juce::uint32 rng = 0x1234567u;
        bool wasActive = false, stopping = false;
        float noise() noexcept { rng = rng * 1664525u + 1013904223u; return (float) (rng >> 8) / 8388608.0f - 1.0f; }
    };

    struct FilterParams
    {
        int   type = 0;           // 0 off, 1 ladder LP, 2 SVF LP, 3 band, 4 high
        float cutoff = 20000.0f;  // Hz
        float reso = 0.0f;        // 0..1
        float drive = 0.0f;       // 0..1
        float drift = 0.0f;       // 0..1 slow analog wander of the cutoff
    };

    class FilterStage
    {
    public:
        void prepare (double sampleRate);
        void reset();
        void process (juce::AudioBuffer<float>&, const FilterParams&);
    private:
        double sr = 48000.0;
        float s[2][4] {};              // ladder stages
        float ic1[2] {}, ic2[2] {};    // svf
        juce::SmoothedValue<float> cut, res;
        float drift = 0.0f, driftTarget = 0.0f;
        int driftCount = 0;
        juce::uint32 rng = 0x9e3779b9u;
    };

    // Beat repeat: grabs the next 1/4, 1/8 or 1/16 at host tempo and loops it while on.
    class RepeatStage
    {
    public:
        void prepare (double sampleRate);
        void process (juce::AudioBuffer<float>&, int division, double bpm);   // division 0 off, 1 1/4, 2 1/8, 3 1/16
    private:
        double sr = 48000.0;
        std::vector<float> buf[2];
        int len = 0, filled = 0, pos = 0, current = 0;
        float fade = 0.0f;
    };

    // Free-running LFO, block rate is fine for modulation.
    struct Lfo
    {
        double phase = 0.0;
        float held = 0.0f;
        juce::uint32 rng = 0xabcdef1u;
        // shape: 0 sine, 1 triangle, 2 saw, 3 square, 4 random. Returns -1..1.
        float advance (int shape, double hz, double seconds) noexcept;
    };
}
