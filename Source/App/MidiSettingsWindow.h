#pragma once
// File > MIDI postavke: which MIDI inputs are on, which controller profile each one uses,
// MIDI Learn and the controls learned per controller.
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "MidiMapping.h"

class MidiSettingsComponent : public juce::Component,
                              private juce::Timer
{
public:
    MidiSettingsComponent (juce::AudioDeviceManager&, uz::MidiMapper&);
    ~MidiSettingsComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void setLearnActive (bool on);                // keeps the toggle in step with the panel
    void setLearnStatus (const juce::String& text);

    std::function<void (bool)> onLearnModeChanged;
    std::function<void()> onChanged;              // settings to save

private:
    struct Row
    {
        juce::String identifier, name;
        std::unique_ptr<juce::ToggleButton> enabled;
        std::unique_ptr<juce::ComboBox> profile;
        std::unique_ptr<juce::Label> learned;
        std::unique_ptr<juce::TextButton> clear;
    };

    void timerCallback() override;
    void rebuild();
    juce::String signature() const;

    juce::AudioDeviceManager& dm;
    uz::MidiMapper& mapper;
    std::vector<std::unique_ptr<Row>> rows;
    juce::String shownSignature;

    juce::Label title, headIn, headProfile, headLearned, noDevices, hint, status;
    juce::ToggleButton learn, velocity;
    juce::Viewport viewport;
    juce::Component list;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiSettingsComponent)
};

class MidiSettingsWindow : public juce::DocumentWindow
{
public:
    MidiSettingsWindow (juce::AudioDeviceManager&, uz::MidiMapper&);
    void closeButtonPressed() override;
    MidiSettingsComponent& content() { return *comp; }
    std::function<void()> onClose;

private:
    MidiSettingsComponent* comp = nullptr;
};
