#include "audio/AudioOutput.h"

#include "core/Log.h"

#include <Windows.h>
#include <unknwn.h>
#include <mmreg.h>
#include <audioclient.h>
#include <avrt.h>
#include <mmdeviceapi.h>

#include <winrt/base.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <format>
#include <thread>
#include <utility>

namespace
{
    using namespace midisynth;
    using namespace midisynth::audio;
    using Clock = std::chrono::steady_clock;

    constexpr wchar_t Component[] = L"audio";

    // Without an output: time between two renderings, and between two attempts to open one.
    constexpr DWORD IdleStepMs = 10;
    constexpr auto RetryInterval = std::chrono::seconds(1);
    constexpr auto LostInterval = std::chrono::milliseconds(200);

    // The device asks for samples every few ms. After this time, it is considered lost.
    constexpr DWORD DeviceSilentMs = 2000;

    constexpr DWORD StopWaitMs = 1000;

    winrt::handle NewEvent(bool manualReset)
    {
        winrt::handle event{ CreateEventW(nullptr, manualReset, FALSE, nullptr) };
        winrt::check_bool(static_cast<bool>(event));
        return event;
    }

    // Signals an event when Windows has another default output, or none.
    struct DefaultWatcher : winrt::implements<DefaultWatcher, IMMNotificationClient>
    {
        DefaultWatcher() : changed(NewEvent(false)) {}

        HRESULT __stdcall OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) noexcept override
        {
            if (flow == eRender && role == eConsole)
                SetEvent(changed.get());
            return S_OK;
        }
        HRESULT __stdcall OnDeviceStateChanged(LPCWSTR, DWORD) noexcept override { return S_OK; }
        HRESULT __stdcall OnDeviceAdded(LPCWSTR) noexcept override { return S_OK; }
        HRESULT __stdcall OnDeviceRemoved(LPCWSTR) noexcept override { return S_OK; }
        HRESULT __stdcall OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) noexcept override { return S_OK; }

        winrt::handle changed;
    };

    struct Stream
    {
        winrt::com_ptr<IAudioClient> client;
        winrt::com_ptr<IAudioRenderClient> render;
        winrt::com_ptr<IAudioClock> clock;
        winrt::handle ready;
        UINT64 clockFrequency = 0;
        UINT32 bufferFrames = 0;

        // Written while it plays, logged after.
        uint64_t written = 0;
        uint32_t underruns = 0;
        uint64_t delayCount = 0;
        double delaySum = 0;
        double delayMax = 0;
        double lastUnderrun = 0; // in seconds of music
    };

    // Throws winrt::hresult_error if there is no usable output.
    Stream OpenDefault(IMMDeviceEnumerator* devices)
    {
        winrt::com_ptr<IMMDevice> device;
        winrt::check_hresult(devices->GetDefaultAudioEndpoint(eRender, eConsole, device.put()));

        Stream stream;
        winrt::check_hresult(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, stream.client.put_void()));

        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        format.nChannels = 2;
        format.nSamplesPerSec = SampleRate;
        format.wBitsPerSample = 32;
        format.nBlockAlign = format.nChannels * format.wBitsPerSample / 8;
        format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;

        // Duration 0: the smallest buffer that Windows considers safe.
        winrt::check_hresult(stream.client->Initialize(AUDCLNT_SHAREMODE_SHARED,
            AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
            0, 0, &format, nullptr));
        stream.ready = NewEvent(false);
        winrt::check_hresult(stream.client->SetEventHandle(stream.ready.get()));
        winrt::check_hresult(stream.client->GetBufferSize(&stream.bufferFrames));
        winrt::check_hresult(stream.client->GetService(__uuidof(IAudioRenderClient), stream.render.put_void()));
        winrt::check_hresult(stream.client->GetService(__uuidof(IAudioClock), stream.clock.put_void()));
        winrt::check_hresult(stream.clock->GetFrequency(&stream.clockFrequency));

        REFERENCE_TIME period = 0; // in units of 100 ns
        winrt::check_hresult(stream.client->GetDevicePeriod(&period, nullptr));
        log::Write(SYNTH_LOG_INFO, Component, SYNTH_OK, std::format(
            L"Default output open: {} Hz stereo, buffer {:.1f} ms, period {:.1f} ms",
            SampleRate, stream.bufferFrames * 1000.0 / SampleRate, period / 10000.0));
        return stream;
    }

    winrt::com_ptr<IMMDeviceEnumerator> CreateEnumerator()
    {
        return winrt::create_instance<IMMDeviceEnumerator>(__uuidof(MMDeviceEnumerator), CLSCTX_ALL);
    }

    Result AudioError(const winrt::hresult_error& error)
    {
        return Fail(SYNTH_AUDIO_FAILED, std::format(L"No usable audio output, Windows error 0x{:08X}: {}",
            static_cast<uint32_t>(error.code()), std::wstring_view(error.message())));
    }

    // Balances CoInitializeEx on threads that belong to the DLL.
    struct ComApartment
    {
        ComApartment() { winrt::init_apartment(winrt::apartment_type::multi_threaded); }
        ~ComApartment() { winrt::uninit_apartment(); }
    };
}

namespace midisynth::audio
{
    // Shared with the audio thread, which can outlive the AudioOutput if Windows blocks it.
    struct AudioOutput::Control
    {
        winrt::handle stop{ NewEvent(true) };
        winrt::handle started{ NewEvent(true) }; // firstResult is ready
        winrt::handle ended{ NewEvent(true) };
        Result firstResult;

        std::atomic<uint64_t> frames = 0;
        std::atomic<uint32_t> underruns = 0;
        std::atomic<uint32_t> reopened = 0;
        std::atomic<uint64_t> delayCount = 0;
        std::atomic<double> delaySum = 0;
        std::atomic<double> delayMax = 0;

        void Run(AudioSource& source) noexcept;

    private:
        enum class Ending { Stopped, DefaultChanged, DeviceLost };

        void RunWithCom(AudioSource& source);
        Ending Play(AudioSource& source, Stream& stream, HANDLE changed) noexcept;
        void MeasureDelay(Stream& stream) noexcept;
        void CatchUp(AudioSource& source) noexcept;

        // Where the music is, in time, while nothing plays.
        Clock::time_point m_renderedUntil;
        float m_discarded[2 * SampleRate / 100];
    };

    void AudioOutput::Control::Run(AudioSource& source) noexcept
    {
        try
        {
            RunWithCom(source);
        }
        catch (const winrt::hresult_error& error)
        {
            const Result result = AudioError(error);
            if (WaitForSingleObject(started.get(), 0) != WAIT_OBJECT_0)
                firstResult = result; // logged by the caller
            else
                log::Write(SYNTH_LOG_ERROR, Component, result.code, L"The sound stopped. " + result.message);
        }
        catch (...)
        {
            if (WaitForSingleObject(started.get(), 0) != WAIT_OBJECT_0)
                firstResult = { SYNTH_INTERNAL, {} };
        }
        SetEvent(started.get());
    }

    // This thread uses the log and allocates only while no stream is playing.
    void AudioOutput::Control::RunWithCom(AudioSource& source)
    {
        const ComApartment apartment;
        const auto devices = CreateEnumerator();
        const auto watcher = winrt::make_self<DefaultWatcher>();

        struct Registration
        {
            IMMDeviceEnumerator* devices;
            IMMNotificationClient* client;
            ~Registration() { devices->UnregisterEndpointNotificationCallback(client); }
        };
        winrt::check_hresult(devices->RegisterEndpointNotificationCallback(watcher.get()));
        const Registration registration{ devices.get(), watcher.get() };

        DWORD taskIndex = 0;
        const HANDLE priority = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
        if (priority == nullptr)
            log::Write(SYNTH_LOG_WARNING, Component, SYNTH_OK, L"Windows refused the audio priority.");

        bool first = true;
        bool failureLogged = false;
        Clock::time_point nextAttempt{};
        for (;;)
        {
            if (Clock::now() >= nextAttempt)
            {
                try
                {
                    ResetEvent(watcher->changed.get());
                    Stream stream = OpenDefault(devices.get());
                    if (!first)
                    {
                        reopened.fetch_add(1, std::memory_order_relaxed);
                        CatchUp(source);
                    }
                    winrt::check_hresult(stream.client->Start());
                    if (first)
                        SetEvent(started.get());
                    first = false;
                    failureLogged = false;

                    const Ending ending = Play(source, stream, watcher->changed.get());
                    m_renderedUntil = Clock::now();
                    stream.client->Stop();
                    log::Write(SYNTH_LOG_INFO, Component, SYNTH_OK, std::format(
                        L"Output closed after {:.1f} s. Underruns: {}, the last one at {:.1f} s. "
                        L"Delay to the device: average {:.1f}, maximum {:.1f} ms.",
                        static_cast<double>(stream.written) / SampleRate, stream.underruns, stream.lastUnderrun,
                        stream.delayCount == 0 ? 0.0 : stream.delaySum / static_cast<double>(stream.delayCount), stream.delayMax));
                    if (ending == Ending::Stopped)
                        break;
                    log::Write(SYNTH_LOG_INFO, Component, SYNTH_OK, ending == Ending::DefaultChanged
                        ? L"The default output changed."
                        : L"The output was lost.");
                    if (ending == Ending::DefaultChanged)
                        continue;
                    // Usually another setting of the same device, so it comes back quickly.
                    nextAttempt = Clock::now() + LostInterval;
                }
                catch (const winrt::hresult_error& error)
                {
                    if (first)
                        throw;
                    if (!failureLogged)
                        log::Write(SYNTH_LOG_WARNING, Component, SYNTH_AUDIO_FAILED, AudioError(error).message);
                    failureLogged = true;
                    nextAttempt = Clock::now() + RetryInterval;
                }
            }

            const HANDLE events[] = { stop.get(), watcher->changed.get() };
            const DWORD event = WaitForMultipleObjects(2, events, FALSE, IdleStepMs);
            if (event == WAIT_OBJECT_0)
                break;
            if (event == WAIT_OBJECT_0 + 1)
                nextAttempt = {};
            CatchUp(source);
        }

        if (priority != nullptr)
            AvRevertMmThreadCharacteristics(priority);
    }

    // The real-time part.
    AudioOutput::Control::Ending AudioOutput::Control::Play(AudioSource& source, Stream& stream, HANDLE changed) noexcept
    {
        const HANDLE events[] = { stop.get(), changed, stream.ready.get() };
        uint64_t& written = stream.written;

        for (;;)
        {
            // The device calls first when the stream starts, with an empty buffer.
            switch (WaitForMultipleObjects(3, events, FALSE, DeviceSilentMs))
            {
            case WAIT_OBJECT_0: return Ending::Stopped;
            case WAIT_OBJECT_0 + 1: return Ending::DefaultChanged;
            case WAIT_OBJECT_0 + 2: break;
            default: return Ending::DeviceLost;
            }

            UINT32 queued = 0;
            if (FAILED(stream.client->GetCurrentPadding(&queued)))
                return Ending::DeviceLost;
            if (queued == 0 && written > 0)
            {
                underruns.fetch_add(1, std::memory_order_relaxed);
                ++stream.underruns;
                stream.lastUnderrun = static_cast<double>(written) / SampleRate;
            }
            // Keep the buffer full: with less, some outputs crackle, such as Bluetooth speakers.
            const UINT32 free = stream.bufferFrames - queued;
            if (free == 0)
                continue;

            if (written > 0)
                MeasureDelay(stream);
            BYTE* buffer = nullptr;
            if (FAILED(stream.render->GetBuffer(free, &buffer)))
                return Ending::DeviceLost;
            source.Render(reinterpret_cast<float*>(buffer), free);
            if (FAILED(stream.render->ReleaseBuffer(free, 0)))
                return Ending::DeviceLost;
            written += free;
            frames.fetch_add(free, std::memory_order_relaxed);
        }
    }

    // Time until the device plays the next sample rendered.
    void AudioOutput::Control::MeasureDelay(Stream& stream) noexcept
    {
        UINT64 position = 0;
        if (FAILED(stream.clock->GetPosition(&position, nullptr)))
            return;
        const double delay = 1000.0 * (static_cast<double>(stream.written) / SampleRate
            - static_cast<double>(position) / static_cast<double>(stream.clockFrequency));
        ++stream.delayCount;
        stream.delaySum += delay;
        stream.delayMax = std::max(stream.delayMax, delay);
        delayCount.fetch_add(1, std::memory_order_relaxed);
        delaySum.store(delaySum.load(std::memory_order_relaxed) + delay, std::memory_order_relaxed);
        if (delay > delayMax.load(std::memory_order_relaxed))
            delayMax.store(delay, std::memory_order_relaxed);
    }

    void AudioOutput::Control::CatchUp(AudioSource& source) noexcept
    {
        constexpr uint32_t step = SampleRate / 100;
        constexpr auto stepTime = std::chrono::milliseconds(10);

        // After a pause of the PC, do not play the whole pause.
        m_renderedUntil = std::max(m_renderedUntil, Clock::now() - std::chrono::seconds(2));
        for (; m_renderedUntil + stepTime <= Clock::now(); m_renderedUntil += stepTime)
            source.Render(m_discarded, step);
    }

    Result AudioOutput::Probe()
    {
        try
        {
            const ComApartment apartment;
            OpenDefault(CreateEnumerator().get());
            return {};
        }
        catch (const winrt::hresult_error& error)
        {
            return AudioError(error);
        }
    }

    AudioOutput::AudioOutput() = default;

    AudioOutput::~AudioOutput()
    {
        Stop();
    }

    Result AudioOutput::Start(std::shared_ptr<AudioSource> source)
    {
        const auto control = std::make_shared<Control>();
        std::thread([control, source = std::move(source)]() mutable
        {
            control->Run(*source);
            source.reset();
            SetEvent(control->ended.get());
        }).detach();

        WaitForSingleObject(control->started.get(), INFINITE);
        if (!control->firstResult.Ok())
            return control->firstResult;
        m_control = control;
        return {};
    }

    void AudioOutput::Stop()
    {
        if (!m_control)
            return;
        SetEvent(m_control->stop.get());
        if (WaitForSingleObject(m_control->ended.get(), StopWaitMs) != WAIT_OBJECT_0)
            log::Write(SYNTH_LOG_WARNING, Component, SYNTH_AUDIO_FAILED, L"Windows did not close the audio output in time.");
    }

    OutputStats AudioOutput::Stats() const
    {
        if (!m_control)
            return {};
        const uint64_t count = m_control->delayCount;
        return { m_control->frames, m_control->underruns, m_control->reopened,
            count == 0 ? 0.0 : m_control->delaySum / static_cast<double>(count), m_control->delayMax };
    }
}
