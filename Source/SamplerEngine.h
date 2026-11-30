#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <array>

// Hazeltape sampler engine.
// Three modes:
//   Sampler - one sound played chromatically across the keys (pitch and speed move together, OP-1 style)
//   Slice   - one sound chopped into N slices, one per key, each at original pitch (OP-1 drum sampler)
//   Multi   - a separate sound on each key
// Low CPU: 4-point Hermite interpolation, no FFT, idle voices cost nothing.
namespace hz
{
    enum class Mode { sampler = 0, slice = 1, multi = 2, grain = 3 };

    // Tempo warp for loops (Sampler and Multi modes).
    //   Repitch - speed follows tempo, pitch moves with it (tape style)
    //   Stretch - WSOLA time-stretch: tempo changes, pitch stays
    //   Beats   - transient segments retriggered on the new grid, each at its own speed
    enum class Warp { off = 0, repitch = 1, stretch = 2, beats = 3 };

    // Best guess at a loop's tempo from its length: a power-of-two number of beats
    // that lands the tempo in 80..160 BPM.
    double guessBpm (double seconds) noexcept;

    struct SamplerParams
    {
        Mode  mode    = Mode::sampler;
        float start   = 0.0f;   // 0..1 of sample length (Sampler mode)
        float end     = 1.0f;
        bool  loop    = false;
        bool  reverse = false;
        float tuneSemis = 0.0f;
        int   rootNote  = 60;   // C3 in Live's naming
        float attack  = 0.002f, decay = 0.3f, sustain = 1.0f, release = 0.25f;
        float velSens = 1.0f;
        int   sliceCount = 24;          // OP-1 drum sampler has 24
        bool  sliceTransient = false;   // false = equal chunks
        int   sliceBaseNote = 48;       // C2 plays slice 1

        // Grain mode
        float grainPos     = 0.0f;   // 0..1 playhead
        float grainScan    = 0.0f;   // playhead speed, -2..2 x real time
        float grainSizeMs  = 120.0f; // 5..1000
        float grainDensity = 20.0f;  // grains per second, 1..200
        float grainSpray   = 0.05f;  // 0..1 random offset around the playhead (fraction of sample)
        float grainPitchScatter = 0.0f; // semitones of random pitch per grain, 0..24
        float grainReverse = 0.0f;   // 0..1 chance a grain plays backwards
        float grainSpread  = 0.5f;   // 0..1 random stereo placement
        bool  grainFreeze  = false;  // stop the playhead where it is

        // Mono / legato / glide (Sampler and Grain modes)
        bool  mono    = false;
        bool  legato  = true;
        float glideMs = 80.0f;
        float slideFrom = -1.0f;   // set by the engine: the pitch a fresh mono note glides in from (-1 = none)

        // Tempo warp
        Warp   warp      = Warp::off;
        double hostBpm   = 120.0;
        double srcBpm    = 120.0;
        bool   srcBpmAuto = true;     // guess the loop's tempo from its length
    };

    static constexpr int maxSlices = 64;
    static constexpr int maxGrains = 64;    // per voice

    class SampleSound final : public juce::SynthesiserSound
    {
    public:
        using Ptr = juce::ReferenceCountedObjectPtr<SampleSound>;

        // keyNote < 0: the main sound (Sampler/Slice modes). keyNote >= 0: a Multi-mode key sound.
        SampleSound (juce::AudioBuffer<float>&& data, double sourceRate, juce::String sourceName,
                     int keyNote, const std::atomic<int>& modeRef);

        bool appliesToNote (int midiNote) override;
        bool appliesToChannel (int) override { return true; }

        const juce::AudioBuffer<float>& getBuffer() const noexcept { return buffer; }
        double getSourceRate() const noexcept { return rate; }
        const juce::String& getName() const noexcept { return name; }
        int getKeyNote() const noexcept { return keyNote; }

        // Fills boundaries[0..n] (n+1 entries, sample positions) and returns n, the number of slices.
        // Allocation-free: safe on the audio thread.
        int computeSlices (int count, bool transient, std::array<int, maxSlices + 1>& boundaries) const noexcept;

    private:
        juce::AudioBuffer<float> buffer;
        double rate;
        juce::String name;
        int keyNote;
        const std::atomic<int>& mode;
        std::vector<int> onsetsByStrength;   // strongest first; computed once at load
    };

    class SampleVoice final : public juce::SynthesiserVoice
    {
    public:
        explicit SampleVoice (const SamplerParams& p) : params (p) {}

        bool canPlaySound (juce::SynthesiserSound* s) override { return dynamic_cast<SampleSound*> (s) != nullptr; }
        void startNote (int midiNote, float velocity, juce::SynthesiserSound*, int pitchWheel) override;
        void stopNote (float velocity, bool allowTailOff) override;
        void pitchWheelMoved (int newValue) override;
        void controllerMoved (int, int) override {}
        void renderNextBlock (juce::AudioBuffer<float>&, int startSample, int numSamples) override;

        // For the UI (read on the audio thread by the engine, published as atomics).
        double getPlayPositionSamples() const noexcept { return voiceMode == Mode::grain ? playhead : position; }
        // Mono legato: bend this voice to another key without retriggering it.
        void glideToNote (int midiNote) noexcept;
        void advanceGlide (int numSamples) noexcept;
        float currentPitch() const noexcept { return (float) note + glideCur; }

    private:
        void updateIncrement (const SampleSound&);
        void currentRegion (const SampleSound&, double& lo, double& hi) const;
        void applyEnvelopeParams();
        static float hermite (const float* d, int len, double pos) noexcept;
        void startGrains (const SampleSound&);
        void renderGrains (const SampleSound&, juce::AudioBuffer<float>&, int start, int num);
        float nextRandom() noexcept;   // 0..1, lock-free xorshift

        struct Grain
        {
            double pos = 0.0, inc = 0.0;   // source position and step (negative = reversed)
            float phase = 0.0f, phaseInc = 0.0f;   // window position, 0..1
            float gainL = 0.0f, gainR = 0.0f;
        };
        // Tempo warp
        double sourceBpm (const SampleSound&, double lo, double hi) const;
        void renderWarped (const SampleSound&, juce::AudioBuffer<float>&, int start, int num, double lo, double hi);
        float readLooped (const float* d, int len, double pos, double lo, double hi) const noexcept;
        void spawnStretchGrain (const SampleSound&, double lo, double hi);
        struct Head { double pos = 0.0; int age = 0; int fade = 0; bool live = false; };
        Warp   voiceWarp = Warp::off;
        double pitchInc = 1.0, clockInc = 1.0;   // read step for pitch, clock step for tempo
        // Stretch: two Hann grains at 50% overlap, WSOLA-aligned
        std::array<Head, 2> sg;
        int    sgLen = 2048, sgHop = 1024, sgCounter = 0, sgNext = 0;
        // Beats: segment boundaries (source samples), the head playing now and one fading out
        std::array<int, maxSlices + 1> seg {};
        int    numSeg = 0, curSeg = -1;
        bool   gridSegs = false;
        double gridLen = 0.0;
        Head   beatHead, beatTail;
        double beatLo = 0.0, beatHi = 0.0;

        std::array<Grain, maxGrains> grains;   // grains[0..numActive) are live
        int numActive = 0;
        double playhead = 0.0;             // source samples
        double spawnAccum = 0.0;
        juce::uint32 rng = 0x9e3779b9u;

        const SamplerParams& params;
        juce::ADSR env;
        Mode   voiceMode = Mode::sampler;
        double fixedLo = 0.0, fixedHi = 0.0;   // region for Slice/Multi, locked at note start
        double position  = 0.0;
        double increment = 1.0;
        float  gain      = 1.0f;
        int    note      = 60;
        float  bendSemis = 0.0f;
        float  glideCur = 0.0f, glideTarget = 0.0f;   // semitones relative to `note`
        bool   playingReverse = false;
        int    fadeRemaining  = -1;
    };

    class SamplerEngine
    {
    public:
        SamplerEngine();

        void prepare (double sampleRate, int blockSize);
        void setParams (const SamplerParams& p);
        void render (juce::AudioBuffer<float>& out, juce::MidiBuffer& midi);

        // Message thread. Return an error string, or empty on success.
        juce::String loadFile (const juce::File& file);
        juce::String loadKeyFile (int midiNote, const juce::File& file);
        void clearKey (int midiNote);
        void loadBuffer (juce::AudioBuffer<float>&& data, double rate, const juce::String& name, int keyNote = -1);

        SampleSound::Ptr getMainSound() const;

        // UI feedback, safe to read from any thread.
        std::atomic<int>    activeVoices { 0 };
        std::atomic<double> playheadSeconds { -1.0 };   // -1 = nothing playing
        void panic() { panicRequested = true; }
        SampleSound::Ptr getKeySound (int midiNote) const;

        static constexpr int numVoices = 12;
        static constexpr double maxSeconds = 60.0;

    private:
        int indexOfSound (int keyNote) const;
        juce::String readFile (const juce::File&, juce::AudioBuffer<float>&, double& rate);

        void renderMono (juce::AudioBuffer<float>& out, juce::MidiBuffer& midi);
        SampleVoice* voicePlaying (int midiNote);
        juce::Synthesiser synth;
        SamplerParams params;
        juce::Array<int> held;       // mono: keys held, oldest first
        int   voiceNote = -1;        // mono: the note number the synth thinks is playing
        float lastPitch = -1.0f;     // mono: last sounding pitch, for glides between notes
        juce::MidiBuffer monoMidi;
        std::atomic<int> mode { 0 };
        std::atomic<bool> panicRequested { false };
        juce::AudioFormatManager formats;
    };
}
