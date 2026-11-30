#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <vector>

// Hazeltape output chain: WARP -> PITCH -> SMASH. All in-house DSP, no third-party code.
namespace hz
{
    struct FxParams
    {
        // WARP: one-knob vocal tricks
        float wShift   = 0.0f;   // semitones, -24..24
        float wBlend   = 0.0f;   // 0 = original, 1 = shifted
        int   wOctave  = 0;      // 0 off, 1 = -2 oct, 2 = -1 oct, 3 = +1 oct, 4 = +2 oct (layered in)
        float wWidth   = 0.0f;   // 0..1, mono-safe
        float wTone    = 0.0f;   // -1 underwater .. 0 clean .. +1 telephone
        float wWobble  = 0.0f;   // 0..1 record wow and flutter
        bool  wReverse = false;
        float wDelay   = 0.0f;   // 0..1 mix
        int   wDiv     = 1;      // 0 1/2, 1 1/4, 2 1/8D, 3 1/8, 4 1/8T, 5 1/16
        float wFeed    = 0.35f;  // 0..0.9
        bool  wSync    = true;   // echo time from the host tempo, or free in ms
        float wTimeMs  = 375.0f; // free echo time, 10..2000

        // PITCH: two pitch-shifting delay heads in parallel
        float pHead1   = 12.0f;  // semitones
        float pHead2   = -12.0f;
        float pDelayMs = 0.0f;   // 0..1000
        float pFeed    = 0.0f;   // 0..0.95, each repeat is shifted again
        float pMix     = 0.0f;   // 0..1 wet added on top of the dry
        float pRandom  = 0.0f;   // 0..1 chance per 1/8 note that a head jumps to another interval
        bool  pReverse = false;
        bool  pSync    = true;   // random jumps every 1/8 note, or every pRateMs
        float pRateMs  = 250.0f; // free random-jump interval, 30..2000

        // SMASH: parallel compression
        float sMix     = 0.0f;   // 0..1 smashed signal blended under the dry
        float sDrive   = 12.0f;  // dB into the compressor
        float sRelease = 120.0f; // ms

        double bpm = 120.0;
    };

    // Delay-line pitch shifter: two taps sweep through the delay line and crossfade, so the read
    // speed is `ratio` while the write speed is 1. Negative ratio plays backwards. Each new tap
    // is phase-aligned (by correlation) with the tap it takes over from, so the crossfades
    // don't comb-filter or cancel.
    class DelayShifter
    {
    public:
        void prepare (double sampleRate, double maxDelaySeconds, double windowSeconds);
        void reset();
        void setWindow (double samples);
        // Writes `in` and returns the shifted output, read at least `baseDelay` samples behind.
        float process (float in, float ratio, float baseDelay = 0.0f) noexcept;
    private:
        float read (float delay) const noexcept;
        float at (int delay) const noexcept { return buf[(size_t) ((write - delay) & mask)]; }
        void spawn (float ratio, float baseDelay) noexcept;
        struct Tap { float d = 1.0f; int age = 0; bool live = false; };
        std::vector<float> buf;
        int mask = 0, write = 0;
        int life = 2048, counter = 0, search = 512;
        Tap taps[2];
    };

    // Topology-preserving state-variable filter.
    struct Svf
    {
        float ic1 = 0.0f, ic2 = 0.0f, g = 0.0f, k = 1.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
        void set (float cutoff, float q, double sr) noexcept;
        void reset() noexcept { ic1 = ic2 = 0.0f; }
        // Returns {low, band, high}
        void tick (float x, float& lp, float& bp, float& hp) noexcept;
    };

    class FxChain
    {
    public:
        void prepare (double sampleRate, int blockSize);
        void reset();
        void process (juce::AudioBuffer<float>&, const FxParams&);

        std::atomic<float> smashReductionDb { 0.0f };   // for the UI meter

    private:
        void processWarp (float* l, float* r, int n, const FxParams&);
        void processPitch (float* l, float* r, int n, const FxParams&);
        void processSmash (float* l, float* r, int n, const FxParams&);
        float nextRandom() noexcept;

        double sr = 48000.0;
        juce::uint32 rng = 0x2545f491u;

        // WARP
        std::array<DelayShifter, 2> shift, octave, reverse;
        std::array<Svf, 2> lowpass, highpass;
        std::vector<float> wobbleBuf[2];
        int wobbleMask = 0, wobbleWrite = 0;
        double wowPhase = 0.0, flutterPhase = 0.0;
        float wobbleDrift = 0.0f, wobbleDriftTarget = 0.0f;
        std::vector<float> haas;
        int haasMask = 0, haasWrite = 0;
        std::vector<float> echo[2];
        int echoMask = 0, echoWrite = 0;
        Svf echoTone[2];
        float reverseMix = 0.0f, toneDrive = 0.0f;
        juce::SmoothedValue<float> sBlend, sOct, sWidth, sTone, sWobble, sDelay, sEchoSamples;

        // PITCH
        std::array<DelayShifter, 2> head;   // mono in, head 1 left-ish, head 2 right-ish
        std::array<float, 2> headFb { 0.0f, 0.0f };
        std::array<float, 2> headJump { 0.0f, 0.0f };
        double stepCounter = 0.0;
        juce::SmoothedValue<float> sPitchMix;

        // SMASH
        float env = 0.0f;
        juce::SmoothedValue<float> sSmash;
    };
}
