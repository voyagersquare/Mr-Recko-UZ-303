#include "Device.h"

#include <algorithm>
#include <cmath>

#include <juce_audio_formats/juce_audio_formats.h>

#include "FactoryContent.h"

namespace uz
{

// =========================================================================
// ids
// =========================================================================
static const char* kBtnIds[kNumBtns] = {
    "fx_filter", "fx_pitch", "fx_delay", "fx_mfx", "fx_vinyl", "fx_isolator", "start_end_level", "time_bpm",
    "pattern_select", "length", "quantize", "tap_tempo",
    "cancel", "remain", "long_lofi", "stereo", "gate", "loop", "reverse",
    "del", "rec", "resample", "mark", "bank_a", "bank_b", "bank_c", "bank_d",
    "pad1", "pad2", "pad3", "pad4", "pad5", "pad6", "pad7", "pad8", "hold", "ext_source",
};

const char* btnId (Btn b) { return kBtnIds[(int) b]; }

Btn btnFromId (const juce::String& id)
{
    for (int i = 0; i < kNumBtns; ++i)
        if (id == kBtnIds[i]) return (Btn) i;
    return Btn::Count;
}

static bool isPadBtn (Btn b) { return (int) b >= (int) Btn::Pad1 && (int) b <= (int) Btn::Pad8; }
static int padIndex (Btn b) { return (int) b - (int) Btn::Pad1; }
static bool isFxBtn (Btn b) { return (int) b >= (int) Btn::FxFilter && (int) b <= (int) Btn::FxIsolator; }
static bool isBankBtn (Btn b) { return (int) b >= (int) Btn::BankA && (int) b <= (int) Btn::BankD; }

static FxType fxForButton (Btn b, int mfx)
{
    switch (b)
    {
        case Btn::FxFilter: return FxType::FilterDrive;
        case Btn::FxPitch: return FxType::Pitch;
        case Btn::FxDelay: return FxType::Delay;
        case Btn::FxVinyl: return FxType::VinylSim;
        case Btn::FxIsolator: return FxType::Isolator;
        case Btn::FxMfx: return mfxToType (mfx);
        default: return FxType::None;
    }
}

static Btn buttonForFx (FxType t)
{
    switch (t)
    {
        case FxType::FilterDrive: return Btn::FxFilter;
        case FxType::Pitch: return Btn::FxPitch;
        case FxType::Delay: return Btn::FxDelay;
        case FxType::VinylSim: return Btn::FxVinyl;
        case FxType::Isolator: return Btn::FxIsolator;
        case FxType::None: return Btn::Count;
        default: return Btn::FxMfx;
    }
}

// =========================================================================
// SampleSlot
// =========================================================================
double SampleSlot::costUnits() const
{
    if (! used) return 0.0;
    // lo-fi additionally uses a lower bit depth on the hardware
    return (double) frames() * channels * (grade == 2 ? 0.65 : 1.0);
}

void SampleSlot::clear()
{
    *this = SampleSlot();
}

// =========================================================================
// construction
// =========================================================================
Device::Device()
{
    for (auto& k : knobs) k.store (0.5f);
    knobs[KVolume].store (0.75f);
    knobs[KMicLevel].store (1.0f);
    for (int i = 0; i < kNumKnobs; ++i) knobVal[i] = knobs[(size_t) i].load();
    for (auto& h : held) h.store (false);
    for (auto& l : leds) l.store (0);
    cardFolder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                     .getChildFile ("Mr Recko UZ-303").getChildFile ("SmartMedia");
    loadFactoryContent();
    readCard();
    setDisplay ("303");
    publish();
}

Device::~Device() = default;

void Device::prepare (double sampleRate, int)
{
    const juce::ScopedLock sl (lock);
    sr = sampleRate;
    fxProc.prepare (sr);
    updateEffect();
}

void Device::loadFactoryContent()
{
    const juce::ScopedLock sl (lock);
    for (int i = 0; i < 16; ++i) slots[(size_t) i].clear();
    for (int i = 0; i < 16; ++i) patterns[(size_t) i] = Pattern();
    factory::build (slots, patterns, patternBpm);
}

// =========================================================================
// memory
// =========================================================================
double Device::memoryCapacity (bool card) const
{
    // internal: 31 s standard mono, card (64 MB SmartMedia): 33 min
    return card ? 33.0 * 60.0 * 44100.0 : 31.0 * 44100.0;
}

double Device::memoryUsed (bool card) const
{
    double u = 0;
    for (int i = 0; i < kNumSlots; ++i)
        if (isCard (i) == card) u += slots[(size_t) i].costUnits();
    return u;
}

SampleSlot* Device::currentSample()
{
    if (currentIsExt || currentSlot < 0) return nullptr;
    auto& s = slots[(size_t) currentSlot];
    return s.used ? &s : nullptr;
}

// =========================================================================
// display helpers
// =========================================================================
void Device::setDisplay (const juce::String& t) { dispText = t; }

void Device::showTemp (const juce::String& txt, double seconds, bool dots)
{
    tempText = txt;
    tempUntil = clock + (int64_t) (seconds * sr);
    tempDots = dots;
}

void Device::showNumber (int n) { showTemp (juce::String (n).paddedLeft (' ', 3)); }

static juce::String bpmText (double bpm)
{
    if (bpm <= 0) return "---";
    return juce::String ((int) std::lround (bpm)).paddedLeft (' ', 3);
}

static const char* quantizeText (int q)
{
    static const char* t[] = { "oFF", "  4", "  8", "8-3", " 16" };
    return t[std::clamp (q, 0, 4)];
}

juce::String Device::idleText()
{
    auto* s = currentSample();
    switch (mode)
    {
        case Mode::RecStandby:
        case Mode::RecArmed: return timeBpmOn ? bpmText (recPresetBpm) : (recPresetBpm > 0 ? bpmText (recPresetBpm) : juce::String ("---"));
        case Mode::Recording:
        case Mode::Resampling: return "rEC";
        case Mode::AutoReady: return "rdY";
        case Mode::AutoLevel: return "-" + juce::String (autoLevel) + "-";
        case Mode::ResampleSource:
        case Mode::ResampleDest:
        case Mode::ResampleArmed: return "LEV";
        case Mode::DelSelect:
        case Mode::DelConfirm: return "dEL";
        case Mode::DelAllSelect:
        case Mode::DelAllConfirm: return "dAL";
        case Mode::ChgSelect1:
        case Mode::ChgSelect2:
        case Mode::ChgConfirm: return "CHG";
        case Mode::TruncConfirm: return "trC";
        case Mode::FormatSelect:
        case Mode::FormatConfirm: return "FMt";
        case Mode::SaveSelect:
        case Mode::SaveConfirm: return patternSelect ? "P.SV" : "S.SV";
        case Mode::LoadSelect:
        case Mode::LoadConfirm: return patternSelect ? "P.Ld" : "S.Ld";
        case Mode::PowerOnInit: return "ini";
        case Mode::MidiSyncSet:
        {
            static const char* t[] = { "Aut", "tMp", "oFF" };
            return t[midiSync];
        }
        case Mode::PatRecStandby:
        case Mode::PatRecArmed:
            if (lengthOn) return juce::String (recWork.bars).paddedLeft (' ', 3);
            if (quantizeOn) return quantizeText (recWork.quantize);
            if (startEndLevelOn) return juce::String ((int) std::lround (metroLevel * 127)).paddedLeft (' ', 3);
            if (timeBpmOn) return tempoSynced ? juce::String ("---") : bpmText (currentTempo());
            return "Ptn";   // [PATTERN SELECT] stays lit: "Ptn" until an edit button is pressed
        case Mode::PatCountIn:
        {
            // manual p.45: countdown "-4, -3, -2, -1", one count per beat
            const int count = 4 - std::clamp ((int) (seqTick / kPPQ), 0, 3);
            return " -" + juce::String (count);
        }
        case Mode::PatRecording:
        {
            if (erasing) return "ErS";
            if (lengthOn) return juce::String (recWork.bars).paddedLeft (' ', 3);
            if (quantizeOn) return quantizeText (recWork.quantize);
            if (startEndLevelOn) return juce::String ((int) std::lround (metroLevel * 127)).paddedLeft (' ', 3);
            if (timeBpmOn) return tempoSynced ? juce::String ("---") : bpmText (currentTempo());
            int t = (int) seqTick;
            int bar = t / (4 * kPPQ) + 1;
            int beat = (t / kPPQ) % 4 + 1;
            return juce::String (bar).paddedLeft (' ', 2) + "." + juce::String (beat);
        }
        case Mode::Busy:
        case Mode::Normal:
        default: break;
    }
    if (patternSelect)
    {
        // manual p.43: "---" while the pattern tempo follows a MIDI sequencer
        if (timeBpmOn) return tempoSynced ? juce::String ("---") : bpmText (currentTempo());
        return "Ptn";
    }
    if (startEndLevelOn)
    {
        if (currentIsExt) return juce::String ((int) std::lround (extLevel * 127)).paddedLeft (' ', 3);
        if (s) return juce::String (s->level).paddedLeft (' ', 3);
    }
    if (timeBpmOn && s)
    {
        if (s->timeMode == 2) return "Ptn";
        if (s->timeMode == 1) return bpmText (s->timeBpm);
        return bpmText (s->bpm);
    }
    if (markState != 0) return "---";
    if (s) return bpmText (s->bpm);
    if (currentIsExt) return "---";
    return "---";
}

DisplaySnapshot Device::getDisplay() const
{
    DisplaySnapshot d;
    uint32_t p = dispPacked.load();
    uint8_t f = dispFlags.load();
    for (int i = 0; i < 3; ++i)
    {
        d.text[i] = (char) ((p >> (i * 8)) & 0x7f);
        d.dot[i] = (f >> i) & 1;
    }
    d.dotsBlink = (f >> 3) & 1;
    d.textBlink = (f >> 4) & 1;
    return d;
}

// =========================================================================
// panel input
// =========================================================================
void Device::press (Btn b, float velocity)
{
    if (b == Btn::Count) return;
    const juce::ScopedLock sl (lock);
    held[(size_t) b].store (true);
    heldInt[(int) b] = true;
    pressVelocity = juce::jlimit (0.05f, 1.0f, velocity);   // pads hit from a MIDI controller
    if (powered.load() && ! booting)
        doPress (b);
    pressVelocity = 1.0f;
    publish();
}

void Device::flashText (const juce::String& text, double seconds)
{
    const juce::ScopedLock sl (lock);
    if (! powered.load() || booting) return;
    showTemp (text, seconds);
    publish();
}

void Device::release (Btn b)
{
    if (b == Btn::Count) return;
    const juce::ScopedLock sl (lock);
    held[(size_t) b].store (false);
    heldInt[(int) b] = false;
    if (powered.load() && ! booting)
        doRelease (b);
    publish();
}

void Device::setKnob (int k, float v)
{
    const juce::ScopedLock sl (lock);
    v = juce::jlimit (0.0f, 1.0f, v);
    float old = knobVal[k];
    knobVal[k] = v;
    knobs[(size_t) k].store (v);
    if (powered.load() && ! booting)
        knobMoved (k, v, old);
    publish();
}

int Device::getPlayingPattern() { const juce::ScopedLock sl (lock); return playingPattern; }
double Device::getPatternTempo() { const juce::ScopedLock sl (lock); return patternBpm; }
double Device::getSequencerTick() { const juce::ScopedLock sl (lock); return seqTick; }
int Device::getMidiSyncMode() { const juce::ScopedLock sl (lock); return midiSync; }
juce::Range<int64_t> Device::getSamplePoints (int slot)
{
    const juce::ScopedLock sl (lock);
    auto& s = slots[(size_t) slot];
    return { s.start, s.end };
}

void Device::togglePower()
{
    const juce::ScopedLock sl (lock);
    if (powered.load())
    {
        powered.store (false);
        stopAllVoices();
        stopPattern();
        mode = Mode::Normal;
        extOn = false;
    }
    else
    {
        powered.store (true);
        powerOnSequence();
    }
    publish();
}

void Device::powerOnSequence()
{
    resetTransientModes();
    patternSelect = false;
    sampleBank = patternBank = 0;
    fxEnabled = false;
    fxAll = false;
    for (auto& s : slots) s.fx = false;
    extFx = false;
    booting = true;
    bootUntil = clock + (int64_t) (1.6 * sr);
    setDisplay ("303");

    auto h = [this] (Btn b) { return heldInt[(int) b]; };
    if (h (Btn::Cancel) && h (Btn::Del) && h (Btn::Remain))
    {
        mode = Mode::PowerOnInit;
        return;
    }
    if (h (Btn::Cancel)) protect = false;
    else if (h (Btn::Remain)) protect = true;
    if (h (Btn::TimeBpm)) { mode = Mode::MidiSyncSet; timeBpmOn = true; return; }
    if (h (Btn::ExtSource) && h (Btn::Hold)) { midiChannel = 10; rhythmMap = true; return; }
    if (h (Btn::ExtSource)) { midiChannel = 1; midiSync = 0; rhythmMap = false; return; }
    for (int i = 0; i < 8; ++i)
        if (h ((Btn) ((int) Btn::Pad1 + i)))
            midiChannel = h (Btn::Hold) ? 9 + i : 1 + i;
}

void Device::resetTransientModes()
{
    mode = Mode::Normal;
    startEndLevelOn = timeBpmOn = lengthOn = quantizeOn = false;
    markState = 0;
    erasing = false;
    resampleMode = false;
    mfxHeld = false;
    selSlotA = selSlotB = selBank = selArea = -1;
    recSlot = -1;
}

// -------------------------------------------------------------------------
void Device::doPress (Btn b)
{
    if (mode == Mode::Busy) return;

    if (mode == Mode::PowerOnInit)
    {
        if (b == Btn::Rec)
        {
            startBusy (2.0, [this] {
                for (int i = 0; i < 16; ++i) { slots[(size_t) i].clear(); patterns[(size_t) i] = Pattern(); }
                protect = false;
            });
        }
        return;
    }
    if (mode == Mode::MidiSyncSet)
    {
        if (b == Btn::TimeBpm) { mode = Mode::Normal; timeBpmOn = false; }
        return;
    }

    if (isPadBtn (b)) { padPress (padIndex (b)); return; }
    if (isBankBtn (b)) { bankPress ((int) b - (int) Btn::BankA); return; }
    if (isFxBtn (b)) { effectButton (b); return; }

    const bool patMode = mode == Mode::PatRecStandby || mode == Mode::PatRecArmed
                         || mode == Mode::PatCountIn || mode == Mode::PatRecording;
    const bool recMode = mode == Mode::RecStandby || mode == Mode::RecArmed;
    const bool resMode = mode == Mode::ResampleSource || mode == Mode::ResampleDest || mode == Mode::ResampleArmed;

    switch (b)
    {
        case Btn::Cancel:
        {
            if (mode == Mode::Normal)
            {
                if (markState != 0) { markState = 0; break; }
                if (playingPattern >= 0) stopPattern();
                startEndLevelOn = timeBpmOn = false;
                tempUntil = 0;
            }
            else if (mode == Mode::Recording || mode == Mode::Resampling)
            {
                recFrames = 0;
                stopAllVoices();
                resetTransientModes();
                fxEnabled = false;
            }
            else if (mode == Mode::PatCountIn || mode == Mode::PatRecording)
            {
                // abandon the take
                stopPattern();
                resetTransientModes();
            }
            else
            {
                if (patMode) stopPattern();
                resetTransientModes();
            }
            break;
        }

        case Btn::Remain:
        {
            if (heldInt[(int) Btn::Cancel] && mode == Mode::Normal)
            {
                mode = Mode::FormatSelect;
                break;
            }
            if (mode == Mode::Normal && ! patternSelect)
            {
                bool card = isCard (slotOf (sampleBank, 0));
                double rem = std::max (0.0, memoryCapacity (card) - memoryUsed (card)) / 44100.0;
                int mins = (int) (rem / 60.0);
                int secs = (int) rem % 60;
                juce::String t;
                if (mins >= 100) t = juce::String (mins).paddedLeft (' ', 3);
                else if (mins >= 10) t = juce::String (mins) + "." + juce::String (secs / 10);
                else t = juce::String (mins) + "." + juce::String (secs).paddedLeft ('0', 2);
                showTemp (t, 2.0);
            }
            break;
        }

        case Btn::Rec:
        {
            if (protect && (mode == Mode::Normal)) { showTemp ("Prt"); break; }
            if (heldInt[(int) Btn::Cancel] && mode == Mode::Normal && ! patternSelect)
            {
                mode = Mode::AutoLevel;
                break;
            }
            if (heldInt[(int) Btn::Del] && mode == Mode::DelSelect)
            {
                mode = Mode::ChgSelect1;
                selSlotA = selSlotB = -1;
                break;
            }
            switch (mode)
            {
                case Mode::Normal:
                    if (patternSelect)
                    {
                        stopPattern();
                        mode = Mode::PatRecStandby;
                        recPattern = -1;
                        recWork = Pattern();
                        seqTick = 0;
                        countInTicks = 0;
                    }
                    else
                    {
                        mode = Mode::RecStandby;
                        recSlot = -1;
                        recGrade = 0;
                        recStereo = false;
                        recPresetBpm = 0;
                        fxEnabled = false;
                    }
                    break;
                case Mode::AutoLevel: mode = Mode::Normal; break;
                case Mode::RecArmed:
                    if (autoLevel > 0) mode = Mode::AutoReady;
                    else startSampling (false);
                    break;
                case Mode::Recording: finishSampling (false); break;
                case Mode::AutoReady: mode = Mode::RecArmed; break;
                case Mode::ResampleSource:
                    if (resampleSource >= 0) { mode = Mode::ResampleDest; recSlot = -1; recGrade = 0; recStereo = false; }
                    break;
                case Mode::ResampleDest:
                    if (recSlot >= 0) mode = Mode::ResampleArmed;
                    break;
                case Mode::Resampling: finishSampling (false); break;
                case Mode::ChgConfirm:
                    startBusy (1.2, [this] {
                        const auto a = (size_t) selSlotA, bb = (size_t) selSlotB;
                        if (patternSelect)
                        {
                            std::swap (patterns[a], patterns[bb]);
                            writeCardSlot (-1);
                            return;
                        }
                        bool fits = true;
                        for (int card = 0; card < 2; ++card)
                        {
                            double delta = 0;
                            if (isCard (selSlotA) == (bool) card) delta += slots[bb].costUnits() - slots[a].costUnits();
                            if (isCard (selSlotB) == (bool) card) delta += slots[a].costUnits() - slots[bb].costUnits();
                            if (delta > 0 && memoryUsed (card) + delta > memoryCapacity (card)) fits = false;
                        }
                        if (! fits) { showTemp ("FuL", 2.0); return; }
                        stopSlot (selSlotA);
                        stopSlot (selSlotB);
                        std::swap (slots[a], slots[bb]);
                        writeCardSlot (selSlotA);
                        writeCardSlot (selSlotB);
                    });
                    break;
                case Mode::SaveConfirm:
                {
                    int area = selArea;
                    bool pat = patternSelect;
                    startBusy (1.5, [this, area, pat] { saveBackupSet (pat, area); });
                    break;
                }
                case Mode::LoadConfirm:
                {
                    int area = selArea;
                    bool pat = patternSelect;
                    startBusy (1.5, [this, area, pat] { loadBackupSet (pat, area); });
                    break;
                }
                case Mode::PatRecArmed:
                    tempUntil = 0;   // the countdown must be visible at once
                    mode = Mode::PatCountIn;
                    countInTicks = 4 * kPPQ;
                    seqTick = 0;
                    seqIndex = 0;
                    seqPass = 0;
                    lengthOn = quantizeOn = false;
                    break;
                case Mode::PatCountIn: stopPattern(); resetTransientModes(); break;
                case Mode::PatRecording: finishPatternRecording(); break;
                default: break;
            }
            break;
        }

        case Btn::Del:
        {
            if (protect && mode == Mode::Normal) { showTemp ("Prt"); break; }
            if (heldInt[(int) Btn::Cancel] && mode == Mode::Normal)
            {
                mode = Mode::DelAllSelect;
                selBank = -1;
                break;
            }
            switch (mode)
            {
                case Mode::Normal:
                {
                    bool any = false;
                    for (int i = 0; i < kNumSlots; ++i)
                        any |= patternSelect ? patterns[(size_t) i].used : slots[(size_t) i].used;
                    if (! any) { showTemp ("EMP", 2.0); break; }
                    mode = Mode::DelSelect;
                    selSlotA = -1;
                    break;
                }
                case Mode::DelSelect: mode = Mode::Normal; break;
                case Mode::DelConfirm:
                {
                    int s = selSlotA;
                    bool pat = patternSelect;
                    startBusy (pat ? 0.6 : 1.2, [this, s, pat] {
                        if (pat) { patterns[(size_t) s] = Pattern(); writeCardSlot (-1); }
                        else { stopSlot (s); slots[(size_t) s].clear(); writeCardSlot (s); }
                    });
                    break;
                }
                case Mode::DelAllConfirm:
                {
                    int bank = selBank;
                    bool pat = patternSelect;
                    startBusy (2.0, [this, bank, pat] {
                        int first = bank < 2 ? 0 : 16;
                        for (int i = first; i < first + 16; ++i)
                        {
                            if (pat) patterns[(size_t) i] = Pattern();
                            else { stopSlot (i); slots[(size_t) i].clear(); }
                            if (! pat && i >= 16) writeCardSlot (i);
                        }
                        if (pat) writeCardSlot (-1);
                    });
                    break;
                }
                case Mode::TruncConfirm:
                {
                    int s = currentSlot;
                    startBusy (1.2, [this, s] {
                        auto& sl = slots[(size_t) s];
                        if (! sl.used) return;
                        stopSlot (s);
                        for (int c = 0; c < sl.channels; ++c)
                        {
                            std::vector<float> nd (sl.data[c].begin() + sl.start, sl.data[c].begin() + sl.end);
                            sl.data[c].swap (nd);
                        }
                        sl.start = 0;
                        sl.end = sl.frames();
                        sl.mark = false;
                        writeCardSlot (s);
                    });
                    break;
                }
                case Mode::FormatConfirm:
                    startBusy (2.5, [this] {
                        for (int i = 16; i < 32; ++i) { stopSlot (i); slots[(size_t) i].clear(); patterns[(size_t) i] = Pattern(); }
                        auto dir = cardDir();
                        dir.deleteRecursively();
                        dir.createDirectory();
                    });
                    break;
                case Mode::PatRecording:
                    erasing = ! erasing;
                    erasingTarget = -1;
                    break;
                default: break;
            }
            break;
        }

        case Btn::Mark:
        {
            if (mode == Mode::DelSelect)
            {
                if (auto* s = currentSample(); s && s->mark) mode = Mode::TruncConfirm;
                break;
            }
            if (mode != Mode::Normal || patternSelect) break;
            auto* s = currentSample();
            if (! s) break;
            if (markState == 0)
            {
                if (slotPlaying (currentSlot))
                {
                    if (s->mark)
                    {
                        s->mark = false;
                        s->start = 0;
                        s->end = s->frames();
                        computeBpmFromLength (*s);
                        writeCardSlot (currentSlot);
                    }
                    else
                    {
                        markStart = (int64_t) heardPosition (currentSlot);
                        markState = 1;
                        markBpmSet = false;
                    }
                }
            }
            else
            {
                const int64_t pos = (int64_t) heardPosition (currentSlot);
                // markState 2 = MARK + pad: only the End Point (the start stays where playback begins)
                applyMarks (*s, markState == 1 ? markStart : -1, pos);
                markState = 0;
                writeCardSlot (currentSlot);
            }
            break;
        }

        case Btn::StartEndLevel:
        {
            tempUntil = 0;
            if (resMode || mode == Mode::Recording || mode == Mode::AutoReady) break;
            startEndLevelOn = ! startEndLevelOn;
            if (startEndLevelOn)
            {
                timeBpmOn = lengthOn = quantizeOn = false;
                for (int k = 0; k < kNumKnobs; ++k) { editKnobRef[k] = knobVal[k]; editKnobMoved[k] = false; }
                if (auto* s = currentSample()) { editStart = s->start; editEnd = s->end; }
            }
            else if (auto* s = currentSample())
                writeCardSlot (currentSlot), (void) s;
            break;
        }

        case Btn::TimeBpm:
        {
            tempUntil = 0;
            if (resMode || mode == Mode::Recording) break;
            timeBpmOn = ! timeBpmOn;
            if (timeBpmOn)
            {
                startEndLevelOn = lengthOn = quantizeOn = false;
                for (int k = 0; k < kNumKnobs; ++k) { editKnobRef[k] = knobVal[k]; editKnobMoved[k] = false; }
                if (auto* s = currentSample()) editBpm = s->bpm;
            }
            else if (currentSample())
                writeCardSlot (currentSlot);
            break;
        }

        case Btn::Length:
            if (patMode) tempUntil = 0;
            if (patMode) { lengthOn = ! lengthOn; if (lengthOn) quantizeOn = startEndLevelOn = timeBpmOn = false; }
            break;

        case Btn::Quantize:
            if (patMode) tempUntil = 0;
            if (patMode) { quantizeOn = ! quantizeOn; if (quantizeOn) lengthOn = startEndLevelOn = timeBpmOn = false; }
            break;

        case Btn::TapTempo:
        {
            // effect grab is handled by the effect buttons while TAP is held
            int64_t now = clock;
            if (tapCount > 0 && now - tapTimes[(tapCount - 1) % 4] > (int64_t) (2.0 * sr)) tapCount = 0;
            tapTimes[tapCount % 4] = now;
            ++tapCount;
            if (tapCount >= 4)
            {
                int64_t first = tapTimes[(tapCount - 4) % 4], last = tapTimes[(tapCount - 1) % 4];
                double interval = (double) (last - first) / 3.0 / sr;
                double bpm = juce::jlimit (40.0, 200.0, 60.0 / std::max (0.05, interval));
                bpm = std::round (bpm);
                if ((patternSelect || patMode) && tempoSynced) { showTemp ("---", 1.5); break; }
                if (patternSelect || patMode) patternBpm = bpm;
                else if (recMode) recPresetBpm = bpm;
                else if (auto* s = currentSample())
                {
                    s->bpm = bpm;
                    if (markState != 0) markBpmSet = true;   // manual p.39: End Point snaps to the beat
                }
                else patternBpm = bpm;
                showTemp (bpmText (bpm), 1.5);
            }
            break;
        }

        case Btn::LongLofi:
            if (recMode || mode == Mode::ResampleDest || mode == Mode::ResampleArmed)
                recGrade = (recGrade + 1) % 3;
            break;

        case Btn::Stereo:
            if (recMode || mode == Mode::ResampleDest || mode == Mode::ResampleArmed) recStereo = ! recStereo;
            else if (currentIsExt) extStereo = ! extStereo;
            break;

        case Btn::Gate:
            if (mode != Mode::Normal) break;
            if (currentIsExt) extGate = ! extGate;
            else if (auto* s = currentSample()) { s->gate = ! s->gate; writeCardSlot (currentSlot); }
            break;

        case Btn::Loop:
            if (mode != Mode::Normal) break;
            if (auto* s = currentSample())
            {
                s->loop = ! s->loop;
                writeCardSlot (currentSlot);
            }
            break;

        case Btn::Reverse:
            if (mode != Mode::Normal) break;
            if (auto* s = currentSample()) { s->reverse = ! s->reverse; writeCardSlot (currentSlot); }
            break;

        case Btn::Resample:
            if (mode == Mode::Normal && ! patternSelect)
            {
                if (protect) { showTemp ("Prt"); break; }
                mode = Mode::ResampleSource;
                resampleSource = -1;
                startEndLevelOn = timeBpmOn = false;
            }
            else if (resMode)
                resetTransientModes();
            break;

        case Btn::PatternSelect:
            if (mode == Mode::Normal)
            {
                patternSelect = ! patternSelect;
                startEndLevelOn = false;
                if (patternSelect) markState = 0;
            }
            break;

        case Btn::Hold:
        {
            bool any = false;
            for (auto& v : voices)
                if (v.active && v.holdLatched) { v.holdLatched = false; v.releasing = ! v.gateHeld; any = true; }
            if (extOn && hold && ! extGateHeld && extGate) { extOn = false; any = true; }
            if (any) { hold = false; break; }
            for (auto& v : voices)
                if (v.active && v.gateHeld && ! v.releasing) { v.holdLatched = true; hold = true; }
            if (extOn && extGate && extGateHeld) hold = true;
            break;
        }

        case Btn::ExtSource:
        {
            if (heldInt[(int) Btn::Remain])
            {
                currentIsExt = true;
                if (fxEnabled && ! fxAll) extFx = ! extFx;
                break;
            }
            currentIsExt = true;
            if (extGate) { extOn = true; extGateHeld = true; }
            else extOn = ! extOn;
            if (mode == Mode::PatRecording && ! erasing) recordPatternEvent (kExtTarget, true);
            break;
        }

        default: break;
    }
}

void Device::doRelease (Btn b)
{
    if (isPadBtn (b)) { padRelease (padIndex (b)); return; }
    if (b == Btn::FxMfx && mfxHeld)
    {
        mfxHeld = false;
        if (mfxTurned)
        {
            // MFX selected by turning CTRL 3 while holding: switch it on
            fxType = mfxToType (mfxType);
            fxEnabled = true;
            if (currentIsExt) extFx = true;
            else if (currentSlot >= 0) slots[(size_t) currentSlot].fx = true;
            updateEffect();
        }
        else
            effectButton (Btn::Count); // plain toggle on release
        return;
    }
    if (isFxBtn (b) && grabActive && b == grabButton)
    {
        grabActive = false;
        updateEffect();
        return;
    }
    if (b == Btn::Mark && markHeldWithPad)
    {
        markHeldWithPad = false;
        markState = 2;
        return;
    }
    if (b == Btn::ExtSource)
    {
        extGateHeld = false;
        if (extGate && ! hold) extOn = false;
        if (mode == Mode::PatRecording && extGate) recordPatternEvent (kExtTarget, false);
        return;
    }
}

// -------------------------------------------------------------------------
void Device::bankPress (int bank)
{
    const bool cardBank = bank >= 2;
    if (heldInt[(int) Btn::Cancel] && mode == Mode::Normal)
    {
        // backup save (C/D) and load (A/B)
        if (cardBank) { mode = Mode::SaveSelect; selArea = -1; }
        else
        {
            bool any = false;
            for (int i = 0; i < 7; ++i) any |= backupExists (patternSelect, i);
            if (! any) { showTemp ("EMP", 2.0); return; }
            mode = Mode::LoadSelect;
            selArea = -1;
        }
        return;
    }
    switch (mode)
    {
        case Mode::DelAllSelect:
        case Mode::DelAllConfirm:
            selBank = bank;
            mode = Mode::DelAllConfirm;
            return;
        case Mode::FormatSelect:
        case Mode::FormatConfirm:
            if (cardBank) { selBank = bank; mode = Mode::FormatConfirm; }
            return;
        case Mode::SaveSelect: case Mode::SaveConfirm: case Mode::LoadSelect: case Mode::LoadConfirm:
            return;
        default: break;
    }
    const bool patMode = patternSelect || mode == Mode::PatRecStandby || mode == Mode::PatRecArmed;
    if (patMode && mode != Mode::PatRecording && mode != Mode::PatCountIn) patternBank = bank;
    else sampleBank = bank;
}

// -------------------------------------------------------------------------
void Device::padPress (int pad)
{
    const int sslot = slotOf (sampleBank, pad);
    const int pslot = slotOf (patternBank, pad);

    switch (mode)
    {
        case Mode::RecStandby:
        case Mode::RecArmed:
            if (! slots[(size_t) sslot].used) { recSlot = sslot; mode = Mode::RecArmed; }
            return;
        case Mode::Recording:
            if (sslot == recSlot) finishSampling (true);
            return;
        case Mode::AutoReady:
            return;
        case Mode::ResampleSource:
            if (slots[(size_t) sslot].used)
            {
                resampleSource = sslot;
                currentSlot = sslot;
                currentIsExt = false;
                triggerSlot (sslot, false);
            }
            return;
        case Mode::ResampleDest:
        case Mode::ResampleArmed:
            if (mode == Mode::ResampleArmed && sslot == resampleSource)
            {
                startSampling (true);
                triggerSlot (sslot, false);
                return;
            }
            if (mode == Mode::ResampleDest && ! slots[(size_t) sslot].used && sslot != resampleSource)
                recSlot = sslot;
            return;
        case Mode::Resampling:
            if (slots[(size_t) sslot].used) triggerSlot (sslot, false);
            return;
        case Mode::DelSelect:
        case Mode::DelConfirm:
        {
            int s = patternSelect ? pslot : sslot;
            if (patternSelect ? patterns[(size_t) s].used : slots[(size_t) s].used)
            {
                selSlotA = s;
                mode = Mode::DelConfirm;
            }
            return;
        }
        case Mode::ChgSelect1:
            selSlotA = patternSelect ? pslot : sslot;
            mode = Mode::ChgSelect2;
            return;
        case Mode::ChgSelect2:
        case Mode::ChgConfirm:
        {
            int s = patternSelect ? pslot : sslot;
            if (s != selSlotA) { selSlotB = s; mode = Mode::ChgConfirm; }
            return;
        }
        case Mode::SaveSelect:
        case Mode::SaveConfirm:
        case Mode::LoadSelect:
        case Mode::LoadConfirm:
            if (pad == 7) return; // 7 backup areas
            if ((mode == Mode::LoadSelect || mode == Mode::LoadConfirm) && ! backupExists (patternSelect, pad)) return;
            selArea = pad;
            mode = (mode == Mode::SaveSelect || mode == Mode::SaveConfirm) ? Mode::SaveConfirm : Mode::LoadConfirm;
            return;
        case Mode::PatRecStandby:
        case Mode::PatRecArmed:
        {
            // LENGTH / QUANTIZE may already have been set while waiting for the pad:
            // a new (empty) pattern keeps those settings, an existing one keeps its own length
            const int keepBars = recWork.bars, keepQuant = recWork.quantize;
            recPattern = pslot;
            recWork = patterns[(size_t) pslot];
            if (! recWork.used)
            {
                recWork = Pattern();
                recWork.bars = keepBars;
                recWork.quantize = keepQuant;
            }
            for (auto& e : recWork.events) e.pass = -1;
            mode = Mode::PatRecArmed;
            return;
        }
        case Mode::PatCountIn:
        case Mode::PatRecording:
            if (erasing)
            {
                erasingTarget = sslot;
                return;
            }
            if (slots[(size_t) sslot].used)
            {
                currentSlot = sslot;
                currentIsExt = false;
                triggerSlot (sslot, false, pressVelocity);
                if (mode == Mode::PatRecording) recordPatternEvent (sslot, true);
                recHeld[(size_t) sslot] = true;
            }
            return;
        case Mode::Normal:
            break;
        default:
            return;
    }

    // ---- normal mode ----
    if (patternSelect)
    {
        if (heldInt[(int) Btn::Remain])
        {
            if (patterns[(size_t) pslot].used) specifiedPattern = pslot;
            return;
        }
        if (! patterns[(size_t) pslot].used) return;
        if (playingPattern == pslot) { stopPattern(); return; }
        startPattern (pslot);
        patternSelect = false;
        return;
    }

    auto& s = slots[(size_t) sslot];
    if (heldInt[(int) Btn::Remain])
    {
        if (s.used && ! fxAll)
        {
            if (currentSlot == sslot && ! currentIsExt) s.fx = ! s.fx;
            else { s.fx = true; }
            currentSlot = sslot;
            currentIsExt = false;
        }
        return;
    }
    if (! s.used) return;

    if (heldInt[(int) Btn::Mark])
    {
        markHeldWithPad = true;
        currentSlot = sslot;
        currentIsExt = false;
        triggerSlot (sslot, false);
        return;
    }
    if (markState == 1 && sslot == currentSlot && ! s.gate)
    {
        // only the start point: end = end of sample
        applyMarks (s, markStart, -1);
        markState = 0;
        writeCardSlot (sslot);
        stopSlot (sslot);
        return;
    }
    currentSlot = sslot;
    currentIsExt = false;
    if (startEndLevelOn || timeBpmOn)
    {
        for (int k = 0; k < kNumKnobs; ++k) { editKnobRef[k] = knobVal[k]; editKnobMoved[k] = false; }
        editStart = s.start; editEnd = s.end; editBpm = s.bpm;
    }
    triggerSlot (sslot, false, pressVelocity);
}

void Device::padRelease (int pad)
{
    const int sslot = slotOf (sampleBank, pad);
    if (mode == Mode::PatRecording || mode == Mode::PatCountIn)
    {
        if (erasing) { erasingTarget = -1; return; }
        for (int i = 0; i < kNumSlots; ++i)
        {
            // the bank may have changed while holding: release whatever this pad started
            if (recHeld[(size_t) i] && i % 8 == pad)
            {
                recHeld[(size_t) i] = false;
                releaseSlot (i, false);
                if (mode == Mode::PatRecording && slots[(size_t) i].gate) recordPatternEvent (i, false);
            }
        }
        return;
    }
    if (mode == Mode::Normal && markState == 1 && sslot == currentSlot && slots[(size_t) sslot].gate)
    {
        auto& s = slots[(size_t) sslot];
        applyMarks (s, markStart, -1);
        markState = 0;
        writeCardSlot (sslot);
    }
    releaseSlot (sslot, false);
}

// -------------------------------------------------------------------------
void Device::effectButton (Btn b)
{
    if (b == Btn::FxMfx && mode != Mode::Busy && ! heldInt[(int) Btn::TapTempo] && ! heldInt[(int) Btn::Remain]
        && ! mfxHeld)
    {
        // decide on release: hold + turn CTRL3 selects the type
        mfxHeld = true;
        mfxTurned = false;
        return;
    }
    if (b == Btn::Count) b = Btn::FxMfx; // MFX released without turning

    FxType t = fxForButton (b, mfxType);

    if (heldInt[(int) Btn::TapTempo])
    {
        // EFFECT GRAB: on only while held
        fxType = t;
        grabActive = true;
        grabButton = b;
        updateEffect();
        return;
    }

    const bool sampling = mode == Mode::RecStandby || mode == Mode::RecArmed || mode == Mode::Recording
                          || mode == Mode::AutoReady;
    if (sampling)
    {
        if (fxEnabled && fxType == t) fxEnabled = false;
        else { fxType = t; fxEnabled = true; }
        updateEffect();
        return;
    }

    if (heldInt[(int) Btn::Remain])
    {
        if (fxAll && fxType == t) { fxAll = false; }
        else { fxType = t; fxEnabled = true; fxAll = true; }
        updateEffect();
        return;
    }

    bool targetHasFx = currentIsExt ? extFx : (currentSlot >= 0 && slots[(size_t) currentSlot].fx);
    if (fxEnabled && fxType == t && (targetHasFx || fxAll))
    {
        if (fxAll) { fxAll = false; fxEnabled = false; }
        else if (currentIsExt) extFx = false;
        else slots[(size_t) currentSlot].fx = false;
        bool any = extFx;
        for (auto& s : slots) any |= s.fx;
        if (! any) fxEnabled = false;
    }
    else
    {
        fxType = t;
        fxEnabled = true;
        if (currentIsExt) extFx = true;
        else if (currentSlot >= 0) slots[(size_t) currentSlot].fx = true;
        if (isMfx (t)) showTemp (juce::String (mfxType).paddedLeft (' ', 3), 0.8);
    }
    updateEffect();
}

void Device::updateEffect()
{
    fxProc.setType ((fxEnabled || grabActive) ? fxType : FxType::None);
}

// -------------------------------------------------------------------------
void Device::knobMoved (int k, float v, float old)
{
    juce::ignoreUnused (old);
    if (k == KVolume || k == KMicLevel) return;

    if (mode == Mode::MidiSyncSet && k == KCtrl1)
    {
        midiSync = std::clamp ((int) (v * 3.0f), 0, 2);
        return;
    }
    if (mfxHeld && k == KCtrl3)
    {
        mfxType = std::clamp (1 + (int) std::lround (v * 20.0f), 1, 21);
        mfxTurned = true;
        showTemp (juce::String (mfxType).paddedLeft (' ', 3), 1.0);
        return;
    }
    if (mode == Mode::AutoLevel && k == KCtrl3)
    {
        autoLevel = std::clamp ((int) std::lround (v * 8.0f), 0, 8);
        return;
    }
    const bool sampling = mode == Mode::RecStandby || mode == Mode::RecArmed || mode == Mode::Recording
                          || mode == Mode::AutoReady;
    if (sampling)
    {
        if (k == KCtrl3) { inputLevel = v; showNumber ((int) std::lround (v * 127)); return; }
        if (k == KCtrl2 && timeBpmOn)
        {
            recPresetBpm = v < 0.03f ? 0.0 : std::round (40.0 + (v - 0.03) / 0.97 * 160.0);
            return;
        }
    }
    const bool resampling = mode == Mode::ResampleSource || mode == Mode::ResampleDest
                            || mode == Mode::ResampleArmed || mode == Mode::Resampling;
    if (resampling && k == KCtrl3) { resampleLevel = v; showNumber ((int) std::lround (v * 127)); return; }

    const bool patMode = mode == Mode::PatRecStandby || mode == Mode::PatRecArmed || mode == Mode::PatCountIn
                         || mode == Mode::PatRecording;
    auto setPatternBpm = [this] (float val) {
        if (tempoSynced) { showTemp ("---", 1.0); return; }
        // manual p.43: "Turn the knob to the left to increase the BPM ... to the right to decrease"
        double b = 40.0 + (1.0 - val) * 160.0;
        if (b < 60 || (b >= 160 && b < 180)) b = 2.0 * std::round (b / 2.0);
        else if (b >= 180)
        {
            static const double steps[] = { 180, 183, 186, 190, 193, 196, 200 };
            b = steps[std::clamp ((int) std::lround ((b - 180.0) / 20.0 * 6.0), 0, 6)];
        }
        else b = std::round (b);
        patternBpm = b;   // shown live by idleText() while [TIME/BPM] is lit
    };
    if (patMode)
    {
        if (lengthOn && k == KCtrl3)
        {
            // 1..20 in single bars, then 4-bar steps up to 99
            int idx = (int) std::lround (v * 40.0f);
            int bars = idx <= 19 ? idx + 1 : std::min (99, 20 + (idx - 19) * 4);
            recWork.bars = bars;
            return;
        }
        if (quantizeOn && k == KCtrl3) { recWork.quantize = std::clamp ((int) std::lround (v * 4.0f), 0, 4); return; }
        if (startEndLevelOn && k == KCtrl3) { metroLevel = v; return; }
        if (timeBpmOn && k == KCtrl2) { setPatternBpm (v); return; }
    }
    if (patternSelect && timeBpmOn && k == KCtrl2) { setPatternBpm (v); return; }

    if (startEndLevelOn)
    {
        if (currentIsExt)
        {
            if (k == KCtrl3) extLevel = v;
            return;
        }
        auto* s = currentSample();
        if (! s) return;
        if (k == KCtrl3) { s->level = (int) std::lround (v * 127); return; }
        // START / END: centre = stored point, +-130 ms
        double off = (v - 0.5) / 0.5 * 0.13 * s->rate;
        int64_t minLen = (int64_t) (0.1 * s->rate);
        if (k == KCtrl1)
        {
            s->start = juce::jlimit<int64_t> (0, std::max<int64_t> (0, s->end - minLen), editStart + (int64_t) off);
            showNumber ((int) std::lround ((v - 0.5) * 198));
        }
        else if (k == KCtrl2)
        {
            s->end = juce::jlimit<int64_t> (std::min (s->frames(), s->start + minLen), s->frames(), editEnd + (int64_t) off);
            showNumber ((int) std::lround ((v - 0.5) * 198));
        }
        s->mark = s->start > 0 || s->end < s->frames();
        if (s->bpm > 0) computeBpmFromLength (*s);
        return;
    }
    if (timeBpmOn)
    {
        auto* s = currentSample();
        if (! s) return;
        if (k == KCtrl2)
        {
            double b = editBpm > 0 ? editBpm : 120.0;
            if (v < 0.35f) b *= 0.5;
            else if (v > 0.65f) b *= 2.0;
            s->bpm = juce::jlimit (20.0, 400.0, b);
            showTemp (bpmText (s->bpm), 1.0);
            if (markState != 0) markBpmSet = true;
        }
        else if (k == KCtrl1)
        {
            if (v < 0.03f) { s->timeMode = 0; showTemp ("oFF", 1.0); }
            else if (v > 0.97f) { s->timeMode = 2; showTemp ("Ptn", 1.0); }
            else
            {
                double base = s->bpm > 0 ? s->bpm : 120.0;
                s->timeMode = 1;
                s->timeBpm = juce::jlimit (40.0, 200.0, std::round (base * (0.5 + (v - 0.03) / 0.94 * 0.8)));
                showTemp (bpmText (s->timeBpm), 1.0);
            }
        }
        return;
    }

    // effect parameter
    if ((fxEnabled || grabActive) && fxType != FxType::None)
    {
        int idx = k - KCtrl1;
        showTemp (juce::String (EffectProcessor::formatValue (fxType, idx, v)), 1.2);
    }
}

// =========================================================================
// voices
// =========================================================================
int Device::voicesInUse() const
{
    int n = 0;
    for (auto& v : voices)
        if (v.active) n += v.cost;
    return n;
}

void Device::stealVoices (int needed)
{
    const int maxPoly = (mode == Mode::Resampling) ? 4 : 8;
    while (voicesInUse() + needed > maxPoly)
    {
        Voice* oldest = nullptr;
        for (auto& v : voices)
            if (v.active && (! oldest || v.age < oldest->age)) oldest = &v;
        if (! oldest) break;
        oldest->active = false; // last-note priority
    }
}

bool Device::slotPlaying (int slot) const
{
    for (auto& v : voices)
        if (v.active && v.slot == slot && ! v.releasing) return true;
    return false;
}

double Device::voicePlayPosition (int slot) const
{
    const Voice* best = nullptr;
    for (auto& v : voices)
        if (v.active && v.slot == slot && (! best || v.age > best->age)) best = &v;
    return best ? best->pos : 0.0;
}

void Device::triggerSlot (int slot, bool fromPattern, float vel)
{
    auto& s = slots[(size_t) slot];
    if (! s.used || s.frames() < 2) return;

    // trigger + loop: a second press stops the loop
    if (! s.gate && s.loop && slotPlaying (slot) && ! fromPattern)
    {
        for (auto& v : voices)
            if (v.active && v.slot == slot) v.releasing = true;
        return;
    }
    // retrigger: stop the previous voice of this pad
    for (auto& v : voices)
        if (v.active && v.slot == slot) v.releasing = true;

    int cost = s.channels;
    stealVoices (cost);
    Voice* free = nullptr;
    for (auto& v : voices)
        if (! v.active) { free = &v; break; }
    if (! free) return;
    Voice& v = *free;
    v = Voice();
    v.active = true;
    v.slot = slot;
    v.cost = cost;
    v.gain = vel;
    v.age = clock;
    v.fromPattern = fromPattern;
    v.gateHeld = s.gate;
    v.inc = s.rate / sr;
    v.pos = s.reverse ? (double) s.end - 1.0 : (double) s.start;
    double bpm = slotEffectiveBpm (s);
    v.tm = ! s.reverse && s.timeMode != 0 && s.bpm > 0 && bpm > 0;
    v.tmRate = v.tm ? bpm / s.bpm : 1.0;
    v.grainPh = 0.0;
    v.grainStart[0] = v.grainStart[1] = v.pos;
}

void Device::releaseSlot (int slot, bool fromPattern)
{
    for (auto& v : voices)
        if (v.active && v.slot == slot && v.gateHeld && v.fromPattern == fromPattern)
        {
            v.gateHeld = false;
            if (! v.holdLatched) v.releasing = true;
        }
}

void Device::stopSlot (int slot)
{
    for (auto& v : voices)
        if (v.active && v.slot == slot) v.active = false;
}

void Device::stopAllVoices()
{
    for (auto& v : voices) v.active = false;
}

double Device::slotEffectiveBpm (const SampleSlot& s) const
{
    if (s.timeMode == 1) return s.timeBpm;
    if (s.timeMode == 2 && s.bpm > 0)
    {
        double t = currentTempo();
        return juce::jlimit (std::max (40.0, s.bpm * 0.5), std::min (200.0, s.bpm * 1.3), t);
    }
    return s.bpm;
}

float Device::renderVoice (Voice& v, float& outR)
{
    auto& s = slots[(size_t) v.slot];
    const int64_t st = s.start, en = std::max (s.start + 2, s.end);
    const float* d0 = s.data[0].data();
    const float* d1 = s.channels > 1 ? s.data[1].data() : d0;
    const int64_t n = s.frames();

    auto read = [&] (double p, float& r) -> float {
        int64_t i = (int64_t) p;
        if (i < 0 || i >= n - 1) { r = 0; return 0; }
        float f = (float) (p - (double) i);
        r = d1[i] + (d1[i + 1] - d1[i]) * f;
        return d0[i] + (d0[i + 1] - d0[i]) * f;
    };

    float l = 0, r = 0;
    bool ended = false;
    // Time Modify "Ptn" follows the pattern tempo live (knob, TAP TEMPO, MIDI clock)
    if (v.tm && s.timeMode == 2 && s.bpm > 0) v.tmRate = slotEffectiveBpm (s) / s.bpm;
    if (! v.tm)
    {
        l = read (v.pos, r);
        if (s.reverse)
        {
            v.pos -= v.inc;
            if (v.pos < (double) st) { if (s.loop) v.pos += (double) (en - st); else ended = true; }
        }
        else
        {
            v.pos += v.inc;
            if (v.pos >= (double) (en - 1)) { if (s.loop) v.pos -= (double) (en - st - 1); else ended = true; }
        }
    }
    else
    {
        // granular time stretch (audible "tremor" like the hardware)
        const double grain = 0.045 * s.rate;
        for (int g = 0; g < 2; ++g)
        {
            double ph = v.grainPh + (g ? 0.5 : 0.0);
            ph -= std::floor (ph);
            double p = v.grainStart[g] + ph * grain;
            if (p >= (double) en - 1) p -= (double) (en - st - 1);
            float rr;
            float w = (float) std::sin (juce::MathConstants<double>::pi * ph);
            w *= w;
            l += read (p, rr) * w;
            r += rr * w;
        }
        double prevA = v.grainPh, prevB = v.grainPh + 0.5;
        v.grainPh += v.inc / grain;
        if (std::floor (v.grainPh) != std::floor (prevA)) v.grainStart[0] = v.pos;
        if (std::floor (v.grainPh + 0.5) != std::floor (prevB)) v.grainStart[1] = v.pos;
        v.grainPh -= std::floor (v.grainPh);
        v.pos += v.inc * v.tmRate;
        if (v.pos >= (double) (en - 1)) { if (s.loop) v.pos -= (double) (en - st - 1); else ended = true; }
    }

    // envelope
    const float attack = 1.0f / (0.002f * (float) sr), releaseRate = 1.0f / (0.012f * (float) sr);
    if (v.releasing) v.env -= releaseRate;
    else v.env = std::min (1.0f, v.env + attack);
    if (v.env <= 0.0f || ended)
    {
        if (ended && ! v.releasing)
        {
            // let the last sample fade quickly
            v.releasing = true;
            v.env = std::min (v.env, 0.3f);
        }
        if (v.env <= 0.0f) v.active = false;
    }
    float g = v.env * v.gain * (float) s.level / 127.0f;
    outR = r * g;
    return l * g;
}

// =========================================================================
// sampling
// =========================================================================
void Device::startSampling (bool resample)
{
    resampleMode = resample;
    mode = resample ? Mode::Resampling : Mode::Recording;
    recFrames = 0;
    recMemBase = recSlot >= 0 ? memoryUsed (isCard (recSlot)) : 0.0;
    const size_t reserve = (size_t) (sr * 30.0);
    for (auto& b : recBuf) { b.clear(); b.reserve (reserve); }
}

void Device::finishSampling (bool playAfter)
{
    const bool wasResample = resampleMode;
    const int slot = recSlot;
    mode = Mode::Normal;
    resampleMode = false;
    if (wasResample)
    {
        stopAllVoices();
        if (resampleSource >= 0) slots[(size_t) resampleSource].fx = false;
    }
    fxEnabled = false;
    updateEffect();
    if (slot < 0 || recFrames < (int64_t) (0.05 * sr)) { recFrames = 0; return; }

    // convert to storage rate (Standard 44.1k, Long 22.05k, Lo-Fi 11.025k)
    const double rates[] = { 44100.0, 22050.0, 11025.0 };
    const double rate = rates[recGrade];
    const int ch = recStereo ? 2 : 1;
    const double step = sr / rate;
    const int64_t outFrames = (int64_t) ((double) recFrames / step);
    SampleSlot s;
    s.used = true;
    s.channels = ch;
    s.grade = recGrade;
    s.rate = rate;
    // simple box-filter decimation: lets some aliasing through (the hardware's grit)
    const int box = std::max (1, (int) std::floor (step * (recGrade == 2 ? 0.6 : 0.8)));
    for (int c = 0; c < ch; ++c)
    {
        s.data[c].resize ((size_t) outFrames);
        for (int64_t i = 0; i < outFrames; ++i)
        {
            double src = (double) i * step;
            float acc = 0;
            for (int k = 0; k < box; ++k)
            {
                int64_t j = std::min<int64_t> (recFrames - 1, (int64_t) src + k);
                acc += ch == 2 ? recBuf[c][(size_t) j] : 0.5f * (recBuf[0][(size_t) j] + recBuf[1][(size_t) j]);
            }
            float x = acc / (float) box;
            // storage quantisation (data compression flavour)
            float q = recGrade == 2 ? 2048.0f : (recGrade == 1 ? 16384.0f : 32768.0f);
            s.data[c][(size_t) i] = std::round (x * q) / q;
        }
    }
    s.start = 0;
    s.end = s.frames();

    // memory check
    const bool card = isCard (slot);
    if (memoryUsed (card) + s.costUnits() > memoryCapacity (card))
    {
        // keep what fits
        double room = memoryCapacity (card) - memoryUsed (card);
        int64_t fit = (int64_t) (room / (ch * (recGrade == 2 ? 0.65 : 1.0)));
        if (fit < (int64_t) (0.1 * rate)) { showTemp ("FuL", 2.0); recFrames = 0; return; }
        for (int c = 0; c < ch; ++c) s.data[c].resize ((size_t) fit);
        s.end = s.frames();
        showTemp ("FuL", 2.0);
    }
    if (recPresetBpm > 0)
    {
        s.bpm = recPresetBpm;
        applyMarkerBpm (s);
    }
    else
        computeBpmFromLength (s);
    slots[(size_t) slot] = s;
    recFrames = 0;
    for (auto& b : recBuf) { b.clear(); b.shrink_to_fit(); }
    currentSlot = slot;
    currentIsExt = false;
    sampleBank = slot / 8;
    showTemp (bpmText (s.bpm), 2.0);
    writeCardSlot (slot);
    if (playAfter) triggerSlot (slot, false);
    recSlot = -1;
}

void Device::computeBpmFromLength (SampleSlot& s)
{
    double secs = (double) (s.end - s.start) / s.rate;
    if (secs <= 0.05) { s.bpm = 0; return; }
    // assume a whole number of 4/4 measures; pick the count that lands closest to 90 BPM
    double best = 0, bestErr = 1e9;
    for (int beats : { 1, 2, 4, 8, 16, 32 })
    {
        double b = beats * 60.0 / secs;
        if (b < 40 || b > 200) continue;
        double err = std::fabs (std::log (b / 100.0));
        if (err < bestErr) { bestErr = err; best = b; }
    }
    s.bpm = best > 0 ? std::round (best) : 0.0;
}

// -------------------------------------------------------------------------
// MARK precision
// -------------------------------------------------------------------------
double Device::heardPosition (int slot) const
{
    // The voice position is where the renderer is, at the end of the last audio block.
    // What you HEAR at the moment of the click is older: subtract the part of that block
    // not yet played and the output latency of the sound card.
    const Voice* best = nullptr;
    for (auto& v : voices)
        if (v.active && v.slot == slot && (! best || v.age > best->age)) best = &v;
    if (best == nullptr) return 0.0;
    const auto& s = slots[(size_t) slot];
    double pos = best->pos;
    const int lat = outputLatency.load();
    if (lat > 0 && lastBlockLen > 0)
    {
        const double dpos = s.reverse ? -best->inc : best->inc * (best->tm ? best->tmRate : 1.0);
        const double elapsed = juce::jlimit (0.0, 4.0 * lastBlockLen,
                                             (juce::Time::getMillisecondCounterHiRes() - blockWallMs) * 0.001 * sr);
        pos -= dpos * ((double) lastBlockLen + (double) lat - elapsed);
        const double st = (double) s.start, en = (double) std::max (s.start + 2, s.end);
        if (s.loop && en - st > 2.0)
        {
            while (pos < st) pos += en - st - 1.0;
            while (pos >= en - 1.0) pos -= en - st - 1.0;
        }
        pos = juce::jlimit (st, en, pos);
    }
    return juce::jlimit (0.0, (double) std::max<int64_t> (0, s.frames() - 1), pos);
}

namespace
{
float monoAbs (const SampleSlot& s, int64_t i)
{
    float a = std::abs (s.data[0][(size_t) i]);
    if (s.channels > 1) a = std::max (a, std::abs (s.data[1][(size_t) i]));
    return a;
}

float monoVal (const SampleSlot& s, int64_t i)
{
    return s.channels > 1 ? 0.5f * (s.data[0][(size_t) i] + s.data[1][(size_t) i]) : s.data[0][(size_t) i];
}

// nearest zero crossing within 'radius' frames (backwards only when onlyBefore)
int64_t zeroCrossing (const SampleSlot& s, int64_t pos, int64_t radius, bool onlyBefore)
{
    const int64_t n = s.frames();
    for (int64_t d = 0; d <= radius; ++d)
        for (int dir : { -1, 1 })
        {
            if (onlyBefore && dir > 0) continue;
            const int64_t i = pos + dir * d;
            if (i < 1 || i >= n) continue;
            const float a = monoVal (s, i - 1), b = monoVal (s, i);
            if ((a <= 0.0f && b >= 0.0f) || (a >= 0.0f && b <= 0.0f))
                return std::abs (a) < std::abs (b) ? i - 1 : i;
        }
    return pos;
}

// Strongest attack (drum hit / note onset) between pos-beforeMs and pos+afterMs, preferring
// the one nearest to pos.  Returns the first frame of the attack, or -1 if there is none.
int64_t findAttack (const SampleSlot& s, int64_t pos, double beforeMs, double afterMs)
{
    const double r = s.rate;
    const int64_t n = s.frames();
    if (n < 64) return -1;
    const int64_t hop = std::max<int64_t> (1, (int64_t) (r * 0.001));      // 1 ms envelope
    const int preHops = 10, postHops = 3;
    const int64_t a = std::max<int64_t> (0, pos - (int64_t) (beforeMs * 0.001 * r));
    const int64_t b = std::min<int64_t> (n - 1, pos + (int64_t) (afterMs * 0.001 * r));
    const int64_t h0 = std::max<int64_t> (0, a - preHops * hop);
    const int count = (int) ((b - h0) / hop) + postHops + 1;
    std::vector<float> env ((size_t) count, 0.0f);
    float peak = 0.0f;
    for (int k = 0; k < count; ++k)
    {
        float m = 0.0f;
        for (int64_t i = h0 + k * hop, e = std::min (n, h0 + (k + 1) * hop); i < e; ++i) m = std::max (m, monoAbs (s, i));
        env[(size_t) k] = m;
        peak = std::max (peak, m);
    }
    if (peak < 0.004f) return -1;                                          // silence

    int bestK = -1;
    float bestScore = 0.0f, bestAfter = 0.0f, bestBefore = 0.0f;
    const double span = std::max (beforeMs, afterMs) * 0.001 * r;
    for (int k = (int) ((a - h0) / hop); k < count - postHops; ++k)
    {
        float before = 0.0f, after = 0.0f;
        for (int j = std::max (0, k - preHops); j < k; ++j) before = std::max (before, env[(size_t) j]);
        for (int j = k; j <= k + postHops; ++j) after = std::max (after, env[(size_t) j]);
        if (after < 0.1f * peak) continue;                                 // only real hits
        const float rise = after - 1.7f * before;                          // at least ~+4.6 dB
        if (rise <= 0.0f) continue;
        const double dist = std::abs ((double) (h0 + k * hop - pos)) / span;
        const float score = rise * (1.0f - 0.6f * (float) std::min (1.0, dist));
        if (score > bestScore) { bestScore = score; bestK = k; bestAfter = after; bestBefore = before; }
    }
    if (bestK < 0) return -1;

    // exact frame: first sample that clearly rises out of what came before
    const float thr = std::max (bestBefore * 1.3f, bestAfter * 0.12f);
    const int64_t i0 = std::max<int64_t> (1, h0 + (bestK - 1) * hop);
    const int64_t i1 = std::min (n - 1, h0 + (bestK + postHops + 1) * hop);
    int64_t hit = -1;
    for (int64_t i = i0; i < i1; ++i)
        if (monoAbs (s, i) > thr) { hit = i; break; }
    if (hit < 0) return -1;
    // start just before the wave leaves the zero line
    return zeroCrossing (s, hit, (int64_t) (0.003 * r), true);
}
} // namespace

int64_t Device::snapMarkStart (const SampleSlot& s, int64_t pos) const
{
    if (! markSnap.load()) return pos;
    if (! s.reverse)
        if (auto hit = findAttack (s, pos, 60.0, 40.0); hit >= 0) return hit;
    return zeroCrossing (s, pos, (int64_t) (0.002 * s.rate), false);
}

int64_t Device::snapMarkEnd (const SampleSlot& s, int64_t pos) const
{
    if (! markSnap.load()) return pos;
    // end right before the next hit, so a loop or a chop never catches its first milliseconds
    if (! s.reverse)
        if (auto hit = findAttack (s, pos, 40.0, 60.0); hit >= 0) return hit;
    return zeroCrossing (s, pos, (int64_t) (0.002 * s.rate), false);
}

void Device::applyMarks (SampleSlot& s, int64_t first, int64_t second)
{
    // first / second are in the order you heard them (-1 = not marked).  With REVERSE the
    // sample runs backwards, so the first mark is the End Point in the sample (manual p.37).
    const int64_t n = s.frames();
    const int64_t minLen = (int64_t) (0.1 * s.rate);
    int64_t st, en;
    if (! s.reverse)
    {
        st = first >= 0 ? snapMarkStart (s, first) : 0;
        en = second >= 0 ? snapMarkEnd (s, second) : n;
    }
    else
    {
        en = first >= 0 ? snapMarkEnd (s, first) : n;
        st = second >= 0 ? snapMarkStart (s, second) : 0;
    }
    st = juce::jlimit<int64_t> (0, std::max<int64_t> (0, n - minLen), st);
    en = juce::jlimit<int64_t> (0, n, en);
    if (en < st + minLen)
    {
        if (! s.reverse || first < 0) en = std::min (n, st + minLen);
        else st = std::max<int64_t> (0, en - minLen);
    }
    s.start = st;
    s.end = en;
    s.mark = s.start > 0 || s.end < n;
    if (markBpmSet && second >= 0) applyMarkerBpm (s);   // BPM set while marking: End on the beat
    else computeBpmFromLength (s);                       // otherwise the BPM follows the new length
    markBpmSet = false;
}

void Device::applyMarkerBpm (SampleSlot& s)
{
    if (s.bpm <= 0) { computeBpmFromLength (s); return; }
    // snap the end point to the beat closest to the marked length
    double beat = 60.0 / s.bpm * s.rate;
    double len = (double) (s.end - s.start);
    double beats = std::max (1.0, std::round (len / beat));
    int64_t e = s.start + (int64_t) std::llround (beats * beat);
    s.end = std::min (s.frames(), e);
    if (markSnap.load() && s.end < s.frames()) s.end = zeroCrossing (s, s.end, (int64_t) (0.002 * s.rate), false);
    s.mark = s.start > 0 || s.end < s.frames();
}

// =========================================================================
// pattern sequencer
// =========================================================================
double Device::currentTempo() const { return patternBpm; }

void Device::startPattern (int index)
{
    stopPattern();
    playingPattern = index;
    lastPattern = index;
    syncLocked = false;
    seqTick = 0;
    seqIndex = 0;
    seqPass = 0;
    for (auto& e : patterns[(size_t) index].events) e.pass = -1;
}

void Device::locatePattern (double tick)
{
    if (playingPattern < 0) return;
    auto& p = patterns[(size_t) playingPattern];
    seqTick = std::max (0.0, tick);
    seqIndex = 0;
    while (seqIndex < p.events.size() && (double) p.events[seqIndex].tick < seqTick) ++seqIndex;
}

void Device::stopPattern()
{
    // PATTERN STOP: everything the pattern started falls silent (12 ms fade), including
    // long one-shot phrases; what was played by hand on the pads keeps sounding
    if (playingPattern >= 0 || mode == Mode::PatRecording)
        for (auto& v : voices)
            if (v.active && v.fromPattern)
            {
                v.releasing = true;
                v.holdLatched = false;
            }
    if (playingPattern >= 0) lastPattern = playingPattern;
    playingPattern = -1;
    songActive = false;
}

// ---- song: the pattern arranger's steps, played back to back ------------------
int Device::songStepTicks (int step) const
{
    if (step < 0 || step >= (int) songSteps.size()) return 0;
    const int v = songSteps[(size_t) step];
    if (v < 0) return 4 * kPPQ;                                   // empty step: one bar of rest
    if (v < kNumSlots && patterns[(size_t) v].used) return patterns[(size_t) v].lengthTicks();
    return 0;                                                     // pattern deleted: skipped
}

int Device::songLastStep() const
{
    for (int i = (int) songSteps.size() - 1; i >= 0; --i)
        if (songSteps[(size_t) i] >= 0 && songStepTicks (i) > 0) return i;   // trailing rests don't count
    return -1;
}

void Device::songEnter (int step)
{
    const int prevPattern = playingPattern;
    songPos = step;
    const int v = songSteps[(size_t) step];
    playingPattern = v >= 0 ? v : -1;
    if (playingPattern >= 0) lastPattern = playingPattern;
    // a held GATE / LOOP note of the previous pattern would never get its note-off
    if (prevPattern != playingPattern)
        for (auto& vc : voices)
            if (vc.active && vc.fromPattern && vc.slot >= 0
                && (slots[(size_t) vc.slot].gate || slots[(size_t) vc.slot].loop))
                vc.releasing = true;
    seqIndex = 0;
    if (playingPattern >= 0)
        for (auto& e : patterns[(size_t) playingPattern].events) e.pass = -1;
}

bool Device::songNext()
{
    const int last = songLastStep();
    if (last < 0) return false;
    for (int i = songPos + 1; i <= last; ++i)
        if (songStepTicks (i) > 0) { songEnter (i); return true; }
    if (! songLoop) return false;
    for (int i = 0; i <= last; ++i)
        if (songStepTicks (i) > 0) { songEnter (i); return true; }
    return false;
}

void Device::setSong (const std::vector<int>& steps)
{
    const juce::ScopedLock sl (lock);
    songSteps.clear();
    for (size_t i = 0; i < steps.size() && i < 4096; ++i)   // (export repeats the song: more than the arranger's 256)
        songSteps.push_back (steps[i] >= 0 && steps[i] < kNumSlots ? steps[i] : -1);
    if (songActive && songPos >= (int) songSteps.size()) stopPattern();
}

std::vector<int> Device::getSong() const
{
    const juce::ScopedLock sl (lock);
    return songSteps;
}

bool Device::playSong (int fromStep)
{
    const juce::ScopedLock sl (lock);
    if (! powered.load() || booting || mode != Mode::Normal) return false;
    const int last = songLastStep();
    if (last < 0) return false;
    int start = -1;
    for (int i = std::max (0, fromStep); i <= last && start < 0; ++i)
        if (songStepTicks (i) > 0) start = i;
    for (int i = 0; i <= last && start < 0; ++i)
        if (songStepTicks (i) > 0) start = i;
    stopPattern();
    patternSelect = false;
    songActive = true;
    seqTick = 0;
    seqPass = 0;
    playingPattern = -1;
    songEnter (start);
    songPosUi.store (start);
    songProgressUi.store (0.0f);
    publish();
    return true;
}

void Device::stopSong()
{
    const juce::ScopedLock sl (lock);
    if (songActive) stopPattern();
    songPosUi.store (-1);
    publish();
}

void Device::setSongLoop (bool on)
{
    const juce::ScopedLock sl (lock);
    songLoop = on;
}

bool Device::getSongLoop() const
{
    const juce::ScopedLock sl (lock);
    return songLoop;
}

int Device::getSongStepBars (int step) const
{
    const juce::ScopedLock sl (lock);
    return songStepTicks (step) / (4 * kPPQ);
}

double Device::getSongSeconds() const
{
    const juce::ScopedLock sl (lock);
    const int last = songLastStep();
    double ticks = 0;
    for (int i = 0; i <= last; ++i) ticks += songStepTicks (i);
    return ticks / kPPQ * 60.0 / std::max (1.0, patternBpm);
}

void Device::copyStateFrom (const Device& o)
{
    const juce::ScopedLock sl (lock);
    const juce::ScopedLock sl2 (o.lock);
    stopAllVoices();
    stopPattern();
    slots = o.slots;
    patterns = o.patterns;
    songSteps = o.songSteps;
    songLoop = o.songLoop;
    patternBpm = o.patternBpm;
    for (int k = 0; k < kNumKnobs; ++k)
    {
        knobVal[k] = o.knobVal[k];
        knobs[(size_t) k].store (o.knobVal[k]);
    }
    for (int i = 0; i < 3; ++i) fxKnob[i] = o.fxKnob[i];
    fxType = o.fxType;
    fxEnabled = o.fxEnabled;
    mfxType = o.mfxType;
    fxAll = o.fxAll;
    extFx = o.extFx;
    midiSync = 2;                  // offline: no MIDI clock
    mode = Mode::Normal;
    booting = false;
    powered.store (true);
    updateEffect();
}

void Device::seqTriggerEvent (const PatEvent& e)
{
    if (e.target == kExtTarget)
    {
        if (e.on) extOn = extGate ? true : ! extOn;
        else if (extGate) extOn = false;
        return;
    }
    if (e.on) triggerSlot (e.target, true, (float) e.vel / 127.0f);
    else releaseSlot (e.target, true);
}

void Device::recordPatternEvent (int target, bool on)
{
    if (recPattern < 0) return;
    int total = 0;
    for (auto& p : patterns) total += (int) p.events.size();
    if (total > 7500) { showTemp ("FuL", 1.5); return; }

    const int len = recWork.lengthTicks();
    int t = (int) seqTick;
    if (on)
    {
        static const int grid[] = { 1, 96, 48, 32, 24 };
        int g = grid[std::clamp (recWork.quantize, 0, 4)];
        if (g > 1) t = (int) std::lround ((double) t / g) * g;
    }
    t %= len;
    PatEvent e;
    e.tick = t;
    e.target = (uint8_t) target;
    e.on = on;
    e.vel = (uint8_t) juce::jlimit (1, 127, (int) std::lround (pressVelocity * 127.0f));
    e.pass = seqPass;
    auto it = std::upper_bound (recWork.events.begin(), recWork.events.end(), t,
                                [] (int tick, const PatEvent& ev) { return tick < ev.tick; });
    size_t idx = (size_t) (it - recWork.events.begin());
    recWork.events.insert (it, e);
    if (idx < seqIndex) ++seqIndex;
    recWork.used = true;
}

void Device::finishPatternRecording()
{
    // drop dangling note-offs without matching note-ons
    if (recPattern >= 0)
    {
        recWork.used = ! recWork.events.empty();
        for (auto& e : recWork.events) e.pass = -1;
        patterns[(size_t) recPattern] = recWork;
        if (isCard (recPattern)) writeCardSlot (-1);
    }
    stopPattern();
    for (auto& v : voices)
        if (v.active && (slots[(size_t) v.slot].loop || slots[(size_t) v.slot].gate)) v.releasing = true;
    resetTransientModes();
    startBusy (0.6, nullptr, false);
}

void Device::seqAdvance()
{
    const bool recording = mode == Mode::PatRecording;
    const bool counting = mode == Mode::PatCountIn;
    const bool playing = playingPattern >= 0 || songActive;
    if (! (recording || counting || playing || mode == Mode::PatRecStandby || mode == Mode::PatRecArmed)) return;

    const double tps = currentTempo() * kPPQ / 60.0 / sr * (playing && ! recording ? syncRate : 1.0);
    const double prev = seqTick;

    if (counting || mode == Mode::PatRecStandby || mode == Mode::PatRecArmed)
    {
        seqTick += tps;
        // metronome
        if ((int) (seqTick / kPPQ) != (int) (prev / kPPQ) || prev == 0.0)
        {
            int beat = ((int) (seqTick / kPPQ)) % 4;
            metroEnv = 1.0f;
            metroFreq = beat == 0 ? 2000.0f : 1000.0f;
            metroPh = 0;
        }
        if (counting)
        {
            countInTicks = std::max (0, 4 * kPPQ - (int) seqTick);
            if (seqTick >= 4 * kPPQ)
            {
                mode = Mode::PatRecording;
                seqTick = 0;
                seqIndex = 0;
                seqPass = 0;
                metroEnv = 1.0f; metroFreq = 2000.0f; metroPh = 0;
            }
        }
        else if (seqTick >= 4 * kPPQ)
            seqTick -= 4 * kPPQ;
        return;
    }

    if (songActive && ! recording)
    {
        // song: at the end of a step the next pattern starts on the very same tick
        auto firePattern = [&] (double upTo)
        {
            if (playingPattern < 0) return;
            auto& sp = patterns[(size_t) playingPattern];
            while (seqIndex < sp.events.size() && sp.events[seqIndex].tick <= upTo)
                seqTriggerEvent (sp.events[seqIndex++]);
        };
        seqTick += tps;
        firePattern (seqTick);
        for (int guard = 0; songActive && guard < kMaxSongSteps * 2; ++guard)
        {
            const int len = songStepTicks (songPos);
            if (seqTick < len) break;
            seqTick -= len;
            if (! songNext())
            {
                // end of the song: what is still sounding rings out
                songActive = false;
                playingPattern = -1;
                seqTick = 0;
                break;
            }
            firePattern (seqTick);
        }
        return;
    }

    Pattern& p = recording ? recWork : patterns[(size_t) playingPattern];
    const int len = p.lengthTicks();
    seqTick += tps;
    if (recording && ((int) (seqTick / kPPQ) != (int) (prev / kPPQ)))
    {
        int beat = ((int) (seqTick / kPPQ)) % 4;
        metroEnv = 1.0f;
        metroFreq = beat == 0 ? 2000.0f : 1000.0f;
        metroPh = 0;
    }
    auto fire = [&] (double upTo) {
        while (seqIndex < p.events.size() && p.events[seqIndex].tick <= upTo)
        {
            auto& e = p.events[seqIndex];
            if (recording && erasing && erasingTarget >= 0 && e.target == erasingTarget)
            {
                p.events.erase (p.events.begin() + (long) seqIndex);
                continue;
            }
            if (e.pass != seqPass) seqTriggerEvent (e);
            ++seqIndex;
        }
    };
    fire (seqTick);
    if (seqTick >= len)
    {
        seqTick -= len;
        seqIndex = 0;
        ++seqPass;
        fire (seqTick);
    }
}

// =========================================================================
// busy
// =========================================================================
void Device::startBusy (double seconds, std::function<void()> fn, bool padsAnim)
{
    mode = Mode::Busy;
    busyStartedAt = clock;
    busyUntil = clock + (int64_t) (seconds * sr);
    busyFn = std::move (fn);
    busyPadsAnim = padsAnim;
}

// =========================================================================
// MIDI
// =========================================================================
void Device::handleMidi (const juce::MidiMessage& m)
{
    if (m.getChannel() != midiChannel) return;
    if (! (m.isNoteOn() || m.isNoteOff())) return;
    int n = m.getNoteNumber();
    int base = rhythmMap ? 95 : 35;
    int t = n - base;
    if (t < 0 || t > 32) return;
    if (t == 0)
    {
        if (m.isNoteOn()) { extOn = extGate ? true : ! extOn; }
        else if (extGate && ! hold) extOn = false;
        return;
    }
    int slot = t - 1;
    if (m.isNoteOn())
    {
        currentSlot = slot;
        currentIsExt = false;
        triggerSlot (slot, false, m.getVelocity() / 127.0f);
        if (mode == Mode::PatRecording) recordPatternEvent (slot, true);
    }
    else
    {
        releaseSlot (slot, false);
        if (mode == Mode::PatRecording && slots[(size_t) slot].gate) recordPatternEvent (slot, false);
    }
}

// =========================================================================
// audio
// =========================================================================
void Device::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi,
                           bool hostPlaying, double hostBpm, double hostPpq)
{
    const juce::ScopedLock sl (lock);
    const int n = buffer.getNumSamples();
    const int nch = buffer.getNumChannels();
    blockWallMs = juce::Time::getMillisecondCounterHiRes();
    lastBlockLen = n;
    float* outL = buffer.getWritePointer (0);
    float* outR = nch > 1 ? buffer.getWritePointer (1) : nullptr;

    if (! powered.load())
    {
        buffer.clear();
        clock += n;
        publish();
        return;
    }
    if (booting && clock >= bootUntil) booting = false;

    // ---- MIDI clock sync (manual p.55) ----
    // hostBpm > 0  : MIDI clock is arriving -> the pattern tempo follows it (Aut and tMp)
    // hostPlaying  : between MIDI Start/Continue and Stop
    // hostPpq      : song position in quarter notes
    tempoSynced = midiSync != 2 && hostBpm > 0;
    if (tempoSynced)
        patternBpm = juce::jlimit (40.0, 200.0, hostBpm);
    syncRate = 1.0;
    // master position in ticks, a little ahead to make up for the output latency
    const double hostAbs = std::max (0.0, hostPpq) * kPPQ
                           + (double) outputLatency.load() / sr * std::max (40.0, hostBpm) / 60.0 * kPPQ;
    auto wrapTo = [] (double t, double len) { t = std::fmod (t, len); return t < 0 ? t + len : t; };
    if (midiSync == 0 && mode == Mode::Normal && ! songActive)   // Aut: MIDI Start / Stop / Continue (not while recording)
    {
        if (hostPlaying && ! hostWasPlaying)
        {
            int idx = specifiedPattern >= 0 ? specifiedPattern : (playingPattern >= 0 ? playingPattern : lastPattern);
            if (idx >= 0 && patterns[(size_t) idx].used)
            {
                startPattern (idx);
                locatePattern (wrapTo (hostAbs, (double) patterns[(size_t) idx].lengthTicks()));
                syncOffset = 0.0;          // on the master's song position
                syncLocked = true;
            }
        }
        if (! hostPlaying && hostWasPlaying && playingPattern >= 0)
            stopPattern();
    }
    if (tempoSynced && playingPattern >= 0 && mode == Mode::Normal && ! songActive)
    {
        // phase lock to the clock ticks: the pattern can never drift away from the master.
        // Small tempo nudges; a real jump only when it is more than an eighth note off.
        auto& p = patterns[(size_t) playingPattern];
        const double len = (double) p.lengthTicks();
        if (! syncLocked) { syncOffset = seqTick - hostAbs; syncLocked = true; }  // started from a pad
        double err = wrapTo (hostAbs + syncOffset, len) - seqTick;
        if (err > len * 0.5) err -= len;
        if (err < -len * 0.5) err += len;
        if (std::fabs (err) > kPPQ * 0.5)
            locatePattern (wrapTo (hostAbs + syncOffset, len));
        else
        {
            const double blockTicks = patternBpm * kPPQ / 60.0 / sr * n;
            syncRate = juce::jlimit (0.9, 1.1, 1.0 + err / std::max (1.0, 6.0 * blockTicks));
        }
    }
    hostWasPlaying = hostPlaying;

    for (const auto meta : midi)
        handleMidi (meta.getMessage());
    midi.clear();

    // ---- effect parameters (knobs not captured by an edit function) ----
    {
        const bool edit = startEndLevelOn || timeBpmOn || lengthOn || quantizeOn || mfxHeld;
        const bool ctrl3Captured = mode == Mode::RecStandby || mode == Mode::RecArmed || mode == Mode::Recording
                                   || mode == Mode::AutoReady || mode == Mode::AutoLevel
                                   || mode == Mode::ResampleSource || mode == Mode::ResampleDest
                                   || mode == Mode::ResampleArmed || mode == Mode::Resampling;
        if (! edit)
        {
            fxKnob[0] = knobVal[KCtrl1];
            fxKnob[1] = knobVal[KCtrl2];
            if (! ctrl3Captured) fxKnob[2] = knobVal[KCtrl3];
        }
        FxContext ctx;
        ctx.sampleRate = sr;
        double tempo = 0;
        if (playingPattern >= 0 || songActive || mode == Mode::PatRecording) tempo = currentTempo();
        else
        {
            for (auto& v : voices)
                if (v.active && slots[(size_t) v.slot].fx && slots[(size_t) v.slot].bpm > 0)
                    tempo = std::max (tempo, slotEffectiveBpm (slots[(size_t) v.slot]));
            if (tempo <= 0) tempo = currentTempo();
        }
        ctx.tempo = tempo;
        if (playingPattern >= 0 || songActive || mode == Mode::PatRecording)
            ctx.barPhase = std::fmod (seqTick, 4.0 * kPPQ) / (4.0 * kPPQ);
        else
        {
            freePhase += n * tempo / 60.0 / 4.0 / sr;
            freePhase -= std::floor (freePhase);
            ctx.barPhase = freePhase;
        }
        fxProc.setParams (fxKnob[0], fxKnob[1], fxKnob[2], ctx);
    }

    const float volume = std::pow (knobVal[KVolume], 2.0f) * 1.6f;
    const bool fxOn = fxEnabled || grabActive;
    const bool samplingInput = mode == Mode::RecStandby || mode == Mode::RecArmed || mode == Mode::Recording
                               || mode == Mode::AutoReady || mode == Mode::AutoLevel;
    const bool resampling = mode == Mode::Resampling;
    const float autoThresh = autoLevel > 0 ? std::pow (10.0f, (-48.0f + autoLevel * 5.0f) / 20.0f) : 0.0f;
    int peak = 0;

    const bool monitorIn = inputMonitor.load();
    const float* inL = buffer.getReadPointer (0);
    const float* inR = nch > 1 ? buffer.getReadPointer (1) : inL;

    for (int i = 0; i < n; ++i)
    {
        float il = inL[i], ir = inR[i];
        float dryL = 0, dryR = 0, wetL = 0, wetR = 0;

        // ---- sequencer ----
        seqAdvance();

        // ---- voices ----
        for (auto& v : voices)
        {
            if (! v.active) continue;
            float r;
            float l = renderVoice (v, r);
            const bool toFx = fxOn && v.slot >= 0
                              && (fxAll || slots[(size_t) v.slot].fx || (grabActive && v.slot == currentSlot && ! currentIsExt));
            if (toFx) { wetL += l; wetR += r; }
            else { dryL += l; dryR += r; }
        }

        // ---- input / ext source ----
        float xl = il, xr = ir;
        if (samplingInput)
        {
            float g = (float) inputLevel * 2.0f;
            xl *= g; xr *= g;
            if (! recStereo) { float m = 0.5f * (xl + xr); xl = xr = m; }
            if (std::max (std::fabs (xl), std::fabs (xr)) > 0.89f) peak = 1;
            if (fxOn) { wetL += xl; wetR += xr; }
            else if (monitorIn) { dryL += xl; dryR += xr; }
        }
        else
        {
            float target = extOn ? 1.0f : 0.0f;
            extEnv += (target - extEnv) * 0.004f;
            if (extEnv > 0.0005f)
            {
                float g = (float) extLevel * 1.6f * extEnv;
                xl *= g; xr *= g;
                if (! extStereo) { float m = 0.5f * (xl + xr); xl = xr = m; }
                if (fxOn && (extFx || fxAll || (grabActive && currentIsExt))) { wetL += xl; wetR += xr; }
                else { dryL += xl; dryR += xr; }
            }
        }

        // ---- the single effect ----
        if (fxOn)
        {
            fxProc.process (wetL, wetR);
            dryL += wetL; dryR += wetR;
        }
        else
        {
            dryL += wetL; dryR += wetR;
        }

        // ---- output stage: limiter/compressor -> "pumping" glue ----
        float lvl = std::max (std::fabs (dryL), std::fabs (dryR));
        if (lvl > 0.89f) peak = 1;
        compEnv = lvl > compEnv ? compEnv + (lvl - compEnv) * 0.25f : compEnv * 0.99985f;
        float thr = 0.5f;
        float target = compEnv > thr ? std::pow (compEnv / thr, -0.6f) : 1.0f;
        compGain += (target - compGain) * (target < compGain ? 0.02f : 0.00025f);
        float ol = std::tanh (dryL * compGain * 1.15f);
        float orr = std::tanh (dryR * compGain * 1.15f);

        // ---- recording ----
        if (mode == Mode::Recording || mode == Mode::AutoReady || resampling)
        {
            float rl, rr;
            if (resampling) { rl = ol * (float) resampleLevel * 1.6f; rr = orr * (float) resampleLevel * 1.6f; }
            else
            {
                rl = std::tanh ((fxOn ? wetL : xl));
                rr = std::tanh ((fxOn ? wetR : xr));
            }
            if (mode == Mode::AutoReady)
            {
                if (std::max (std::fabs (rl), std::fabs (rr)) > autoThresh) mode = Mode::Recording;
            }
            if (mode == Mode::Recording || resampling)
            {
                recBuf[0].push_back (rl);
                recBuf[1].push_back (rr);
                ++recFrames;
                const bool card = isCard (recSlot);
                double costPerFrame = (recStereo ? 2.0 : 1.0) * (44100.0 / sr)
                                      * (recGrade == 1 ? 0.5 : (recGrade == 2 ? 0.25 * 0.65 : 1.0));
                if (recMemBase + (double) recFrames * costPerFrame > memoryCapacity (card))
                {
                    finishSampling (false);
                    showTemp ("FuL", 2.0);
                }
            }
        }

        // ---- metronome (not recorded) ----
        float metro = 0;
        if (metroEnv > 0.0001f)
        {
            metroPh += metroFreq / (float) sr;
            metro = std::sin (metroPh * juce::MathConstants<float>::twoPi) * metroEnv * (float) metroLevel * 0.5f;
            metroEnv *= 0.9985f;
        }

        float yl = ol * volume + metro, yr = orr * volume + metro;
        // DC blocker
        dcL += (yl - dcL) * 0.0003f; dcR += (yr - dcR) * 0.0003f;
        outL[i] = yl - dcL;
        if (outR) outR[i] = yr - dcR;
        ++clock;
    }
    for (int c = 2; c < nch; ++c) buffer.clear (c, 0, n);

    if (peak) peakHold.store ((int) (0.12 * sr));
    else peakHold.store (std::max (0, peakHold.load() - n));

    if (mode == Mode::Busy && clock >= busyUntil)
    {
        auto fn = std::move (busyFn);
        busyFn = nullptr;
        mode = Mode::Normal;
        selSlotA = selSlotB = selBank = selArea = -1;
        if (fn) fn();
    }
    publish();
}

// =========================================================================
// publishing for the UI
// =========================================================================
void Device::computeLeds (std::array<Led, kNumBtns>& L)
{
    L.fill (Led::Off);
    if (! powered.load()) return;

    auto setB = [&] (Btn b, Led s) { L[(size_t) b] = s; };
    auto pad = [&] (int i, Led s) { L[(size_t) ((int) Btn::Pad1 + i)] = s; };

    if (booting)
        return;

    if (mode == Mode::Busy)
    {
        if (busyPadsAnim)
        {
            double frac = (double) (clock - busyStartedAt) / (double) std::max<int64_t> (1, busyUntil - busyStartedAt);
            for (int i = 0; i < 8; ++i) pad (i, frac < (i + 1) / 9.0 ? Led::On : Led::Off);
        }
        return;
    }

    const bool patMode = mode == Mode::PatRecStandby || mode == Mode::PatRecArmed || mode == Mode::PatCountIn
                         || mode == Mode::PatRecording;
    // while a take runs the BANK buttons switch sample banks (manual p.45 step 15)
    const bool takeRunning = mode == Mode::PatCountIn || mode == Mode::PatRecording;
    const int bankShown = (! takeRunning && (patternSelect || mode == Mode::PatRecStandby || mode == Mode::PatRecArmed)) ? patternBank : sampleBank;

    // banks
    for (int b = 0; b < 4; ++b)
        L[(size_t) ((int) Btn::BankA + b)] = b == bankShown ? Led::On : Led::Off;

    // pads: default = playing voices
    auto playingPads = [&] {
        for (int i = 0; i < 8; ++i)
            if (slotPlaying (slotOf (sampleBank, i))) pad (i, Led::On);
    };

    switch (mode)
    {
        case Mode::RecStandby:
            setB (Btn::Rec, Led::On);
            for (int i = 0; i < 8; ++i) if (! slots[(size_t) slotOf (sampleBank, i)].used) pad (i, Led::Blink);
            break;
        case Mode::RecArmed:
        case Mode::AutoReady:
        case Mode::Recording:
            setB (Btn::Rec, mode == Mode::RecArmed ? Led::Blink : Led::On);
            if (recSlot / 8 == sampleBank) pad (recSlot % 8, Led::On);
            break;
        case Mode::AutoLevel: setB (Btn::Rec, Led::Blink); break;
        case Mode::ResampleSource:
            setB (Btn::Resample, Led::On);
            playingPads();
            break;
        case Mode::ResampleDest:
            setB (Btn::Resample, Led::On);
            setB (Btn::Rec, Led::Blink);
            for (int b = 0; b < 4; ++b) if (b != sampleBank) L[(size_t) ((int) Btn::BankA + b)] = Led::Blink;
            for (int i = 0; i < 8; ++i)
            {
                int s = slotOf (sampleBank, i);
                if (s == recSlot) pad (i, Led::On);
                else if (! slots[(size_t) s].used && s != resampleSource) pad (i, Led::Blink);
            }
            break;
        case Mode::ResampleArmed:
        case Mode::Resampling:
            setB (Btn::Resample, Led::On);
            setB (Btn::Rec, Led::On);
            playingPads();
            if (recSlot / 8 == sampleBank && mode == Mode::ResampleArmed) pad (recSlot % 8, Led::On);
            break;
        case Mode::DelSelect:
            setB (Btn::Del, Led::On);
            for (int i = 0; i < 8; ++i)
            {
                int s = slotOf (bankShown, i);
                if (patternSelect ? patterns[(size_t) s].used : slots[(size_t) s].used) pad (i, Led::Blink);
            }
            if (auto* cs = currentSample(); cs && cs->mark && ! patternSelect) setB (Btn::Mark, Led::On);
            break;
        case Mode::DelConfirm:
            setB (Btn::Del, Led::Blink);
            if (selSlotA / 8 == bankShown) pad (selSlotA % 8, Led::On);
            break;
        case Mode::TruncConfirm: setB (Btn::Del, Led::Blink); setB (Btn::Mark, Led::On); break;
        case Mode::DelAllSelect:
            setB (Btn::Del, Led::On);
            for (int b = 0; b < 4; ++b) L[(size_t) ((int) Btn::BankA + b)] = Led::Blink;
            break;
        case Mode::DelAllConfirm:
            setB (Btn::Del, Led::Blink);
            for (int b = 0; b < 4; ++b) L[(size_t) ((int) Btn::BankA + b)] = (b / 2 == selBank / 2) ? Led::On : Led::Off;
            break;
        case Mode::ChgSelect1:
        case Mode::ChgSelect2:
        case Mode::ChgConfirm:
            setB (Btn::Del, Led::On);
            setB (Btn::Rec, mode == Mode::ChgConfirm ? Led::Blink : Led::On);
            for (int i = 0; i < 8; ++i)
            {
                int s = slotOf (bankShown, i);
                if (s == selSlotA || s == selSlotB) pad (i, Led::On);
                else if (mode != Mode::ChgConfirm && (patternSelect ? patterns[(size_t) s].used : slots[(size_t) s].used))
                    pad (i, Led::Blink);
            }
            break;
        case Mode::FormatSelect:
            setB (Btn::BankC, Led::Blink); setB (Btn::BankD, Led::Blink);
            setB (Btn::BankA, Led::Off); setB (Btn::BankB, Led::Off);
            break;
        case Mode::FormatConfirm:
            setB (Btn::BankC, Led::On); setB (Btn::BankD, Led::On);
            setB (Btn::BankA, Led::Off); setB (Btn::BankB, Led::Off);
            setB (Btn::Del, Led::Blink);
            break;
        case Mode::SaveSelect:
        case Mode::SaveConfirm:
        case Mode::LoadSelect:
        case Mode::LoadConfirm:
        {
            const bool save = mode == Mode::SaveSelect || mode == Mode::SaveConfirm;
            for (int b = 0; b < 4; ++b) L[(size_t) ((int) Btn::BankA + b)] = ((b >= 2) == save) ? Led::On : Led::Off;
            for (int i = 0; i < 7; ++i)
            {
                if (i == selArea) pad (i, Led::On);
                else if (selArea < 0 && (save ? ! backupExists (patternSelect, i) : backupExists (patternSelect, i)))
                    pad (i, Led::Blink);
            }
            if (selArea >= 0) setB (Btn::Rec, Led::Blink);
            break;
        }
        case Mode::PatRecStandby:
            setB (Btn::Rec, Led::On);
            for (int i = 0; i < 8; ++i) if (! patterns[(size_t) slotOf (patternBank, i)].used) pad (i, Led::Blink);
            break;
        case Mode::PatRecArmed:
            setB (Btn::Rec, Led::Blink);
            if (recPattern / 8 == patternBank) pad (recPattern % 8, Led::On);
            break;
        case Mode::PatCountIn:
        case Mode::PatRecording:
            setB (Btn::Rec, Led::On);
            if (erasing) setB (Btn::Del, Led::On);
            playingPads();
            break;
        case Mode::PowerOnInit: setB (Btn::Rec, Led::Blink); break;
        case Mode::MidiSyncSet: setB (Btn::TimeBpm, Led::On); break;
        case Mode::Normal:
        default:
            if (patternSelect)
            {
                for (int i = 0; i < 8; ++i)
                {
                    int s = slotOf (patternBank, i);
                    if (s == playingPattern || s == specifiedPattern) pad (i, Led::On);
                    else if (patterns[(size_t) s].used) pad (i, Led::Blink);
                }
            }
            else if (heldInt[(int) Btn::Remain])
            {
                for (int i = 0; i < 8; ++i)
                {
                    int s = slotOf (sampleBank, i);
                    if (! slots[(size_t) s].used) continue;
                    if (s == currentSlot && ! currentIsExt) pad (i, (slots[(size_t) s].fx || fxAll) ? Led::BlinkLong : Led::BlinkShort);
                    else if (slots[(size_t) s].fx || fxAll) pad (i, Led::On);
                }
                if (currentIsExt) setB (Btn::ExtSource, (extFx || fxAll) ? Led::BlinkLong : Led::BlinkShort);
            }
            else
                playingPads();
            break;
    }

    if (mode == Mode::Normal || patMode)
    {
        if (patternSelect) setB (Btn::PatternSelect, Led::On);
        if (! heldInt[(int) Btn::Remain] && extOn) setB (Btn::ExtSource, Led::On);
        if (! heldInt[(int) Btn::Remain] && heldInt[(int) Btn::ExtSource]) setB (Btn::ExtSource, extOn ? Led::On : Led::Off);
    }

    // edit / mode buttons
    if (startEndLevelOn) setB (Btn::StartEndLevel, Led::On);
    if (timeBpmOn) setB (Btn::TimeBpm, Led::On);
    if (lengthOn) setB (Btn::Length, Led::On);
    if (quantizeOn) setB (Btn::Quantize, Led::On);

    // sample mode buttons
    const bool recSetup = mode == Mode::RecStandby || mode == Mode::RecArmed || mode == Mode::Recording
                          || mode == Mode::AutoReady || mode == Mode::ResampleDest || mode == Mode::ResampleArmed
                          || mode == Mode::Resampling;
    if (recSetup)
    {
        setB (Btn::LongLofi, recGrade == 0 ? Led::Off : (recGrade == 1 ? Led::On : Led::Blink));
        setB (Btn::Stereo, recStereo ? Led::On : Led::Off);
    }
    else if (currentIsExt)
    {
        setB (Btn::Stereo, extStereo ? Led::On : Led::Off);
        setB (Btn::Gate, extGate ? Led::On : Led::Off);
    }
    else if (currentSlot >= 0 && slots[(size_t) currentSlot].used && ! patternSelect)
    {
        auto& s = slots[(size_t) currentSlot];
        setB (Btn::LongLofi, s.grade == 0 ? Led::Off : (s.grade == 1 ? Led::On : Led::Blink));
        setB (Btn::Stereo, s.channels == 2 ? Led::On : Led::Off);
        setB (Btn::Gate, s.gate ? Led::On : Led::Off);
        setB (Btn::Loop, s.loop ? Led::On : Led::Off);
        setB (Btn::Reverse, s.reverse ? Led::On : Led::Off);
        if (mode == Mode::Normal) setB (Btn::Mark, markState != 0 ? Led::Blink : (s.mark ? Led::On : Led::Off));
    }

    // effects
    {
        const bool sampling = mode == Mode::RecStandby || mode == Mode::RecArmed || mode == Mode::Recording
                              || mode == Mode::AutoReady;
        bool show = false;
        if (grabActive) show = true;
        else if (fxEnabled)
        {
            if (fxAll || sampling) show = true;
            else if (currentIsExt) show = extFx;
            else if (currentSlot >= 0) show = slots[(size_t) currentSlot].fx;
        }
        Btn fb = buttonForFx (fxType);
        if (show && fb != Btn::Count) setB (fb, fxAll ? Led::Blink : Led::On);
        if (mfxHeld) setB (Btn::FxMfx, Led::On);
    }

    // tap tempo flashes on the beat while a pattern runs
    if (playingPattern >= 0 || mode == Mode::PatRecording || mode == Mode::PatCountIn)
    {
        double beatPos = std::fmod (seqTick, (double) kPPQ) / kPPQ;
        if (beatPos < 0.18) setB (Btn::TapTempo, Led::On);
    }
}

void Device::publish()
{
    songPosUi.store (songActive ? songPos : -1);
    {
        const int len = songActive ? songStepTicks (songPos) : 0;
        songProgressUi.store (len > 0 ? (float) juce::jlimit (0.0, 1.0, seqTick / len) : 0.0f);
    }
    std::array<Led, kNumBtns> L;
    computeLeds (L);
    sampleBankUi.store (sampleBank);
    for (int i = 0; i < kNumBtns; ++i) leds[(size_t) i].store ((uint8_t) L[(size_t) i], std::memory_order_relaxed);

    juce::String t;
    bool dotsBlink = false, textBlink = false;
    if (! powered.load()) t = "   ";
    else if (booting) { t = "303"; dotsBlink = true; }
    else if (mode == Mode::Busy) { t = "   "; dotsBlink = true; }
    else if (clock < tempUntil) t = tempText;
    else t = idleText();
    // manual p.46: "The dots in the display blink while the pad is held down" (erase)
    if (mode == Mode::PatRecording && erasing && erasingTarget >= 0) dotsBlink = true;
    if (mode == Mode::MidiSyncSet || mode == Mode::PowerOnInit) textBlink = false;

    // parse "S.SV" style dots
    char c[3] { ' ', ' ', ' ' };
    bool d[3] { false, false, false };
    int pos = 0;
    for (int i = 0; i < t.length() && pos <= 3; ++i)
    {
        auto ch = t[i];
        if (ch == '.')
        {
            if (pos > 0) d[pos - 1] = true;
            continue;
        }
        if (pos < 3) c[pos] = (char) ch;
        ++pos;
    }
    if (dotsBlink) d[0] = d[1] = d[2] = true;
    uint32_t packed = (uint32_t) (uint8_t) c[0] | ((uint32_t) (uint8_t) c[1] << 8) | ((uint32_t) (uint8_t) c[2] << 16);
    uint8_t flags = (uint8_t) ((d[0] ? 1 : 0) | (d[1] ? 2 : 0) | (d[2] ? 4 : 0) | (dotsBlink ? 8 : 0) | (textBlink ? 16 : 0));
    dispPacked.store (packed);
    dispFlags.store (flags);
}

// =========================================================================
// persistence
// =========================================================================
void Device::encodeSlot (const SampleSlot& s, juce::ValueTree& t) const
{
    t.setProperty ("used", s.used, nullptr);
    if (! s.used) return;
    t.setProperty ("ch", s.channels, nullptr);
    t.setProperty ("grade", s.grade, nullptr);
    t.setProperty ("rate", s.rate, nullptr);
    t.setProperty ("start", (juce::int64) s.start, nullptr);
    t.setProperty ("end", (juce::int64) s.end, nullptr);
    t.setProperty ("mark", s.mark, nullptr);
    t.setProperty ("gate", s.gate, nullptr);
    t.setProperty ("loop", s.loop, nullptr);
    t.setProperty ("rev", s.reverse, nullptr);
    t.setProperty ("level", s.level, nullptr);
    t.setProperty ("bpm", s.bpm, nullptr);
    t.setProperty ("tm", s.timeMode, nullptr);
    t.setProperty ("tmBpm", s.timeBpm, nullptr);
    for (int c = 0; c < s.channels; ++c)
    {
        juce::MemoryBlock mb (s.data[c].size() * sizeof (int16_t));
        auto* p = static_cast<int16_t*> (mb.getData());
        for (size_t i = 0; i < s.data[c].size(); ++i)
            p[i] = (int16_t) juce::jlimit (-32768.0f, 32767.0f, std::round (s.data[c][i] * 32767.0f));
        t.setProperty (c == 0 ? "pcmL" : "pcmR", mb.toBase64Encoding(), nullptr);
    }
}

void Device::decodeSlot (SampleSlot& s, const juce::ValueTree& t) const
{
    s.clear();
    if (! (bool) t.getProperty ("used", false)) return;
    s.used = true;
    s.channels = t.getProperty ("ch", 1);
    s.grade = t.getProperty ("grade", 0);
    s.rate = t.getProperty ("rate", 44100.0);
    for (int c = 0; c < s.channels; ++c)
    {
        juce::MemoryBlock mb;
        mb.fromBase64Encoding (t.getProperty (c == 0 ? "pcmL" : "pcmR").toString());
        auto n = mb.getSize() / sizeof (int16_t);
        auto* p = static_cast<const int16_t*> (mb.getData());
        s.data[c].resize (n);
        for (size_t i = 0; i < n; ++i) s.data[c][i] = (float) p[i] / 32767.0f;
    }
    s.start = (juce::int64) t.getProperty ("start", 0);
    s.end = (juce::int64) t.getProperty ("end", (juce::int64) s.frames());
    s.end = std::min (s.end, s.frames());
    s.mark = t.getProperty ("mark", false);
    s.gate = t.getProperty ("gate", false);
    s.loop = t.getProperty ("loop", false);
    s.reverse = t.getProperty ("rev", false);
    s.level = t.getProperty ("level", 127);
    s.bpm = t.getProperty ("bpm", 0.0);
    s.timeMode = t.getProperty ("tm", 0);
    s.timeBpm = t.getProperty ("tmBpm", 0.0);
    if (s.frames() < 2) s.clear();
}

void Device::encodePattern (const Pattern& p, juce::ValueTree& t) const
{
    t.setProperty ("used", p.used, nullptr);
    t.setProperty ("bars", p.bars, nullptr);
    t.setProperty ("q", p.quantize, nullptr);
    juce::MemoryBlock mb;
    for (auto& e : p.events)
    {
        int32_t v[2] { e.tick, (int32_t) e.target | (e.on ? 0x100 : 0) | ((int32_t) e.vel << 16) };
        mb.append (v, sizeof (v));
    }
    t.setProperty ("ev", mb.toBase64Encoding(), nullptr);
}

void Device::decodePattern (Pattern& p, const juce::ValueTree& t) const
{
    p = Pattern();
    p.used = t.getProperty ("used", false);
    p.bars = t.getProperty ("bars", 1);
    p.quantize = t.getProperty ("q", 0);
    juce::MemoryBlock mb;
    mb.fromBase64Encoding (t.getProperty ("ev").toString());
    auto* v = static_cast<const int32_t*> (mb.getData());
    for (size_t i = 0; i + 1 < mb.getSize() / sizeof (int32_t); i += 2)
    {
        PatEvent e;
        e.tick = v[i];
        e.target = (uint8_t) (v[i + 1] & 0xff);
        e.on = (v[i + 1] & 0x100) != 0;
        e.vel = (uint8_t) ((v[i + 1] >> 16) & 0x7f);
        if (e.vel == 0) e.vel = 127;
        p.events.push_back (e);
    }
}

juce::ValueTree Device::saveInternal() const
{
    const juce::ScopedLock sl (lock);
    juce::ValueTree root ("UZ303");
    root.setProperty ("version", 1, nullptr);
    root.setProperty ("patternBpm", patternBpm, nullptr);
    root.setProperty ("midiCh", midiChannel, nullptr);
    root.setProperty ("midiSync", midiSync, nullptr);
    root.setProperty ("rhythmMap", rhythmMap, nullptr);
    root.setProperty ("protect", protect, nullptr);
    root.setProperty ("extLevel", extLevel, nullptr);
    root.setProperty ("metro", metroLevel, nullptr);
    root.setProperty ("card", cardFolder.getFullPathName(), nullptr);
    for (int k = 0; k < kNumKnobs; ++k) root.setProperty ("knob" + juce::String (k), knobVal[k], nullptr);
    {
        juce::StringArray song;
        for (auto v : songSteps) song.add (juce::String (v));
        root.setProperty ("song", song.joinIntoString (","), nullptr);
        root.setProperty ("songLoop", songLoop, nullptr);
    }
    for (int i = 0; i < 16; ++i)
    {
        juce::ValueTree s ("Sample");
        s.setProperty ("index", i, nullptr);
        encodeSlot (slots[(size_t) i], s);
        root.appendChild (s, nullptr);
        juce::ValueTree p ("Pattern");
        p.setProperty ("index", i, nullptr);
        encodePattern (patterns[(size_t) i], p);
        root.appendChild (p, nullptr);
    }
    return root;
}

void Device::loadInternal (const juce::ValueTree& root)
{
    if (! root.hasType ("UZ303")) return;
    const juce::ScopedLock sl (lock);
    stopAllVoices();
    stopPattern();
    patternBpm = root.getProperty ("patternBpm", 120.0);
    midiChannel = root.getProperty ("midiCh", 1);
    midiSync = root.getProperty ("midiSync", 0);
    rhythmMap = root.getProperty ("rhythmMap", false);
    protect = root.getProperty ("protect", false);
    extLevel = root.getProperty ("extLevel", 0.8);
    metroLevel = root.getProperty ("metro", 0.6);
    auto card = root.getProperty ("card").toString();
    songSteps.clear();
    for (auto& v : juce::StringArray::fromTokens (root.getProperty ("song").toString(), ",", ""))
        if (v.trim().isNotEmpty() && songSteps.size() < (size_t) kMaxSongSteps)
            songSteps.push_back (juce::jlimit (-1, kNumSlots - 1, v.trim().getIntValue()));
    songLoop = root.getProperty ("songLoop", false);
    for (int k = 0; k < kNumKnobs; ++k)
    {
        float v = root.getProperty ("knob" + juce::String (k), knobVal[k]);
        knobVal[k] = v;
        knobs[(size_t) k].store (v);
    }
    for (auto c : root)
    {
        int i = c.getProperty ("index", -1);
        if (i < 0 || i >= 16) continue;
        if (c.hasType ("Sample")) { slots[(size_t) i].clear(); decodeSlot (slots[(size_t) i], c); }
        else if (c.hasType ("Pattern")) { patterns[(size_t) i] = Pattern(); decodePattern (patterns[(size_t) i], c); }
    }
    if (card.isNotEmpty() && juce::File::isAbsolutePath (card)) cardFolder = juce::File (card);
    readCard();
    publish();
}

// ---- projects: everything in one file --------------------------------------
juce::ValueTree Device::saveProject() const
{
    juce::ValueTree project ("UZ303PROJECT");
    project.setProperty ("version", 1, nullptr);
    auto internal = saveInternal();
    internal.removeProperty ("card", nullptr);
    project.appendChild (internal, nullptr);

    const juce::ScopedLock sl (lock);
    juce::ValueTree card ("Card");
    for (int i = 16; i < 32; ++i)
    {
        juce::ValueTree smp ("Sample");
        smp.setProperty ("index", i, nullptr);
        encodeSlot (slots[(size_t) i], smp);
        card.appendChild (smp, nullptr);
        juce::ValueTree pat ("Pattern");
        pat.setProperty ("index", i, nullptr);
        encodePattern (patterns[(size_t) i], pat);
        card.appendChild (pat, nullptr);
    }
    // the card's backup area (Sample / Pattern Save sets) as it is on disk
    auto backup = cardDir().getChildFile ("backup");
    for (auto& f : backup.findChildFiles (juce::File::findFiles, false, "*.xml"))
    {
        juce::MemoryBlock mb;
        if (! f.loadFileAsData (mb)) continue;
        juce::ValueTree b ("Backup");
        b.setProperty ("name", f.getFileName(), nullptr);
        b.setProperty ("data", juce::var (mb), nullptr);
        card.appendChild (b, nullptr);
    }
    project.appendChild (card, nullptr);
    return project;
}

bool Device::loadProject (const juce::ValueTree& project, const juce::File& newCardFolder)
{
    if (! project.hasType ("UZ303PROJECT")) return false;
    auto internal = project.getChildWithName ("UZ303");
    if (! internal.isValid()) return false;

    // unpack the project's memory card into its own folder (the old card stays untouched)
    newCardFolder.deleteRecursively();
    newCardFolder.createDirectory();
    auto card = project.getChildWithName ("Card");
    juce::ValueTree pats ("CardPatterns");
    for (auto c : card)
    {
        if (c.hasType ("Sample"))
        {
            const int i = c.getProperty ("index", -1);
            if (i < 16 || i >= 32 || ! (bool) c.getProperty ("used", false)) continue;
            if (auto xml = c.createXml())
                xml->writeTo (newCardFolder.getChildFile ("sample_" + juce::String (i).paddedLeft ('0', 2) + ".xml"));
        }
        else if (c.hasType ("Pattern"))
            pats.appendChild (c.createCopy(), nullptr);
        else if (c.hasType ("Backup"))
        {
            const auto name = juce::File::createLegalFileName (c.getProperty ("name").toString());
            if (auto* mb = c.getProperty ("data").getBinaryData(); mb != nullptr && name.endsWithIgnoreCase (".xml"))
            {
                auto dir = newCardFolder.getChildFile ("backup");
                dir.createDirectory();
                dir.getChildFile (name).replaceWithData (mb->getData(), mb->getSize());
            }
        }
    }
    if (auto xml = pats.createXml()) xml->writeTo (newCardFolder.getChildFile ("patterns.xml"));

    auto tree = internal.createCopy();
    tree.setProperty ("card", newCardFolder.getFullPathName(), nullptr);
    loadInternal (tree);           // internal memory + settings, then reads the new card
    {
        const juce::ScopedLock sl (lock);
        resetTransientModes();
        patternSelect = false;
        currentSlot = 0;
        currentIsExt = false;
        publish();
    }
    return true;
}

bool Device::exportSample (int slot, const juce::File& file)
{
    const juce::ScopedLock sl (lock);
    if (slot < 0 || slot >= kNumSlots) return false;
    const auto& s = slots[(size_t) slot];
    if (! s.used || s.frames() < 2) return false;
    const int64_t st = juce::jlimit<int64_t> (0, s.frames() - 1, s.start);
    const int64_t en = juce::jlimit<int64_t> (st + 1, s.frames(), s.end > st ? s.end : s.frames());
    juce::AudioBuffer<float> b (s.channels, (int) (en - st));
    for (int c = 0; c < s.channels; ++c)
        b.copyFrom (c, 0, s.data[c].data() + st, (int) (en - st));
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> os (file.createOutputStream().release());
    if (os == nullptr) return false;
    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (s.rate)
                                                .withNumChannels (s.channels).withBitsPerSample (24));
    return writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

int Device::getCurrentSlot()
{
    const juce::ScopedLock sl (lock);
    return currentIsExt ? -1 : currentSlot;
}

// ---- SmartMedia emulation: banks C/D + backup area live in a folder ----------
juce::File Device::cardDir() const { return cardFolder; }

int Device::getPatternBars (int slot) const
{
    const juce::ScopedLock sl (lock);
    const auto& p = patterns[(size_t) juce::jlimit (0, kNumSlots - 1, slot)];
    return p.used ? p.bars : 0;
}

void Device::setCardFolder (const juce::File& f)
{
    const juce::ScopedLock sl (lock);
    cardFolder = f;
    readCard();
}

void Device::writeCardSlot (int slot)
{
    // slot -1 = card patterns
    if (slot >= 0 && ! isCard (slot)) return;
    juce::ValueTree t;
    juce::File file;
    if (slot < 0)
    {
        t = juce::ValueTree ("CardPatterns");
        for (int i = 16; i < 32; ++i)
        {
            juce::ValueTree p ("Pattern");
            p.setProperty ("index", i, nullptr);
            encodePattern (patterns[(size_t) i], p);
            t.appendChild (p, nullptr);
        }
        file = cardDir().getChildFile ("patterns.xml");
    }
    else
    {
        t = juce::ValueTree ("Sample");
        t.setProperty ("index", slot, nullptr);
        encodeSlot (slots[(size_t) slot], t);
        file = cardDir().getChildFile ("sample_" + juce::String (slot).paddedLeft ('0', 2) + ".xml");
    }
    // write in the background so the audio thread never waits for the disk
    juce::Thread::launch ([t, file] {
        file.getParentDirectory().createDirectory();
        if (auto xml = t.createXml()) xml->writeTo (file);
    });
}

void Device::readCard()
{
    auto dir = cardDir();
    for (int i = 16; i < 32; ++i)
    {
        stopSlot (i);
        slots[(size_t) i].clear();
        patterns[(size_t) i] = Pattern();
    }
    if (! dir.isDirectory()) return;
    for (int i = 16; i < 32; ++i)
    {
        auto f = dir.getChildFile ("sample_" + juce::String (i).paddedLeft ('0', 2) + ".xml");
        if (auto xml = juce::XmlDocument::parse (f))
            decodeSlot (slots[(size_t) i], juce::ValueTree::fromXml (*xml));
    }
    if (auto xml = juce::XmlDocument::parse (dir.getChildFile ("patterns.xml")))
    {
        auto t = juce::ValueTree::fromXml (*xml);
        for (auto c : t)
        {
            int i = c.getProperty ("index", -1);
            if (i >= 16 && i < 32) decodePattern (patterns[(size_t) i], c);
        }
    }
}

bool Device::backupExists (bool pat, int set) const
{
    return cardDir().getChildFile ("backup").getChildFile ((pat ? "P" : "S") + juce::String (set + 1) + ".xml").existsAsFile();
}

void Device::saveBackupSet (bool pat, int set)
{
    juce::ValueTree t ("Backup");
    for (int i = 0; i < 16; ++i)
    {
        juce::ValueTree c (pat ? "Pattern" : "Sample");
        c.setProperty ("index", i, nullptr);
        if (pat) encodePattern (patterns[(size_t) i], c);
        else encodeSlot (slots[(size_t) i], c);
        t.appendChild (c, nullptr);
    }
    auto f = cardDir().getChildFile ("backup").getChildFile ((pat ? "P" : "S") + juce::String (set + 1) + ".xml");
    juce::Thread::launch ([t, f] {
        f.getParentDirectory().createDirectory();
        if (auto xml = t.createXml()) xml->writeTo (f);
    });
}

void Device::loadBackupSet (bool pat, int set)
{
    auto f = cardDir().getChildFile ("backup").getChildFile ((pat ? "P" : "S") + juce::String (set + 1) + ".xml");
    auto xml = juce::XmlDocument::parse (f);
    if (! xml) { showTemp ("Err", 2.0); return; }
    auto t = juce::ValueTree::fromXml (*xml);
    stopAllVoices();
    for (auto c : t)
    {
        int i = c.getProperty ("index", -1);
        if (i < 0 || i >= 16) continue;
        if (pat) decodePattern (patterns[(size_t) i], c);
        else decodeSlot (slots[(size_t) i], c);
    }
}

bool Device::importAudioFile (const juce::File& file, int bank, int pad)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (file));
    if (! r) return false;
    const int ch = r->numChannels > 1 ? 2 : 1;
    const int64_t maxFrames = (int64_t) (r->sampleRate * 60.0 * 10);
    const int64_t n = std::min<int64_t> ((int64_t) r->lengthInSamples, maxFrames);
    if (n < (int64_t) (0.1 * r->sampleRate)) return false;
    juce::AudioBuffer<float> buf (ch, (int) n);
    r->read (&buf, 0, (int) n, 0, true, ch > 1);

    SampleSlot s;
    s.used = true;
    s.channels = ch;
    s.grade = 0;
    s.rate = 44100.0;
    const double step = r->sampleRate / 44100.0;
    const int64_t out = (int64_t) ((double) n / step);
    for (int c = 0; c < ch; ++c)
    {
        s.data[c].resize ((size_t) out);
        const float* src = buf.getReadPointer (c);
        for (int64_t i = 0; i < out; ++i)
        {
            double p = (double) i * step;
            int64_t j = (int64_t) p;
            float f = (float) (p - (double) j);
            float a = src[std::min (j, n - 1)], b = src[std::min (j + 1, n - 1)];
            s.data[c][(size_t) i] = std::round ((a + (b - a) * f) * 32767.0f) / 32767.0f;
        }
    }
    s.end = s.frames();
    computeBpmFromLength (s);

    const juce::ScopedLock sl (lock);
    const int slot = slotOf (bank, pad);
    const bool card = isCard (slot);
    if (memoryUsed (card) - slots[(size_t) slot].costUnits() + s.costUnits() > memoryCapacity (card))
    {
        showTemp ("FuL", 2.0);
        publish();
        return false;
    }
    stopSlot (slot);
    slots[(size_t) slot] = std::move (s);
    currentSlot = slot;
    currentIsExt = false;
    writeCardSlot (slot);
    showTemp (bpmText (slots[(size_t) slot].bpm), 1.5);
    publish();
    return true;
}

} // namespace uz
