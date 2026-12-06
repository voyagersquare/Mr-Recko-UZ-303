#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// Records whatever the computer is playing (YouTube, a DAW, a media player ...) so it can
// be sampled.  Windows only: WASAPI *process loopback* capturing every process EXCEPT this
// application, so the unit's own output never feeds back into its input.
// Needs Windows 10 version 2004 (build 19041) or newer.
//
// The capture runs on its own thread at the capture device clock; read() is called from the
// audio callback and resamples adaptively so the two clocks never drift apart.
class SystemAudioCapture
{
public:
    SystemAudioCapture() = default;
    ~SystemAudioCapture() { stop(); }

    static bool isSupportedPlatform();

    void start (double deviceSampleRate);
    void stop();

    enum class State { Stopped, Starting, Running, Failed };
    State getState() const { return (State) state.load(); }
    std::string getError() const;

    // audio thread: adds (or writes) n frames of captured stereo audio
    void read (float* left, float* right, int n, bool add);

private:
    void run (double rate);
    void write (const float* interleaved, uint32_t frames);
    void fail (const std::string& message);

    static constexpr uint32_t ringFrames = 1u << 17; // ~2.7 s at 48 kHz
    std::vector<float> ring = std::vector<float> (ringFrames * 2, 0.0f);
    std::atomic<uint64_t> writePos { 0 };
    std::atomic<double> captureRate { 0.0 };
    std::atomic<int> state { (int) State::Stopped };
    std::atomic<bool> quit { false };
    std::thread thread;

    // reader (audio thread) state
    double deviceRate = 44100.0;
    double readPos = 0.0;
    bool synced = false;

    mutable std::mutex errorLock;
    std::string error;
};
