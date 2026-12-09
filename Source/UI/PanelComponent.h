#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

#include <map>

#include "Engine/Device.h"

// The front panel: Blender renders (panel_off / panel_on / knob_strip) composited
// live.  Lit keys are cropped from the "all LEDs on" render, knobs come from the
// 101-frame filmstrip and the LED display is drawn on top.
//
// Mouse:  left click = press,  right click (or Ctrl/Cmd click) = latch a key down
//         so two-key combinations (CANCEL+REC, REMAIN+pad ...) can be made with a mouse.
//         Drag knobs vertically, double click = centre, wheel = fine.
//         Click "POWER ON" on the housing to switch the unit off/on.
//         Drop WAV/AIFF files on a pad to import them into the current bank.
// Keys:   1-8 pads, H hold, E ext source, Esc cancel.
class PanelComponent : public juce::Component,
                       public juce::FileDragAndDropTarget,
                       private juce::Timer
{
public:
    explicit PanelComponent (uz::Device&);
    ~PanelComponent() override;

    // size of the panel artwork in panel pixels (scale 1.0)
    float getPanelWidth() const { return panelW; }
    float getPanelHeight() const { return panelH; }

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMove (const juce::MouseEvent&) override;

    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    // MIDI Learn: clicks choose a control instead of playing it
    void setLearnMode (bool on);
    bool isLearnMode() const { return learnMode; }
    void clearLearnTarget();
    std::function<void (uz::Btn)> onLearnButton;
    std::function<void (int knob)> onLearnKnob;

private:
    struct KeyInfo
    {
        uz::Btn id = uz::Btn::Count;
        juce::Rectangle<float> rect;   // panel px (key top + front face)
        juce::String style;
        bool lit = false;
    };
    struct KnobInfo
    {
        int knob = 0;
        juce::Point<float> centre;
        float radius = 50;
    };

    void timerCallback() override;
    void loadAssets();
    float scale() const { return (float) getWidth() / panelW; }
    juce::Rectangle<float> toScreen (juce::Rectangle<float> r) const { return r * scale(); }
    juce::Rectangle<int> dirty (juce::Rectangle<float> r) const { return toScreen (r.expanded (4)).getSmallestIntegerContainer(); }
    bool ledVisible (uz::Led l, juce::uint32 now) const;
    int knobAt (juce::Point<float> panelPos) const;
    const KeyInfo* keyAt (juce::Point<float> panelPos) const;
    void pressKey (uz::Btn b);
    void releaseKey (uz::Btn b);
    void drawKey (juce::Graphics& g, const KeyInfo& k, bool lit, bool down);
    void drawDisplay (juce::Graphics& g);
    void drawKnob (juce::Graphics& g, const KnobInfo& k);

    uz::Device& dev;

    juce::Image imgOff, imgOn, imgKnob;
    float imgScale = 2.0f;
    float panelW = 772, panelH = 1124;
    std::vector<KeyInfo> keys;
    std::vector<KnobInfo> knobs;
    juce::Rectangle<float> displayRect;
    std::vector<juce::Rectangle<float>> digitRects;
    juce::Point<float> peakPos;
    float peakR = 3.2f;
    int knobFrames = 101, knobCols = 10;
    float knobCell = 150;
    juce::Rectangle<float> powerRect { 532, 10, 616, 34 };

    // state for dirty tracking
    std::array<bool, uz::kNumBtns> shownLit {}, shownDown {};
    std::array<int, uz::kNumKnobs> shownFrame {};
    juce::String shownDisplay;
    bool shownPeak = false, shownPower = true;

    std::array<bool, uz::kNumBtns> latched {};
    std::map<int, uz::Btn> mouseKeys;           // per mouse/touch source
    int dragKnob = -1;
    float dragValue = 0;
    juce::Point<float> dragLast;
    float wheelAccum = 0;
    std::map<int, uz::Btn> keyboardDown;

    bool learnMode = false;
    uz::Btn learnBtn = uz::Btn::Count;
    int learnKnob = -1;
    juce::Rectangle<float> learnTargetRect() const;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PanelComponent)
};
