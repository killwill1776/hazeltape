#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "Skin.h"
#include "VoxLibrary.h"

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

    // LOAD opens this: every vocal sample on the machine, sorted by kind, searchable. Click to load.
    class VoxBrowser final : public juce::Component,
                             private juce::ListBoxModel,
                             private juce::Timer
    {
    public:
        VoxBrowser();
        ~VoxBrowser() override;
        void paint (juce::Graphics&) override;
        void resized() override;

        std::function<void (const juce::File&)> onPick;
        std::function<void()> onClose, onFile;
        juce::ToggleButton previewOnClick { "PREVIEW ON CLICK" };
        void step (int delta);   // previous / next in the current list (works with the browser closed)

    private:
        int getNumRows() override { return filtered.size(); }
        void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
        void selectedRowsChanged (int row) override;
        void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override { if (onClose) onClose(); }
        void returnKeyPressed (int) override { if (onClose) onClose(); }
        void timerCallback() override;
        void reload();
        void refilter();

        struct CatModel : public juce::ListBoxModel
        {
            VoxBrowser& o;
            explicit CatModel (VoxBrowser& b) : o (b) {}
            int getNumRows() override { return o.cats.size(); }
            void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
            void selectedRowsChanged (int) override { o.refilter(); }
        };

        juce::SharedResourcePointer<VoxLibrary> lib;
        juce::Array<VoxItem> items;
        struct Cat { int cat; juce::String name; int count; };
        juce::Array<Cat> cats;
        juce::Array<int> filtered;
        int libVer = -1;
        bool silent = false;
        CatModel catModel { *this };
        juce::ListBox catList { "cats", &catModel }, list { "vox", this };
        juce::TextEditor search;
        juce::TextButton rescanBtn { "RESCAN" }, fileBtn { "FILE..." }, closeBtn { "X" };
        juce::TextButton byType { "BY TYPE" }, byPack { "BY PACK" };
        bool packView = false;
        juce::StringArray packNames;
        void setPackView (bool);
        juce::Label status;
    };

    // PERFORM: drag in two dimensions. X = DJ filter (left low-pass, right high-pass), Y = tape.
    class XYPad final : public juce::Component
    {
    public:
        XYPad (juce::RangedAudioParameter& x, juce::RangedAudioParameter& y);
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
    private:
        void set (juce::Point<float>);
        juce::RangedAudioParameter& px, & py;
        juce::ParameterAttachment ax, ay;
        float vx = 0.5f, vy = 0.0f;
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
    juce::TextButton loadButton { "LOAD" }, voxPrev { "<" }, voxNext { ">" };
    hz::VoxBrowser vox;
    void openFileChooser();
    void previewLoaded();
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

    // TAPE
    Knob tDrive, tWow, tFlutter, tAge, tHiss, tStopTime;
    juce::TextButton tStopBtn { "TAPE STOP" }, tStopBtn2 { "TAPE STOP" };
    std::unique_ptr<ButtonAttach> tStopAttach, tStopAttach2;
    // FILTER
    juce::ComboBox fType;
    juce::Label fTypeLabel;
    std::unique_ptr<ComboAttach> fTypeAttach;
    Knob fCut, fReso, fDrive, fDrift;
    // MOD
    Knob l1Rate, l1Depth, l2Rate, l2Depth;
    juce::ComboBox l1Shape, l1Target, l2Shape, l2Target;
    std::unique_ptr<ComboAttach> l1ShapeA, l1TargetA, l2ShapeA, l2TargetA;
    juce::Rectangle<int> lfoArea[2];
    // CAPTURE
    juce::TextButton recBtn { "REC" };
    std::array<juce::TextButton, 4> grabBtns;
    juce::Rectangle<int> inMeterArea, captureInfoArea;
    // PERFORM
    std::unique_ptr<hz::XYPad> xy;
    // SOUND page: mono / legato / glide
    juce::ToggleButton monoToggle { "MONO" }, legatoToggle { "LEGATO" };
    std::unique_ptr<ButtonAttach> monoAttach, legatoAttach;
    juce::Slider glideBar;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> glideAttach;
    std::unique_ptr<juce::ParameterAttachment> repeatAttach;
    juce::Rectangle<int> performInfoArea;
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
