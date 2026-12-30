// Tests that create no MIDI port. Run them with ctest.
// Start is only called with arguments that are refused before a port is created.

#include "Api.h"

#include "Expect.h"
#include "core/Checks.h"
#include "core/Identity.h"
#include "core/InstanceLock.h"
#include "core/Log.h"
#include "midi/LoopbackPorts.h"
#include "midi/PortSession.h"
#include "synth/Mt32Synth.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

int RunRomTests(const wchar_t* folder, const wchar_t* wavPath); // RomTests.cpp
int RunPortTests(); // PortTests.cpp
int RunSoundTests(const wchar_t* data, int seconds, float volume, bool withPort); // SoundTests.cpp
int RunSoundFontTests(const wchar_t* file, const wchar_t* wavPath); // SoundFontTests.cpp
void TestMessageQueue();
void TestVolume();
void TestSoundFont(const fs::path& parent);
void TestDataSearch(const fs::path& parent);
void TestSettings(const fs::path& parent); // SettingsTests.cpp

namespace
{
    std::string ReadFile(const fs::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
    }

    void TestWindowsVersion()
    {
        EXPECT(!midisynth::IsSupportedWindowsBuild(0));
        EXPECT(!midisynth::IsSupportedWindowsBuild(19045)); // Windows 10 22H2
        EXPECT(!midisynth::IsSupportedWindowsBuild(26100)); // Windows 11 24H2
        EXPECT(midisynth::IsSupportedWindowsBuild(26200));  // Windows 11 25H2
        EXPECT(midisynth::IsSupportedWindowsBuild(26300));
        EXPECT(midisynth::CheckWindows(19045).code == SYNTH_UNSUPPORTED_WINDOWS);
        EXPECT(midisynth::GetWindowsBuild() > 0);
    }

    // Invented files only. The tests with real ROMs are in RomTests.cpp.
    void TestRomFolder(const fs::path& folder)
    {
        const fs::path roms = folder / L"ROMs é à 音 test";
        std::unique_ptr<midisynth::synth::Mt32Synth> synth;
        const auto load = [&](const wchar_t* path) { return midisynth::synth::Mt32Synth::Load(path, synth).code; };
        const auto write = [](const fs::path& path, size_t size)
        {
            std::ofstream(path, std::ios::binary) << std::string(size, 'x');
        };

        EXPECT(load(nullptr) == SYNTH_BAD_ARGUMENT);
        EXPECT(load(L"") == SYNTH_BAD_ARGUMENT);
        EXPECT(load(roms.c_str()) == SYNTH_ROMS_MISSING);
        fs::create_directories(roms / L"subfolder");
        EXPECT(load(roms.c_str()) == SYNTH_ROMS_MISSING);

        write(roms / L"subfolder" / L"MT32_CONTROL.ROM", 65536); // subfolders are not searched
        write(roms / L"empty.rom", 0);
        write(roms / L"small.rom", 65535);
        write(roms / L"large.rom", 2 * 1024 * 1024);
        EXPECT(load(roms.c_str()) == SYNTH_ROMS_MISSING);
        EXPECT(load((roms / L"small.rom").c_str()) == SYNTH_ROMS_MISSING);

        write(roms / L"MT32_CONTROL é.ROM", 65536);
        write(roms / L"MT32_PCM.ROM", 524288);
        EXPECT(load(roms.c_str()) == SYNTH_ROMS_MISSING); // right names and sizes, unknown content
        EXPECT(midisynth::synth::Mt32Synth::Load(std::vector<midisynth::synth::RomFile>{}, synth).code == SYNTH_ROMS_INVALID);
        EXPECT(!synth);
    }

    void TestNamesAndIds()
    {
        EXPECT(midisynth::CheckPortName(L"Test MT-32").Ok());
        EXPECT(midisynth::CheckPortName(std::wstring(23, L'a').c_str()).Ok());
        EXPECT(!midisynth::CheckPortName(std::wstring(24, L'a').c_str()).Ok());
        EXPECT(!midisynth::CheckPortName(L"").Ok());
        EXPECT(!midisynth::CheckPortName(L" a").Ok());
        EXPECT(!midisynth::CheckPortName(L"a\tb").Ok());

        for (const std::wstring id : { midisynth::identity::Game, midisynth::identity::Synth })
        {
            EXPECT(id.size() <= 32);
            for (const wchar_t c : id)
                EXPECT(c < 128 && std::iswalnum(c) && c != L'X');
        }

        using midisynth::midi::IsLoopbackEndpoint;
        const wchar_t device[] = L"\\\\?\\SWD#MIDISRV#MIDIU_LOOP_A_TESTGAME#{guid}";
        EXPECT(IsLoopbackEndpoint(device, L'A', L"TestGame"));
        EXPECT(!IsLoopbackEndpoint(device, L'B', L"TestGame"));
        EXPECT(!IsLoopbackEndpoint(device, L'A', L"Test"));
        EXPECT(!IsLoopbackEndpoint(L"", L'A', L"TestGame"));
    }

    // One name per process, so that two runs of the tests cannot disturb each other.
    std::wstring TestMutexName(const wchar_t* suffix)
    {
        return L"Local\\MidiSynthUnitTest" + std::to_wstring(GetCurrentProcessId()) + suffix;
    }

    void TestInstanceLock()
    {
        const std::wstring name = TestMutexName(L"Lock");
        midisynth::InstanceLock first;
        midisynth::InstanceLock second;
        EXPECT(first.TryAcquire(name.c_str()));
        EXPECT(!second.TryAcquire(name.c_str()));
        first.Release();
        EXPECT(second.TryAcquire(name.c_str()));
    }

    void TestLog(const fs::path& folder)
    {
        namespace log = midisynth::log;
        const fs::path path = folder / L"journal é 音.log";
        EXPECT(log::Open(path.c_str(), SYNTH_LOG_INFO));
        log::Write(SYNTH_LOG_INFO, L"test", 7, L"first é\r\nsecond");
        log::Write(SYNTH_LOG_DEBUG, L"test", 0, L"hidden");
        EXPECT(log::Open(nullptr, SYNTH_LOG_INFO));
        const std::string text = ReadFile(path);
        EXPECT(text.ends_with(" info test 7 first \xC3\xA9  second\r\n"));
        EXPECT(text.find("hidden") == std::string::npos);

        std::ofstream(path, std::ios::binary) << std::string(1024 * 1024, 'x');
        EXPECT(log::Open(path.c_str(), SYNTH_LOG_INFO));
        log::Write(SYNTH_LOG_INFO, L"test", 0, L"after rotation");
        log::Open(nullptr, SYNTH_LOG_INFO);
        EXPECT(fs::file_size(path) < 200);
        EXPECT(fs::file_size(path.wstring() + L".old") == 1024 * 1024);

        EXPECT(!log::Open((folder / L"missing" / L"a.log").c_str(), SYNTH_LOG_INFO));
        log::Write(SYNTH_LOG_INFO, L"test", 0, L"goes nowhere");
    }

    void TestApi(const fs::path& folder)
    {
        wchar_t text[256];
        int number = 0;
        EXPECT(Synth_GetVersion(text, 256) == SYNTH_OK && text[0] != L'\0');
        EXPECT(Synth_GetVersion(text, 2) == SYNTH_BAD_ARGUMENT && text[0] == L'\0');
        EXPECT(Synth_GetVersion(nullptr, 0) == SYNTH_BAD_ARGUMENT);
        EXPECT(Synth_SetLog(nullptr, 9) == SYNTH_BAD_ARGUMENT);
        EXPECT(Synth_Log(SYNTH_LOG_INFO, L"no file is open") == SYNTH_OK);
        EXPECT(Synth_Log(SYNTH_LOG_INFO, nullptr) == SYNTH_BAD_ARGUMENT);
        EXPECT(Synth_Log(9, L"x") == SYNTH_BAD_ARGUMENT);
        EXPECT(Synth_SetLog((folder / L"missing" / L"a.log").c_str(), SYNTH_LOG_INFO) == SYNTH_BAD_ARGUMENT);

        const wchar_t* const places[] = { folder.c_str(), L"", nullptr };
        for (const int mode : { -1, 2 })
        {
            EXPECT(Synth_Start(mode, places, 1, nullptr) == SYNTH_BAD_ARGUMENT);
            EXPECT(Synth_GetLastError(text, 256) == SYNTH_OK && text[0] != L'\0');
            EXPECT(Synth_Stop() == SYNTH_OK); // clears the error
            EXPECT(Synth_Check(mode, places, 1) == SYNTH_BAD_ARGUMENT);
            EXPECT(Synth_GetLastError(text, 256) == SYNTH_OK && text[0] != L'\0');
        }
        EXPECT(Synth_GetLastError(text, 2) == SYNTH_BAD_ARGUMENT && text[0] == L'\0');

        for (const int mode : { SYNTH_MODE_MT32, SYNTH_MODE_GM })
        {
            EXPECT(Synth_Start(mode, nullptr, 1, nullptr) == SYNTH_BAD_ARGUMENT);
            EXPECT(Synth_Start(mode, places, -1, nullptr) == SYNTH_BAD_ARGUMENT);
            EXPECT(Synth_Start(mode, places, 2, nullptr) == SYNTH_BAD_ARGUMENT);
            EXPECT(Synth_Start(mode, places + 2, 1, nullptr) == SYNTH_BAD_ARGUMENT);
            EXPECT(Synth_Start(mode, places, 1, L"") == SYNTH_BAD_ARGUMENT);
            EXPECT(Synth_Check(mode, places, 3) == SYNTH_BAD_ARGUMENT);
        }
        EXPECT(Synth_GetPortInfo(text, 256, &number) == SYNTH_BAD_ARGUMENT && number == -1);
        EXPECT(Synth_GetPortInfo(nullptr, 0, nullptr) == SYNTH_BAD_ARGUMENT);
        EXPECT(Synth_Stop() == SYNTH_OK);
        EXPECT(Synth_GetLastError(text, 256) == SYNTH_OK && text[0] == L'\0');
        EXPECT(Synth_GetOutputPort(-1, text, 256) == SYNTH_BAD_ARGUMENT);
        EXPECT(Synth_GetOutputPort(100000, text, 256) == SYNTH_BAD_ARGUMENT);
        EXPECT(Synth_GetAudioOutput(-1, text, 256) == SYNTH_BAD_ARGUMENT);
        EXPECT(Synth_GetAudioOutput(100000, text, 256) == SYNTH_BAD_ARGUMENT);
        EXPECT(Synth_GetAudioOutput(0, nullptr, 0) == SYNTH_BAD_ARGUMENT);
    }

    class Recording final : public midisynth::midi::MessageSink
    {
    public:
        void OnShort(uint32_t message) noexcept override
        {
            for (int i = 0; i < 3; ++i)
                bytes.push_back(static_cast<uint8_t>(message >> 8 * i));
        }
        void OnSysex(const uint8_t* data, size_t size) noexcept override { bytes.insert(bytes.end(), data, data + size); }
        void Close() override { ++closed; }

        std::atomic<int> closed = 0;

        std::vector<uint8_t> bytes;
    };

    void TestMessageParser()
    {
        using midisynth::midi::MessageParser;
        using Bytes = std::vector<uint8_t>;
        const auto sink = std::make_shared<Recording>();
        const auto parser = std::make_unique<MessageParser>(sink);
        const auto push = [&](uint32_t word0, uint32_t word1 = 0)
        {
            const uint32_t words[4] = { word0, word1 };
            parser->Push(words);
        };
        const auto received = [&](const Bytes& expected)
        {
            const bool same = sink->bytes == expected;
            sink->bytes.clear();
            return same;
        };
        const auto& count = parser->Count();

        push(0x20913C64); // note on
        push(0x20C10500); // program change
        EXPECT(received({ 0x91, 0x3C, 0x64, 0xC1, 0x05, 0x00 }));

        push(0x30034110, 0x16000000);
        EXPECT(received({ 0xF0, 0x41, 0x10, 0x16, 0xF7 }));
        push(0x30000000);
        EXPECT(received({ 0xF0, 0xF7 }));

        // Three packets, with a clock and another group in between.
        push(0x30160102, 0x03040506);
        push(0x10F80000);
        push(0x21913C64);
        push(0x30260708, 0x090A0B0C);
        push(0x30310D00);
        EXPECT(received({ 0xF0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 0xF7 }));
        EXPECT(count.shortMessages == 2 && count.sysex == 3 && count.brokenSysex == 0);

        // Interrupted by a note, then the rest without a start.
        push(0x30160102, 0x03040506);
        push(0x20903C64);
        EXPECT(received({ 0x90, 0x3C, 0x64 }) && count.brokenSysex == 1);
        push(0x30260708, 0x090A0B0C);
        push(0x30310D00);
        EXPECT(received({}) && count.brokenSysex == 2);

        // A new start replaces a message without an end.
        push(0x30160102, 0x03040506);
        push(0x30014200);
        EXPECT(received({ 0xF0, 0x42, 0xF7 }) && count.brokenSysex == 3);

        // Wrong sizes and states, timing and MIDI 2.0 messages.
        push(0x30070102, 0x03040506);
        push(0x30F10102);
        push(0x00200000);
        push(0x40903C00, 0xFFFF0000);
        EXPECT(received({}) && count.brokenSysex == 3);

        // The longest message, then one byte more.
        const auto sendLong = [&](size_t dataSize)
        {
            push(0x30100000);
            for (; dataSize > 6; dataSize -= 6)
                push(0x30260101, 0x01010101);
            push(0x30300000 | static_cast<uint32_t>(dataSize) << 16 | 0x0101, 0x01010101);
        };
        sendLong(MessageParser::MaxSysex - 2);
        EXPECT(sink->bytes.size() == MessageParser::MaxSysex && sink->bytes.back() == 0xF7);
        sink->bytes.clear();
        sendLong(MessageParser::MaxSysex - 1);
        EXPECT(received({}) && count.tooLongSysex == 1);
        push(0x20903C64);
        EXPECT(received({ 0x90, 0x3C, 0x64 }) && count.brokenSysex == 3);
    }

    // Stands for Windows. Each function can block until Release, like a service that hangs.
    class FakePorts final : public midisynth::midi::PortProvider
    {
    public:
        enum Step { None, Service, Open_, Listening, Number, Closing, Removal };

        midisynth::Result CheckAvailable() override { Pass(Service); return {}; }

        midisynth::Result Open(const midisynth::midi::PortRequest&) override
        {
            Pass(Open_);
            if (!openFails)
                exists = true;
            ++opened;
            return openFails ? midisynth::Fail(SYNTH_PORT_FAILED, L"fake failure") : midisynth::Result{};
        }

        class FakeListener final : public midisynth::midi::Listener
        {
        public:
            explicit FakeListener(FakePorts& ports) : m_ports(ports) { m_ports.listening = true; }
            void Close() override
            {
                m_ports.Pass(Closing);
                m_ports.listening = false;
            }

        private:
            FakePorts& m_ports;
        };

        midisynth::Result Listen(const midisynth::midi::PortRequest&, std::shared_ptr<midisynth::midi::MessageSink>,
            std::shared_ptr<midisynth::midi::Listener>& listener) override
        {
            Pass(Listening);
            if (listenFails)
                return midisynth::Fail(SYNTH_PORT_FAILED, L"fake failure");
            listener = std::make_shared<FakeListener>(*this);
            return {};
        }

        midisynth::Result FindNumber(const midisynth::midi::PortRequest&, std::optional<int>& number) override
        {
            Pass(Number);
            if (!listening)
                wrongOrder = true;
            if (exists && visible)
                number = 4;
            return {};
        }

        midisynth::Result Remove(const std::wstring&, const std::wstring&) override
        {
            Pass(Removal);
            if (listening)
                wrongOrder = true;
            exists = false;
            return {};
        }

        void Block(Step step)
        {
            const std::lock_guard lock(m_mutex);
            m_blocked = step;
        }

        void Release()
        {
            Block(None);
            m_released.notify_all();
        }

        std::atomic<bool> exists = false;
        std::atomic<bool> visible = true;
        std::atomic<bool> openFails = false;
        std::atomic<bool> listenFails = false;
        std::atomic<bool> listening = false;
        std::atomic<bool> wrongOrder = false; // port visible or removed at the wrong time
        std::atomic<int> opened = 0;

    private:
        void Pass(Step step)
        {
            std::unique_lock lock(m_mutex);
            m_released.wait(lock, [&] { return m_blocked != step; });
        }

        std::mutex m_mutex;
        std::condition_variable m_released;
        Step m_blocked = None;
    };

    // A service that hangs, answers late or fails. The time limit is short here.
    void TestTimeLimit()
    {
        using namespace std::chrono_literals;
        using midisynth::midi::PortSession;
        using Clock = std::chrono::steady_clock;
        constexpr auto limit = 300ms;
        const midisynth::midi::PortIdentity identity{ L"game", L"synth", TestMutexName(L"Session") };
        const auto good = [](midisynth::TimedCall&) { return midisynth::Result{}; };
        const auto sink = std::make_shared<Recording>();
        std::wstring name;
        int number = -1;

        const auto isLockFree = [&]
        {
            midisynth::InstanceLock lock;
            return lock.TryAcquire(identity.mutexName.c_str());
        };
        const auto becomesTrue = [](auto condition)
        {
            for (int i = 0; i < 200; ++i)
            {
                if (condition())
                    return true;
                std::this_thread::sleep_for(10ms);
            }
            return false;
        };
        const auto takesTheLimit = [&](auto call, int code)
        {
            const auto start = Clock::now();
            const bool rightCode = call().code == code;
            const auto time = Clock::now() - start;
            return rightCode && time >= limit - 50ms && time < limit + 1500ms;
        };
        const auto isImmediate = [&](auto call, int code)
        {
            const auto start = Clock::now();
            return call().code == code && Clock::now() - start < limit / 2;
        };

        // Normal life, then a second instance.
        {
            const auto ports = std::make_shared<FakePorts>();
            PortSession session(ports, identity, limit);
            PortSession other(ports, identity, limit);
            EXPECT(session.GetPort(name, number).code == SYNTH_BAD_ARGUMENT);
            EXPECT(session.Start(L"Test", good, sink).Ok());
            EXPECT(session.GetPort(name, number).Ok() && name == L"Test" && number == 4);
            EXPECT(session.Start(L"Test", good, sink).code == SYNTH_ALREADY_RUNNING);
            EXPECT(other.Start(L"Test", good, sink).code == SYNTH_ALREADY_RUNNING);
            EXPECT(other.Cleanup().code == SYNTH_ALREADY_RUNNING);
            EXPECT(ports->exists && ports->opened == 1);
            ports->visible = false;
            EXPECT(session.GetPort(name, number).code == SYNTH_PORT_TIMEOUT);
            EXPECT(ports->listening);
            EXPECT(session.Stop().Ok() && !ports->exists && !ports->listening && !ports->wrongOrder && isLockFree());
        }

        // The service never answers, then wakes up: nothing is created.
        {
            const auto ports = std::make_shared<FakePorts>();
            PortSession session(ports, identity, limit);
            ports->Block(FakePorts::Service);
            EXPECT(takesTheLimit([&] { return session.Start(L"Test", good, sink); }, SYNTH_MIDI_UNAVAILABLE));
            EXPECT(isImmediate([&] { return session.Start(L"Test", good, sink); }, SYNTH_MIDI_UNAVAILABLE));
            EXPECT(isImmediate([&] { return session.Check(good); }, SYNTH_MIDI_UNAVAILABLE));
            EXPECT(isImmediate([&] { return session.Stop(); }, SYNTH_OK));
            ports->Release();
            EXPECT(becomesTrue([&] { return session.Check(good).Ok(); }));
            EXPECT(ports->opened == 0 && isLockFree());
        }

        // The creation ends too late: the port is removed, and the lock is kept until then.
        {
            const auto ports = std::make_shared<FakePorts>();
            PortSession session(ports, identity, limit);
            ports->Block(FakePorts::Open_);
            EXPECT(takesTheLimit([&] { return session.Start(L"Test", good, sink); }, SYNTH_MIDI_UNAVAILABLE));
            EXPECT(!isLockFree());
            ports->Release();
            EXPECT(becomesTrue(isLockFree));
            EXPECT(ports->opened == 1 && !ports->exists);
            EXPECT(becomesTrue([&] { return session.Start(L"Test", good, sink).Ok(); }));
            EXPECT(session.Stop().Ok() && !ports->wrongOrder);
        }

        // The session can disappear while its call is blocked.
        {
            const auto ports = std::make_shared<FakePorts>();
            ports->Block(FakePorts::Open_);
            {
                PortSession session(ports, identity, limit);
                EXPECT(session.Start(L"Test", good, sink).code == SYNTH_MIDI_UNAVAILABLE);
            }
            ports->Release();
            EXPECT(becomesTrue(isLockFree) && !ports->exists);
        }

        // The port never becomes visible: it is removed before Start returns.
        {
            const auto ports = std::make_shared<FakePorts>();
            PortSession session(ports, identity, limit);
            ports->visible = false;
            EXPECT(takesTheLimit([&] { return session.Start(L"Test", good, sink); }, SYNTH_PORT_TIMEOUT));
            EXPECT(ports->opened == 1 && !ports->exists && isLockFree());
        }

        // The list of older apps never answers.
        {
            const auto ports = std::make_shared<FakePorts>();
            PortSession session(ports, identity, limit);
            ports->Block(FakePorts::Number);
            EXPECT(takesTheLimit([&] { return session.Start(L"Test", good, sink); }, SYNTH_PORT_TIMEOUT));
            ports->Release();
            EXPECT(becomesTrue(isLockFree) && !ports->exists);
        }

        // The removal hangs: Stop can be tried again.
        {
            const auto ports = std::make_shared<FakePorts>();
            PortSession session(ports, identity, limit);
            EXPECT(session.Start(L"Test", good, sink).Ok());
            ports->Block(FakePorts::Removal);
            EXPECT(takesTheLimit([&] { return session.Stop(); }, SYNTH_MIDI_UNAVAILABLE));
            EXPECT(isImmediate([&] { return session.Stop(); }, SYNTH_MIDI_UNAVAILABLE));
            ports->Release();
            EXPECT(becomesTrue([&] { return session.Stop().Ok(); }));
            EXPECT(!ports->exists && isLockFree());
        }

        // The end of the reception hangs, during Stop.
        {
            const auto ports = std::make_shared<FakePorts>();
            PortSession session(ports, identity, limit);
            EXPECT(session.Start(L"Test", good, sink).Ok());
            ports->Block(FakePorts::Closing);
            EXPECT(takesTheLimit([&] { return session.Stop(); }, SYNTH_MIDI_UNAVAILABLE));
            ports->Release();
            EXPECT(becomesTrue([&] { return session.Stop().Ok(); }));
            EXPECT(!ports->exists && !ports->wrongOrder && isLockFree());
        }

        // The connection opens too late, then fails.
        {
            const auto ports = std::make_shared<FakePorts>();
            PortSession session(ports, identity, limit);
            ports->Block(FakePorts::Listening);
            EXPECT(takesTheLimit([&] { return session.Start(L"Test", good, sink); }, SYNTH_MIDI_UNAVAILABLE));
            ports->Release();
            EXPECT(becomesTrue(isLockFree) && !ports->exists && !ports->listening && !ports->wrongOrder);
            ports->listenFails = true;
            EXPECT(becomesTrue([&] { return session.Start(L"Test", good, sink).code == SYNTH_PORT_FAILED; }));
            EXPECT(!ports->exists && isLockFree());
        }

        // Failures and exceptions.
        {
            const auto ports = std::make_shared<FakePorts>();
            PortSession session(ports, identity, limit);
            ports->openFails = true;
            EXPECT(session.Start(L"Test", good, sink).code == SYNTH_PORT_FAILED && isLockFree());
            EXPECT(session.Check([](midisynth::TimedCall&) -> midisynth::Result { throw 1; }).code == SYNTH_INTERNAL);
            EXPECT(session.Check([](midisynth::TimedCall&) { return midisynth::Fail(SYNTH_ROMS_MISSING, L"x"); }).code == SYNTH_ROMS_MISSING);
        }

        // The sound never stays open: closed once after any failure, and by Stop.
        {
            const auto ports = std::make_shared<FakePorts>();
            PortSession session(ports, identity, limit);
            const auto noSound = [](midisynth::TimedCall&) { return midisynth::Fail(SYNTH_AUDIO_FAILED, L"x"); };
            const auto refused = std::make_shared<Recording>();
            EXPECT(session.Start(L"Test", noSound, refused).code == SYNTH_AUDIO_FAILED);
            EXPECT(refused->closed == 1 && ports->opened == 0 && isLockFree());

            const auto played = std::make_shared<Recording>();
            EXPECT(session.Start(L"Test", good, played).Ok() && played->closed == 0);
            const auto second = std::make_shared<Recording>();
            EXPECT(session.Start(L"Test", good, second).code == SYNTH_ALREADY_RUNNING);
            EXPECT(second->closed == 1 && played->closed == 0);
            EXPECT(session.Stop().Ok() && played->closed == 1);

            // The output hangs, then opens when nobody waits any more.
            const auto late = std::make_shared<Recording>();
            const auto slow = [limit](midisynth::TimedCall& call)
            {
                call.SetTimeoutResult(midisynth::Fail(SYNTH_AUDIO_FAILED, L"x"));
                std::this_thread::sleep_for(limit + limit / 2);
                return midisynth::Result{};
            };
            EXPECT(takesTheLimit([&] { return session.Start(L"Test", slow, late); }, SYNTH_AUDIO_FAILED));
            EXPECT(becomesTrue([&] { return late->closed == 1; }) && ports->opened == 1 && isLockFree());
        }
    }

    // Needs a supported Windows with a working MIDI service, and does not create a port.
    void TestRefusedStart(const fs::path& folder)
    {
        const fs::path empty = folder / L"empty";
        fs::create_directories(empty);
        const fs::path nowhere = folder / L"nowhere";
        const wchar_t* const places[] = { empty.c_str(), nowhere.c_str() };
        for (const auto [mode, code] : { std::pair{ SYNTH_MODE_MT32, SYNTH_ROMS_MISSING }, std::pair{ SYNTH_MODE_GM, SYNTH_SOUNDFONT_MISSING } })
        {
            // With data or a settings file next to the DLL, Start would create a port.
            const bool missing = Synth_Check(mode, places, 2) == code;
            EXPECT(missing);
            // Several calls, because each one starts and ends a Windows Runtime thread.
            for (int i = 0; missing && i < 3; ++i)
            {
                EXPECT(Synth_Start(mode, places, 2, nullptr) == code);
                EXPECT(Synth_Start(mode, nullptr, 0, nullptr) == code);
            }
        }
    }
}

int wmain(int argc, wchar_t** argv)
{
    if (argc == 4 && std::wstring_view(argv[1]) == L"--roms")
        return RunRomTests(argv[2], argv[3]);
    if (argc == 4 && std::wstring_view(argv[1]) == L"--soundfont")
        return RunSoundFontTests(argv[2], argv[3]);
    if (argc == 2 && std::wstring_view(argv[1]) == L"--port")
        return RunPortTests();
    if ((argc == 5 || argc == 6) && std::wstring_view(argv[1]) == L"--sound")
        return RunSoundTests(argv[2], _wtoi(argv[3]), static_cast<float>(_wtof(argv[4])), argc == 6);

    const fs::path folder = fs::temp_directory_path() / (L"midisynth-tests-" + std::to_wstring(GetCurrentProcessId()));
    fs::create_directories(folder);

    if (argc > 1 && std::wstring_view(argv[1]) == L"--service")
        TestRefusedStart(folder);
    else
    {
        TestWindowsVersion();
        TestRomFolder(folder);
        TestNamesAndIds();
        TestInstanceLock();
        TestLog(folder);
        TestApi(folder);
        TestMessageParser();
        TestMessageQueue();
        TestVolume();
        TestSettings(folder);
        TestSoundFont(folder);
        TestDataSearch(folder);
        TestTimeLimit();
    }

    std::error_code ignored;
    fs::remove_all(folder, ignored);
    std::printf(g_failures == 0 ? "All tests passed\n" : "%d failure(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
