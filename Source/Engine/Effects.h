#pragma once
// Mr. Recko UZ-303 -- the single DSP effect processor (26 algorithms).
//
// Exactly one effect can run at a time, like the original hardware.  Every
// algorithm maps its three parameters to CTRL 1-3 (normalised 0..1).
#include <array>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace uz
{

enum class FxType : int
{
    None = 0,
    FilterDrive, Pitch, Delay, VinylSim, Isolator,
    // MFX 1..21
    Reverb, TapeEcho, Chorus, Flanger, Phaser, TremoloPan, Distortion, Overdrive, Fuzz, Wah,
    LowBoost, Comp, Equalizer, LoFi, NoiseGen, RadioTuning, Slicer, RingMod, ChromaticPS,
    VoiceTrans, CCanceler,
    Count
};

inline FxType mfxToType (int mfxNumber) { return (FxType) ((int) FxType::Reverb + mfxNumber - 1); }
inline bool isMfx (FxType t) { return (int) t >= (int) FxType::Reverb; }

struct FxContext
{
    double sampleRate = 44100.0;
    double tempo = 120.0;        // BPM used for synced effects (delay, slicer)
    double barPhase = 0.0;       // 0..1 position within the current measure (for slicer sync)
};

class Effect
{
public:
    virtual ~Effect() = default;
    virtual void prepare (double sr) { sampleRate = sr; reset(); }
    virtual void reset() {}
    // params in 0..1 (knob positions)
    virtual void setParams (float c1, float c2, float c3, const FxContext& ctx) { p1 = c1; p2 = c2; p3 = c3; context = ctx; }
    virtual void process (float& l, float& r) = 0;

protected:
    double sampleRate = 44100.0;
    float p1 = 0.5f, p2 = 0.5f, p3 = 0.5f;
    FxContext context;
};

class EffectProcessor
{
public:
    EffectProcessor();
    void prepare (double sampleRate);
    void setType (FxType t);
    FxType getType() const { return type; }
    void setParams (float c1, float c2, float c3, const FxContext& ctx);
    void process (float& l, float& r);   // in-place, wet path
    void reset();

    // 3-character display text for a knob value, plus the parameter abbreviation
    static std::string formatValue (FxType t, int knob, float v);
    static std::string paramName (FxType t, int knob);
    static double delayNoteBeats (float v, int* index = nullptr);

private:
    std::array<std::unique_ptr<Effect>, (size_t) FxType::Count> fx;
    FxType type = FxType::None;
    // smooth crossfade when switching algorithms
    float fade = 1.0f;
};

} // namespace uz
