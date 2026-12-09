#include "MidiMapping.h"

namespace uz
{
namespace
{
MidiBinding noteBtn (int note, Btn b, int channel = 0, int notChannel = 0)
{
    MidiBinding m;
    m.number = note;
    m.btn = b;
    m.channel = channel;
    m.notChannel = notChannel;
    return m;
}

MidiBinding ccAct (int cc, MapAction a, int knob = -1, int channel = 0)
{
    MidiBinding m;
    m.cc = true;
    m.number = cc;
    m.action = a;
    m.knob = knob;
    m.channel = channel;
    return m;
}

Btn padBtn (int i) { return (Btn) ((int) Btn::Pad1 + i); }
Btn bankBtn (int i) { return (Btn) ((int) Btn::BankA + i); }

// same blink timing as the panel
bool ledLit (Led l, juce::uint32 now)
{
    switch (l)
    {
        case Led::Off:        return false;
        case Led::On:         return true;
        case Led::Blink:      return (now / 250) % 2 == 0;
        case Led::BlinkFast:  return (now / 100) % 2 == 0;
        case Led::BlinkLong:  return now % 600 < 450;
        case Led::BlinkShort: return now % 600 < 150;
    }
    return false;
}

const char* actionId (MapAction a)
{
    switch (a)
    {
        case MapAction::Button:          return "button";
        case MapAction::Knob:            return "knob";
        case MapAction::KnobRelative:    return "knobRel";
        case MapAction::SelKnob:         return "selKnob";
        case MapAction::SelKnobRelative: return "selKnobRel";
        case MapAction::KnobPrev:        return "knobPrev";
        case MapAction::KnobNext:        return "knobNext";
        case MapAction::SelKnobUp:       return "selKnobUp";
        case MapAction::SelKnobDown:     return "selKnobDown";
        case MapAction::Shift:           return "shift";
    }
    return "button";
}

MapAction actionFromId (const juce::String& s)
{
    for (int i = 0; i <= (int) MapAction::Shift; ++i)
        if (s == actionId ((MapAction) i))
            return (MapAction) i;
    return MapAction::Button;
}

std::vector<MidiProfile> buildProfiles()
{
    std::vector<MidiProfile> list;

    {   // the real SP-303: notes 36-67 = A-1..D-8 (+ MIDI clock), set by the unit itself
        MidiProfile p;
        p.id = "sp303";
        p.name = "SP-303 original (note 36-67 = A-1..D-8)";
        p.passThrough = true;
        list.push_back (p);
    }

    // 4x4 pad controllers in their factory preset (pads 36-51, bottom left = 36):
    // top two rows = the eight UZ-303 pads, third row = BANK A-D, bottom row = functions
    auto fourByFour = [] (MidiProfile& p)
    {
        for (int i = 0; i < 4; ++i)
        {
            p.bindings.push_back (noteBtn (48 + i, padBtn (i)));
            p.bindings.push_back (noteBtn (44 + i, padBtn (4 + i)));
            p.bindings.push_back (noteBtn (40 + i, bankBtn (i)));
        }
        p.bindings.push_back (noteBtn (36, Btn::Hold));
        p.bindings.push_back (noteBtn (37, Btn::ExtSource));
        p.bindings.push_back (noteBtn (38, Btn::PatternSelect));
        p.bindings.push_back (noteBtn (39, Btn::Cancel));
        p.passUnmapped = true;   // other pad banks (52-67) reach the SP-303 note map
    };

    {
        MidiProfile p;
        p.id = "mpd26";
        p.name = "Akai MPD26";
        p.match = { "MPD26" };
        fourByFour (p);
        list.push_back (p);
    }

    {   // Akai MPC Studio MK2, "Public" port (MIDI chart: github.com/bcrowe306/MPC-Studio-Mk2-Midi-Sysex-Charts)
        MidiProfile p;
        p.id = "mpcstudio2";
        p.name = "Akai MPC Studio MK2";
        p.match = { "MPC Studio" };
        p.padRgb = true;

        // pads (any channel except 1; the buttons use channel 1 and share some note numbers)
        static const int padNotes[16] = { 37, 36, 42, 82, 40, 38, 46, 44, 48, 47, 45, 43, 49, 55, 51, 53 };
        auto pad = [&] (int mpcPad, Btn b)    // mpcPad 1..16 (1 = bottom left)
        {
            auto m = noteBtn (padNotes[mpcPad - 1], b, 0, 1);
            m.padLed = mpcPad - 1;
            p.bindings.push_back (m);
        };
        for (int i = 0; i < 4; ++i)
        {
            pad (13 + i, padBtn (i));       // top row    = UZ pads 1-4
            pad (9 + i, padBtn (4 + i));    // second row = UZ pads 5-8
        }
        pad (1, Btn::Hold);
        pad (2, Btn::ExtSource);
        pad (3, Btn::PatternSelect);
        pad (4, Btn::Cancel);
        pad (5, Btn::Loop);
        pad (6, Btn::Gate);
        pad (7, Btn::Reverse);
        pad (8, Btn::Mark);

        // buttons: note on/off on channel 1, LED = CC with the same number on channel 1
        auto button = [&] (int note, Btn b, int ledOn = 2)
        {
            auto m = noteBtn (note, b, 1);
            m.ledCc = note;
            m.ledOn = ledOn;
            p.bindings.push_back (m);
        };
        button (35, Btn::BankA, 3);
        button (36, Btn::BankB, 3);
        button (37, Btn::BankC, 3);
        button (38, Btn::BankD, 3);
        button (73, Btn::Rec);
        button (80, Btn::Resample);
        button (81, Btn::Cancel);
        button (82, Btn::PatternSelect);
        button (53, Btn::TapTempo);
        button (9, Btn::Del);
        button (12, Btn::Quantize);
        button (13, Btn::Length);
        button (14, Btn::TimeBpm);
        button (33, Btn::StartEndLevel);
        button (34, Btn::Mark);
        button (11, Btn::Hold);
        button (4, Btn::Remain);
        button (39, Btn::Gate);
        button (40, Btn::Loop);
        button (42, Btn::Reverse);
        button (79, Btn::Stereo);
        button (50, Btn::LongLofi);
        button (52, Btn::ExtSource);
        button (66, Btn::FxFilter);
        button (67, Btn::FxPitch);
        button (122, Btn::FxDelay);
        button (70, Btn::FxIsolator);
        button (71, Btn::FxVinyl);
        button (72, Btn::FxMfx);

        auto action = [&] (int note, MapAction a)
        {
            MidiBinding m;
            m.number = note;
            m.channel = 1;
            m.action = a;
            p.bindings.push_back (m);
        };
        action (68, MapAction::KnobPrev);     // <
        action (69, MapAction::KnobNext);     // >
        action (54, MapAction::SelKnobUp);    // +
        action (55, MapAction::SelKnobDown);  // -
        action (49, MapAction::Shift);

        auto jog = ccAct (100, MapAction::SelKnobRelative, -1, 1);   // 1 = +1, 127 = -1
        jog.rel = Relative::TwosComplement;
        p.bindings.push_back (jog);
        p.bindings.push_back (ccAct (33, MapAction::SelKnob, -1, 1)); // touch strip
        list.push_back (p);
    }

    {
        MidiProfile p;
        p.id = "pads4x4";
        p.name = "Pad kontroler 4x4 (note 36-51)";
        p.match = { "MPD", "MPC", "MASCHINE", "BEATSTEP", "NANOPAD", "ATOM", "LAUNCHPAD", "PADKONTROL", "QUNEO", "MPX" };
        fourByFour (p);
        list.push_back (p);
    }

    {   // 2x4 pads: MPK mini, LPD8, MiniLab, Oxygen, Keystation pads ... (bottom row 36-39)
        MidiProfile p;
        p.id = "pads2x4";
        p.name = "Pad kontroler 2x4 (note 36-43)";
        p.match = { "MPK", "LPD8", "MINILAB", "OXYGEN", "KEYSTATION", "LAUNCHKEY", "IMPACT", "NANOKEY", "MINILAB" };
        for (int i = 0; i < 4; ++i)
        {
            p.bindings.push_back (noteBtn (40 + i, padBtn (i)));
            p.bindings.push_back (noteBtn (36 + i, padBtn (4 + i)));
        }
        p.passUnmapped = true;
        list.push_back (p);
    }

    return list;
}
} // namespace

// ---------------------------------------------------------------------------------------------
juce::ValueTree MidiBinding::toTree() const
{
    juce::ValueTree t ("Binding");
    t.setProperty ("type", cc ? "cc" : "note", nullptr);
    t.setProperty ("ch", channel, nullptr);
    if (notChannel > 0) t.setProperty ("notCh", notChannel, nullptr);
    t.setProperty ("num", number, nullptr);
    t.setProperty ("action", actionId (action), nullptr);
    if (btn != Btn::Count) t.setProperty ("btn", btnId (btn), nullptr);
    if (knob >= 0) t.setProperty ("knob", knob, nullptr);
    t.setProperty ("rel", (int) rel, nullptr);
    return t;
}

MidiBinding MidiBinding::fromTree (const juce::ValueTree& t)
{
    MidiBinding m;
    m.cc = t["type"].toString() == "cc";
    m.channel = juce::jlimit (0, 16, (int) t["ch"]);
    m.notChannel = juce::jlimit (0, 16, (int) t.getProperty ("notCh", 0));
    m.number = juce::jlimit (0, 127, (int) t["num"]);
    m.action = actionFromId (t["action"].toString());
    m.btn = t.hasProperty ("btn") ? btnFromId (t["btn"].toString()) : Btn::Count;
    m.knob = t.hasProperty ("knob") ? juce::jlimit (0, kNumKnobs - 1, (int) t["knob"]) : -1;
    m.rel = (int) t.getProperty ("rel", 0) == 1 ? Relative::BinaryOffset : Relative::TwosComplement;
    return m;
}

// ---------------------------------------------------------------------------------------------
MidiMapper::MidiMapper (Device& d) : dev (d) {}

const std::vector<MidiProfile>& MidiMapper::profiles()
{
    static const std::vector<MidiProfile> list = buildProfiles();
    return list;
}

const MidiProfile* MidiMapper::findProfile (const juce::String& id)
{
    for (auto& p : profiles())
        if (p.id == id)
            return &p;
    return nullptr;
}

juce::String MidiMapper::autoProfileFor (const juce::String& port) const
{
    const auto name = port.toUpperCase();
    for (auto& p : profiles())          // order matters: specific models come first
        for (auto& m : p.match)
            if (name.contains (m.toUpperCase()))
                return p.id;
    return "sp303";
}

juce::String MidiMapper::getOverride (const juce::String& port) const
{
    const juce::ScopedLock sl (lock);
    auto it = overrides.find (port);
    return it != overrides.end() ? it->second : juce::String();
}

void MidiMapper::setOverride (const juce::String& port, const juce::String& id)
{
    const juce::ScopedLock sl (lock);
    if (id.isEmpty() || findProfile (id) == nullptr) overrides.erase (port);
    else overrides[port] = id;
    sentLed.erase (port);
}

juce::String MidiMapper::profileFor (const juce::String& port) const
{
    auto o = getOverride (port);
    return o.isNotEmpty() ? o : autoProfileFor (port);
}

const MidiBinding* MidiMapper::find (const std::vector<MidiBinding>& list, bool cc, int ch, int num) const
{
    for (auto& b : list)
        if (b.matches (cc, ch, num))
            return &b;
    return nullptr;
}

// ---------------------------------------------------------------------------------------------
bool MidiMapper::handle (const juce::String& port, const juce::MidiMessage& m)
{
    const bool isNote = m.isNoteOnOrOff();
    const bool isCc = m.isController();
    if (! isNote && ! isCc)
    {
        // aftertouch / pitch bend from a mapped controller must not reach the SP-303 note map
        if (m.isAftertouch() || m.isChannelPressure() || m.isPitchWheel())
            return ! findProfile (profileFor (port))->passThrough;
        return false;
    }

    const int ch = m.getChannel();
    const int num = isNote ? m.getNoteNumber() : m.getControllerNumber();
    const int value = isNote ? m.getVelocity() : m.getControllerValue();
    const bool noteOn = m.isNoteOn();   // velocity 0 counts as note off

    MidiBinding binding;
    bool found = false, swallow = false;
    {
        const juce::ScopedLock sl (lock);

        // ---- MIDI Learn ----
        if ((learnBtn != Btn::Count || learnKnob >= 0) && (noteOn || isCc))
        {
            if (learnKnob >= 0 && ! isCc)
                return true;   // a knob needs a knob / fader / encoder (CC)
            MidiBinding nb;
            nb.cc = isCc;
            nb.channel = ch;
            nb.number = num;
            juce::String what;
            if (learnKnob >= 0)
            {
                nb.action = MapAction::Knob;
                nb.knob = learnKnob;
                what = knobName (learnKnob);
            }
            else
            {
                nb.action = MapAction::Button;
                nb.btn = learnBtn;
                what = targetName (learnBtn);
            }
            auto& list = learned[port];
            list.erase (std::remove_if (list.begin(), list.end(),
                                        [&] (const MidiBinding& o) { return o.matches (isCc, ch, num); }),
                        list.end());
            list.push_back (nb);
            if (learnKnob >= 0)
            {
                watchPort = port;
                watchIndex = (int) list.size() - 1;
                watchLast = -1;
                watchRepeats = 0;
                watchUntil = juce::Time::getMillisecondCounterHiRes() + 8000.0;
            }
            learnBtn = Btn::Count;
            learnKnob = -1;
            const auto msg = what + "  <-  " + (isCc ? "CC " : "nota ") + juce::String (num)
                             + " (kanal " + juce::String (ch) + ", " + port + ")";
            if (onLearned) onLearned (msg);
            return true;
        }

        // ---- learned bindings first, then the profile ----
        auto lit = learned.find (port);
        if (lit != learned.end())
        {
            // a freshly learned knob: an encoder sends the same value again and again
            if (isCc && port == watchPort && watchIndex >= 0 && watchIndex < (int) lit->second.size()
                && juce::Time::getMillisecondCounterHiRes() < watchUntil)
            {
                auto& wb = lit->second[(size_t) watchIndex];
                if (wb.matches (true, ch, num) && wb.action == MapAction::Knob)
                {
                    watchRepeats = value == watchLast ? watchRepeats + 1 : 0;
                    watchLast = value;
                    if (watchRepeats >= 2)
                    {
                        wb.action = MapAction::KnobRelative;
                        wb.rel = (value >= 60 && value <= 68) ? Relative::BinaryOffset : Relative::TwosComplement;
                        watchIndex = -1;
                    }
                }
            }
            if (auto* b = find (lit->second, isCc, ch, num))
            {
                binding = *b;
                found = true;
            }
        }

        const auto* prof = findProfile (profileFor (port));
        if (! found && prof != nullptr)
        {
            if (auto* b = find (prof->bindings, isCc, ch, num))
            {
                binding = *b;
                found = true;
            }
            else if (! prof->passThrough && ! (prof->passUnmapped && isNote))
            {
                swallow = true;
            }
        }
    }

    if (! found)
        return swallow;

    apply (binding, isCc, value, noteOn, value);
    juce::ignoreUnused (port);
    return true;
}

void MidiMapper::apply (const MidiBinding& b, bool cc, int value, bool noteOn, int vel)
{
    // a CC used as a button: >= 64 down, < 64 up
    bool down = noteOn;
    if (cc) down = value >= 64;

    switch (b.action)
    {
        case MapAction::Button:
        {
            if (b.btn == Btn::Count) return;
            if (cc)
            {
                const auto key = juce::String (b.channel) + "/" + juce::String (b.number) + "/" + btnId (b.btn);
                const juce::ScopedLock sl (lock);
                const bool was = ccDown.count (key) > 0;
                if (was == down) return;
                if (down) ccDown.insert (key); else ccDown.erase (key);
            }
            if (down)
                dev.press (b.btn, velocity.load() && ! cc ? (float) vel / 127.0f : 1.0f);
            else
                dev.release (b.btn);
            return;
        }
        case MapAction::Knob:
            if (b.knob >= 0) dev.setKnob (b.knob, (float) value / 127.0f);
            return;
        case MapAction::KnobRelative:
        case MapAction::SelKnobRelative:
        {
            int steps = 0;
            if (b.rel == Relative::BinaryOffset) steps = value - 64;
            else steps = value < 64 ? value : value - 128;
            int knob = b.knob;
            bool fine = false;
            {
                const juce::ScopedLock sl (lock);
                if (b.action == MapAction::SelKnobRelative) knob = selKnob;
                fine = shift;
            }
            nudgeKnob (knob, steps * (fine ? 0.25 : 1.0));
            return;
        }
        case MapAction::SelKnob:
        {
            int knob;
            { const juce::ScopedLock sl (lock); knob = selKnob; }
            dev.setKnob (knob, (float) value / 127.0f);
            return;
        }
        case MapAction::KnobPrev:
        case MapAction::KnobNext:
        {
            if (! down) return;
            int k;
            { const juce::ScopedLock sl (lock); k = selKnob; }
            // VOLUME, CTRL 1-3
            k = (k + (b.action == MapAction::KnobNext ? 1 : 3)) % 4;
            chooseKnob (k);
            return;
        }
        case MapAction::SelKnobUp:
        case MapAction::SelKnobDown:
        {
            if (! down) return;
            int k;
            { const juce::ScopedLock sl (lock); k = selKnob; }
            nudgeKnob (k, b.action == MapAction::SelKnobUp ? 2.0 : -2.0);
            return;
        }
        case MapAction::Shift:
        {
            const juce::ScopedLock sl (lock);
            shift = down;
            return;
        }
    }
}

void MidiMapper::nudgeKnob (int knob, double steps)
{
    if (knob < 0 || knob >= kNumKnobs || std::abs (steps) < 1.0e-9) return;
    const float v = juce::jlimit (0.0f, 1.0f, dev.getKnob (knob) + (float) (steps / 127.0));
    dev.setKnob (knob, v);
}

void MidiMapper::chooseKnob (int k)
{
    {
        const juce::ScopedLock sl (lock);
        selKnob = k;
    }
    static const char* names[] = { "UoL", "c1", "c2", "c3", "nic" };
    dev.flashText (names[juce::jlimit (0, 4, k)], 0.8);
}

// ---------------------------------------------------------------------------------------------
void MidiMapper::startLearnButton (Btn b)
{
    const juce::ScopedLock sl (lock);
    learnBtn = b;
    learnKnob = -1;
}

void MidiMapper::startLearnKnob (int k)
{
    const juce::ScopedLock sl (lock);
    learnKnob = k;
    learnBtn = Btn::Count;
}

void MidiMapper::stopLearn()
{
    const juce::ScopedLock sl (lock);
    learnBtn = Btn::Count;
    learnKnob = -1;
}

bool MidiMapper::isLearning() const
{
    const juce::ScopedLock sl (lock);
    return learnBtn != Btn::Count || learnKnob >= 0;
}

juce::String MidiMapper::learnTargetName() const
{
    const juce::ScopedLock sl (lock);
    if (learnKnob >= 0) return knobName (learnKnob);
    if (learnBtn != Btn::Count) return targetName (learnBtn);
    return {};
}

int MidiMapper::learnedCount (const juce::String& port) const
{
    const juce::ScopedLock sl (lock);
    auto it = learned.find (port);
    return it != learned.end() ? (int) it->second.size() : 0;
}

void MidiMapper::clearLearned (const juce::String& port)
{
    const juce::ScopedLock sl (lock);
    learned.erase (port);
    watchIndex = -1;
}

juce::String MidiMapper::targetName (Btn b)
{
    static const char* names[] = {
        "FILTER+DRIVE", "PITCH", "DELAY", "MFX", "VINYL SIM", "ISOLATOR", "START/END/LEVEL", "TIME/BPM",
        "PATTERN SELECT", "LENGTH", "QUANTIZE", "TAP TEMPO",
        "CANCEL", "REMAIN", "LONG/LO-FI", "STEREO", "GATE", "LOOP", "REVERSE",
        "DEL", "REC", "RESAMPLE", "MARK", "BANK A", "BANK B", "BANK C", "BANK D",
        "PAD 1", "PAD 2", "PAD 3", "PAD 4", "PAD 5", "PAD 6", "PAD 7", "PAD 8", "HOLD", "EXT SOURCE"
    };
    static_assert (sizeof (names) / sizeof (names[0]) == (size_t) kNumBtns, "button names");
    if (b == Btn::Count) return {};
    return names[(int) b];
}

juce::String MidiMapper::knobName (int k)
{
    static const char* names[] = { "VOLUME", "CTRL 1", "CTRL 2", "CTRL 3", "MIC LEVEL" };
    return k >= 0 && k < kNumKnobs ? names[k] : "";
}

// ---------------------------------------------------------------------------------------------
juce::ValueTree MidiMapper::toTree() const
{
    const juce::ScopedLock sl (lock);
    juce::ValueTree t ("MIDIMAP");
    t.setProperty ("velocity", velocity.load(), nullptr);
    std::set<juce::String> ports;
    for (auto& o : overrides) ports.insert (o.first);
    for (auto& l : learned) ports.insert (l.first);
    for (auto& port : ports)
    {
        juce::ValueTree p ("Port");
        p.setProperty ("name", port, nullptr);
        auto o = overrides.find (port);
        if (o != overrides.end()) p.setProperty ("profile", o->second, nullptr);
        auto l = learned.find (port);
        if (l != learned.end())
            for (auto& b : l->second)
                p.appendChild (b.toTree(), nullptr);
        t.appendChild (p, nullptr);
    }
    return t;
}

void MidiMapper::fromTree (const juce::ValueTree& t)
{
    const juce::ScopedLock sl (lock);
    overrides.clear();
    learned.clear();
    sentLed.clear();
    if (! t.isValid()) return;
    velocity.store ((bool) t.getProperty ("velocity", true));
    for (auto p : t)
    {
        if (! p.hasType ("Port")) continue;
        const auto port = p["name"].toString();
        if (port.isEmpty()) continue;
        const auto prof = p["profile"].toString();
        if (prof.isNotEmpty() && findProfile (prof) != nullptr) overrides[port] = prof;
        for (auto b : p)
            if (b.hasType ("Binding"))
                learned[port].push_back (MidiBinding::fromTree (b));
    }
}

// ---------------------------------------------------------------------------------------------
bool MidiMapper::hasFeedback (const juce::String& port) const
{
    const auto* prof = findProfile (profileFor (port));
    if (prof == nullptr) return false;
    if (prof->padRgb) return true;
    for (auto& b : prof->bindings)
        if (b.ledCc >= 0) return true;
    return false;
}

void MidiMapper::collectFeedback (const juce::String& port, std::vector<juce::MidiMessage>& out, bool force, bool allOff)
{
    const auto* prof = findProfile (profileFor (port));
    if (prof == nullptr) return;

    const auto now = juce::Time::getMillisecondCounter();
    const bool powered = dev.isPowered() && ! allOff;
    const juce::ScopedLock sl (lock);
    auto& sent = sentLed[port];
    if (force) sent.clear();

    auto send = [&] (int key, int value, std::function<void()> make)
    {
        auto it = sent.find (key);
        if (it != sent.end() && it->second == value) return;
        sent[key] = value;
        make();
    };

    for (auto& b : prof->bindings)
    {
        if (b.btn == Btn::Count) continue;
        const bool lit = powered && ledLit (dev.getLed (b.btn), now);

        if (b.ledCc >= 0)
        {
            const int v = lit ? b.ledOn : 0;
            send (b.ledCc, v, [&] { out.push_back (juce::MidiMessage::controllerEvent (1, b.ledCc, v)); });
        }
        if (prof->padRgb && b.padLed >= 0)
        {
            const bool isPad = b.btn >= Btn::Pad1 && b.btn <= Btn::Pad8;
            int r, g, bl;
            if (! powered)        { r = 0; g = 0; bl = 0; }
            else if (isPad)       { r = lit ? 127 : 10; g = lit ? 40 : 3; bl = 0; }    // warm red/orange
            else                  { r = 0; g = lit ? 50 : 3; bl = lit ? 127 : 12; }    // functions: blue
            const int value = (r << 16) | (g << 8) | bl;
            const int pad = b.padLed;
            send (1000 + pad, value, [&]
            {
                const juce::uint8 data[] = { 0x47, 0x47, 0x4A, 0x65, 0x00, 0x04,
                                             (juce::uint8) pad, (juce::uint8) r, (juce::uint8) g, (juce::uint8) bl };
                out.push_back (juce::MidiMessage::createSysExMessage (data, (int) sizeof (data)));
            });
        }
    }
}
} // namespace uz
