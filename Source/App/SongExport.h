#pragma once
// Song export: the arranger's song is rendered offline (faster than real time) by a copy of
// the unit, then written as WAV (16 / 24 / 32-bit float) or MP3 (LAME: CBR / VBR, ID3 tags).
#include <juce_audio_formats/juce_audio_formats.h>

#include <functional>

#include "Engine/Device.h"

namespace uz
{
struct ExportSettings
{
    enum Format { Wav = 0, Mp3 };
    Format format = Wav;
    double sampleRate = 44100.0;
    int channels = 2;               // 1 = mono, 2 = stereo
    int repeats = 1;                // the song played this many times
    double tailSeconds = 4.0;       // let reverb / delay / long samples ring out (stops early on silence)
    bool normalize = false;
    double normalizeDb = -0.3;      // peak level after normalizing
    // WAV
    int bitDepth = 24;              // 16, 24 or 32 (float)
    bool dither = true;             // TPDF dither when going to 16 bit
    // MP3
    bool vbr = false;
    int bitrate = 320;              // kbps (CBR)
    int vbrQuality = 2;             // V0 (best) .. V9
    bool jointStereo = true;
    int encoderQuality = 2;         // LAME -q: 0 best/slowest .. 9 fastest
    juce::String title, artist, album, year, comment;

    juce::ValueTree toTree() const;
    static ExportSettings fromTree (const juce::ValueTree&);
};

// progress: 0..1, return false to cancel
using ExportProgress = std::function<bool (double)>;

// renders the song of `source` (does not touch the running unit)
juce::Result renderSong (const Device& source, const ExportSettings&, juce::AudioBuffer<float>& out,
                         const ExportProgress& progress = {});
juce::Result writeWav (const juce::AudioBuffer<float>&, const ExportSettings&, const juce::File&);
juce::Result writeMp3 (const juce::AudioBuffer<float>&, const ExportSettings&, const juce::File&,
                       const ExportProgress& progress = {});
juce::Result exportSong (const Device& source, const ExportSettings&, const juce::File&,
                         const ExportProgress& progress = {});
} // namespace uz
