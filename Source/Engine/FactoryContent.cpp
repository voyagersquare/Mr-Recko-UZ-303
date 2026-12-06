#include "FactoryContent.h"

#include <algorithm>
#include <cmath>
#include <random>

#include "Device.h"

namespace uz::factory
{
namespace
{
constexpr double SR = 44100.0;
constexpr double PI = 3.14159265358979323846;
constexpr double BPM = 90.0;

struct Gen
{
    std::minstd_rand rng { 1303 };
    float noise() { return std::uniform_real_distribution<float> (-1.f, 1.f) (rng); }
};

void finish (SampleSlot& s, std::vector<float> l, std::vector<float> r = {})
{
    float peak = 1e-6f;
    for (float v : l) peak = std::max (peak, std::fabs (v));
    for (float v : r) peak = std::max (peak, std::fabs (v));
    float g = 0.89f / peak;
    for (auto& v : l) v = std::round (v * g * 32767.f) / 32767.f;
    for (auto& v : r) v = std::round (v * g * 32767.f) / 32767.f;
    s.clear();
    s.used = true;
    s.channels = r.empty() ? 1 : 2;
    s.data[0] = std::move (l);
    if (! r.empty()) s.data[1] = std::move (r);
    s.rate = SR;
    s.start = 0;
    s.end = s.frames();
}

std::vector<float> kick (Gen& g)
{
    int n = (int) (0.55 * SR);
    std::vector<float> o ((size_t) n);
    double ph = 0;
    for (int i = 0; i < n; ++i)
    {
        double t = i / SR;
        double f = 45.0 + 95.0 * std::exp (-t * 28.0);
        ph += 2 * PI * f / SR;
        double env = std::exp (-t * 6.5);
        double click = std::exp (-t * 400.0) * g.noise() * 0.4;
        o[(size_t) i] = (float) std::tanh ((std::sin (ph) * env + click) * 1.8);
    }
    return o;
}

std::vector<float> snare (Gen& g)
{
    int n = (int) (0.32 * SR);
    std::vector<float> o ((size_t) n);
    double ph = 0, lp = 0, hp = 0;
    for (int i = 0; i < n; ++i)
    {
        double t = i / SR;
        ph += 2 * PI * (185.0 + 40 * std::exp (-t * 40)) / SR;
        double tone = std::sin (ph) * std::exp (-t * 22.0) * 0.7;
        double nz = g.noise();
        lp += (nz - lp) * 0.45;
        hp = lp - hp * 0.0;
        double noise = (nz - lp * 0.6) * std::exp (-t * 13.0);
        o[(size_t) i] = (float) std::tanh ((tone + noise * 0.8) * 1.4);
    }
    return o;
}

std::vector<float> hat (Gen& g, double decay, double len)
{
    int n = (int) (len * SR);
    std::vector<float> o ((size_t) n);
    double prev = 0;
    for (int i = 0; i < n; ++i)
    {
        double t = i / SR;
        double nz = g.noise();
        double h = nz - prev;   // crude high-pass
        prev = nz;
        // metallic partials
        double m = 0;
        for (double f : { 3150.0, 4720.0, 6210.0, 8530.0 })
            m += std::sin (2 * PI * f * t) > 0 ? 1.0 : -1.0;
        o[(size_t) i] = (float) ((h * 0.7 + m * 0.08) * std::exp (-t * decay));
    }
    return o;
}

std::vector<float> clap (Gen& g)
{
    int n = (int) (0.35 * SR);
    std::vector<float> o ((size_t) n);
    double bp1 = 0, bp2 = 0;
    for (int i = 0; i < n; ++i)
    {
        double t = i / SR;
        double env = 0;
        for (double d : { 0.0, 0.011, 0.022, 0.031 })
            if (t >= d) env = std::max (env, std::exp (-(t - d) * (d < 0.03 ? 120.0 : 14.0)));
        double nz = g.noise();
        bp1 += (nz - bp1) * 0.35;
        bp2 += (bp1 - bp2) * 0.35;
        o[(size_t) i] = (float) ((bp1 - bp2) * env * 3.0);
    }
    return o;
}

std::vector<float> rim (Gen& g)
{
    int n = (int) (0.12 * SR);
    std::vector<float> o ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        double t = i / SR;
        double v = std::sin (2 * PI * 1680 * t) * 0.6 + std::sin (2 * PI * 515 * t) * 0.5 + g.noise() * 0.2;
        o[(size_t) i] = (float) (v * std::exp (-t * 55.0));
    }
    return o;
}

double midiHz (int n) { return 440.0 * std::pow (2.0, (n - 69) / 12.0); }

// one measure bass line at 90 BPM
std::vector<float> bass()
{
    const double beat = 60.0 / BPM;
    const int n = (int) (4 * beat * SR);
    std::vector<float> o ((size_t) n, 0.0f);
    struct N { double at, len; int note; };
    const N notes[] = { { 0, 0.75, 33 }, { 0.75, 0.25, 33 }, { 1.5, 0.5, 36 }, { 2.0, 0.75, 31 },
                        { 2.75, 0.5, 31 }, { 3.5, 0.5, 35 } };
    for (auto& nt : notes)
    {
        int s0 = (int) (nt.at * beat * SR), len = (int) (nt.len * beat * SR);
        double f = midiHz (nt.note), ph = 0;
        for (int i = 0; i < len && s0 + i < n; ++i)
        {
            double t = i / SR;
            ph += 2 * PI * f / SR;
            double env = std::min (1.0, t * 200.0) * std::exp (-t * 2.5) * std::min (1.0, (len - i) / (0.01 * SR));
            double v = std::sin (ph) + 0.25 * std::sin (2 * ph) + 0.1 * std::sin (3 * ph);
            o[(size_t) (s0 + i)] += (float) std::tanh (v * env * 1.6);
        }
    }
    return o;
}

// electric piano chords, one measure, stereo
void keys (std::vector<float>& l, std::vector<float>& r)
{
    const double beat = 60.0 / BPM;
    const int n = (int) (4 * beat * SR);
    l.assign ((size_t) n, 0.0f);
    r.assign ((size_t) n, 0.0f);
    const int chordA[] = { 57, 60, 64, 67, 71 };  // Am9
    const int chordB[] = { 50, 57, 60, 64, 65 };  // Dm9-ish
    auto play = [&] (const int* c, double at, double len) {
        int s0 = (int) (at * beat * SR), ln = (int) (len * beat * SR);
        for (int k = 0; k < 5; ++k)
        {
            double f = midiHz (c[k]);
            double pan = 0.3 + 0.1 * k;
            for (int i = 0; i < ln && s0 + i < n; ++i)
            {
                double t = i / SR;
                double env = std::min (1.0, t * 400.0) * std::exp (-t * 1.4) * std::min (1.0, (ln - i) / (0.03 * SR));
                double trem = 1.0 + 0.25 * std::sin (2 * PI * 4.5 * t);
                double v = std::sin (2 * PI * f * t + 0.6 * std::sin (2 * PI * f * 2 * t) * std::exp (-t * 6))
                           * env * trem * 0.25;
                l[(size_t) (s0 + i)] += (float) (v * (1 - pan));
                r[(size_t) (s0 + i)] += (float) (v * pan);
            }
        }
    };
    play (chordA, 0.0, 1.75);
    play (chordA, 1.75, 0.5);
    play (chordB, 2.5, 1.5);
}

} // namespace

void build (std::array<SampleSlot, 32>& slots, std::array<Pattern, 32>& patterns, double& patternBpm)
{
    Gen g;
    finish (slots[0], kick (g));
    finish (slots[1], snare (g));
    finish (slots[2], hat (g, 45.0, 0.12));
    {
        auto b = bass();
        finish (slots[3], b);
        slots[3].bpm = BPM;
    }
    {
        std::vector<float> l, r;
        keys (l, r);
        finish (slots[4], l, r);
        slots[4].bpm = BPM;
    }
    finish (slots[5], clap (g));
    finish (slots[6], hat (g, 7.0, 0.45));
    finish (slots[7], rim (g));
    slots[2].level = 90;
    slots[6].level = 85;
    slots[7].level = 100;

    // ---- demo pattern A-1: two measures of boom bap ----
    Pattern p;
    p.used = true;
    p.bars = 2;
    p.quantize = 4;
    auto ev = [&] (int bar, double beat, int target) {
        PatEvent e;
        e.tick = (int) std::lround ((bar * 4 + beat) * kPPQ);
        e.target = (uint8_t) target;
        e.on = true;
        p.events.push_back (e);
    };
    for (int bar = 0; bar < 2; ++bar)
    {
        ev (bar, 0.0, 0);
        ev (bar, 1.5, 0);
        ev (bar, bar == 0 ? 2.25 : 2.5, 0);
        ev (bar, 1.0, 1);
        ev (bar, 3.0, 1);
        ev (bar, 3.0, 5);
        for (int h = 0; h < 8; ++h) ev (bar, h * 0.5, h == 7 && bar == 1 ? 6 : 2);
        ev (bar, 0.0, 3);
        ev (bar, 0.0, 4);
    }
    ev (1, 3.75, 7);
    std::sort (p.events.begin(), p.events.end(), [] (const PatEvent& a, const PatEvent& b) { return a.tick < b.tick; });
    patterns[0] = p;
    patternBpm = BPM;
}

} // namespace uz::factory
