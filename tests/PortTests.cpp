// WARNING: creates the port, plays on it like an old app, then removes it. No sound.
// ctest does not run it.
//
//   midi_tests --port

#include "core/Identity.h"
#include "midi/LoopbackPorts.h"
#include "midi/PortSession.h"

#include <Windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <thread>
#include <vector>

namespace
{
    using Clock = std::chrono::steady_clock;

    // Keeps every byte. Memory is reserved before, so that the callback does not allocate.
    class Recorder final : public midisynth::midi::MessageSink
    {
    public:
        Recorder() : m_bytes(4 * 1024 * 1024) {}

        void OnShort(uint32_t message) noexcept override
        {
            const uint8_t bytes[3] = { static_cast<uint8_t>(message), static_cast<uint8_t>(message >> 8), static_cast<uint8_t>(message >> 16) };
            Add(bytes, 3);
        }
        void OnSysex(const uint8_t* data, size_t size) noexcept override { Add(data, size); }

        size_t Size() const { return m_size.load(); }
        std::vector<uint8_t> Bytes(size_t from) const { return { m_bytes.begin() + from, m_bytes.begin() + Size() }; }
        Clock::time_point LastTime() const { return Clock::time_point(Clock::duration(m_lastTime.load())); }

    private:
        void Add(const uint8_t* data, size_t size) noexcept
        {
            const size_t start = m_size.load();
            if (start + size > m_bytes.size())
                return;
            std::copy_n(data, size, m_bytes.begin() + start);
            m_lastTime = Clock::now().time_since_epoch().count();
            m_size = start + size;
        }

        std::vector<uint8_t> m_bytes;
        std::atomic<size_t> m_size = 0;
        std::atomic<Clock::rep> m_lastTime = 0;
    };

    class Player
    {
    public:
        explicit Player(HMIDIOUT output) : m_output(output) {}

        void Short(int status, int data1, int data2 = 0)
        {
            const DWORD message = status | data1 << 8 | data2 << 16;
            m_failed |= midiOutShortMsg(m_output, message) != MMSYSERR_NOERROR;
            for (int i = 0; i < 3; ++i)
                expected.push_back(static_cast<uint8_t>(message >> 8 * i));
        }

        void Sysex(size_t size)
        {
            std::vector<uint8_t> data(size);
            for (size_t i = 0; i < size; ++i)
                data[i] = static_cast<uint8_t>((i * 7 + size) & 0x7F);
            data.front() = 0xF0;
            data.back() = 0xF7;
            expected.insert(expected.end(), data.begin(), data.end());

            MIDIHDR header{};
            header.lpData = reinterpret_cast<LPSTR>(data.data());
            header.dwBufferLength = static_cast<DWORD>(size);
            header.dwBytesRecorded = header.dwBufferLength;
            m_failed |= midiOutPrepareHeader(m_output, &header, sizeof(header)) != MMSYSERR_NOERROR;
            m_failed |= midiOutLongMsg(m_output, &header, sizeof(header)) != MMSYSERR_NOERROR;
            const auto deadline = Clock::now() + std::chrono::seconds(5);
            while (midiOutUnprepareHeader(m_output, &header, sizeof(header)) == MIDIERR_STILLPLAYING)
            {
                if (Clock::now() > deadline)
                {
                    std::printf("SysEx of %zu bytes still playing\n", size);
                    std::exit(2); // the header must not be freed
                }
                Sleep(1);
            }
        }

        bool Failed() const { return m_failed; }
        std::vector<uint8_t> expected;

    private:
        HMIDIOUT m_output;
        bool m_failed = false;
    };
}

int RunPortTests()
{
    int failures = 0;
    const auto expect = [&](bool condition, const char* text)
    {
        std::printf("%s: %s\n", condition ? "ok" : "FAILED", text);
        failures += condition ? 0 : 1;
    };

    const auto recorder = std::make_shared<Recorder>();
    midisynth::midi::PortSession session(std::make_shared<midisynth::midi::LoopbackPorts>(),
        { midisynth::identity::Game, midisynth::identity::Synth, midisynth::identity::Mutex },
        std::chrono::seconds(5));
    const midisynth::Result started = session.Start(L"Test MT-32", [](midisynth::TimedCall&) { return midisynth::Result{}; }, recorder);
    if (!started.Ok())
    {
        std::printf("FAILED: start, code %d: %ls\n", started.code, started.message.c_str());
        return 1;
    }

    std::wstring name;
    int number = -1;
    HMIDIOUT output = nullptr;
    if (session.GetPort(name, number).Ok()
        && midiOutOpen(&output, static_cast<UINT>(number), 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR)
    {
        const auto run = [&](const char* text, auto play)
        {
            const size_t from = recorder->Size();
            Player player(output);
            const auto start = Clock::now();
            play(player);
            const auto sent = Clock::now();
            while (recorder->Size() < from + player.expected.size() && Clock::now() < sent + std::chrono::seconds(3))
                Sleep(1);
            Sleep(50); // nothing more must come
            const auto bytes = recorder->Bytes(from);
            const auto ms = [](auto time) { return std::chrono::duration<double, std::milli>(time).count(); };
            std::printf("%zu of %zu bytes, sent in %.1f ms, received after %.1f ms\n",
                bytes.size(), player.expected.size(), ms(sent - start), ms(recorder->LastTime() - start));
            if (bytes != player.expected)
            {
                const auto difference = std::ranges::mismatch(bytes, player.expected);
                std::printf("first difference at byte %zd\n", difference.in1 - bytes.begin());
            }
            expect(!player.Failed() && bytes == player.expected, text);
        };

        run("first message after the start", [](Player& p) { p.Short(0x91, 60, 100); });
        run("every channel message on every channel", [](Player& p)
        {
            for (int channel = 0; channel < 16; ++channel)
            {
                for (const int status : { 0x80, 0x90, 0xA0, 0xB0, 0xE0 })
                    p.Short(status | channel, 1 + channel, 127 - channel);
                p.Short(0xC0 | channel, 5);
                p.Short(0xD0 | channel, 6);
            }
        });
        run("SysEx of many sizes", [](Player& p)
        {
            for (size_t size = 2; size <= 40; ++size)
                p.Sysex(size);
            for (const size_t size : { 256, 266, 1024, 4096 })
                p.Sysex(size);
        });
        run("longest SysEx", [](Player& p) { p.Sysex(midisynth::midi::MessageParser::MaxSysex); });
        run("notes and SysEx mixed", [](Player& p)
        {
            for (int i = 0; i < 100; ++i)
            {
                p.Short(0x91, i, 100);
                p.Sysex(20 + i);
                p.Short(0x81, i, 0);
            }
        });
        run("burst of 5000 messages", [](Player& p)
        {
            for (int i = 0; i < 5000; ++i)
                p.Short(0x90 | (i & 15), i % 128, i / 128);
        });

        std::vector<double> delays;
        for (int i = 0; i < 300; ++i)
        {
            const size_t from = recorder->Size();
            const auto start = Clock::now();
            midiOutShortMsg(output, 0x643C91);
            while (recorder->Size() == from && Clock::now() < start + std::chrono::seconds(1))
                std::this_thread::yield();
            delays.push_back(std::chrono::duration<double, std::milli>(recorder->LastTime() - start).count());
            Sleep(5);
        }
        std::ranges::sort(delays);
        std::printf("Delay of one note, 300 times: min %.3f, median %.3f, 99%% %.3f, max %.3f ms\n",
            delays.front(), delays[150], delays[297], delays.back());
        expect(delays.front() >= 0 && delays[297] < 10, "a note arrives in less than 10 ms");

        midiOutClose(output);
    }
    else
        expect(false, "the port opens like in an old app");

    expect(session.Stop().Ok(), "stop");
    std::printf(failures == 0 ? "All port tests passed\n" : "%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
