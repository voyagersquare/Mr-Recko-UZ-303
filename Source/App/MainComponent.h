#pragma once
#include <array>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <atomic>

#include "Engine/Device.h"
#include "SystemAudioCapture.h"
#include "UI/PanelComponent.h"

// The whole application: owns the audio/MIDI devices, the emulated unit and the
// front panel.  Audio In (line/mic) -> unit -> Audio Out, every MIDI input port
// goes to MIDI IN (notes play pads, MIDI clock drives the pattern sequencer).
class MainComponent : public juce::Component,
                      public juce::MenuBarModel,
                      private juce::AudioIODeviceCallback,
                      private juce::MidiInputCallback,
                      private juce::ChangeListener,
                      private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // preferred window content size for a given panel scale
    juce::Point<int> sizeForScale (float s) const;
    float getPanelScale() const { return panelScale; }
    void setPanelScale (float s);

    void saveState();

    // menu
    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex (int index, const juce::String& name) override;
    void menuItemSelected (int itemId, int topLevelMenuIndex) override;

    static constexpr int menuHeight = 24;

private:
    // audio
    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    void enableAllMidiInputs();
    void showAudioSettings();
    void chooseCardFolder();
    void importFiles();
    void showHelp();
    juce::File stateDir() const;
    void setInputSource (int source);

public:
    // where the unit's LINE IN / MIC comes from
    enum InputSource { SourceCard = 0, SourcePc = 1, SourceBoth = 2 };

private:

    juce::AudioDeviceManager deviceManager;
    uz::Device device;
    PanelComponent panel { device };
    std::unique_ptr<juce::MenuBarComponent> menuBar;
    std::unique_ptr<juce::FileChooser> chooser;

    juce::AudioBuffer<float> work;
    juce::MidiBuffer midiBlock;
    juce::MidiMessageCollector midiCollector;
    juce::StringArray openedMidiInputs;

    // MIDI clock (24 PPQN) -> tempo + song position for the sequencer
    std::atomic<bool> clockRunning { false };
    std::atomic<double> clockBpm { 0.0 };
    std::atomic<double> clockPpq { 0.0 };
    std::atomic<double> lastClockMs { 0.0 };
    static constexpr int kTickWindow = 49;        // two beats of clock ticks
    std::array<double, kTickWindow> tickTimes {};
    int64_t tickCount = 0;
    juce::MidiInput* clockSource = nullptr;
    double clockTicks = 0.0;
    juce::CriticalSection clockLock;

    float panelScale = 0.8f;

    SystemAudioCapture pcCapture;
    std::atomic<int> inputSource { SourceCard };
    std::atomic<double> currentRate { 0.0 };
    bool pcErrorShown = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
