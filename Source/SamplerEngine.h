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
    enum class Mode { sampler = 0, slice = 1, multi = 2 };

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
    };

    static constexpr int maxSlices = 64;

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

    private:
        void updateIncrement (const SampleSound&);
        void currentRegion (const SampleSound&, double& lo, double& hi) const;
        void applyEnvelopeParams();
        static float hermite (const float* d, int len, double pos) noexcept;

        const SamplerParams& params;
        juce::ADSR env;
        Mode   voiceMode = Mode::sampler;
        double fixedLo = 0.0, fixedHi = 0.0;   // region for Slice/Multi, locked at note start
        double position  = 0.0;
        double increment = 1.0;
        float  gain      = 1.0f;
        int    note      = 60;
        float  bendSemis = 0.0f;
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
        SampleSound::Ptr getKeySound (int midiNote) const;

        static constexpr int numVoices = 12;
        static constexpr double maxSeconds = 60.0;

    private:
        int indexOfSound (int keyNote) const;
        juce::String readFile (const juce::File&, juce::AudioBuffer<float>&, double& rate);

        juce::Synthesiser synth;
        SamplerParams params;
        std::atomic<int> mode { 0 };
        juce::AudioFormatManager formats;
    };
}
