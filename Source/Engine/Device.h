#pragma once
// Mr. Recko UZ-303 -- complete device emulation (state machine + audio engine).
//
// The behaviour follows the SP-303 Owner's Manual: sampling, auto sampling,
// resampling, sample modes (gate/loop/reverse/hold), markers, truncate,
// level / start / end edit, BPM + time modify, the single effect slot with
// per-pad assignment, effect grab, the pattern sequencer (loop recording,
// overdub, quantize, erase), delete / delete all / exchange, memory card
// banks with backup sets, MIDI note map, power-on key combinations.
//
// Threading: every public method locks `lock`; the audio thread calls
// processBlock() which locks it too.  The UI reads the published snapshot
// (atomics) without locking.

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

#include "Effects.h"

namespace uz
{

enum class Btn : int
{
    FxFilter, FxPitch, FxDelay, FxMfx, FxVinyl, FxIsolator, StartEndLevel, TimeBpm,
    PatternSelect, Length, Quantize, TapTempo,
    Cancel, Remain, LongLofi, Stereo, Gate, Loop, Reverse,
    Del, Rec, Resample, Mark, BankA, BankB, BankC, BankD,
    Pad1, Pad2, Pad3, Pad4, Pad5, Pad6, Pad7, Pad8, Hold, ExtSource,
    Count
};
constexpr int kNumBtns = (int) Btn::Count;

const char* btnId (Btn b);            // matches the ids in layout.json
Btn btnFromId (const juce::String& id);

enum class Led : uint8_t { Off = 0, On, Blink, BlinkFast, BlinkLong, BlinkShort };

enum Knob { KVolume = 0, KCtrl1, KCtrl2, KCtrl3, KMicLevel, kNumKnobs };

constexpr int kNumSlots = 32;     // 4 banks x 8 pads
constexpr int kExtTarget = 32;    // EXT SOURCE pad
constexpr int kPPQ = 96;

struct SampleSlot
{
    bool used = false;
    std::vector<float> data[2];
    int channels = 1;
    int grade = 0;               // 0 standard, 1 long, 2 lo-fi
    double rate = 44100.0;       // storage rate
    int64_t start = 0, end = 0;  // frames
    bool mark = false;
    bool gate = false, loop = false, reverse = false;
    int level = 127;
    double bpm = 0.0;            // 0 = not set
    int timeMode = 0;            // 0 off, 1 fixed BPM, 2 follow pattern ("Ptn")
    double timeBpm = 0.0;
    bool fx = false;             // effect assigned to this pad
    int64_t frames() const { return (int64_t) data[0].size(); }
    double costUnits() const;    // memory cost in "standard mono samples"
    void clear();
};

struct PatEvent
{
    int tick = 0;
    uint8_t target = 0;    // 0..31 sample slot, 32 EXT SOURCE
    bool on = true;
    uint8_t vel = 127;
    int pass = -1;         // recording pass that created it (to avoid instant re-trigger)
};

struct Pattern
{
    bool used = false;
    int bars = 1;
    int quantize = 0;      // 0 off, 1 = 4, 2 = 8, 3 = 8-3, 4 = 16
    std::vector<PatEvent> events;
    int lengthTicks() const { return bars * 4 * kPPQ; }
};

struct DisplaySnapshot
{
    char text[4] { ' ', ' ', ' ', 0 };
    bool dot[3] { false, false, false };
    bool dotsBlink = false;
    bool textBlink = false;
};

class Device
{
public:
    Device();
    ~Device();

    // ---- host -------------------------------------------------------------
    void prepare (double sampleRate, int blockSize);
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi,
                       bool hostPlaying, double hostBpm, double hostPpq);

    // ---- panel ------------------------------------------------------------
    void press (Btn b, float velocity = 1.0f);   // velocity: pads played from a MIDI controller
    void flashText (const juce::String& text, double seconds = 1.0);   // short message on the display
    void release (Btn b);
    void setKnob (int knob, float value01);
    float getKnob (int knob) const { return knobs[(size_t) knob].load(); }
    void togglePower();
    bool isPowered() const { return powered.load(); }

    // ---- snapshot for the UI (lock free) ------------------------------------
    // ---- inspection (tests) ---------------------------------------------------
    int getPlayingPattern();
    double getPatternTempo();
    double getSequencerTick();
    juce::Range<int64_t> getSamplePoints (int slot);
    int getMidiSyncMode();
    Led getLed (Btn b) const { return (Led) leds[(size_t) b].load (std::memory_order_relaxed); }
    DisplaySnapshot getDisplay() const;
    bool getPeak() const { return peakHold.load() > 0; }
    bool isPressed (Btn b) const { return held[(size_t) b].load(); }

    // ---- data ---------------------------------------------------------------
    juce::ValueTree saveInternal() const;          // internal memory + settings
    void loadInternal (const juce::ValueTree& t);
    bool importAudioFile (const juce::File& f, int bank, int pad);  // drag & drop
    // a project = internal memory, settings, memory card banks C/D and its backup area
    juce::ValueTree saveProject() const;
    bool loadProject (const juce::ValueTree& project, const juce::File& newCardFolder);
    bool exportSample (int slot, const juce::File& wavFile);   // Start..End of the pad, 24-bit WAV
    int getCurrentSlot();                                      // current pad (-1 = EXT SOURCE)
    void setCardFolder (const juce::File& folder);
    juce::File getCardFolder() const { return cardFolder; }
    void loadFactoryContent();
    int getSampleBank() const { return sampleBankUi.load(); }
    int getPatternBars (int slot) const;   // 0 = empty pattern
    // false: the dry input is not monitored on the output while sampling (used when the
    // input is the computer's own audio, which the user already hears)
    void setInputMonitor (bool on) { inputMonitor.store (on); }
    // samples between rendering and hearing (driver latency + one buffer); makes MARK hit
    // the spot you heard.  0 = offline (tests).
    void setOutputLatency (int samples) { outputLatency.store (std::max (0, samples)); }
    // MARK snaps the Start Point to the attack of a hit and the End Point to just before the next one
    void setMarkSnap (bool on) { markSnap.store (on); }

    // ---- song (pattern arranger): patterns played one after another, seamlessly ----
    // steps: pattern index 0..31 (P1 = A-1 ... P32 = D-8), -1 = empty step (one bar of rest)
    static constexpr int kMaxSongSteps = 256;
    void setSong (const std::vector<int>& steps);
    std::vector<int> getSong() const;
    bool playSong (int fromStep = 0);      // false: nothing to play / unit busy
    void stopSong();                       // = PATTERN STOP
    void setSongLoop (bool on);
    bool getSongLoop() const;
    bool isSongPlaying() const { return songPosUi.load() >= 0; }
    int getSongStep() const { return songPosUi.load(); }        // -1 = not playing
    float getSongStepProgress() const { return songProgressUi.load(); }
    int getSongStepBars (int step) const;                       // bars a step lasts (0 = skipped)
    double getSongSeconds() const;                              // one pass at the current tempo
    // offline rendering (song export): copy samples, patterns, song, tempo, knobs and effect
    void copyStateFrom (const Device& other);
    bool getMarkSnap() const { return markSnap.load(); }

private:
    struct Voice
    {
        bool active = false;
        int slot = -1;
        double pos = 0.0;
        double inc = 1.0;
        float gain = 1.0f;
        float env = 0.0f;       // click-free attack/release
        bool releasing = false;
        bool gateHeld = false;
        bool holdLatched = false;
        bool fromPattern = false;
        int64_t age = 0;
        int cost = 1;           // voices used (stereo = 2)
        // time modify (granular)
        bool tm = false;
        double tmSrc = 0.0;     // position in source
        double tmRate = 1.0;    // timeline speed
        double grainPh = 0.0;
        double grainStart[2] { 0.0, 0.0 };
    };

    enum class Mode
    {
        Normal,
        RecStandby, RecArmed, Recording, AutoReady,
        AutoLevel,
        ResampleSource, ResampleDest, ResampleArmed, Resampling,
        DelSelect, DelConfirm,
        DelAllSelect, DelAllConfirm,
        ChgSelect1, ChgSelect2, ChgConfirm,
        TruncConfirm,
        PatRecStandby, PatRecArmed, PatCountIn, PatRecording,
        FormatSelect, FormatConfirm,
        SaveSelect, SaveConfirm, LoadSelect, LoadConfirm,
        Busy,
        PowerOnInit, MidiSyncSet
    };

    // ---- helpers ---------------------------------------------------------------
    void doPress (Btn b);
    void doRelease (Btn b);
    void padPress (int pad);
    void padRelease (int pad);
    void bankPress (int bank);
    void effectButton (Btn b);
    void knobMoved (int knob, float v, float old);

    int slotOf (int bank, int pad) const { return bank * 8 + pad; }
    SampleSlot* currentSample();
    bool isCard (int slot) const { return slot >= 16 && slot < 32; }
    double memoryCapacity (bool card) const;
    double memoryUsed (bool card) const;

    void triggerSlot (int slot, bool fromPattern, float vel = 1.0f);
    void releaseSlot (int slot, bool fromPattern);
    void stopSlot (int slot);
    void stopAllVoices();
    int voicesInUse() const;
    void stealVoices (int needed);
    bool slotPlaying (int slot) const;
    double voicePlayPosition (int slot) const;   // frames in source of most recent voice
    float renderVoice (Voice& v, float& outR);

    void startSampling (bool resample);
    void finishSampling (bool playAfter);
    void startBusy (double seconds, std::function<void()> fn, bool padsAnim = true);

    void startPattern (int index);
    void stopPattern();
    double heardPosition (int slot) const;
    int64_t snapMarkStart (const SampleSlot& s, int64_t pos) const;
    int64_t snapMarkEnd (const SampleSlot& s, int64_t pos) const;
    void applyMarks (SampleSlot& s, int64_t first, int64_t second);
    void locatePattern (double tick);
    void seqAdvance();
    void seqTriggerEvent (const PatEvent& e);
    void recordPatternEvent (int target, bool on);
    void finishPatternRecording();
    double currentTempo() const;
    double slotEffectiveBpm (const SampleSlot& s) const;

    void showTemp (const juce::String& txt, double seconds = 1.2, bool dots = false);
    void showNumber (int n);
    void setDisplay (const juce::String& txt);
    juce::String idleText();
    void publish();
    void computeLeds (std::array<Led, kNumBtns>& out);
    void updateEffect();
    void applyMarkerBpm (SampleSlot& s);
    void computeBpmFromLength (SampleSlot& s);
    void resetTransientModes();
    void powerOnSequence();
    void handleMidi (const juce::MidiMessage& m);

    void writeCardSlot (int slot);
    void readCard();
    void saveBackupSet (bool patterns, int set);
    void loadBackupSet (bool patterns, int set);
    bool backupExists (bool patterns, int set) const;
    juce::File cardDir() const;

    void encodeSlot (const SampleSlot& s, juce::ValueTree& t) const;
    void decodeSlot (SampleSlot& s, const juce::ValueTree& t) const;
    void encodePattern (const Pattern& p, juce::ValueTree& t) const;
    void decodePattern (Pattern& p, const juce::ValueTree& t) const;

    // ---- state ---------------------------------------------------------------
    mutable juce::CriticalSection lock;
    double sr = 44100.0;
    int64_t clock = 0;            // samples since start

    std::array<SampleSlot, kNumSlots> slots;
    std::array<Pattern, kNumSlots> patterns;
    std::array<Voice, 8> voices;

    std::atomic<bool> powered { true };
    bool booting = false;
    int64_t bootUntil = 0;

    Mode mode = Mode::Normal;
    int sampleBank = 0, patternBank = 0;
    std::atomic<int> sampleBankUi { 0 };
    std::atomic<bool> inputMonitor { true };
    bool patternSelect = false;
    int currentSlot = 0;
    bool currentIsExt = false;

    // effect
    EffectProcessor fxProc;
    FxType fxType = FxType::None;     // the effect currently selected
    bool fxEnabled = false;
    int mfxType = 1;
    bool fxAll = false;
    bool extFx = false;
    bool grabActive = false;
    Btn grabButton = Btn::FxFilter;
    bool mfxHeld = false, mfxTurned = false;

    // edit modes
    bool startEndLevelOn = false;
    bool timeBpmOn = false;
    bool lengthOn = false, quantizeOn = false;
    float editKnobRef[kNumKnobs] {};
    bool editKnobMoved[kNumKnobs] {};
    int64_t editStart = 0, editEnd = 0;
    double editBpm = 0;

    // marker
    int markState = 0;            // 0 idle, 1 waiting for end, 2 waiting end (end-only)
    int64_t markStart = 0;
    bool markHeldWithPad = false;

    // sampling
    int recSlot = -1;
    int recGrade = 0;
    bool recStereo = false;
    double recPresetBpm = 0;
    std::vector<float> recBuf[2];
    int64_t recFrames = 0;
    double recMemBase = 0.0;
    float fxKnob[3] { 0.5f, 0.5f, 0.5f };
    double freePhase = 0.0;
    double inputLevel = 0.8;
    int autoLevel = 0;            // 0..8 auto sampling threshold
    bool resampleMode = false;
    int resampleSource = -1;
    double resampleLevel = 0.8;

    // ext source
    bool extOn = false, extGateHeld = false, extStereo = true, extGate = false;
    double extLevel = 0.8;
    float extEnv = 0.0f;

    bool hold = false;

    // tap tempo
    int64_t tapTimes[4] {};
    int tapCount = 0;

    // pattern sequencer
    double patternBpm = 120.0;
    int playingPattern = -1;
    double seqTick = 0.0;
    size_t seqIndex = 0;
    int seqPass = 0;
    int recPattern = -1;
    Pattern recWork;
    int countInTicks = 0;
    double metroLevel = 0.6;
    float metroEnv = 0.0f, metroFreq = 1000.0f, metroPh = 0.0f;
    bool erasing = false;
    int erasingTarget = -1;
    std::array<bool, 33> recHeld {};
    int specifiedPattern = -1;    // REMAIN + pad (MIDI sync)

    // song
    std::vector<int> songSteps;
    bool songActive = false, songLoop = false;
    int songPos = 0;
    std::atomic<int> songPosUi { -1 };
    std::atomic<float> songProgressUi { 0.0f };
    int songStepTicks (int step) const;
    int songLastStep() const;
    void songEnter (int step);
    bool songNext();
    int lastPattern = 0;          // last pattern played (MIDI Start without a specified pattern)
    bool hostWasPlaying = false;
    bool tempoSynced = false;      // pattern tempo follows MIDI clock / host
    double syncRate = 1.0;         // phase-lock nudge for the playing pattern
    double syncOffset = 0.0;       // pattern position minus master position (ticks)
    bool syncLocked = false;
    float pressVelocity = 1.0f;
    bool markBpmSet = false;       // BPM set between the two MARK presses
    double blockWallMs = 0.0;      // when the last audio block started (for MARK timing)
    int lastBlockLen = 0;
    std::atomic<int> outputLatency { 0 };   // samples from render to speaker (0 = offline)
    std::atomic<bool> markSnap { true };    // MARK snaps to hits / zero crossings

    // del/exchange/format/backup
    int selSlotA = -1, selSlotB = -1, selBank = -1, selArea = -1;

    // busy
    int64_t busyUntil = 0;
    int64_t busyStartedAt = 0;
    bool busyPadsAnim = true;
    std::function<void()> busyFn;
    Mode modeAfterBusy = Mode::Normal;

    // display
    juce::String dispText { "303" };
    juce::String tempText;
    int64_t tempUntil = 0;
    bool tempDots = false;

    // knobs and buttons
    std::array<std::atomic<float>, kNumKnobs> knobs;
    float knobVal[kNumKnobs] {};
    std::array<std::atomic<bool>, kNumBtns> held {};
    bool heldInt[kNumBtns] {};
    std::array<std::atomic<uint8_t>, kNumBtns> leds {};
    std::atomic<uint32_t> dispPacked { 0 };
    std::atomic<uint8_t> dispFlags { 0 };
    std::atomic<int> peakHold { 0 };
    std::atomic<bool> powerToggleRequested { false };

    // output stage
    float compEnv = 0.0f, compGain = 1.0f;
    float dcL = 0, dcR = 0;

    // MIDI
    int midiChannel = 1;
    int midiSync = 0;             // 0 Aut, 1 tMp, 2 oFF
    bool rhythmMap = false;       // notes 95..127 when used as rhythm module
    bool protect = false;

    juce::File cardFolder;
    juce::Random rng;
};

} // namespace uz
