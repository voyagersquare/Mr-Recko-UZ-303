// Headless test of the UZ-303 engine: drives the panel exactly like the GUI does
// (press/release/knobs) and checks the audio coming out.
#include <juce_core/juce_core.h>

#include <cmath>
#include <cstdio>

#include "App/MidiMapping.h"
#include "App/SongExport.h"
#include "Engine/Device.h"

using namespace uz;

namespace
{
constexpr double kSr = 44100.0;
constexpr int kBlock = 256;
int failures = 0;

void check (bool ok, const char* what)
{
    std::printf ("  [%s] %s\n", ok ? " OK " : "FAIL", what);
    if (! ok) ++failures;
}

juce::String disp (Device& d)
{
    auto s = d.getDisplay();
    juce::String t;
    for (int i = 0; i < 3; ++i) { t << s.text[i]; if (s.dot[i]) t << '.'; }
    return t;
}

struct Rig
{
    Device dev;
    double inPhase = 0;
    float inLevel = 0;      // sine on Line In
    juce::MidiBuffer midi;
    bool hostPlaying = false;   // MIDI clock running (Start .. Stop)
    double hostBpm = 0, hostPpq = 0;

    Rig()
    {
        dev.setCardFolder (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("uz303-test-card"));
        dev.prepare (kSr, kBlock);
    }

    // run audio, return RMS of the output
    float run (double seconds)
    {
        juce::AudioBuffer<float> buf (2, kBlock);
        double sum = 0;
        int64_t n = 0;
        const int blocks = (int) std::ceil (seconds * kSr / kBlock);
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                float s = inLevel * (float) std::sin (inPhase);
                inPhase += 2 * juce::MathConstants<double>::pi * 220.0 / kSr;
                buf.setSample (0, i, s);
                buf.setSample (1, i, s);
            }
            dev.processBlock (buf, midi, hostPlaying, hostBpm, hostPpq);
            if (hostBpm > 0) hostPpq += kBlock / kSr * hostBpm / 60.0;   // clock ticks run whenever clock is sent
            midi.clear();
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < kBlock; ++i)
                {
                    float v = buf.getSample (c, i);
                    if (! std::isfinite (v)) return -1.0f;
                    sum += (double) v * v;
                    ++n;
                }
        }
        return (float) std::sqrt (sum / (double) std::max<int64_t> (1, n));
    }

    void tap (Btn b, double hold = 0.02)
    {
        dev.press (b);
        run (hold);
        dev.release (b);
        run (0.02);
    }
};
} // namespace

int main()
{
    std::printf ("Mr Recko UZ-303 engine test\n");
    Rig r;
    r.run (2.0); // boot

    std::printf ("power on display: %s\n", disp (r.dev).toRawUTF8());
    check (r.run (0.2) < 1e-3f, "silent when idle");

    // ---- pads -----------------------------------------------------------------
    r.dev.press (Btn::Pad1);
    float pad1 = r.run (0.4);
    r.dev.release (Btn::Pad1);
    r.run (0.5);
    std::printf ("pad 1 rms %.4f\n", pad1);
    check (pad1 > 0.01f, "factory pad A-1 plays");

    // all 8 pads at once (polyphony / voice stealing)
    for (int i = 0; i < 8; ++i) r.dev.press ((Btn) ((int) Btn::Pad1 + i));
    float poly = r.run (0.3);
    for (int i = 0; i < 8; ++i) r.dev.release ((Btn) ((int) Btn::Pad1 + i));
    check (poly > 0.01f && poly < 1.5f, "8 pads together, output bounded");
    r.run (1.0);

    // ---- every effect: 5 direct + MFX ------------------------------------------
    const Btn fx[] = { Btn::FxFilter, Btn::FxPitch, Btn::FxDelay, Btn::FxVinyl, Btn::FxIsolator, Btn::FxMfx };
    const char* fxName[] = { "FILTER+DRIVE", "PITCH", "DELAY", "VINYL SIM", "ISOLATOR", "MFX" };
    for (int f = 0; f < 6; ++f)
    {
        r.tap (Btn::Remain); // REMAIN alone = select all pads? (harmless if not)
        r.dev.press (Btn::Remain);
        r.tap (Btn::Pad2);
        r.dev.release (Btn::Remain);
        r.tap (fx[f]);
        r.dev.setKnob (KCtrl1, 0.7f);
        r.dev.setKnob (KCtrl2, 0.4f);
        r.dev.press (Btn::Pad2);
        float rms = r.run (0.4);
        r.dev.release (Btn::Pad2);
        r.run (0.3);
        juce::String msg = juce::String ("effect ") + fxName[f] + " produces finite audio (" + disp (r.dev) + ")";
        check (rms > 0.0005f && rms < 2.0f, msg.toRawUTF8());
        r.tap (fx[f]); // off
        r.run (1.2);
    }

    // all 21 MFX types via MFX + CTRL3
    r.tap (Btn::FxMfx);
    bool mfxOk = true;
    for (int t = 0; t < 21; ++t)
    {
        r.dev.press (Btn::FxMfx);
        r.dev.setKnob (KCtrl3, (t + 0.5f) / 21.0f);
        r.run (0.03);
        r.dev.release (Btn::FxMfx);
        r.dev.press (Btn::Pad3);
        float rms = r.run (0.15);
        r.dev.release (Btn::Pad3);
        r.run (0.1);
        if (! (rms >= 0 && rms < 2.0f)) { mfxOk = false; std::printf ("   MFX %d -> %f\n", t + 1, rms); }
    }
    check (mfxOk, "21 MFX types stable");
    r.tap (Btn::FxMfx);
    r.run (2.0);

    // ---- sampling from Line In into bank B pad 1 ---------------------------------
    r.tap (Btn::BankB);
    r.inLevel = 0.5f;
    r.tap (Btn::Rec);
    std::printf ("rec standby display: %s\n", disp (r.dev).toRawUTF8());
    r.tap (Btn::Pad1);
    r.tap (Btn::Rec); // start
    r.run (1.0);
    r.tap (Btn::Rec); // stop
    r.inLevel = 0;
    r.run (1.5);
    r.dev.press (Btn::Pad1);
    float rec = r.run (0.5);
    r.dev.release (Btn::Pad1);
    r.run (0.3);
    std::printf ("recorded pad rms %.4f\n", rec);
    check (rec > 0.02f, "sampled audio plays back from B-1");

    // ---- pattern: record a few hits into pattern A1 ---------------------------------
    r.tap (Btn::PatternSelect);
    r.dev.press (Btn::Pad1);
    r.run (2.5);
    r.dev.release (Btn::Pad1);
    float pat = r.run (1.0);
    std::printf ("pattern A1 rms %.4f, display %s\n", pat, disp (r.dev).toRawUTF8());
    check (pat > 0.01f, "demo pattern plays");
    r.tap (Btn::Pad1); // stop
    r.tap (Btn::PatternSelect);
    r.run (0.5);

    // ---- pattern recording keeps the LENGTH that was set ------------------------------
    // order 1: LENGTH set while waiting (before the pad), order 2: pad first, then LENGTH
    for (int order = 0; order < 2; ++order)
    {
        const Btn dest = order == 0 ? Btn::Pad2 : Btn::Pad3;
        const int slot = order == 0 ? 1 : 2;
        r.tap (Btn::Cancel);
        r.tap (Btn::Cancel);
        if (r.dev.getLed (Btn::PatternSelect) == Led::Off) r.tap (Btn::PatternSelect);
        r.tap (Btn::Rec);                       // pattern rec standby
        if (order == 1) r.tap (dest);
        r.tap (Btn::Length);
        r.dev.setKnob (KCtrl3, 3.0f / 40.0f);   // 4 bars
        r.run (0.05);
        juce::String shown = disp (r.dev);
        r.tap (Btn::Length);
        if (order == 0) r.tap (dest);
        r.tap (Btn::Rec);                       // count-in, then recording
        r.run (3.0);
        r.tap (Btn::Pad1);
        r.run (2.0);
        r.tap (Btn::Rec);                       // stop + store
        r.run (1.0);
        const int bars = r.dev.getPatternBars (slot);
        std::printf ("pattern A%d: LENGTH showed '%s', stored %d bars\n", slot + 1, shown.toRawUTF8(), bars);
        check (bars == 4, order == 0 ? "LENGTH set before choosing the pad is kept (4 bars)"
                                     : "LENGTH set after choosing the pad is kept (4 bars)");
        r.run (0.5);
    }
    // ---- pattern recording, step by step as in the owner's manual (p.44-46) ----------
    {
        r.tap (Btn::Cancel);
        r.tap (Btn::Cancel);
        if (r.dev.getLed (Btn::PatternSelect) == Led::Off) r.tap (Btn::PatternSelect);
        check (disp (r.dev) == "Ptn", "PATTERN SELECT lit: display shows \"Ptn\"");
        r.tap (Btn::Rec);
        check (r.dev.getLed (Btn::Rec) == Led::On && disp (r.dev) == "Ptn", "REC: recording standby, REC lit");
        check (r.dev.getLed (Btn::Pad5) == Led::Blink, "standby: pads without a pattern blink");
        r.tap (Btn::Pad5);
        check (r.dev.getLed (Btn::Rec) == Led::Blink && r.dev.getLed (Btn::Pad5) == Led::On, "pad chosen: pad lit, REC blinks");

        r.tap (Btn::TimeBpm);
        r.dev.setKnob (KCtrl2, 0.0f); r.run (0.02);
        const juce::String left = disp (r.dev);
        r.dev.setKnob (KCtrl2, 1.0f); r.run (0.02);
        const juce::String right = disp (r.dev);
        r.dev.setKnob (KCtrl2, 0.5f); r.run (0.02);
        const juce::String mid = disp (r.dev);
        std::printf ("BPM knob: left '%s', right '%s', centre '%s'\n", left.toRawUTF8(), right.toRawUTF8(), mid.toRawUTF8());
        check (left == "200" && right == " 40" && mid == "120", "CTRL 2: left = faster, right = slower (40-200)");
        r.tap (Btn::TimeBpm);
        check (disp (r.dev) == "Ptn", "TIME/BPM off: back to \"Ptn\"");

        r.tap (Btn::Quantize);
        r.dev.setKnob (KCtrl3, 0.25f); r.run (0.02);
        check (disp (r.dev) == "  4", "QUANTIZE: \"4\" = quarter notes");
        r.tap (Btn::Length);
        check (r.dev.getLed (Btn::Quantize) == Led::Off && r.dev.getLed (Btn::Length) == Led::On, "LENGTH and QUANTIZE exclude each other");
        r.dev.setKnob (KCtrl3, 1.0f / 40.0f); r.run (0.02);
        check (disp (r.dev) == "  2", "LENGTH: 2 measures");
        r.tap (Btn::Length);

        r.dev.press (Btn::Rec); r.dev.release (Btn::Rec);
        r.run (0.05);
        const juce::String c1 = disp (r.dev);
        r.run (0.5);
        const juce::String c2 = disp (r.dev);
        r.run (0.5);
        const juce::String c3 = disp (r.dev);
        r.run (0.5);
        const juce::String c4 = disp (r.dev);
        std::printf ("count-in: '%s' '%s' '%s' '%s'\n", c1.toRawUTF8(), c2.toRawUTF8(), c3.toRawUTF8(), c4.toRawUTF8());
        check (c1 == " -4" && c2 == " -3" && c3 == " -2" && c4 == " -1", "count-in shows -4, -3, -2, -1 on the beats");
        check (r.dev.getLed (Btn::Rec) == Led::On, "REC lit steadily while counting / recording");
        r.run (0.5);
        const juce::String m1 = disp (r.dev);
        r.run (0.55);
        const juce::String m2 = disp (r.dev);
        r.run (2.0);
        const juce::String m3 = disp (r.dev);
        std::printf ("recording: '%s' '%s' '%s'\n", m1.toRawUTF8(), m2.toRawUTF8(), m3.toRawUTF8());
        check (m1 == " 1.1" && m2 == " 1.2" && m3 == " 2.2", "recording shows measure.beat");
        r.tap (Btn::Pad1);
        r.run (2.0);
        check (disp (r.dev).startsWith (" 1."), "loop recording returns to measure 1 after LENGTH");
        r.tap (Btn::BankB);
        check (r.dev.getLed (Btn::BankB) == Led::On, "BANK buttons switch sample banks during recording");
        r.tap (Btn::BankA);

        r.tap (Btn::Del);
        check (disp (r.dev) == "ErS" && r.dev.getLed (Btn::Del) == Led::On, "DEL while recording: \"ErS\"");
        r.dev.press (Btn::Pad1);
        r.run (0.1);
        check (r.dev.getDisplay().dotsBlink, "erase: dots blink while the pad is held");
        r.dev.release (Btn::Pad1);
        r.run (0.05);
        check (! r.dev.getDisplay().dotsBlink, "erase: dots stop when the pad is released");
        r.tap (Btn::Del);
        check (disp (r.dev) != "ErS", "DEL again: back to normal recording");
        r.tap (Btn::Pad2);
        r.run (0.5);

        r.tap (Btn::Rec);
        check (r.dev.getDisplay().dotsBlink, "REC: dots blink while the pattern is written");
        r.run (1.0);
        check (disp (r.dev) == "Ptn" && r.dev.getPatternBars (4) == 2, "pattern A5 stored with 2 measures");
    }

    r.tap (Btn::Cancel);
    if (r.dev.getLed (Btn::PatternSelect) != Led::Off) r.tap (Btn::PatternSelect);
    r.run (0.5);

    // ---- pattern stop (manual p.44) ----------------------------------------------------
    {
        r.tap (Btn::Cancel); r.tap (Btn::Cancel);
        if (r.dev.getLed (Btn::PatternSelect) == Led::Off) r.tap (Btn::PatternSelect);
        r.tap (Btn::BankA);
        r.tap (Btn::Pad1);                       // demo pattern (its bass / chord phrases are long one-shots)
        const float playing = r.run (1.5);
        check (r.dev.getLed (Btn::PatternSelect) == Led::Off, "pattern started: PATTERN SELECT goes out");
        r.tap (Btn::Cancel);                     // PATTERN STOP
        r.run (0.05);
        const float after = r.run (0.5);
        std::printf ("pattern rms %.4f, after CANCEL %.5f\n", playing, after);
        check (playing > 0.01f && after < 0.001f && r.dev.getPlayingPattern() < 0, "CANCEL stops the pattern and its sounds");

        r.tap (Btn::Pad1);                       // pads play samples again ...
        r.tap (Btn::PatternSelect);
        r.tap (Btn::Pad1);                       // ... PATTERN SELECT + pad: pattern
        r.run (1.0);
        r.tap (Btn::PatternSelect);
        check (r.dev.getLed (Btn::Pad1) == Led::On, "PATTERN SELECT: the playing pattern's pad is lit");
        r.tap (Btn::Pad1);                       // lit pad = stop
        r.run (0.05);
        check (r.dev.getPlayingPattern() < 0 && r.run (0.5) < 0.001f, "PATTERN SELECT + lit pad stops the pattern");
        r.tap (Btn::PatternSelect);
    }

    // ---- sample playback modes (manual p.19, 36-37) ------------------------------------
    {
        auto padLevel = [&] (double t) { return r.run (t); };
        r.tap (Btn::BankA);
        // LOOP + trigger: plays on, a second press stops it
        r.tap (Btn::Pad5); r.run (0.1);
        r.tap (Btn::Loop);
        check (r.dev.getLed (Btn::Loop) == Led::On, "LOOP on for pad A-5");
        padLevel (4.0);                          // LOOP is live: the sounding phrase now loops
        const float looping = padLevel (0.5);
        r.tap (Btn::Pad5);
        r.run (0.05);
        const float stopped = padLevel (0.3);
        std::printf ("loop: after 4 s %.4f, after 2nd press %.5f\n", looping, stopped);
        check (looping > 0.01f && stopped < 0.001f, "trigger + loop: keeps looping, second press stops");
        r.tap (Btn::Loop);                       // back to one shot (A-5 is still the current pad)
        check (r.dev.getLed (Btn::Loop) == Led::Off && padLevel (0.3) < 0.001f, "LOOP off again, silence");

        // GATE: sound only while the pad is held; HOLD keeps it, HOLD again stops it
        r.tap (Btn::Pad4); r.run (0.05);
        r.tap (Btn::Gate);
        r.tap (Btn::Pad4);                       // trigger + one shot: a press restarts it ...
        r.run (3.5);                             // ... and it ends by itself
        check (r.dev.getLed (Btn::Gate) == Led::On, "GATE on for pad A-4");
        r.dev.press (Btn::Pad4);
        const float held = padLevel (0.3);
        r.dev.release (Btn::Pad4);
        r.run (0.1);                             // 12 ms release + output filter settling
        const float released = padLevel (0.3);
        check (held > 0.01f && released < 0.001f, "gate: plays while held, stops on release");
        r.dev.press (Btn::Pad4);
        r.run (0.2);
        r.tap (Btn::Hold);
        r.dev.release (Btn::Pad4);
        const float holding = padLevel (0.4);
        r.tap (Btn::Hold);
        r.run (0.1);
        const float unheld = padLevel (0.3);
        std::printf ("gate: held %.4f released %.5f holding %.4f unheld %.5f\n", held, released, holding, unheld);
        check (holding > 0.01f && unheld < 0.001f, "gate + HOLD: sounds after release, HOLD again stops it");
        r.tap (Btn::Gate);
    }

    // ---- MIDI sync (manual p.54-55) -----------------------------------------------------
    {
        Rig s;
        s.run (2.0);
        auto phaseError = [&] (double offset) {
            const double len = 2 * 4 * 96;                 // demo pattern: 2 measures
            double e = std::fmod (s.hostPpq * 96 + offset - s.dev.getSequencerTick(), len);
            if (e < 0) e += len;
            return std::min (e, len - e);
        };
        auto setSyncMode = [&] (float knob) {          // power on with TIME/BPM held, CTRL 1, TIME/BPM
            s.dev.togglePower();
            s.dev.press (Btn::TimeBpm);
            s.dev.togglePower();
            s.dev.release (Btn::TimeBpm);
            s.run (2.0);
            s.dev.setKnob (KCtrl1, knob);
            s.run (0.05);
            const juce::String shown = disp (s.dev);
            s.tap (Btn::TimeBpm);
            s.run (0.1);
            return shown;
        };
        // Aut (factory): specify the pattern with REMAIN + pad, then MIDI clock + Start
        s.tap (Btn::PatternSelect);
        s.dev.press (Btn::Remain); s.run (0.02);
        s.tap (Btn::Pad1);
        s.dev.release (Btn::Remain); s.run (0.02);
        check (s.dev.getLed (Btn::Pad1) == Led::On && s.dev.getPlayingPattern() < 0, "REMAIN + pad specifies the pattern (lit, not playing)");
        s.hostBpm = 100.0; s.hostPpq = 0.0;
        s.run (0.5);
        check (std::abs (s.dev.getPatternTempo() - 100.0) < 0.01, "MIDI clock alone sets the pattern tempo");
        s.tap (Btn::TimeBpm);
        check (disp (s.dev) == "---", "TIME/BPM while synced shows \"---\"");
        s.tap (Btn::TimeBpm);
        s.hostPpq = 0.0; s.hostPlaying = true;          // MIDI Start
        s.run (0.1);
        check (s.dev.getPlayingPattern() == 0, "Aut: MIDI Start starts the specified pattern");
        s.run (10.0);
        const double e1 = phaseError (0.0);
        s.hostBpm = 131.0;                              // tempo change on the master
        s.run (8.0);
        const double e2 = phaseError (0.0);
        std::printf ("sync: phase error %.2f ticks at 100 BPM, %.2f ticks after change to 131 (tempo %.2f)\n",
                     e1, e2, s.dev.getPatternTempo());
        check (e1 < 1.0 && e2 < 1.0 && std::abs (s.dev.getPatternTempo() - 131.0) < 0.01,
               "Aut: pattern stays on the master's beat (also after a tempo change)");
        s.hostPlaying = false;                          // MIDI Stop
        s.run (0.15);
        check (s.dev.getPlayingPattern() < 0 && s.run (0.4) < 0.001f, "Aut: MIDI Stop stops the pattern");

        // tMp: tempo only, Start/Stop ignored, the pads start the pattern, CANCEL stops it
        check (setSyncMode (0.5f) == "tMp", "power on + TIME/BPM, CTRL 1: \"tMp\"");
        check (s.dev.getMidiSyncMode() == 1, "MIDI Sync mode tMp stored");
        s.hostBpm = 112.0; s.hostPlaying = true; s.hostPpq = 0.0;
        s.run (1.0);
        check (s.dev.getPlayingPattern() < 0, "tMp: MIDI Start does not start the pattern");
        s.tap (Btn::PatternSelect);
        s.tap (Btn::Pad1);
        s.run (1.0);
        const double off = std::fmod (s.dev.getSequencerTick() - s.hostPpq * 96 + 7680.0, 768.0);
        s.run (12.0);
        const double e3 = phaseError (off);
        std::printf ("tMp: tempo %.2f, drift after 12 s %.2f ticks\n", s.dev.getPatternTempo(), e3);
        check (s.dev.getPlayingPattern() == 0 && std::abs (s.dev.getPatternTempo() - 112.0) < 0.01 && e3 < 1.0,
               "tMp: pattern from a pad follows the clock without drifting");
        s.hostPlaying = false;
        s.run (0.5);
        check (s.dev.getPlayingPattern() == 0, "tMp: stopping the sequencer does not stop the pattern");
        s.tap (Btn::Cancel);
        check (s.dev.getPlayingPattern() < 0, "tMp: CANCEL stops it");

        // oFF: clock ignored
        check (setSyncMode (1.0f) == "oFF", "MIDI Sync mode oFF");
        const double before = s.dev.getPatternTempo();
        s.hostBpm = 150.0;
        s.run (0.5);
        check (std::abs (s.dev.getPatternTempo() - before) < 0.01, "oFF: MIDI clock does not change the tempo");
        check (setSyncMode (0.0f) == "Aut", "back to Aut");
    }

    // ---- MARK precision ----------------------------------------------------------------
    {
        Rig m;
        m.run (2.0);
        // 2 s test loop: low noise and three hits at exactly 0.5 / 1.0 / 1.5 s
        auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("uz303-mark.wav");
        f.deleteFile();
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());
            auto writer = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (44100).withNumChannels (1).withBitsPerSample (24));
            juce::AudioBuffer<float> b (1, 88200);
            juce::Random rnd (7);
            for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.002f * (rnd.nextFloat() - 0.5f));
            for (int hit : { 22050, 44100, 66150 })
                for (int i = 0; i < 6000; ++i)
                    b.addSample (0, hit + i, 0.8f * std::exp (-i / 2600.0f) * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 180.0 * i / 44100.0));
            writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
        check (m.dev.importAudioFile (f, 1, 7), "test loop imported into B-8");
        const int slot = 15;
        m.tap (Btn::BankB);
        auto markPass = [&] (double t1, double t2) {
            m.dev.press (Btn::Pad8); m.dev.release (Btn::Pad8);
            m.run (t1);
            m.dev.press (Btn::Mark); m.dev.release (Btn::Mark);   // Start Point
            m.run (t2 - t1);
            m.dev.press (Btn::Mark); m.dev.release (Btn::Mark);   // End Point
            m.run (1.2);
            return m.dev.getSamplePoints (slot);
        };
        auto p = markPass (0.47, 1.03);                  // pressed 30 ms early and 30 ms late
        std::printf ("MARK snap: start %lld (hit 22050), end %lld (next hit 44100)\n", (long long) p.getStart(), (long long) p.getEnd());
        check (p.getStart() >= 22050 - 40 && p.getStart() <= 22050 && p.getEnd() >= 44100 - 40 && p.getEnd() <= 44100,
               "MARK: Start on the hit's attack, End right before the next hit (< 1 ms)");
        check (m.dev.getLed (Btn::Mark) == Led::On, "MARK lit after setting the points");

        // the same with snapping off: the points land where MARK was pressed
        m.dev.setMarkSnap (false);
        m.dev.press (Btn::Pad8); m.dev.release (Btn::Pad8); m.run (0.1);
        m.dev.press (Btn::Mark); m.dev.release (Btn::Mark);      // lit MARK while playing: clear
        m.run (1.0);
        check (m.dev.getSamplePoints (slot).getStart() == 0, "pressing the lit MARK while playing clears the points");
        auto q = markPass (0.47, 1.03);
        std::printf ("MARK raw: start %lld, end %lld\n", (long long) q.getStart(), (long long) q.getEnd());
        check (std::abs (q.getStart() - 20736) <= 256 && std::abs (q.getEnd() - 45568) <= 512, "MARK without snapping: exact press positions");
        m.dev.setMarkSnap (true);
    }

    // ---- MIDI note in triggers a pad ------------------------------------------------
    r.midi.addEvent (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 100), 0);
    float midiRms = r.run (0.3);
    r.midi.addEvent (juce::MidiMessage::noteOff (1, 36), 0);
    r.run (0.5);
    std::printf ("midi note rms %.4f\n", midiRms);
    check (midiRms > 0.001f, "MIDI note 36 plays pad A-1");

    // ---- state round-trip -------------------------------------------------------------
    auto state = r.dev.saveInternal();
    Rig r2;
    r2.dev.loadInternal (state);
    r2.run (2.0);
    r2.tap (Btn::BankB);
    r2.dev.press (Btn::Pad1);
    float rec2 = r2.run (0.5);
    r2.dev.release (Btn::Pad1);
    check (rec2 > 0.02f, "saved state restores sampled pad");

    // ---- import of a WAV ---------------------------------------------------------------
    {
        auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("uz303-test.wav");
        f.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());
        auto writer = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (48000).withNumChannels (1).withBitsPerSample (16));
        juce::AudioBuffer<float> b (1, 24000);
        for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.6f * (float) std::sin (i * 0.05));
        bool written = writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        writer.reset();
        bool ok = written && r2.dev.importAudioFile (f, 2, 4);
        check (ok, "WAV import into C-5");
        r2.tap (Btn::BankC);
        r2.dev.press (Btn::Pad5);
        float imp = r2.run (0.3);
        r2.dev.release (Btn::Pad5);
        check (imp > 0.05f, "imported sample plays");
        f.deleteFile();
    }

    // ---- project file: save, gzip round trip, open in a fresh unit ----------------------
    {
        auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory);
        auto projFile = tmp.getChildFile ("uz303-test.uz303");
        {
            auto tree = r2.dev.saveProject();
            projFile.deleteFile();
            juce::FileOutputStream fos (projFile);
            juce::GZIPCompressorOutputStream gz (fos, 6);
            tree.writeToStream (gz);
        }
        juce::ValueTree loaded;
        {
            juce::FileInputStream fis (projFile);
            juce::GZIPDecompressorInputStream gz (fis);
            loaded = juce::ValueTree::readFromStream (gz);
        }
        std::printf ("project file %lld bytes\n", (long long) projFile.getSize());
        Rig r5;
        r5.run (2.0);
        auto cardDir = tmp.getChildFile ("uz303-test-project-card");
        check (r5.dev.loadProject (loaded, cardDir), "project opens");
        r5.run (0.3);
        r5.tap (Btn::BankB);
        r5.dev.press (Btn::Pad1);
        const float b1 = r5.run (0.4);
        r5.dev.release (Btn::Pad1);
        r5.run (1.0);
        r5.tap (Btn::BankC);
        r5.dev.press (Btn::Pad5);
        const float c5 = r5.run (0.3);
        r5.dev.release (Btn::Pad5);
        check (b1 > 0.02f && c5 > 0.05f, "project restores internal bank B and card bank C");
        check (cardDir.getChildFile ("sample_20.xml").existsAsFile(), "project card unpacked into its own folder");

        auto wavOut = tmp.getChildFile ("uz303-export.wav");
        check (r5.dev.exportSample (20, wavOut), "Save as: current sample exported as WAV");
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (wavOut));
        const double secs = rd != nullptr ? (double) rd->lengthInSamples / rd->sampleRate : 0.0;
        std::printf ("exported %.3f s\n", secs);
        check (std::abs (secs - 0.5) < 0.01, "exported WAV has the sample's length (0.5 s)");
        rd.reset();
        wavOut.deleteFile();
        projFile.deleteFile();
        cardDir.deleteRecursively();
    }

    // ---- MIDI controllers: profiles, MPC Studio MK2, MIDI Learn ------------------------
    {
        std::printf ("MIDI controllers\n");
        Rig r6;
        r6.run (2.0);
        MidiMapper mm (r6.dev);
        check (mm.autoProfileFor ("MPC Studio mk2 Public") == "mpcstudio2", "MPC Studio MK2 recognised by its port name");
        check (mm.autoProfileFor ("Akai MPD26") == "mpd26", "MPD26 recognised");
        check (mm.autoProfileFor ("MPD218") == "pads4x4" && mm.autoProfileFor ("MPK mini 3") == "pads2x4",
               "other pad controllers get a generic pad profile");
        check (mm.autoProfileFor ("USB MIDI Keyboard") == "sp303", "unknown controller = original SP-303 MIDI");
        check (! mm.handle ("USB MIDI Keyboard", juce::MidiMessage::noteOn (1, 36, (juce::uint8) 100)),
               "SP-303 profile passes notes on to the unit's MIDI IN");

        const juce::String mpc = "MPC Studio mk2 Public";
        // Pad Bank C button = note 37 on channel 1
        mm.handle (mpc, juce::MidiMessage::noteOn (1, 37, (juce::uint8) 127));
        r6.run (0.05);
        mm.handle (mpc, juce::MidiMessage::noteOff (1, 37));
        r6.run (0.05);
        check (r6.dev.getSampleBank() == 2, "MPC: PAD BANK C button selects bank C");
        mm.handle (mpc, juce::MidiMessage::noteOn (1, 35, (juce::uint8) 127));
        r6.run (0.05);
        mm.handle (mpc, juce::MidiMessage::noteOff (1, 35));
        r6.run (0.05);
        // pad 13 (top left, note 49 on the pad channel) = UZ pad 1
        mm.handle (mpc, juce::MidiMessage::noteOn (10, 49, (juce::uint8) 120));
        const float mp = r6.run (0.3);
        check (r6.dev.isPressed (Btn::Pad1), "MPC: top-left pad holds UZ pad 1");
        mm.handle (mpc, juce::MidiMessage::noteOff (10, 49));
        r6.run (0.5);
        check (mp > 0.02f && ! r6.dev.isPressed (Btn::Pad1), "MPC: pad plays A-1 and releases");
        // same note number on the pad channel vs. the button channel
        mm.handle (mpc, juce::MidiMessage::noteOn (10, 37, (juce::uint8) 100));
        check (r6.dev.isPressed (Btn::Hold), "MPC: pad 1 (note 37, pad channel) = HOLD, not BANK C");
        mm.handle (mpc, juce::MidiMessage::noteOff (10, 37));
        check (mm.handle (mpc, juce::MidiMessage::noteOn (1, 111, (juce::uint8) 127)),
               "MPC: unused controls never reach the SP-303 note map");

        // < > choose the knob, the jog wheel turns it
        mm.handle (mpc, juce::MidiMessage::noteOn (1, 69, (juce::uint8) 127));   // >  : CTRL 2
        mm.handle (mpc, juce::MidiMessage::noteOff (1, 69));
        r6.dev.setKnob (KCtrl2, 0.5f);
        for (int i = 0; i < 5; ++i) mm.handle (mpc, juce::MidiMessage::controllerEvent (1, 100, 1));
        const float k2 = r6.dev.getKnob (KCtrl2);
        for (int i = 0; i < 2; ++i) mm.handle (mpc, juce::MidiMessage::controllerEvent (1, 100, 127));
        const float k2b = r6.dev.getKnob (KCtrl2);
        std::printf ("jog: CTRL 2 0.500 -> %.4f -> %.4f\n", k2, k2b);
        check (std::abs (k2 - (0.5f + 5.0f / 127.0f)) < 1e-3f && std::abs (k2b - (0.5f + 3.0f / 127.0f)) < 1e-3f,
               "MPC: jog wheel steps the chosen knob");

        // LED feedback
        std::vector<juce::MidiMessage> fb;
        mm.collectFeedback (mpc, fb, true);
        int ccs = 0, sysex = 0;
        bool bankALit = false;
        for (auto& m : fb)
        {
            if (m.isController()) { ++ccs; if (m.getControllerNumber() == 35 && m.getControllerValue() == 3) bankALit = true; }
            if (m.isSysEx()) ++sysex;
        }
        std::printf ("LED feedback: %d CC, %d sysex\n", ccs, sysex);
        check (ccs >= 25 && sysex == 16 && bankALit, "MPC: button LEDs + 16 RGB pads, BANK A lit");
        fb.clear();
        mm.collectFeedback (mpc, fb, false);
        check (fb.empty() || fb.size() < 4, "MPC: only changed LEDs are sent again");

        // MIDI Learn: a button and an encoder on an unknown controller
        const juce::String foo = "Some Controller";
        mm.startLearnButton (Btn::Rec);
        check (mm.handle (foo, juce::MidiMessage::noteOn (3, 60, (juce::uint8) 90)), "learn: note taken");
        check (mm.learnedCount (foo) == 1 && ! mm.isLearning(), "learn: binding stored, learning ends");
        mm.handle (foo, juce::MidiMessage::noteOn (3, 60, (juce::uint8) 90));
        check (r6.dev.isPressed (Btn::Rec), "learned note presses REC");
        mm.handle (foo, juce::MidiMessage::noteOff (3, 60));
        check (! r6.dev.isPressed (Btn::Rec), "learned note releases REC");
        r6.tap (Btn::Cancel);
        r6.run (0.3);

        mm.startLearnKnob (KCtrl3);
        mm.handle (foo, juce::MidiMessage::controllerEvent (3, 21, 65));
        r6.dev.setKnob (KCtrl3, 0.5f);
        for (int i = 0; i < 3; ++i) mm.handle (foo, juce::MidiMessage::controllerEvent (3, 21, 65));
        const float k3 = r6.dev.getKnob (KCtrl3);
        mm.handle (foo, juce::MidiMessage::controllerEvent (3, 21, 66));
        const float k3b = r6.dev.getKnob (KCtrl3);
        std::printf ("learned encoder: CTRL 3 -> %.4f -> %.4f\n", k3, k3b);
        check (k3b > k3 + 1.5f / 127.0f && k3b < 0.6f, "learned encoder recognised as relative (offset 64)");

        auto saved = mm.toTree();
        MidiMapper mm2 (r6.dev);
        mm2.fromTree (saved);
        mm2.setOverride ("MPD218", "mpd26");
        check (mm2.learnedCount (foo) == 2 && mm2.profileFor ("MPD218") == "mpd26", "learned controls survive save / load");
        mm2.clearLearned (foo);
        check (mm2.learnedCount (foo) == 0, "clear learned controls");
    }

    // ---- song (pattern arranger) + export -------------------------------------------------
    {
        std::printf ("song / arranger\n");
        Rig r7;
        r7.run (2.0);
        const int bars = r7.dev.getPatternBars (0);
        const double bpm = r7.dev.getPatternTempo();
        const double barSec = 4.0 * 60.0 / bpm;
        std::printf ("P1: %d bar(s) at %.1f BPM\n", bars, bpm);
        r7.dev.setSong ({ 0, -1, 0, -1, -1 });      // P1, rest, P1 (trailing rests ignored)
        const double expect = (2.0 * bars + 1.0) * barSec;
        check (bars > 0 && std::abs (r7.dev.getSongSeconds() - expect) < 1e-6, "song length = P1 + one bar rest + P1");
        check (! r7.dev.isSongPlaying() && r7.dev.playSong (0), "PLAY starts the song");
        r7.run (10 * kBlock / kSr);
        check (r7.dev.getSongStep() == 0 && r7.dev.getPlayingPattern() == 0, "song starts on step 1 (P1)");
        double t = 10 * kBlock / kSr;
        while (r7.dev.getSongStep() == 0 && t < 60.0) { r7.run (kBlock / kSr); t += kBlock / kSr; }
        std::printf ("step 1 -> 2 after %.3f s (expected %.3f)\n", t, bars * barSec);
        check (std::abs (t - bars * barSec) < 0.03 && r7.dev.getSongStep() == 1, "next step exactly after the pattern's length");
        check (r7.dev.getPlayingPattern() < 0, "empty step = rest");
        while (r7.dev.getSongStep() == 1 && t < 60.0) { r7.run (kBlock / kSr); t += kBlock / kSr; }
        check (r7.dev.getSongStep() == 2 && r7.dev.getPlayingPattern() == 0, "after the rest P1 again");
        while (r7.dev.isSongPlaying() && t < 60.0) { r7.run (kBlock / kSr); t += kBlock / kSr; }
        std::printf ("song ended after %.3f s (expected %.3f)\n", t, expect);
        check (std::abs (t - expect) < 0.05, "song stops at its end (no LOOP)");

        r7.dev.setSongLoop (true);
        r7.dev.playSong (0);
        r7.run (expect + 0.5);
        check (r7.dev.isSongPlaying() && r7.dev.getSongStep() == 0, "LOOP: starts again from the first step");
        r7.dev.stopSong();
        r7.run (0.3);
        check (! r7.dev.isSongPlaying() && r7.run (0.3) < 0.01f, "STOP silences the song");
        r7.dev.playSong (2);
        r7.run (0.2);
        check (r7.dev.getSongStep() == 2, "play from a chosen step");
        r7.tap (Btn::Cancel);
        check (! r7.dev.isSongPlaying(), "CANCEL on the unit stops the song too");
        r7.dev.setSongLoop (false);

        {   // the song is saved with the unit / project
            auto st = r7.dev.saveInternal();
            Device d2;
            d2.loadInternal (st);
            check (d2.getSong() == r7.dev.getSong() && ! d2.getSongLoop(), "song saved with the internal memory");
        }

        auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory);
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        fm.registerFormat (new juce::MP3AudioFormat(), false);
        auto measure = [&] (const juce::File& f, double& secs, double& rate, int& bitsOut, int& chans) -> float
        {
            std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (f));
            if (rd == nullptr) return -1.0f;
            secs = (double) rd->lengthInSamples / rd->sampleRate;
            rate = rd->sampleRate;
            bitsOut = (int) rd->bitsPerSample;
            chans = (int) rd->numChannels;
            juce::AudioBuffer<float> b ((int) rd->numChannels, (int) rd->lengthInSamples);
            rd->read (&b, 0, (int) rd->lengthInSamples, 0, true, true);
            double sum = 0;
            for (int c = 0; c < b.getNumChannels(); ++c)
                for (int i = 0; i < b.getNumSamples(); ++i) sum += (double) b.getSample (c, i) * b.getSample (c, i);
            return (float) std::sqrt (sum / std::max (1, b.getNumSamples() * b.getNumChannels()));
        };

        ExportSettings es;
        es.format = ExportSettings::Wav;
        es.sampleRate = 48000.0;
        es.bitDepth = 16;
        es.tailSeconds = 2.0;
        es.title = juce::String::fromUTF8 ("Pjesma čćžšđ");
        auto wav = tmp.getChildFile ("uz303-song.wav");
        double secs = 0, rate = 0; int bits = 0, chans = 0;
        int lastPct = -1;
        auto res = exportSong (r7.dev, es, wav, [&] (double p) { lastPct = (int) (p * 100); return true; });
        float rms = res.wasOk() ? measure (wav, secs, rate, bits, chans) : -1.0f;
        std::printf ("WAV: %.3f s, %.0f Hz, %d bit, %d ch, rms %.4f %s\n", secs, rate, bits, chans, rms, res.getErrorMessage().toRawUTF8());
        check (res.wasOk() && rate == 48000.0 && bits == 16 && chans == 2, "Export song: WAV 48 kHz / 16 bit / stereo");
        check (secs >= expect && secs <= expect + es.tailSeconds + 0.1 && rms > 0.01f && lastPct == 100,
               "Export song: whole song + tail, not silent");
        check (r7.dev.isPowered() && ! r7.dev.isSongPlaying(), "export does not disturb the running unit");

        es.repeats = 2;
        es.bitDepth = 32;
        es.channels = 1;
        es.normalize = true;
        res = exportSong (r7.dev, es, wav);
        float rms2 = res.wasOk() ? measure (wav, secs, rate, bits, chans) : -1.0f;
        std::printf ("WAV x2 mono float: %.3f s, %d bit, %d ch, rms %.4f\n", secs, bits, chans, rms2);
        check (res.wasOk() && bits == 32 && chans == 1 && secs >= 2.0 * expect && secs <= 2.0 * expect + 2.1,
               "Export song: repeats, mono, 32-bit float");
        wav.deleteFile();

        es = ExportSettings();
        es.format = ExportSettings::Mp3;
        es.sampleRate = 44100.0;
        es.bitrate = 192;
        es.tailSeconds = 1.0;
        es.title = juce::String::fromUTF8 ("Test čćž");
        es.artist = "Mr Recko";
        auto mp3 = tmp.getChildFile ("uz303-song.mp3");
        res = exportSong (r7.dev, es, mp3);
        float rms3 = res.wasOk() ? measure (mp3, secs, rate, bits, chans) : -1.0f;
        const auto size = mp3.getSize();
        const double kbps = size * 8.0 / 1000.0 / std::max (0.1, secs);
        std::printf ("MP3 CBR: %.3f s, %.0f Hz, %d ch, %lld bytes (%.0f kbps), rms %.4f %s\n", secs, rate, chans,
                     (long long) size, kbps, rms3, res.getErrorMessage().toRawUTF8());
        check (res.wasOk() && rate == 44100.0 && chans == 2 && rms3 > 0.01f, "Export song: MP3 decodes, stereo 44.1 kHz");
        check (secs >= expect - 0.1 && secs <= expect + 1.3 && kbps > 170 && kbps < 215, "Export song: MP3 length and 192 kbps");
        {
            juce::MemoryBlock mb;
            mp3.loadFileAsData (mb);
            check (mb.getSize() > 10 && std::memcmp (mb.getData(), "ID3", 3) == 0, "MP3 has an ID3v2 tag (title / artist)");
        }
        es.vbr = true;
        es.vbrQuality = 4;
        es.channels = 1;
        es.sampleRate = 48000.0;
        res = exportSong (r7.dev, es, mp3);
        float rms4 = res.wasOk() ? measure (mp3, secs, rate, bits, chans) : -1.0f;
        std::printf ("MP3 VBR mono: %.3f s, %.0f Hz, %d ch, rms %.4f\n", secs, rate, chans, rms4);
        check (res.wasOk() && rate == 48000.0 && chans == 1 && rms4 > 0.01f, "Export song: MP3 VBR mono 48 kHz");
        es.sampleRate = 96000.0;
        check (exportSong (r7.dev, es, mp3).failed(), "MP3 refuses sample rates it cannot encode");
        mp3.deleteFile();

        r7.dev.setSong ({ -1, -1 });
        check (exportSong (r7.dev, ExportSettings(), wav).failed() && ! r7.dev.playSong (0), "empty arrangement: nothing to play / export");
    }

    juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("uz303-test-card").deleteRecursively();
    std::printf ("%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
