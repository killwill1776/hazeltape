#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "Skin.h"

namespace hz
{
    // Waveform with draggable start/end markers, slice lines or grain playhead. Also the drop target.
    class WaveView final : public juce::Component,
                           public juce::FileDragAndDropTarget
    {
    public:
        explicit WaveView (HazeltapeProcessor&);

        void refresh();
        void paint (juce::Graphics&) override;
        void resized() override { refresh(); }
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

        bool isInterestedInFileDrag (const juce::StringArray&) override;
        void fileDragEnter (const juce::StringArray&, int, int) override { dragHover = true;  repaint(); }
        void fileDragExit (const juce::StringArray&) override             { dragHover = false; repaint(); }
        void filesDropped (const juce::StringArray&, int, int) override;

        std::function<void (const juce::String&)> onMessage;
        double playheadSeconds = -1.0;   // set by the faceplate timer

    private:
        juce::RangedAudioParameter* paramForMarker (bool startMarker) const;
        float xToNorm (float x) const;

        HazeltapeProcessor& proc;
        std::vector<float> peaks;
        int sampleLength = 0;
        double sampleRate = 44100.0;
        juce::String name;
        bool dragHover = false;
        int dragging = 0;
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

// Everything lives on a fixed 1000x712 faceplate that scales with the window.
class Faceplate final : public juce::Component,
                        private juce::Timer,
                        private juce::ChangeListener,
                        private juce::AudioProcessorValueTreeState::Listener
{
public:
    explicit Faceplate (HazeltapeProcessor&);
    ~Faceplate() override;

    static constexpr int W = 1000, H = 712;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    enum class Page { sound, env, grain, tape, filter, fx, mod, capture, perform };

    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attach;
    };

    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void parameterChanged (const juce::String&, float) override;

    void setupKnob (Knob&, const juce::String& paramId, const juce::String& label, juce::Colour accent, bool big = false);
    void attachKnob (Knob&, const juce::String& paramId, const juce::String& label);
    void setPage (Page);
    void updateModeView();
    void showMessage (const juce::String& m) { message = m; repaint (statusArea); }
    juce::String pageName (Page) const;
    void layoutPanel();

    HazeltapeProcessor& processor;

    // Header
    juce::TextButton loadButton { "LOAD" };
    juce::ToggleButton loopToggle { "LOOP" }, reverseToggle { "REVERSE" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> loopAttach, reverseAttach;
    std::array<juce::TextButton, 4> modeButtons;
    std::unique_ptr<juce::FileChooser> chooser;

    // Deck
    hz::skin::Reel reelL, reelR, miniL, miniR;
    hz::skin::VuMeter vu;
    Knob master;
    float reelAngle = 0.0f;

    // Screen
    hz::WaveView wave;
    hz::KeyStrip keys;

    // Hero encoders + page panel
    std::array<Knob, 4> hero;
    Knob sTune, sFine, sRoot, sVel, sStart, sEnd;
    Knob eA, eD, eS, eR;
    std::array<Knob, 8> gKnobs;
    juce::ToggleButton freezeToggle { "FREEZE" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> freezeAttach;
    juce::Slider slicesSlider;
    juce::Label slicesLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> slicesAttach;
    juce::ComboBox chopBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> chopAttach;
    // SOUND page: tempo warp
    juce::ComboBox warpBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> warpAttach;
    juce::ToggleButton bpmAuto { "AUTO" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bpmAutoAttach;
    juce::Slider bpmSlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> bpmAttach;
    juce::TextButton bpmHalf { "/2" }, bpmDouble { "x2" };
    juce::Label warpLabel, bpmLabel;

    // FX page: WARP / PITCH / SMASH
    using ComboAttach  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttach = juce::AudioProcessorValueTreeState::ButtonAttachment;
    int fxTab = 0;
    std::array<juce::TextButton, 3> fxTabs;
    Knob wShift, wBlend, wWidth, wTone, wWobble, wEcho, wFeed;
    juce::ComboBox wOct, wDiv;
    juce::Label wOctLabel, wDivLabel;
    std::unique_ptr<ComboAttach> wOctAttach, wDivAttach;
    juce::ToggleButton wRev { "REVERSE" };
    std::unique_ptr<ButtonAttach> wRevAttach;
    juce::TextButton abA { "A" }, abB { "B" };
    Knob p1, p2, pDelay, pFeed, pMix, pRand;
    juce::ToggleButton pRev { "REVERSE" };
    juce::ToggleButton wSync { "SYNC" }, pSync { "SYNC" };
    std::unique_ptr<ButtonAttach> wSyncAttach, pSyncAttach;
    juce::Slider wTime, pRate;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> wTimeAttach, pRateAttach;
    juce::Label pRateLabel;
    std::unique_ptr<ButtonAttach> pRevAttach;
    Knob smMix, smDrive, smRel;
    juce::Rectangle<int> grMeterArea;
    void setFxTab (int);

    juce::TextButton pagePrev { "<" }, pageNext { ">" };
    std::array<juce::TextButton, 9> pageButtons;
    Page page = Page::sound;

    // Perform
    std::array<juce::TextButton, 8> pads;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> padLoopAttach, padRevAttach;

    hz::skin::Piano piano;

    juce::Rectangle<int> screenArea, panelArea, statusArea, deckArea, timeArea, heroArea;
    juce::String message;
    int lastMode = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Faceplate)
};

class HazeltapeEditor final : public juce::AudioProcessorEditor
{
public:
    explicit HazeltapeEditor (HazeltapeProcessor&);
    ~HazeltapeEditor() override;

    void resized() override;

private:
    hz::skin::LookAndFeel lnf;
    Faceplate face;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HazeltapeEditor)
};
