#pragma once
// File > Open arranger window: the pattern arranger.
// One row of steps, like one channel of a step sequencer: every step holds a pattern of the
// unit (P1 = A-1 ... P32 = D-8) and lasts as long as that pattern; an empty step is one bar
// of rest. Left click / drag paints the chosen pattern, right click / drag erases.
// PLAY / STOP, LOOP and Export song (WAV / MP3) are in the window itself.
#include <juce_gui_basics/juce_gui_basics.h>

#include "Engine/Device.h"
#include "SongExport.h"

class ArrangerComponent;

class ArrangerWindow : public juce::DocumentWindow
{
public:
    ArrangerWindow (uz::Device&, uz::ExportSettings& exportSettings);
    ~ArrangerWindow() override;
    void closeButtonPressed() override;
    std::function<void()> onClose;
    std::function<void()> onSettingsChanged;   // export settings / song changed: save them

private:
    ArrangerComponent* comp = nullptr;
};

// the export dialog (settings for WAV / MP3); export starts with its Export button
class ExportDialog : public juce::Component
{
public:
    ExportDialog (uz::Device&, uz::ExportSettings&);
    void resized() override;
    void paint (juce::Graphics&) override;
    std::function<void (const uz::ExportSettings&)> onExport;
    std::function<void()> onCancel;

private:
    void formatChanged();
    void updateInfo();
    uz::ExportSettings collect() const;

    uz::Device& device;
    uz::ExportSettings& settings;
    juce::ComboBox format, rate, channels, bits, mp3Mode, bitrate, vbrQuality, stereoMode, encQuality, repeats, tail;
    juce::ToggleButton dither, normalize;
    juce::TextEditor title, artist, album, year, comment;
    juce::Label info;
    juce::TextButton exportButton, cancelButton;
    juce::OwnedArray<juce::Label> labels;
    std::map<juce::Component*, juce::Label*> labelFor;

    juce::Label* label (juce::Component& c, const juce::String& text);
};
