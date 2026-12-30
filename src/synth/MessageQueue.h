#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>

namespace midisynth::synth
{
    // MIDI messages from one thread to another, in order. Takes no lock, and allocates
    // everything when it is created.
    class MessageQueue
    {
    public:
        static constexpr size_t MaxMessages = 8192;
        static constexpr size_t SysexStorage = 262144;

        struct Message
        {
            uint32_t shortMessage = 0;      // if sysex is null
            const uint8_t* sysex = nullptr; // valid until Pop
            size_t size = 0;
        };

        // For the sending thread. False if there is no room left.
        bool PushShort(uint32_t message) noexcept
        {
            return Push({ message, 0, 0, m_storageWritten });
        }

        bool PushSysex(const uint8_t* data, size_t size) noexcept
        {
            if (size == 0 || size > SysexStorage)
                return false;
            // A message stays in one piece: if it would pass the end, it starts again from the beginning.
            size_t offset = m_storageWritten % SysexStorage;
            uint64_t end = m_storageWritten + size;
            if (offset + size > SysexStorage)
            {
                end += SysexStorage - offset;
                offset = 0;
            }
            if (end - m_storageRead.load(std::memory_order_acquire) > SysexStorage || Full())
                return false;
            std::memcpy(m_data->storage.data() + offset, data, size);
            m_storageWritten = end;
            return Push({ 0, static_cast<uint32_t>(offset), static_cast<uint32_t>(size), end });
        }

        // For the receiving thread. False if the queue is empty. Pop removes the message given by Peek.
        bool Peek(Message& message) const noexcept
        {
            const uint64_t read = m_read.load(std::memory_order_relaxed);
            if (read == m_written.load(std::memory_order_acquire))
                return false;
            const Entry& entry = m_data->entries[read % MaxMessages];
            message.shortMessage = entry.shortMessage;
            message.sysex = entry.size == 0 ? nullptr : m_data->storage.data() + entry.offset;
            message.size = entry.size;
            return true;
        }

        void Pop() noexcept
        {
            const uint64_t read = m_read.load(std::memory_order_relaxed);
            m_storageRead.store(m_data->entries[read % MaxMessages].storageEnd, std::memory_order_release);
            m_read.store(read + 1, std::memory_order_release);
        }

    private:
        struct Entry
        {
            uint32_t shortMessage;
            uint32_t offset;
            uint32_t size; // 0 for a short message
            uint64_t storageEnd;
        };

        struct Data
        {
            std::array<Entry, MaxMessages> entries;
            std::array<uint8_t, SysexStorage> storage;
        };

        bool Full() const noexcept
        {
            return m_written.load(std::memory_order_relaxed) - m_read.load(std::memory_order_acquire) >= MaxMessages;
        }

        bool Push(const Entry& entry) noexcept
        {
            if (Full())
                return false;
            const uint64_t written = m_written.load(std::memory_order_relaxed);
            m_data->entries[written % MaxMessages] = entry;
            m_written.store(written + 1, std::memory_order_release);
            return true;
        }

        // These counters only grow. Their remainder gives the place.
        std::unique_ptr<Data> m_data = std::make_unique<Data>();
        std::atomic<uint64_t> m_written = 0;
        std::atomic<uint64_t> m_read = 0;
        std::atomic<uint64_t> m_storageRead = 0;
        uint64_t m_storageWritten = 0; // only used by the sending thread
    };
}
