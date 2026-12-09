#include "SongExport.h"

#include <lame.h>

namespace uz
{
// ---------------------------------------------------------------------------------------------
juce::ValueTree ExportSettings::toTree() const
{
    juce::ValueTree t ("EXPORT");
    t.setProperty ("format", (int) format, nullptr);
    t.setProperty ("rate", sampleRate, nullptr);
    t.setProperty ("channels", channels, nullptr);
    t.setProperty ("repeats", repeats, nullptr);
    t.setProperty ("tail", tailSeconds, nullptr);
    t.setProperty ("normalize", normalize, nullptr);
    t.setProperty ("normalizeDb", normalizeDb, nullptr);
    t.setProperty ("bits", bitDepth, nullptr);
    t.setProperty ("dither", dither, nullptr);
    t.setProperty ("vbr", vbr, nullptr);
    t.setProperty ("bitrate", bitrate, nullptr);
    t.setProperty ("vbrQuality", vbrQuality, nullptr);
    t.setProperty ("joint", jointStereo, nullptr);
    t.setProperty ("encQuality", encoderQuality, nullptr);
    t.setProperty ("artist", artist, nullptr);
    t.setProperty ("album", album, nullptr);
    return t;
}

ExportSettings ExportSettings::fromTree (const juce::ValueTree& t)
{
    ExportSettings s;
    if (! t.isValid()) return s;
    s.format = (int) t.getProperty ("format", 0) == 1 ? Mp3 : Wav;
    s.sampleRate = juce::jlimit (8000.0, 192000.0, (double) t.getProperty ("rate", 44100.0));
    s.channels = (int) t.getProperty ("channels", 2) == 1 ? 1 : 2;
    s.repeats = juce::jlimit (1, 16, (int) t.getProperty ("repeats", 1));
    s.tailSeconds = juce::jlimit (0.0, 30.0, (double) t.getProperty ("tail", 4.0));
    s.normalize = t.getProperty ("normalize", false);
    s.normalizeDb = juce::jlimit (-24.0, 0.0, (double) t.getProperty ("normalizeDb", -0.3));
    const int bits = t.getProperty ("bits", 24);
    s.bitDepth = bits == 16 || bits == 32 ? bits : 24;
    s.dither = t.getProperty ("dither", true);
    s.vbr = t.getProperty ("vbr", false);
    s.bitrate = juce::jlimit (32, 320, (int) t.getProperty ("bitrate", 320));
    s.vbrQuality = juce::jlimit (0, 9, (int) t.getProperty ("vbrQuality", 2));
    s.jointStereo = t.getProperty ("joint", true);
    s.encoderQuality = juce::jlimit (0, 9, (int) t.getProperty ("encQuality", 2));
    s.artist = t["artist"].toString();
    s.album = t["album"].toString();
    return s;
}

// ---------------------------------------------------------------------------------------------
juce::Result renderSong (const Device& source, const ExportSettings& set, juce::AudioBuffer<float>& out,
                         const ExportProgress& progress)
{
    const double sr = set.sampleRate;
    constexpr int block = 512;

    auto unit = std::make_unique<Device>();
    unit->copyStateFrom (source);
    unit->prepare (sr, block);
    unit->setOutputLatency (0);

    // the song repeated: one long song, so every pass joins seamlessly
    auto steps = unit->getSong();
    int last = -1;
    for (int i = 0; i < (int) steps.size(); ++i)
        if (steps[(size_t) i] >= 0 && unit->getSongStepBars (i) > 0) last = i;
    if (last < 0)
        return juce::Result::fail (juce::String::fromUTF8 ("Aranžman je prazan: stavi barem jedan snimljeni pattern u korake."));
    steps.resize ((size_t) last + 1);
    std::vector<int> all;
    for (int r = 0; r < std::max (1, set.repeats); ++r)
        all.insert (all.end(), steps.begin(), steps.end());
    unit->setSong (all);
    unit->setSongLoop (false);

    const double songSeconds = unit->getSongSeconds();
    if (songSeconds > 3600.0)
        return juce::Result::fail (juce::String::fromUTF8 ("Pjesma je dulja od sat vremena."));
    const double maxSeconds = songSeconds + set.tailSeconds + 1.0;
    const int maxFrames = (int) std::ceil (maxSeconds * sr) + block;

    juce::AudioBuffer<float> render (2, maxFrames);
    render.clear();
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;

    if (! unit->playSong (0))
        return juce::Result::fail (juce::String::fromUTF8 ("Pjesma se ne može pokrenuti."));

    int pos = 0;
    int tailFrames = -1;              // frames rendered after the song ended
    int silentFrames = 0;
    const int tailMax = (int) (set.tailSeconds * sr);
    const float silence = std::pow (10.0f, -90.0f / 20.0f);
    while (pos + block <= maxFrames)
    {
        buf.clear();                  // nothing on LINE IN
        unit->processBlock (buf, midi, false, 0.0, 0.0);
        render.copyFrom (0, pos, buf, 0, 0, block);
        render.copyFrom (1, pos, buf, 1, 0, block);
        pos += block;

        if (tailFrames < 0)
        {
            if (! unit->isSongPlaying()) tailFrames = 0;
        }
        else
        {
            tailFrames += block;
            const float peak = std::max (buf.getMagnitude (0, 0, block), buf.getMagnitude (1, 0, block));
            silentFrames = peak < silence ? silentFrames + block : 0;
            if (tailFrames >= tailMax || silentFrames >= (int) (0.25 * sr)) break;
        }
        if (progress && (pos / block) % 64 == 0)
            if (! progress (0.85 * std::min (1.0, pos / (maxSeconds * sr))))
                return juce::Result::fail ("cancel");
    }
    // trim the silence at the very end (keep 50 ms)
    if (silentFrames > 0) pos = std::max (block, pos - silentFrames + (int) (0.05 * sr));

    out.setSize (set.channels, pos);
    if (set.channels == 1)
    {
        out.copyFrom (0, 0, render, 0, 0, pos);
        out.addFrom (0, 0, render, 1, 0, pos);
        out.applyGain (0.5f);
    }
    else
    {
        out.copyFrom (0, 0, render, 0, 0, pos);
        out.copyFrom (1, 0, render, 1, 0, pos);
    }

    if (set.normalize)
    {
        const float peak = out.getMagnitude (0, pos);
        if (peak > 1.0e-6f) out.applyGain (juce::Decibels::decibelsToGain ((float) set.normalizeDb) / peak);
    }
    return juce::Result::ok();
}

// ---------------------------------------------------------------------------------------------
juce::Result writeWav (const juce::AudioBuffer<float>& audio, const ExportSettings& set, const juce::File& file)
{
    juce::AudioBuffer<float> b (audio);
    if (set.bitDepth == 16 && set.dither)
    {
        // TPDF dither, 1 LSB
        juce::Random rnd (12345);
        const float lsb = 1.0f / 32768.0f;
        for (int c = 0; c < b.getNumChannels(); ++c)
        {
            auto* d = b.getWritePointer (c);
            for (int i = 0; i < b.getNumSamples(); ++i)
                d[i] += (rnd.nextFloat() - rnd.nextFloat()) * lsb;
        }
    }
    if (set.bitDepth != 32)
        for (int c = 0; c < b.getNumChannels(); ++c)
            juce::FloatVectorOperations::clip (b.getWritePointer (c), b.getReadPointer (c), -1.0f, 1.0f, b.getNumSamples());

    file.deleteFile();
    std::unique_ptr<juce::OutputStream> os (file.createOutputStream().release());
    if (os == nullptr) return juce::Result::fail (juce::String::fromUTF8 ("Datoteka se ne može stvoriti:\n") + file.getFullPathName());

    std::unordered_map<juce::String, juce::String> meta;
    if (set.title.isNotEmpty()) meta[juce::WavAudioFormat::riffInfoTitle] = set.title;
    if (set.artist.isNotEmpty()) meta[juce::WavAudioFormat::riffInfoArtist] = set.artist;
    if (set.album.isNotEmpty()) meta[juce::WavAudioFormat::riffInfoProductName] = set.album;
    if (set.year.isNotEmpty()) meta[juce::WavAudioFormat::riffInfoYear] = set.year;
    if (set.comment.isNotEmpty()) meta[juce::WavAudioFormat::riffInfoComment] = set.comment;
    meta[juce::WavAudioFormat::riffInfoSoftware] = "Mr Recko UZ-303";

    juce::WavAudioFormat wav;
    auto opts = juce::AudioFormatWriterOptions().withSampleRate (set.sampleRate)
                    .withNumChannels (b.getNumChannels())
                    .withBitsPerSample (set.bitDepth)
                    .withMetadataValues (meta);
    if (set.bitDepth == 32) opts = opts.withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
    auto writer = wav.createWriterFor (os, opts);
    if (writer == nullptr) return juce::Result::fail (juce::String::fromUTF8 ("WAV format nije podržan s tim postavkama."));
    if (! writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()))
        return juce::Result::fail (juce::String::fromUTF8 ("Pisanje WAV datoteke nije uspjelo (disk pun?)."));
    writer.reset();
    return juce::Result::ok();
}

// ---------------------------------------------------------------------------------------------
namespace
{
std::vector<unsigned short> utf16WithBom (const juce::String& s)
{
    std::vector<unsigned short> v { 0xfeff };
    auto p = s.toUTF16();
    while (*p != 0) v.push_back ((unsigned short) *p++);
    v.push_back (0);
    return v;
}

struct LameHandle
{
    lame_global_flags* gf = lame_init();
    ~LameHandle() { if (gf != nullptr) lame_close (gf); }
};
} // namespace

juce::Result writeMp3 (const juce::AudioBuffer<float>& audio, const ExportSettings& set, const juce::File& file,
                       const ExportProgress& progress)
{
    const int rate = (int) set.sampleRate;
    if (rate != 32000 && rate != 44100 && rate != 48000)
        return juce::Result::fail ("MP3: frekvencija uzorkovanja mora biti 32000, 44100 ili 48000 Hz.");

    LameHandle lame;
    auto* gf = lame.gf;
    if (gf == nullptr) return juce::Result::fail (juce::String::fromUTF8 ("MP3 enkoder se ne može pokrenuti."));
    const int ch = audio.getNumChannels() == 1 ? 1 : 2;
    lame_set_in_samplerate (gf, rate);
    lame_set_out_samplerate (gf, rate);
    lame_set_num_channels (gf, ch);
    lame_set_mode (gf, ch == 1 ? MONO : (set.jointStereo ? JOINT_STEREO : STEREO));
    if (set.vbr)
    {
        lame_set_VBR (gf, vbr_default);
        lame_set_VBR_quality (gf, (float) juce::jlimit (0, 9, set.vbrQuality));
    }
    else
    {
        lame_set_VBR (gf, vbr_off);
        lame_set_brate (gf, set.bitrate);
    }
    lame_set_quality (gf, juce::jlimit (0, 9, set.encoderQuality));
    lame_set_write_id3tag_automatic (gf, 0);
    lame_set_bWriteVbrTag (gf, 1);

    id3tag_init (gf);
    id3tag_add_v2 (gf);
    auto text = [gf] (const char* id, const juce::String& v)
    {
        if (v.isEmpty()) return;
        auto u = utf16WithBom (v);
        id3tag_set_textinfo_utf16 (gf, id, u.data());
    };
    text ("TIT2", set.title);
    text ("TPE1", set.artist);
    text ("TALB", set.album);
    text ("TSSE", "Mr Recko UZ-303 (LAME " + juce::String (get_lame_version()) + ")");
    if (set.year.containsOnly ("0123456789") && set.year.isNotEmpty()) id3tag_set_year (gf, set.year.toRawUTF8());
    if (set.comment.isNotEmpty())
    {
        auto desc = utf16WithBom ({});
        auto c = utf16WithBom (set.comment);
        id3tag_set_comment_utf16 (gf, "eng", desc.data(), c.data());
    }

    if (lame_init_params (gf) < 0)
        return juce::Result::fail (juce::String::fromUTF8 ("MP3: enkoder ne prihvaća te postavke (provjeri bitrate i frekvenciju)."));

    file.deleteFile();
    juce::FileOutputStream out (file);
    if (! out.openedOk()) return juce::Result::fail (juce::String::fromUTF8 ("Datoteka se ne može stvoriti:\n") + file.getFullPathName());

    // ID3v2 first, then the audio; the LAME/Xing tag frame is filled in at the end
    std::vector<unsigned char> tag (lame_get_id3v2_tag (gf, nullptr, 0) + 16);
    const size_t v2 = lame_get_id3v2_tag (gf, tag.data(), tag.size());
    if (v2 > 0 && v2 <= tag.size()) out.write (tag.data(), v2);
    const juce::int64 audioStart = out.getPosition();

    constexpr int chunk = 4096;
    std::vector<unsigned char> mp3 ((size_t) (chunk * 5 / 4 + 7200));
    const float* L = audio.getReadPointer (0);
    const float* R = audio.getReadPointer (ch == 2 ? 1 : 0);
    const int total = audio.getNumSamples();
    for (int pos = 0; pos < total; pos += chunk)
    {
        const int n = std::min (chunk, total - pos);
        const int bytes = lame_encode_buffer_ieee_float (gf, L + pos, R + pos, n, mp3.data(), (int) mp3.size());
        if (bytes < 0) return juce::Result::fail (juce::String::fromUTF8 ("MP3: greška enkodera (") + juce::String (bytes) + ").");
        if (bytes > 0 && ! out.write (mp3.data(), (size_t) bytes))
            return juce::Result::fail (juce::String::fromUTF8 ("Pisanje MP3 datoteke nije uspjelo (disk pun?)."));
        if (progress && (pos / chunk) % 32 == 0)
            if (! progress (0.85 + 0.15 * (double) pos / std::max (1, total)))
                return juce::Result::fail ("cancel");
    }
    const int flushed = lame_encode_flush (gf, mp3.data(), (int) mp3.size());
    if (flushed > 0) out.write (mp3.data(), (size_t) flushed);

    unsigned char v1[128];
    const size_t v1n = lame_get_id3v1_tag (gf, v1, sizeof (v1));
    if (v1n > 0 && v1n <= sizeof (v1)) out.write (v1, v1n);

    std::vector<unsigned char> lametag (lame_get_lametag_frame (gf, nullptr, 0) + 16);
    const size_t lt = lame_get_lametag_frame (gf, lametag.data(), lametag.size());
    if (lt > 0 && lt <= lametag.size() && out.setPosition (audioStart))
        out.write (lametag.data(), lt);
    out.flush();
    if (out.getStatus().failed()) return juce::Result::fail (out.getStatus().getErrorMessage());
    return juce::Result::ok();
}

juce::Result exportSong (const Device& source, const ExportSettings& set, const juce::File& file,
                         const ExportProgress& progress)
{
    file.getParentDirectory().createDirectory();
    juce::AudioBuffer<float> audio;
    auto r = renderSong (source, set, audio, progress);
    if (r.failed()) return r;
    r = set.format == ExportSettings::Mp3 ? writeMp3 (audio, set, file, progress) : writeWav (audio, set, file);
    if (r.failed()) file.deleteFile();
    else if (progress) progress (1.0);
    return r;
}
} // namespace uz
