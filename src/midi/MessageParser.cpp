#include "midi/MessageParser.h"

#include <utility>

namespace midisynth::midi
{
    MessageParser::MessageParser(std::shared_ptr<MessageSink> sink)
        : m_sink(std::move(sink))
    {
    }

    void MessageParser::Push(const uint32_t (&words)[4]) noexcept
    {
        const uint32_t word = words[0];
        const uint32_t type = word >> 28;
        // Older apps always play on the first group.
        if (((word >> 24) & 0x0F) != 0)
            return;

        switch (type)
        {
        case 0x1: // system messages: the synthesizers use none of them
            if (((word >> 16) & 0xFF) < 0xF8) // real-time messages may come inside a SysEx
                CancelSysex();
            break;

        case 0x2: // MIDI 1.0 channel messages
            CancelSysex();
            m_count.shortMessages.fetch_add(1, std::memory_order_relaxed);
            m_sink->OnShort(((word >> 16) & 0xFF) | (word & 0x7F00) | ((word & 0x7F) << 16));
            break;

        case 0x3:
            PushSysex(word, words[1]);
            break;

        default: // timing, and MIDI 2.0 messages that older apps cannot send
            break;
        }
    }

    void MessageParser::PushSysex(uint32_t word0, uint32_t word1) noexcept
    {
        enum { Complete = 0, Start = 1, Continue = 2, End = 3 };
        const uint32_t status = (word0 >> 20) & 0x0F;
        const uint32_t size = (word0 >> 16) & 0x0F;
        if (status > End || size > 6)
        {
            CancelSysex();
            return;
        }

        if (status == Complete || status == Start)
        {
            CancelSysex(); // the end of the previous message is missing
            m_state = State::Receiving;
            m_size = 0;
            Append(0xF0);
        }
        else if (m_state == State::Idle)
        {
            // The start is missing. Count the message once, at its end.
            if (status == End)
                m_count.brokenSysex.fetch_add(1, std::memory_order_relaxed);
            return;
        }

        const uint8_t bytes[6] = {
            static_cast<uint8_t>(word0 >> 8), static_cast<uint8_t>(word0),
            static_cast<uint8_t>(word1 >> 24), static_cast<uint8_t>(word1 >> 16),
            static_cast<uint8_t>(word1 >> 8), static_cast<uint8_t>(word1),
        };
        for (uint32_t i = 0; i < size; ++i)
            Append(bytes[i] & 0x7F);

        if (status == Complete || status == End)
        {
            Append(0xF7);
            if (m_state == State::TooLong)
                m_count.tooLongSysex.fetch_add(1, std::memory_order_relaxed);
            else
            {
                m_count.sysex.fetch_add(1, std::memory_order_relaxed);
                m_sink->OnSysex(m_buffer.data(), m_size);
            }
            m_state = State::Idle;
        }
    }

    void MessageParser::CancelSysex() noexcept
    {
        if (m_state != State::Idle)
            m_count.brokenSysex.fetch_add(1, std::memory_order_relaxed);
        m_state = State::Idle;
    }

    void MessageParser::Append(uint8_t value) noexcept
    {
        if (m_state == State::TooLong)
            return;
        if (m_size == m_buffer.size())
            m_state = State::TooLong;
        else
            m_buffer[m_size++] = value;
    }
}
