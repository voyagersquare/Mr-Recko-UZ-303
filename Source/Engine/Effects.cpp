#include "Effects.h"

#include <algorithm>
#include <cstdio>
#include <random>

namespace uz
{
namespace
{
constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717958f;

inline float clamp01 (float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }
inline float lerp (float a, float b, float t) { return a + (b - a) * t; }
inline float dbToGain (float db) { return std::pow (10.0f, db / 20.0f); }
inline float expMap (float v, float lo, float hi) { return lo * std::pow (hi / lo, v); }

// ---------------------------------------------------------------- helpers
struct OnePole
{
    float z = 0, a = 0;
    void setLP (float fc, double sr) { a = std::exp (-kTwoPi * fc / (float) sr); }
    float lp (float x) { z = x + a * (z - x); return z; }
    float hp (float x) { return x - lp (x); }
    void reset() { z = 0; }
};

// Topology preserving state variable filter
struct Svf
{
    float ic1 = 0, ic2 = 0, g = 0, k = 1, a1 = 0, a2 = 0, a3 = 0;
    void set (float fc, float q, double sr)
    {
        fc = std::min (fc, (float) sr * 0.45f);
        g = std::tan (kPi * fc / (float) sr);
        k = 1.0f / std::max (q, 0.05f);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
    // returns lp, writes bp/hp
    float tick (float x, float* bp = nullptr, float* hp = nullptr)
    {
        float v3 = x - ic2;
        float v1 = a1 * ic1 + a2 * v3;
        float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2 * v1 - ic1;
        ic2 = 2 * v2 - ic2;
        if (bp) *bp = v1;
        if (hp) *hp = x - k * v1 - v2;
        return v2;
    }
    void reset() { ic1 = ic2 = 0; }
};

struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void peak (float fc, float q, float db, double sr)
    {
        float A = std::pow (10.f, db / 40.f), w = kTwoPi * fc / (float) sr, al = std::sin (w) / (2 * q);
        float a0 = 1 + al / A;
        b0 = (1 + al * A) / a0; b1 = -2 * std::cos (w) / a0; b2 = (1 - al * A) / a0;
        a1 = -2 * std::cos (w) / a0; a2 = (1 - al / A) / a0;
    }
    void lowShelf (float fc, float db, double sr)
    {
        float A = std::pow (10.f, db / 40.f), w = kTwoPi * fc / (float) sr, c = std::cos (w), s = std::sin (w);
        float al = s / 2 * std::sqrt (2.f), sq = 2 * std::sqrt (A) * al;
        float a0 = (A + 1) + (A - 1) * c + sq;
        b0 = A * ((A + 1) - (A - 1) * c + sq) / a0; b1 = 2 * A * ((A - 1) - (A + 1) * c) / a0;
        b2 = A * ((A + 1) - (A - 1) * c - sq) / a0; a1 = -2 * ((A - 1) + (A + 1) * c) / a0;
        a2 = ((A + 1) + (A - 1) * c - sq) / a0;
    }
    void highShelf (float fc, float db, double sr)
    {
        float A = std::pow (10.f, db / 40.f), w = kTwoPi * fc / (float) sr, c = std::cos (w), s = std::sin (w);
        float al = s / 2 * std::sqrt (2.f), sq = 2 * std::sqrt (A) * al;
        float a0 = (A + 1) - (A - 1) * c + sq;
        b0 = A * ((A + 1) + (A - 1) * c + sq) / a0; b1 = -2 * A * ((A - 1) + (A + 1) * c) / a0;
        b2 = A * ((A + 1) + (A - 1) * c - sq) / a0; a1 = 2 * ((A - 1) - (A + 1) * c) / a0;
        a2 = ((A + 1) - (A - 1) * c - sq) / a0;
    }
    void bandpass (float fc, float q, double sr)
    {
        float w = kTwoPi * fc / (float) sr, al = std::sin (w) / (2 * q), a0 = 1 + al;
        b0 = al / a0; b1 = 0; b2 = -al / a0; a1 = -2 * std::cos (w) / a0; a2 = (1 - al) / a0;
    }
    float tick (float x)
    {
        float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() { z1 = z2 = 0; }
};

struct DelayLine
{
    std::vector<float> buf;
    int w = 0;
    void init (int n) { buf.assign ((size_t) std::max (n, 4), 0.0f); w = 0; }
    void push (float x) { buf[(size_t) w] = x; if (++w >= (int) buf.size()) w = 0; }
    // d samples ago (fractional)
    float read (float d) const
    {
        const int n = (int) buf.size();
        d = std::clamp (d, 1.0f, (float) n - 2);
        float rp = (float) w - d;
        while (rp < 0) rp += (float) n;
        int i0 = (int) rp;
        float f = rp - (float) i0;
        int i1 = i0 + 1 >= n ? 0 : i0 + 1;
        return buf[(size_t) i0] + (buf[(size_t) i1] - buf[(size_t) i0]) * f;
    }
    void clear() { std::fill (buf.begin(), buf.end(), 0.0f); }
};

struct Smooth
{
    float v = 0, c = 0.001f;
    void set (double sr, float ms = 20.f) { c = 1.0f - std::exp (-1.0f / (float) (ms * 0.001 * sr)); }
    float operator() (float target) { v += (target - v) * c; return v; }
};

struct EnvFollower
{
    float env = 0, att = 0, rel = 0;
    void set (float attMs, float relMs, double sr)
    {
        att = std::exp (-1.0f / (attMs * 0.001f * (float) sr));
        rel = std::exp (-1.0f / (relMs * 0.001f * (float) sr));
    }
    float tick (float x)
    {
        x = std::fabs (x);
        env = x > env ? att * env + (1 - att) * x : rel * env + (1 - rel) * x;
        return env;
    }
};

// Granular pitch shifter (two overlapping read heads) -- grainy like old DSPs
struct GrainShifter
{
    DelayLine d;
    float phase = 0;
    float window = 2048;
    void init (double sr, float winMs = 60.f)
    {
        window = (float) (winMs * 0.001 * sr);
        d.init ((int) (window * 2 + 16));
        phase = 0;
    }
    float tick (float x, float ratio)
    {
        d.push (x);
        // delay sweeps from window..0 (ratio>1) or 0..window (ratio<1)
        phase += (1.0f - ratio) / window;
        phase -= std::floor (phase);
        float ph2 = phase + 0.5f; ph2 -= std::floor (ph2);
        float d1 = phase * window + 2, d2 = ph2 * window + 2;
        float w1 = std::sin (kPi * phase), w2 = std::sin (kPi * ph2);
        return d.read (d1) * w1 * w1 + d.read (d2) * w2 * w2;
    }
    void clear() { d.clear(); }
};

inline float softClip (float x) { return std::tanh (x); }

// ================================================================== effects
struct FilterDrive : Effect
{
    Svf f1[2], f2[2];
    Smooth sc, sr_, sd;
    void reset() override
    {
        for (auto& f : f1) f.reset();
        for (auto& f : f2) f.reset();
        sc.set (sampleRate); sr_.set (sampleRate); sd.set (sampleRate);
        sc.v = p1; sr_.v = p2; sd.v = p3;
    }
    void process (float& l, float& r) override
    {
        float c = sc (p1), res = sr_ (p2), dr = sd (p3);
        float fc = expMap (c, 40.f, 16000.f);
        float q = 0.55f + res * res * 11.0f;
        float drive = 1.0f + dr * dr * 24.0f;
        float comp = 1.0f / (1.0f + dr * 2.2f);
        for (int ch = 0; ch < 2; ++ch)
        {
            f1[ch].set (fc, 0.707f, sampleRate);
            f2[ch].set (fc, q, sampleRate);
            float& s = ch == 0 ? l : r;
            float x = softClip (s * drive) * (1.0f + dr);
            x = f2[ch].tick (f1[ch].tick (x));
            s = softClip (x * 1.2f) * comp * 1.1f;
        }
    }
};

struct PitchShift : Effect
{
    GrainShifter g[2];
    float fb[2] { 0, 0 };
    void reset() override { for (auto& s : g) s.init (sampleRate, 70.f); fb[0] = fb[1] = 0; }
    void process (float& l, float& r) override
    {
        float semis = std::round ((p1 - 0.5f) * 48.0f);
        float ratio = std::pow (2.0f, semis / 12.0f);
        float feedback = p2 * 0.85f;
        float bal = p3; // 0 direct .. 1 effect
        float in[2] { l, r };
        for (int ch = 0; ch < 2; ++ch)
        {
            float y = g[ch].tick (in[ch] + fb[ch] * feedback, ratio);
            fb[ch] = y;
            float o = in[ch] * (1 - bal) + y * bal;
            (ch == 0 ? l : r) = o;
        }
    }
};

struct Delay : Effect
{
    DelayLine d[2];
    Smooth st;
    OnePole damp[2];
    void reset() override
    {
        for (auto& x : d) x.init ((int) (1.6 * sampleRate));
        st.set (sampleRate, 120.f);
        st.v = (float) (EffectProcessor::delayNoteBeats (p1) * 60.0 / context.tempo * sampleRate);
        for (auto& x : damp) { x.reset(); x.setLP (7000.f, sampleRate); }
    }
    void process (float& l, float& r) override
    {
        double beats = EffectProcessor::delayNoteBeats (p1);
        double ms = beats * 60000.0 / std::max (40.0, context.tempo);
        while (ms > 1450.0) ms *= 0.5;
        float ds = st ((float) (ms * 0.001 * sampleRate));
        float fbk = p2 * 0.92f;
        float lev = p3;
        float in[2] { l, r };
        for (int ch = 0; ch < 2; ++ch)
        {
            float y = d[ch].read (ds);
            d[ch].push (in[ch] + damp[ch].lp (y) * fbk);
            (ch == 0 ? l : r) = in[ch] + y * lev * 1.2f;
        }
    }
};

struct VinylSim : Effect
{
    EnvFollower env;
    DelayLine wow[2];
    OnePole hp[2], lp[2], hissLp;
    float wowPh = 0, flPh = 0;
    std::minstd_rand rng { 303 };
    float crackleEnv = 0, crackleSign = 1;
    float gainState = 1;
    void reset() override
    {
        env.set (1.5f, 90.f, sampleRate);
        for (auto& w : wow) w.init ((int) (0.05 * sampleRate));
        for (auto& h : hp) { h.reset(); h.setLP (45.f, sampleRate); }
        for (auto& h : lp) { h.reset(); h.setLP (11500.f, sampleRate); }
        hissLp.setLP (5000.f, sampleRate);
        gainState = 1;
    }
    float rnd() { return std::uniform_real_distribution<float> (-1.f, 1.f) (rng); }
    void process (float& l, float& r) override
    {
        // compressor: the famous pumping "glue"
        float amount = p1;
        float lvl = env.tick (0.5f * (l + r)) + 1e-6f;
        float thresh = dbToGain (-6.0f - 26.0f * amount);
        float ratio = 1.0f + amount * 9.0f;
        float g = 1.0f;
        if (lvl > thresh) g = std::pow (lvl / thresh, 1.0f / ratio - 1.0f);
        float makeup = dbToGain (amount * 16.0f);
        gainState += (g - gainState) * (g < gainState ? 0.02f : 0.0009f);
        // wow & flutter
        float wf = p3;
        wowPh += 0.55f / (float) sampleRate; if (wowPh > 1) wowPh -= 1;
        flPh += 7.5f / (float) sampleRate; if (flPh > 1) flPh -= 1;
        float mod = (std::sin (kTwoPi * wowPh) * 1.0f + std::sin (kTwoPi * flPh) * 0.18f) * wf;
        float dly = (float) (0.006 * sampleRate) * (1.0f + mod * 0.9f) + 4;
        // noise: hiss + crackle
        float nl = p2;
        float hiss = hissLp.lp (rnd()) * 0.018f * nl;
        if (crackleEnv < 0.001f && std::uniform_real_distribution<float> (0.f, 1.f) (rng) < 0.00012f * (0.2f + nl * 4))
        {
            crackleEnv = 0.25f + 0.75f * std::uniform_real_distribution<float> (0.f, 1.f) (rng);
            crackleSign = rnd() > 0 ? 1.f : -1.f;
        }
        float crackle = crackleEnv * crackleSign * nl * 0.5f;
        crackleEnv *= 0.82f;
        float in[2] { l, r };
        for (int ch = 0; ch < 2; ++ch)
        {
            wow[ch].push (in[ch]);
            float x = wf > 0.001f ? wow[ch].read (dly) : in[ch];
            x = x * gainState * makeup;
            x = hp[ch].hp (x);
            x = lp[ch].lp (x);
            x = softClip (x * 0.9f) * 1.05f;
            x += hiss + crackle;
            (ch == 0 ? l : r) = x;
        }
    }
};

struct Isolator : Effect
{
    // 4th order Linkwitz-Riley style split via cascaded SVFs
    Svf lo1[2], lo2[2], hi1[2], hi2[2];
    void reset() override
    {
        for (int i = 0; i < 2; ++i)
        {
            lo1[i].set (250.f, 0.707f, sampleRate); lo2[i].set (250.f, 0.707f, sampleRate);
            hi1[i].set (2600.f, 0.707f, sampleRate); hi2[i].set (2600.f, 0.707f, sampleRate);
            lo1[i].reset(); lo2[i].reset(); hi1[i].reset(); hi2[i].reset();
        }
    }
    static float bandGain (float v)
    {
        // centre = 0 dB, full left = kill, full right = +6 dB
        if (v < 0.5f) { float t = v / 0.5f; return t * t * t; }
        return 1.0f + (v - 0.5f) * 2.0f;
    }
    void process (float& l, float& r) override
    {
        float gl = bandGain (p1), gm = bandGain (p2), gh = bandGain (p3);
        float in[2] { l, r };
        for (int ch = 0; ch < 2; ++ch)
        {
            float x = in[ch];
            float low = lo2[ch].tick (lo1[ch].tick (x));
            float rest = x - low;
            float hpOut;
            hi1[ch].tick (rest, nullptr, &hpOut);
            float high; hi2[ch].tick (hpOut, nullptr, &high);
            float mid = rest - high;
            (ch == 0 ? l : r) = low * gl + mid * gm + high * gh;
        }
    }
};

// ------------------------------------------------------------------ MFX
struct ReverbFx : Effect
{
    // Freeverb-like tank
    static constexpr int nc = 8, na = 4;
    DelayLine comb[2][nc], ap[2][na];
    float combLp[2][nc] {};
    int combLen[nc] { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 };
    int apLen[na] { 556, 441, 341, 225 };
    OnePole tone[2];
    void reset() override
    {
        float s = (float) (sampleRate / 44100.0);
        for (int ch = 0; ch < 2; ++ch)
        {
            for (int i = 0; i < nc; ++i) { comb[ch][i].init ((int) ((combLen[i] + ch * 23) * s) + 2); combLp[ch][i] = 0; }
            for (int i = 0; i < na; ++i) ap[ch][i].init ((int) ((apLen[i] + ch * 23) * s) + 2);
            tone[ch].reset();
        }
    }
    void process (float& l, float& r) override
    {
        float fb = 0.70f + p1 * 0.285f;
        float damp = 0.05f + (1.0f - p2) * 0.6f;
        tone[0].setLP (expMap (p2, 1500.f, 16000.f), sampleRate);
        tone[1].a = tone[0].a;
        float in = (l + r) * 0.5f * 0.03f;
        float out[2] {};
        for (int ch = 0; ch < 2; ++ch)
        {
            float acc = 0;
            for (int i = 0; i < nc; ++i)
            {
                auto& d = comb[ch][i];
                float y = d.read ((float) d.buf.size() - 1);
                combLp[ch][i] = y * (1 - damp) + combLp[ch][i] * damp;
                d.push (in + combLp[ch][i] * fb);
                acc += y;
            }
            for (int i = 0; i < na; ++i)
            {
                auto& d = ap[ch][i];
                float b = d.read ((float) d.buf.size() - 1);
                d.push (acc + b * 0.5f);
                acc = b - acc;
            }
            out[ch] = tone[ch].lp (acc);
        }
        l += out[0] * p3 * 2.2f;
        r += out[1] * p3 * 2.2f;
    }
};

struct TapeEcho : Effect
{
    DelayLine d[2];
    OnePole lp[2], hp[2];
    Smooth st;
    float wph = 0;
    void reset() override
    {
        d[0].init ((int) (1.2 * sampleRate));
        for (auto& x : lp) { x.reset(); x.setLP (3800.f, sampleRate); }
        for (auto& x : hp) { x.reset(); x.setLP (120.f, sampleRate); }
        st.set (sampleRate, 400.f);
        st.v = (float) (expMap (1 - p1, 0.06f, 0.75f) * sampleRate);
    }
    void process (float& l, float& r) override
    {
        // REPEAT RATE = tape speed: faster tape => shorter echo
        float ds = st ((float) (expMap (1 - p1, 0.06f, 0.75f) * sampleRate));
        wph += 0.9f / (float) sampleRate; if (wph > 1) wph -= 1;
        float mod = 1.0f + std::sin (kTwoPi * wph) * 0.0035f;
        float fb = p2 * 1.02f;
        float in[2] { l, r };
        float y0 = d[0].read (ds * mod);
        float m = (in[0] + in[1]) * 0.5f;
        float f0 = hp[0].hp (lp[0].lp (y0));
        d[0].push (softClip ((m + f0 * fb) * 1.1f) * 0.92f);
        l = in[0] + y0 * p3 * 1.3f;
        r = in[1] + y0 * p3 * 1.3f;
    }
};

struct Chorus : Effect
{
    DelayLine d[2];
    float ph = 0;
    void reset() override { for (auto& x : d) x.init ((int) (0.05 * sampleRate)); }
    void process (float& l, float& r) override
    {
        float rate = expMap (p2, 0.08f, 6.0f);
        ph += rate / (float) sampleRate; if (ph > 1) ph -= 1;
        float depth = p1 * 0.006f * (float) sampleRate;
        float base = 0.012f * (float) sampleRate;
        float in[2] { l, r };
        for (int ch = 0; ch < 2; ++ch)
        {
            d[ch].push (in[ch]);
            float lfo = std::sin (kTwoPi * (ph + ch * 0.25f));
            float y = d[ch].read (base + depth * (0.5f + 0.5f * lfo));
            (ch == 0 ? l : r) = in[ch] + y * p3 * 1.4f;
        }
    }
};

struct Flanger : Effect
{
    DelayLine d[2];
    float ph = 0, fb[2] {};
    void reset() override { for (auto& x : d) x.init ((int) (0.03 * sampleRate)); fb[0] = fb[1] = 0; }
    void process (float& l, float& r) override
    {
        bool manual = p2 < 0.02f;
        float rate = expMap (p2, 0.05f, 8.0f);
        if (! manual) { ph += rate / (float) sampleRate; if (ph > 1) ph -= 1; }
        float res = p3 * 0.92f;
        float in[2] { l, r };
        for (int ch = 0; ch < 2; ++ch)
        {
            float lfo = 0.5f + 0.5f * std::sin (kTwoPi * (ph + ch * 0.1f));
            float pos = manual ? p1 : (0.15f + lfo * p1 * 0.85f);
            float ds = 1.0f + expMap (pos, 0.0002f, 0.012f) * (float) sampleRate;
            float y = d[ch].read (ds);
            d[ch].push (in[ch] + y * res);
            (ch == 0 ? l : r) = (in[ch] + y) * 0.7f;
        }
    }
};

struct Phaser : Effect
{
    static constexpr int stages = 8;
    float z[2][stages] {}, fb[2] {};
    float ph = 0;
    void reset() override { for (auto& a : z) for (auto& v : a) v = 0; fb[0] = fb[1] = 0; }
    void process (float& l, float& r) override
    {
        bool manual = p2 < 0.02f;
        float rate = expMap (p2, 0.05f, 6.0f);
        if (! manual) { ph += rate / (float) sampleRate; if (ph > 1) ph -= 1; }
        float in[2] { l, r };
        for (int ch = 0; ch < 2; ++ch)
        {
            float lfo = 0.5f + 0.5f * std::sin (kTwoPi * (ph + ch * 0.2f));
            float pos = manual ? p1 : lfo * p1;
            float fc = expMap (pos, 150.f, 5000.f);
            float t = std::tan (kPi * fc / (float) sampleRate);
            float a = (t - 1) / (t + 1);
            float x = in[ch] + fb[ch] * p3 * 0.85f;
            for (int s = 0; s < stages; ++s)
            {
                float y = a * x + z[ch][s];
                z[ch][s] = x - a * y;
                x = y;
            }
            fb[ch] = x;
            (ch == 0 ? l : r) = (in[ch] + x) * 0.7f;
        }
    }
};

struct TremoloPan : Effect
{
    float ph = 0;
    void process (float& l, float& r) override
    {
        float rate = expMap (p2, 0.2f, 14.0f);
        ph += rate / (float) sampleRate; if (ph > 1) ph -= 1;
        // CTRL3: left half = tremolo (shape sine..square), right half = pan (shape sine..square)
        bool pan = p3 >= 0.5f;
        float shape = pan ? (p3 - 0.5f) * 2 : (0.5f - p3) * 2;
        float s = std::sin (kTwoPi * ph);
        float sq = s >= 0 ? 1.f : -1.f;
        float lfo = lerp (s, sq, shape); // -1..1
        float depth = p1;
        if (! pan)
        {
            float g = 1.0f - depth * (0.5f + 0.5f * lfo);
            l *= g; r *= g;
        }
        else
        {
            float p = 0.5f + 0.5f * lfo * depth;
            float m = (l + r) * 0.5f;
            l = m * std::cos (p * kPi * 0.5f) * 1.41f;
            r = m * std::sin (p * kPi * 0.5f) * 1.41f;
        }
    }
};

struct Dist : Effect
{
    int kind = 0; // 0 distortion, 1 overdrive, 2 fuzz
    OnePole pre[2], tone[2], dc[2];
    explicit Dist (int k) : kind (k) {}
    void reset() override
    {
        for (int i = 0; i < 2; ++i)
        {
            pre[i].reset(); pre[i].setLP (kind == 2 ? 250.f : 600.f, sampleRate);
            dc[i].reset(); dc[i].setLP (20.f, sampleRate); tone[i].reset();
        }
    }
    void process (float& l, float& r) override
    {
        float drive = kind == 1 ? 1 + p1 * 20 : (kind == 0 ? 2 + p1 * 80 : 5 + p1 * 200);
        float fc = expMap (p2, 900.f, 12000.f);
        float in[2] { l, r };
        for (int ch = 0; ch < 2; ++ch)
        {
            tone[ch].setLP (fc, sampleRate);
            float x = in[ch];
            x = x + pre[ch].hp (x) * (kind == 1 ? 0.5f : 1.0f); // emphasise mids before clipping
            x *= drive;
            if (kind == 0) x = std::clamp (x, -1.0f, 1.0f) * 0.9f + std::tanh (x) * 0.1f;
            else if (kind == 1) x = softClip (x + 0.15f) - softClip (0.15f);
            else { x = x > 0 ? std::min (x, 1.0f) : std::max (x * 1.3f, -0.6f); x = x * 1.2f; }
            x = dc[ch].hp (tone[ch].lp (x));
            (ch == 0 ? l : r) = x * p3 * 0.9f;
        }
    }
};

struct Wah : Effect
{
    Svf f[2];
    EnvFollower env;
    void reset() override { env.set (3.f, 120.f, sampleRate); for (auto& x : f) x.reset(); }
    void process (float& l, float& r) override
    {
        float e = env.tick ((l + r) * 0.5f);
        float pos = std::clamp (p2 + e * p1 * 6.0f, 0.0f, 1.0f);
        float fc = expMap (pos, 250.f, 3500.f);
        float q = 1.5f + p3 * 12.0f;
        float in[2] { l, r };
        for (int ch = 0; ch < 2; ++ch)
        {
            f[ch].set (fc, q, sampleRate);
            float bp; f[ch].tick (in[ch], &bp);
            (ch == 0 ? l : r) = bp * 1.6f + in[ch] * 0.15f;
        }
    }
};

// LOW BOOST: octave divider (-2 oct, -1 oct, direct) -- "sub" generator
struct LowBoost : Effect
{
    OnePole inLp, outLp1, outLp2;
    bool lastPos = false;
    int flip1 = 1, flip2 = 1, cnt = 0;
    EnvFollower env;
    void reset() override
    {
        inLp.setLP (300.f, sampleRate); outLp1.setLP (220.f, sampleRate); outLp2.setLP (140.f, sampleRate);
        env.set (2.f, 60.f, sampleRate);
    }
    void process (float& l, float& r) override
    {
        float m = (l + r) * 0.5f;
        float lowIn = inLp.lp (inLp.lp (m));
        float e = env.tick (lowIn);
        bool pos = lowIn > 0;
        if (pos && ! lastPos)
        {
            flip1 = -flip1;
            if (++cnt % 2 == 0) flip2 = -flip2;
        }
        lastPos = pos;
        float o1 = outLp1.lp ((float) flip1 * e * 2.4f);
        float o2 = outLp2.lp ((float) flip2 * e * 2.8f);
        float sub = o2 * p1 + o1 * p2;
        l = l * p3 + sub;
        r = r * p3 + sub;
    }
};

struct Comp : Effect
{
    EnvFollower env;
    float g = 1;
    void reset() override { g = 1; }
    void process (float& l, float& r) override
    {
        env.set (expMap (p2, 0.3f, 40.f), 160.f, sampleRate);
        float lvl = env.tick (std::max (std::fabs (l), std::fabs (r))) + 1e-6f;
        float thr = dbToGain (-4.0f - p1 * 36.0f);
        float target = lvl > thr ? std::pow (lvl / thr, 1.0f / 8.0f - 1.0f) : 1.0f;
        g += (target - g) * 0.01f;
        float makeup = dbToGain (p1 * 22.0f) * (0.3f + p3 * 1.4f);
        l = softClip (l * g * makeup);
        r = softClip (r * g * makeup);
    }
};

struct Eq : Effect
{
    Biquad lo[2], mid[2], hi[2];
    float last[3] { -1, -1, -1 };
    void process (float& l, float& r) override
    {
        if (p1 != last[0] || p2 != last[1] || p3 != last[2])
        {
            for (int i = 0; i < 2; ++i)
            {
                lo[i].lowShelf (120.f, (p1 - 0.5f) * 30.f, sampleRate);
                mid[i].peak (1000.f, 0.8f, (p2 - 0.5f) * 30.f, sampleRate);
                hi[i].highShelf (5000.f, (p3 - 0.5f) * 30.f, sampleRate);
            }
            last[0] = p1; last[1] = p2; last[2] = p3;
        }
        l = hi[0].tick (mid[0].tick (lo[0].tick (l)));
        r = hi[1].tick (mid[1].tick (lo[1].tick (r)));
    }
};

struct LoFiFx : Effect
{
    float hold[2] {}, ph = 0;
    Svf f[2];
    void process (float& l, float& r) override
    {
        float rate = expMap (1 - p1, 1500.f, (float) sampleRate);
        ph += rate / (float) sampleRate;
        float bits = 16.0f - p3 * 13.0f;
        float steps = std::pow (2.0f, bits - 1);
        float fc = expMap (1 - p2, 600.f, 18000.f);
        float in[2] { l, r };
        if (ph >= 1)
        {
            ph -= std::floor (ph);
            for (int ch = 0; ch < 2; ++ch)
                hold[ch] = std::round (in[ch] * steps) / steps;
        }
        for (int ch = 0; ch < 2; ++ch)
        {
            f[ch].set (fc, 0.9f, sampleRate);
            (ch == 0 ? l : r) = f[ch].tick (hold[ch]);
        }
    }
};

struct NoiseGen : Effect
{
    std::minstd_rand rng { 7 };
    OnePole col[2];
    float sc = 0;
    void process (float& l, float& r) override
    {
        auto rnd = [this] { return std::uniform_real_distribution<float> (-1.f, 1.f) (rng); };
        col[0].setLP (expMap (p1, 300.f, 16000.f), sampleRate); col[1].a = col[0].a;
        if (sc < 0.001f && std::uniform_real_distribution<float> (0.f, 1.f) (rng) < p2 * 0.0008f) sc = 0.6f;
        float scratch = sc * rnd(); sc *= 0.995f;
        l += (col[0].lp (rnd()) * 0.25f + scratch * 0.3f) * p3;
        r += (col[1].lp (rnd()) * 0.25f + scratch * 0.3f) * p3;
    }
};

struct RadioTuning : Effect
{
    std::minstd_rand rng { 99 };
    Biquad bp1[2], bp2[2];
    float ph = 0, whine = 0;
    float last = -1;
    void process (float& l, float& r) override
    {
        auto rnd = [this] { return std::uniform_real_distribution<float> (-1.f, 1.f) (rng); };
        if (p3 != last)
        {
            float fc = expMap (p3, 500.f, 3000.f);
            for (int i = 0; i < 2; ++i) { bp1[i].bandpass (fc, 0.55f, sampleRate); bp2[i].bandpass (fc, 0.7f, sampleRate); }
            last = p3;
        }
        // tuning: detune = heterodyne whistle + level loss + noise
        float detune = std::fabs (p1 - 0.5f) * 2;
        whine += (900.0f + 2600.0f * detune) / (float) sampleRate; if (whine > 1) whine -= 1;
        float sig = 1.0f - detune * 0.8f;
        float n = rnd() * (0.02f + detune * 0.2f) * p2 * 2;
        float w = std::sin (kTwoPi * whine) * detune * 0.05f * p2;
        float m = (l + r) * 0.5f;
        float y0 = bp2[0].tick (bp1[0].tick (m * sig + n + w));
        y0 = softClip (y0 * 2.5f) * 0.6f;
        l = r = y0;
    }
};

struct SlicerFx : Effect
{
    // 16-step gate patterns
    static constexpr unsigned short pats[16] = {
        0xFFFF, 0xAAAA, 0xEEEE, 0xDDDD, 0xBBBB, 0x8888, 0xCCCC, 0xA5A5,
        0xB6DB, 0xEDB6, 0x9249, 0xF0F0, 0xE4E4, 0xAEAE, 0xC924, 0xDB6D };
    DelayLine d[2];
    float gate = 0, ph = 0;
    void reset() override { for (auto& x : d) x.init ((int) (0.02 * sampleRate)); }
    void process (float& l, float& r) override
    {
        int pat = std::clamp ((int) (p1 * 16), 0, 15);
        int div = 1 << std::clamp ((int) (p2 * 4), 0, 3); // 1, 2, 4, 8 cycles per measure
        double phase = context.barPhase * div;
        phase -= std::floor (phase);
        int step = std::clamp ((int) (phase * 16), 0, 15);
        double stepPos = phase * 16 - step;
        bool on = (pats[pat] >> (15 - step)) & 1;
        float target = (on && stepPos < 0.82) ? 1.f : 0.f;
        gate += (target - gate) * (target > gate ? 0.05f : 0.02f);
        ph += 0.3f / (float) sampleRate; if (ph > 1) ph -= 1;
        float in[2] { l, r };
        for (int ch = 0; ch < 2; ++ch)
        {
            d[ch].push (in[ch]);
            float fl = d[ch].read (1 + (0.0005f + 0.004f * (0.5f + 0.5f * std::sin (kTwoPi * ph))) * (float) sampleRate);
            float x = in[ch] + fl * p3;
            (ch == 0 ? l : r) = x * gate;
        }
    }
};
constexpr unsigned short SlicerFx::pats[16];

struct RingMod : Effect
{
    float ph = 0;
    void process (float& l, float& r) override
    {
        float f = expMap (p1, 30.f, 3000.f);
        ph += f / (float) sampleRate; if (ph > 1) ph -= 1;
        float c = std::sin (kTwoPi * ph);
        l = l * c * p2 * 1.4f + l * p3;
        r = r * c * p2 * 1.4f + r * p3;
    }
};

struct ChromaticPS : Effect
{
    GrainShifter a[2], b[2];
    void reset() override { for (auto& g : a) g.init (sampleRate, 50.f); for (auto& g : b) g.init (sampleRate, 50.f); }
    static float semis (float v) { return std::round ((v - 0.5f) * 24.0f); }
    void process (float& l, float& r) override
    {
        float r1 = std::pow (2.f, semis (p1) / 12.f), r2 = std::pow (2.f, semis (p2) / 12.f);
        float in[2] { l, r };
        for (int ch = 0; ch < 2; ++ch)
        {
            float y = (a[ch].tick (in[ch], r1) + b[ch].tick (in[ch], r2)) * 0.6f;
            (ch == 0 ? l : r) = in[ch] * (1 - p3) + y * p3;
        }
    }
};

// Formant shifter: very short grains read at a different speed, re-triggered at the original rate
struct VoiceTrans : Effect
{
    DelayLine d;
    float ph = 0;
    void reset() override { d.init ((int) (0.1 * sampleRate)); ph = 0; }
    void process (float& l, float& r) override
    {
        float m = (l + r) * 0.5f;
        d.push (m);
        float speed = std::pow (2.0f, (p1 - 0.5f) * 2.0f);     // formant ratio 0.5x .. 2x
        float grain = 0.012f * (float) sampleRate;             // 12 ms
        ph += 1.0f / grain; if (ph >= 1) ph -= 1;
        float ph2 = ph + 0.5f; if (ph2 >= 1) ph2 -= 1;
        auto voice = [&] (float p) {
            float age = p * grain;                     // samples since grain start
            float dly = grain * 1.6f + age - age * speed;
            float w = std::sin (kPi * p);
            return d.read (std::max (2.0f, dly)) * w * w;
        };
        float y = voice (ph) + voice (ph2);
        float o = y * p2 * 1.5f + m * p3;
        l = r = o;
    }
};

struct CCanceler : Effect
{
    Biquad lowShelf, highShelf;
    OnePole lpMid;
    float last2 = -1, last3 = -1;
    void reset() override { lpMid.setLP (180.f, sampleRate); }
    void process (float& l, float& r) override
    {
        if (p2 != last2 || p3 != last3)
        {
            lowShelf.lowShelf (200.f, p2 * 12.f, sampleRate);
            highShelf.highShelf (5000.f, p3 * 12.f, sampleRate);
            last2 = p2; last3 = p3;
        }
        float bal = (p1 - 0.5f) * 0.8f;
        float side = l * (1 + bal) - r * (1 - bal);
        float lowMid = lpMid.lp ((l + r) * 0.5f);           // keep the bass that sits in the centre
        float y = side * 0.7f + lowMid * p2 * 1.5f;
        y = highShelf.tick (lowShelf.tick (y));
        l = y;
        r = y;
    }
};

} // namespace

// ================================================================== processor
EffectProcessor::EffectProcessor()
{
    fx[(size_t) FxType::FilterDrive] = std::make_unique<FilterDrive>();
    fx[(size_t) FxType::Pitch] = std::make_unique<PitchShift>();
    fx[(size_t) FxType::Delay] = std::make_unique<Delay>();
    fx[(size_t) FxType::VinylSim] = std::make_unique<VinylSim>();
    fx[(size_t) FxType::Isolator] = std::make_unique<Isolator>();
    fx[(size_t) FxType::Reverb] = std::make_unique<ReverbFx>();
    fx[(size_t) FxType::TapeEcho] = std::make_unique<TapeEcho>();
    fx[(size_t) FxType::Chorus] = std::make_unique<Chorus>();
    fx[(size_t) FxType::Flanger] = std::make_unique<Flanger>();
    fx[(size_t) FxType::Phaser] = std::make_unique<Phaser>();
    fx[(size_t) FxType::TremoloPan] = std::make_unique<TremoloPan>();
    fx[(size_t) FxType::Distortion] = std::make_unique<Dist> (0);
    fx[(size_t) FxType::Overdrive] = std::make_unique<Dist> (1);
    fx[(size_t) FxType::Fuzz] = std::make_unique<Dist> (2);
    fx[(size_t) FxType::Wah] = std::make_unique<Wah>();
    fx[(size_t) FxType::LowBoost] = std::make_unique<LowBoost>();
    fx[(size_t) FxType::Comp] = std::make_unique<Comp>();
    fx[(size_t) FxType::Equalizer] = std::make_unique<Eq>();
    fx[(size_t) FxType::LoFi] = std::make_unique<LoFiFx>();
    fx[(size_t) FxType::NoiseGen] = std::make_unique<NoiseGen>();
    fx[(size_t) FxType::RadioTuning] = std::make_unique<RadioTuning>();
    fx[(size_t) FxType::Slicer] = std::make_unique<SlicerFx>();
    fx[(size_t) FxType::RingMod] = std::make_unique<RingMod>();
    fx[(size_t) FxType::ChromaticPS] = std::make_unique<ChromaticPS>();
    fx[(size_t) FxType::VoiceTrans] = std::make_unique<VoiceTrans>();
    fx[(size_t) FxType::CCanceler] = std::make_unique<CCanceler>();
}

void EffectProcessor::prepare (double sr)
{
    for (auto& f : fx)
        if (f) f->prepare (sr);
}

void EffectProcessor::reset()
{
    for (auto& f : fx)
        if (f) f->reset();
}

void EffectProcessor::setType (FxType t)
{
    if (t == type) return;
    type = t;
    if (auto& f = fx[(size_t) t]) f->reset();
    fade = 0.0f;
}

void EffectProcessor::setParams (float c1, float c2, float c3, const FxContext& ctx)
{
    if (auto& f = fx[(size_t) type]) f->setParams (c1, c2, c3, ctx);
}

void EffectProcessor::process (float& l, float& r)
{
    auto& f = fx[(size_t) type];
    if (! f) return;
    float dl = l, dr = r;
    f->process (l, r);
    if (! std::isfinite (l) || ! std::isfinite (r)) { f->reset(); l = dl; r = dr; }
    if (fade < 1.0f)
    {
        fade = std::min (1.0f, fade + 0.0005f);
        l = dl + (l - dl) * fade;
        r = dr + (r - dr) * fade;
    }
}

double EffectProcessor::delayNoteBeats (float v, int* index)
{
    static const double beats[] = { 0.125, 0.25, 0.375, 1.0 / 3.0, 0.5, 0.75, 2.0 / 3.0, 1.0, 1.5, 4.0 / 3.0, 2.0, 3.0, 4.0 };
    int i = std::clamp ((int) (v * 13.0f), 0, 12);
    if (index) *index = i;
    return beats[i];
}

std::string EffectProcessor::paramName (FxType t, int k)
{
    static const char* names[(int) FxType::Count][3] = {
        { "", "", "" },
        { "CoF", "rES", "drV" }, { "Pit", "Fdb", "bAL" }, { "t  ", "Fdb", "LEV" }, { "CMP", "noS", "FLu" },
        { "Lo ", "Mid", "Hi " },
        { "tiM", "ton", "LEV" }, { "rAt", "int", "LEV" }, { "dPt", "rAt", "LEV" }, { "dPt", "rAt", "rES" },
        { "dPt", "rAt", "rES" }, { "dPt", "rAt", "trM" }, { "drV", "ton", "LEV" }, { "drV", "ton", "LEV" },
        { "drV", "ton", "LEV" }, { "SnS", "Frq", "rES" }, { "oC2", "oC1", "dir" }, { "SuS", "Att", "LEV" },
        { "Lo ", "Mid", "Hi " }, { "rAt", "FLt", "bit" }, { "CoL", "qLt", "LEV" }, { "tun", "noS", "Frq" },
        { "P01", "rAt", "Fdb" }, { "Frq", "EFF", "dir" }, { "-C ", "-C ", "bAL" }, { "For", "EFF", "dir" },
        { "bAL", "Lo ", "Hi " },
    };
    return names[(int) t][std::clamp (k, 0, 2)];
}

std::string EffectProcessor::formatValue (FxType t, int k, float v)
{
    char buf[8];
    if (t == FxType::Delay && k == 0)
    {
        static const char* n[] = { "t32", "t16", "t16.", "t8.3", "t8", "t8.", "t4.3", "t4", "t4.", "t2.3", "t2", "t2.", "t1" };
        int i; delayNoteBeats (v, &i);
        return n[i];
    }
    if (t == FxType::Pitch && k == 0)
    {
        int s = (int) std::round ((v - 0.5f) * 48.0f);
        std::snprintf (buf, sizeof (buf), "%3d", s);
        return buf;
    }
    if (t == FxType::Slicer && k == 0)
    {
        std::snprintf (buf, sizeof (buf), "P%02d", std::clamp ((int) (v * 16), 0, 15) + 1);
        return buf;
    }
    if (t == FxType::ChromaticPS && k < 2)
    {
        static const char* names[] = { "-C", "-b", "-A.", "-A", "-G.", "-G", "-F.", "-F", "-E", "-d.", "-d", "-C.",
                                       "C", "C.", "d", "d.", "E", "F", "F.", "G", "G.", "A", "A.", "b", "CC" };
        int s = std::clamp ((int) std::round ((v - 0.5f) * 24.0f) + 12, 0, 24);
        return names[s];
    }
    if (t == FxType::TremoloPan && k == 2)
        return v < 0.5f ? "trM" : "PAn";
    if (t == FxType::Isolator || t == FxType::Equalizer)
    {
        int d = (int) std::round ((v - 0.5f) * 30.0f);
        std::snprintf (buf, sizeof (buf), "%3d", d);
        return buf;
    }
    std::snprintf (buf, sizeof (buf), "%3d", (int) std::round (v * 100.0f));
    return buf;
}

} // namespace uz
