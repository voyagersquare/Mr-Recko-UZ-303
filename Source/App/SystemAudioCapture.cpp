// No JUCE in this file on purpose: it needs the Windows 10 SDK declarations, which
// JUCE's older _WIN32_WINNT default would hide.
#include "SystemAudioCapture.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #undef _WIN32_WINNT
 #define _WIN32_WINNT 0x0A00
 #undef NTDDI_VERSION
 #define NTDDI_VERSION 0x0A00000C
 #include <windows.h>
 #include <objbase.h>
 #include <mmdeviceapi.h>
 #include <audioclient.h>
 #include <audioclientactivationparams.h>
 #include <mmreg.h>
 #pragma comment(lib, "mmdevapi.lib")
 #pragma comment(lib, "ole32.lib")
#endif

std::string SystemAudioCapture::getError() const
{
    std::lock_guard<std::mutex> l (errorLock);
    return error;
}

void SystemAudioCapture::fail (const std::string& message)
{
    {
        std::lock_guard<std::mutex> l (errorLock);
        error = message;
    }
    state.store ((int) State::Failed);
}

void SystemAudioCapture::write (const float* interleaved, uint32_t frames)
{
    uint64_t w = writePos.load (std::memory_order_relaxed);
    for (uint32_t i = 0; i < frames; ++i)
    {
        const size_t idx = (size_t) ((w + i) & (ringFrames - 1)) * 2;
        ring[idx] = interleaved[i * 2];
        ring[idx + 1] = interleaved[i * 2 + 1];
    }
    writePos.store (w + frames, std::memory_order_release);
}

void SystemAudioCapture::read (float* left, float* right, int n, bool add)
{
    const double capRate = captureRate.load();
    if (getState() != State::Running || capRate <= 0)
    {
        synced = false;
        if (! add)
        {
            std::fill (left, left + n, 0.0f);
            std::fill (right, right + n, 0.0f);
        }
        return;
    }
    const uint64_t w = writePos.load (std::memory_order_acquire);
    const double target = capRate * 0.04; // 40 ms safety margin
    if (! synced || readPos > (double) w || (double) w - readPos > target * 4.0)
    {
        readPos = std::max (0.0, (double) w - target);
        synced = true;
    }
    const double base = capRate / deviceRate;
    for (int i = 0; i < n; ++i)
    {
        const double avail = (double) w - readPos;
        float l = 0.0f, r = 0.0f;
        if (avail >= 2.0)
        {
            const double err = std::clamp ((avail - target) / target, -1.0, 1.0);
            const double ratio = base * (1.0 + 0.003 * err);
            const uint64_t i0 = (uint64_t) readPos;
            const float f = (float) (readPos - (double) i0);
            const size_t a = (size_t) (i0 & (ringFrames - 1)) * 2;
            const size_t b = (size_t) ((i0 + 1) & (ringFrames - 1)) * 2;
            l = ring[a] + (ring[b] - ring[a]) * f;
            r = ring[a + 1] + (ring[b + 1] - ring[a + 1]) * f;
            readPos += ratio;
        }
        if (add) { left[i] += l; right[i] += r; }
        else { left[i] = l; right[i] = r; }
    }
}

void SystemAudioCapture::stop()
{
    quit.store (true);
    if (thread.joinable()) thread.join();
    quit.store (false);
    if (getState() != State::Failed) state.store ((int) State::Stopped);
}

#if ! defined(_WIN32)

bool SystemAudioCapture::isSupportedPlatform() { return false; }

void SystemAudioCapture::start (double)
{
    fail ("Snimanje zvuka s računala dostupno je samo na Windowsu.");
}

void SystemAudioCapture::run (double) {}

#else

bool SystemAudioCapture::isSupportedPlatform() { return true; }

void SystemAudioCapture::start (double rate)
{
    stop();
    {
        std::lock_guard<std::mutex> l (errorLock);
        error.clear();
    }
    deviceRate = rate > 0 ? rate : 44100.0;
    synced = false;
    state.store ((int) State::Starting);
    thread = std::thread ([this, rate] { run (rate); });
}

namespace
{
// ActivateAudioInterfaceAsync needs an agile completion handler
class ActivateHandler final : public IActivateAudioInterfaceCompletionHandler, public IAgileObject
{
public:
    ActivateHandler() { done = CreateEventW (nullptr, TRUE, FALSE, nullptr); }
    ~ActivateHandler()
    {
        if (client) client->Release();
        if (done) CloseHandle (done);
    }

    HRESULT STDMETHODCALLTYPE QueryInterface (REFIID riid, void** ppv) override
    {
        if (ppv == nullptr) return E_POINTER;
        if (riid == __uuidof (IUnknown) || riid == __uuidof (IActivateAudioInterfaceCompletionHandler))
            *ppv = static_cast<IActivateAudioInterfaceCompletionHandler*> (this);
        else if (riid == __uuidof (IAgileObject))
            *ppv = static_cast<IAgileObject*> (this);
        else
        {
            *ppv = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG) InterlockedIncrement (&refs); }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const auto r = InterlockedDecrement (&refs);
        if (r == 0) delete this;
        return (ULONG) r;
    }

    HRESULT STDMETHODCALLTYPE ActivateCompleted (IActivateAudioInterfaceAsyncOperation* op) override
    {
        HRESULT activateResult = E_FAIL;
        IUnknown* unk = nullptr;
        HRESULT h = op->GetActivateResult (&activateResult, &unk);
        if (SUCCEEDED (h) && SUCCEEDED (activateResult) && unk != nullptr)
            result = unk->QueryInterface (__uuidof (IAudioClient), reinterpret_cast<void**> (&client));
        else
            result = FAILED (h) ? h : activateResult;
        if (unk) unk->Release();
        SetEvent (done);
        return S_OK;
    }

    HANDLE done = nullptr;
    HRESULT result = E_FAIL;
    IAudioClient* client = nullptr;

private:
    LONG refs = 1;
};

std::string hr (const char* what, HRESULT h)
{
    char buf[160];
    std::snprintf (buf, sizeof (buf), "%s (0x%08lX)", what, (unsigned long) h);
    return buf;
}
} // namespace

void SystemAudioCapture::run (double rate)
{
    const HRESULT coInit = CoInitializeEx (nullptr, COINIT_MULTITHREADED);

    IAudioClient* client = nullptr;
    IAudioCaptureClient* capture = nullptr;
    HANDLE evt = nullptr;

    auto cleanup = [&] {
        if (client) client->Stop();
        if (capture) capture->Release();
        if (client) client->Release();
        if (evt) CloseHandle (evt);
        if (SUCCEEDED (coInit)) CoUninitialize();
    };

    // ---- activate a process-loopback client that leaves out our own process ----------
    {
        AUDIOCLIENT_ACTIVATION_PARAMS params {};
        params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
        params.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE;
        params.ProcessLoopbackParams.TargetProcessId = GetCurrentProcessId();

        PROPVARIANT pv {};
        pv.vt = VT_BLOB;
        pv.blob.cbSize = sizeof (params);
        pv.blob.pBlobData = reinterpret_cast<BYTE*> (&params);

        auto* handler = new ActivateHandler();
        IActivateAudioInterfaceAsyncOperation* op = nullptr;
        HRESULT h = ActivateAudioInterfaceAsync (VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof (IAudioClient), &pv,
                                                 handler, &op);
        if (SUCCEEDED (h))
        {
            if (WaitForSingleObject (handler->done, 5000) != WAIT_OBJECT_0) h = E_FAIL;
            else h = handler->result;
            if (SUCCEEDED (h))
            {
                client = handler->client;
                handler->client = nullptr;
            }
        }
        if (op) op->Release();
        handler->Release();
        if (FAILED (h) || client == nullptr)
        {
            fail (hr ("Snimanje zvuka s računala nije uspjelo pokrenuti. Potreban je Windows 10 "
                      "verzija 2004 ili noviji.", h));
            cleanup();
            return;
        }
    }

    // ---- format: float at the device rate if possible, the engine converts ------------
    const DWORD flags = AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK
                        | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    bool isFloat = false;
    HRESULT h = E_FAIL;
    const double rates[] = { rate, 48000.0, 44100.0 };
    for (int fmtKind = 0; fmtKind < 2 && FAILED (h); ++fmtKind)
        for (double r : rates)
        {
            if (r <= 0) continue;
            WAVEFORMATEX fmt {};
            fmt.wFormatTag = fmtKind == 0 ? WAVE_FORMAT_IEEE_FLOAT : WAVE_FORMAT_PCM;
            fmt.nChannels = 2;
            fmt.nSamplesPerSec = (DWORD) std::lround (r);
            fmt.wBitsPerSample = fmtKind == 0 ? 32 : 16;
            fmt.nBlockAlign = (WORD) (fmt.nChannels * fmt.wBitsPerSample / 8);
            fmt.nAvgBytesPerSec = fmt.nSamplesPerSec * fmt.nBlockAlign;
            h = client->Initialize (AUDCLNT_SHAREMODE_SHARED, flags, 200000 /* 20 ms */, 0, &fmt, nullptr);
            if (SUCCEEDED (h))
            {
                isFloat = fmtKind == 0;
                captureRate.store ((double) fmt.nSamplesPerSec);
                break;
            }
        }
    if (FAILED (h))
    {
        fail (hr ("Format zvuka s računala nije podržan.", h));
        cleanup();
        return;
    }

    evt = CreateEventW (nullptr, FALSE, FALSE, nullptr);
    h = client->SetEventHandle (evt);
    if (SUCCEEDED (h)) h = client->GetService (__uuidof (IAudioCaptureClient), reinterpret_cast<void**> (&capture));
    if (SUCCEEDED (h)) h = client->Start();
    if (FAILED (h))
    {
        fail (hr ("Snimanje zvuka s računala nije moguće pokrenuti.", h));
        cleanup();
        return;
    }

    state.store ((int) State::Running);
    std::vector<float> tmp;
    while (! quit.load())
    {
        WaitForSingleObject (evt, 100);
        UINT32 packet = 0;
        while (! quit.load() && SUCCEEDED (capture->GetNextPacketSize (&packet)) && packet > 0)
        {
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD bufFlags = 0;
            if (FAILED (capture->GetBuffer (&data, &frames, &bufFlags, nullptr, nullptr))) break;
            tmp.resize ((size_t) frames * 2);
            if ((bufFlags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || data == nullptr)
                std::fill (tmp.begin(), tmp.end(), 0.0f);
            else if (isFloat)
                std::memcpy (tmp.data(), data, tmp.size() * sizeof (float));
            else
            {
                const auto* s = reinterpret_cast<const int16_t*> (data);
                for (size_t k = 0; k < tmp.size(); ++k) tmp[k] = (float) s[k] * (1.0f / 32768.0f);
            }
            write (tmp.data(), frames);
            capture->ReleaseBuffer (frames);
        }
    }

    cleanup();
    state.store ((int) State::Stopped);
}

#endif
