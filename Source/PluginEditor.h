#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

namespace hz
{
    namespace colours
    {
        const juce::Colour bg       { 0xff2a1e16 };
        const juce::Colour panel    { 0xff3a2a1f };
        const juce::Colour cream    { 0xffe8d5b5 };
        const juce::Colour hazel    { 0xffb08a5e };
        const juce::Colour glow     { 0xfff2b46d };
        const juce::Colour dim      { 0x66e8d5b5 };
    }

    // Waveform with draggable start/end markers. Also the drop target.
    class WaveView final : public juce::Component,
                           public juce::FileDragAndDropTarget
    {
    public:
        explicit WaveView (HazeltapeProcessor&);

        void refresh();
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

        bool isInterestedInFileDrag (const juce::StringArray&) override;
        void fileDragEnter (const juce::StringArray&, int, int) override { dragHover = true;  repaint(); }
        void fileDragExit (const juce::StringArray&) override             { dragHover = false; repaint(); }
        void filesDropped (const juce::StringArray&, int, int) override;

        std::function<void (const juce::String&)> onMessage;

    private:
        juce::RangedAudioParameter* paramForMarker (bool startMarker) const;
        float xToNorm (float x) const;

        HazeltapeProcessor& proc;
        std::vector<float> peaks;   // one max-abs value per pixel column
        int sampleLength = 0;
        juce::String name;
        bool dragHover = false;
        int dragging = 0;           // 0 none, 1 start, 2 end
    };

    // Multi mode: 24 keys (C2..B3). Drop a file on a key; right-click to clear.
    class KeyStrip final : public juce::Component,
                           public juce::FileDragAndDropTarget
    {
    public:
        explicit KeyStrip (HazeltapeProcessor& p) : proc (p) {}

        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent&) override;

        bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
        void fileDragMove (const juce::StringArray&, int x, int) override { hoverKey = keyAt (x); repaint(); }
        void fileDragExit (const juce::StringArray&) override              { hoverKey = -1; repaint(); }
        void filesDropped (const juce::StringArray&, int x, int) override;

        std::function<void (const juce::String&)> onMessage;

    private:
        int keyAt (int x) const;
        HazeltapeProcessor& proc;
        int hoverKey = -1;
    };
}

class HazeltapeEditor final : public juce::AudioProcessorEditor,
                              private juce::ChangeListener,
                              private juce::AudioProcessorValueTreeState::Listener
{
public:
    explicit HazeltapeEditor (HazeltapeProcessor&);
    ~HazeltapeEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void parameterChanged (const juce::String&, float) override;
    void showMessage (const juce::String&);

    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attach;
    };

    HazeltapeProcessor& processor;
    void updateModeView();

    hz::WaveView wave;
    hz::KeyStrip keys;
    juce::ComboBox modeBox, chopBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> modeAttach, chopAttach;
    juce::Slider slicesSlider;
    juce::Label slicesLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> slicesAttach;
    juce::TextButton loadButton { "Load" };
    juce::ToggleButton loopButton { "Loop" }, reverseButton { "Reverse" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> loopAttach, reverseAttach;
    std::array<Knob, 11> knobs;
    std::array<Knob, 8> grainKnobs;
    juce::ToggleButton freezeButton { "Freeze" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> freezeAttach;
    void setupKnob (Knob&, const char* paramId, const char* label);
    juce::Label status;
    std::unique_ptr<juce::FileChooser> chooser;
    bool keysHintShown = false;
    bool grainLayout = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HazeltapeEditor)
};
