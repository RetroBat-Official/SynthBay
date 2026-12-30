#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace midisynth::midi
{
    // Receives complete MIDI 1.0 messages, on the thread of the MIDI service.
    // The next message waits for the end of the call: never block, allocate or log here.
    class MessageSink
    {
    public:
        virtual ~MessageSink() = default;

        // status | data1 << 8 | data2 << 16
        virtual void OnShort(uint32_t message) noexcept = 0;

        // From F0 to F7. The data is valid during the call only.
        virtual void OnSysex(const uint8_t* data, size_t size) noexcept = 0;

        // After the last message, or if nothing could start. May block, and can be called again.
        virtual void Close() {}
    };

    // Rebuilds MIDI 1.0 messages from the packets of Windows MIDI Services.
    class MessageParser
    {
    public:
        // Longest SysEx accepted, F0 and F7 included. Munt has the same limit.
        static constexpr size_t MaxSysex = 32768;

        explicit MessageParser(std::shared_ptr<MessageSink> sink);

        // One whole packet of 1 to 4 words.
        void Push(const uint32_t (&words)[4]) noexcept;

        struct Counters
        {
            std::atomic<uint64_t> shortMessages = 0;
            std::atomic<uint64_t> sysex = 0;
            std::atomic<uint64_t> brokenSysex = 0;  // incomplete or interrupted
            std::atomic<uint64_t> tooLongSysex = 0;
        };
        const Counters& Count() const { return m_count; }

    private:
        enum class State { Idle, Receiving, TooLong };

        void PushSysex(uint32_t word0, uint32_t word1) noexcept;
        void CancelSysex() noexcept;
        void Append(uint8_t value) noexcept;

        std::shared_ptr<MessageSink> m_sink;
        Counters m_count;
        State m_state = State::Idle;
        size_t m_size = 0;
        std::array<uint8_t, MaxSysex> m_buffer;
    };
}
