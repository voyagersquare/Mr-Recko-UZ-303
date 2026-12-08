// Headless test of the UZ-303 engine: drives the panel exactly like the GUI does
// (press/release/knobs) and checks the audio coming out.
#include <juce_core/juce_core.h>

#include <cmath>
#include <cstdio>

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
            dev.processBlock (buf, midi, false, 0, 0);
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

    juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("uz303-test-card").deleteRecursively();
    std::printf ("%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
