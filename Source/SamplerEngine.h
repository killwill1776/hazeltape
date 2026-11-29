#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>

// Hazeltape sampler engine.
// OP-1 style: pitch and speed move together (no time-stretch).
// Low CPU: 4-point Hermite interpolation, no FFT, idle voices cost nothing.
namespace hz
{
    // Parameter snapshot read once per block by the voices.
    struct SamplerParams
    {
        float start   = 0.0f;   // 0..1 of sample length
        float end     = 1.0f;   // 0..1 of sample length
        bool  loop    = false;
        bool  reverse = false;
        float tuneSemis = 0.0f; // coarse + fine combined
        int   rootNote  = 60;   // C3 in Live's naming
        float attack  = 0.002f, decay = 0.3f, sustain = 1.0f, release = 0.25f;
        float velSens = 1.0f;   // 0 = ignore velocity, 1 = full
    };

    class SampleSound final : public juce::SynthesiserSound
    {
    public:
        using Ptr = juce::ReferenceCountedObjectPtr<SampleSound>;

        SampleSound (juce::AudioBuffer<float>&& data, double sourceRate, juce::String sourceName)
            : buffer (std::move (data)), rate (sourceRate), name (std::move (sourceName)) {}

        bool appliesToNote (int) override    { return true; }
        bool appliesToChannel (int) override { return true; }

        const juce::AudioBuffer<float>& getBuffer() const noexcept { return buffer; }
        double getSourceRate() const noexcept { return rate; }
        const juce::String& getName() const noexcept { return name; }

    private:
        juce::AudioBuffer<float> buffer;  // 1 or 2 channels
        double rate;
        juce::String name;
    };

    class SampleVoice final : public juce::SynthesiserVoice
    {
    public:
        explicit SampleVoice (const SamplerParams& p) : params (p) {}

        bool canPlaySound (juce::SynthesiserSound* s) override
        {
            return dynamic_cast<SampleSound*> (s) != nullptr;
        }

        void startNote (int midiNote, float velocity, juce::SynthesiserSound*, int pitchWheel) override;
        void stopNote (float velocity, bool allowTailOff) override;
        void pitchWheelMoved (int newValue) override;
        void controllerMoved (int, int) override {}
        void renderNextBlock (juce::AudioBuffer<float>&, int startSample, int numSamples) override;

    private:
        void updateIncrement();
        void regionBounds (const SampleSound&, double& lo, double& hi) const;
        static float hermite (const float* d, int len, double pos) noexcept;

        const SamplerParams& params;
        juce::ADSR env;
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
        void setParams (const SamplerParams& p) { params = p; }
        void render (juce::AudioBuffer<float>& out, juce::MidiBuffer& midi);

        // Message thread. Returns an error string, or empty on success.
        juce::String loadFile (const juce::File& file);
        void loadBuffer (juce::AudioBuffer<float>&& data, double rate, const juce::String& name);

        SampleSound::Ptr getCurrentSound() const;
        juce::File getCurrentFile() const { return currentFile; }

        static constexpr int numVoices = 12;
        static constexpr double maxSeconds = 60.0;

    private:
        juce::Synthesiser synth;
        SamplerParams params;
        juce::AudioFormatManager formats;
        juce::File currentFile;
    };
}
