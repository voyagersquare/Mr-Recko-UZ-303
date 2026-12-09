#pragma once
// MIDI controllers -> UZ-303 panel.
//
// Every MIDI input port gets a profile.  A profile turns notes / CCs of a controller into
// presses of panel buttons and pads, and turns of the knobs.  Built-in profiles cover the
// original SP-303 MIDI implementation (notes 36-67 straight to A-1..D-8), common pad
// controllers and the Akai MPC Studio MK2 / MPD26.  MIDI Learn adds or overrides single
// controls for any controller: pick a control on the panel, then touch the controller.
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_data_structures/juce_data_structures.h>

#include <atomic>
#include <functional>
#include <map>
#include <set>
#include <vector>

#include "Engine/Device.h"

namespace uz
{
enum class MapAction : int
{
    Button = 0,       // press / release a panel button or pad
    Knob,             // absolute CC 0..127 -> knob
    KnobRelative,     // relative encoder -> knob
    SelKnob,          // absolute -> the knob chosen with KnobPrev / KnobNext
    SelKnobRelative,  // relative encoder (jog wheel) -> chosen knob
    KnobPrev,         // choose the knob the wheel / strip controls
    KnobNext,
    SelKnobUp,        // one step on the chosen knob
    SelKnobDown,
    Shift             // held: finer wheel steps
};

enum class Relative : int
{
    TwosComplement = 0,   // 1..63 = +, 127..65 = -   (MPC jog wheel: 1 / 127)
    BinaryOffset          // 65.. = +, ..63 = -
};

struct MidiBinding
{
    bool cc = false;            // false = note
    int channel = 0;            // 1..16, 0 = any channel
    int notChannel = 0;         // > 0: any channel except this one
    int number = 0;             // note or CC number
    MapAction action = MapAction::Button;
    Btn btn = Btn::Count;
    int knob = -1;
    Relative rel = Relative::TwosComplement;
    int ledCc = -1;             // controller LED driven by a CC on channel 1 (MPC Studio MK2)
    int ledOn = 127;            // value for "lit"
    int padLed = -1;            // RGB pad LED index (MPC Studio MK2 sysex)

    bool matches (bool isCc, int ch, int num) const
    {
        if (cc != isCc || number != num) return false;
        if (channel > 0 && ch != channel) return false;
        if (notChannel > 0 && ch == notChannel) return false;
        return true;
    }
    juce::ValueTree toTree() const;
    static MidiBinding fromTree (const juce::ValueTree&);
};

struct MidiProfile
{
    juce::String id, name;
    juce::StringArray match;           // case-insensitive parts of the port name (auto select)
    bool passThrough = false;          // SP-303 MIDI implementation, handled by the Device
    bool passUnmapped = false;         // notes the profile doesn't use go on to the SP-303 note map
    bool padRgb = false;               // MPC Studio MK2 pad LEDs
    std::vector<MidiBinding> bindings;
};

class MidiMapper
{
public:
    explicit MidiMapper (Device&);

    static const std::vector<MidiProfile>& profiles();
    static const MidiProfile* findProfile (const juce::String& id);

    // profile of a port: the user's choice, else picked by the port name
    juce::String autoProfileFor (const juce::String& port) const;
    juce::String profileFor (const juce::String& port) const;
    juce::String getOverride (const juce::String& port) const;
    void setOverride (const juce::String& port, const juce::String& id);   // "" = automatic

    // true when a controller mapping used the message; false = goes on to the UZ-303's MIDI IN
    // (called on the MIDI thread)
    bool handle (const juce::String& port, const juce::MidiMessage& m);

    // ---- MIDI Learn ----
    void startLearnButton (Btn b);
    void startLearnKnob (int knob);
    void stopLearn();
    bool isLearning() const;
    juce::String learnTargetName() const;
    int learnedCount (const juce::String& port) const;
    void clearLearned (const juce::String& port);
    std::function<void (const juce::String& message)> onLearned;   // MIDI thread

    void setVelocity (bool on) { velocity.store (on); }
    bool getVelocity() const { return velocity.load(); }

    juce::ValueTree toTree() const;
    void fromTree (const juce::ValueTree&);

    // LED feedback (MPC Studio MK2): messages for every LED that changed since the last call.
    // Call regularly on the message thread; force = send everything again.
    void collectFeedback (const juce::String& port, std::vector<juce::MidiMessage>& out, bool force, bool allOff = false);
    bool hasFeedback (const juce::String& port) const;

    static juce::String targetName (Btn b);
    static juce::String knobName (int k);

private:
    Device& dev;
    mutable juce::CriticalSection lock;
    std::map<juce::String, juce::String> overrides;                 // port -> profile id
    std::map<juce::String, std::vector<MidiBinding>> learned;       // port -> learned bindings
    std::map<juce::String, std::map<int, int>> sentLed;             // port -> led key -> value
    Btn learnBtn = Btn::Count;
    int learnKnob = -1;
    // relative-encoder detection right after learning a knob
    juce::String watchPort;
    int watchIndex = -1, watchLast = -1, watchRepeats = 0;
    double watchUntil = 0;
    int selKnob = KCtrl1;
    bool shift = false;
    std::set<juce::String> ccDown;                                  // CC buttons held ("port/ch/num")
    std::atomic<bool> velocity { true };

    const MidiBinding* find (const std::vector<MidiBinding>& list, bool cc, int ch, int num) const;
    void apply (const MidiBinding& b, bool cc, int value, bool noteOn, int vel);
    void nudgeKnob (int knob, double steps);
    void chooseKnob (int k);
};
} // namespace uz
