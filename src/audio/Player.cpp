#include "audio/Player.h"

#include "core/Log.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <utility>

namespace
{
    using Clock = std::chrono::steady_clock;

    int64_t Now() noexcept
    {
        return Clock::now().time_since_epoch().count();
    }

    double Milliseconds(double ticks)
    {
        return std::chrono::duration<double, std::milli>(std::chrono::duration<double, Clock::period>(ticks)).count();
    }
}

namespace midisynth::audio
{
    void ApplyVolume(float* samples, size_t count, float volume) noexcept
    {
        if (volume == 1.0f)
            return;
        for (size_t i = 0; i < count; ++i)
            samples[i] = std::clamp(samples[i] * volume, -1.0f, 1.0f);
    }

    Result Player::Open(std::unique_ptr<synth::Synth> synth, const OutputOptions& options, float volume)
    {
        if (Result result = synth->Open(SampleRate); !result.Ok())
            return result;
        m_synth = std::move(synth);
        m_volume = volume;
        Result result = m_output.Start(shared_from_this(), options);
        m_open = result.Ok();
        return result;
    }

    void Player::OnShort(uint32_t message) noexcept
    {
        Received(m_synth->PlayShort(message));
    }

    void Player::OnSysex(const uint8_t* data, size_t size) noexcept
    {
        // Shows which device the game plays for, when the instruments are wrong.
        const uint8_t model = size > 4 && data[1] == 0x41 ? data[3] : 0; // 0x41: Roland
        (model == 0x16 ? m_mt32Sysex : model == 0x42 ? m_gsSysex : m_otherSysex).fetch_add(1, std::memory_order_relaxed);
        Received(m_synth->PlaySysex(data, size));
    }

    void Player::Received(bool accepted) noexcept
    {
        if (!accepted)
            m_lost.fetch_add(1, std::memory_order_relaxed);
        int64_t none = 0;
        m_firstWaiting.compare_exchange_strong(none, Now(), std::memory_order_relaxed);
    }

    void Player::Render(float* samples, uint32_t frames) noexcept
    {
        if (const int64_t received = m_firstWaiting.exchange(0, std::memory_order_relaxed); received != 0)
        {
            const int64_t wait = Now() - received;
            m_waitCount.fetch_add(1, std::memory_order_relaxed);
            m_waitSum.fetch_add(wait, std::memory_order_relaxed);
            if (wait > m_waitMax.load(std::memory_order_relaxed))
                m_waitMax.store(wait, std::memory_order_relaxed);
        }
        m_synth->Render(samples, frames);
        ApplyVolume(samples, size_t{ frames } * 2, m_volume);
    }

    void Player::Close()
    {
        m_output.Stop();
        if (!std::exchange(m_open, false))
            return;

        log::Write(SYNTH_LOG_INFO, L"audio", SYNTH_OK, std::format(L"SysEx for the MT-32 family: {}, for GS: {}, other: {}.",
            m_mt32Sysex.load(), m_gsSysex.load(), m_otherSysex.load()));
        const PlayerStats stats = Stats();
        const bool perfect = stats.lostMessages == 0 && stats.output.underruns == 0;
        log::Write(perfect ? SYNTH_LOG_INFO : SYNTH_LOG_WARNING, L"audio", SYNTH_OK, std::format(
            L"Played {:.1f} s. Underruns: {}, lost messages: {}, output reopened: {}. "
            L"Delay from message to rendering: average {:.1f}, maximum {:.1f} ms; then to the device: average {:.1f}, maximum {:.1f} ms.",
            static_cast<double>(stats.output.frames) / SampleRate, stats.output.underruns, stats.lostMessages, stats.output.reopened,
            stats.averageWait, stats.longestWait, stats.output.averageDelay, stats.output.longestDelay));
    }

    PlayerStats Player::Stats() const
    {
        const uint64_t count = m_waitCount;
        return { m_output.Stats(), m_lost,
            count == 0 ? 0.0 : Milliseconds(static_cast<double>(m_waitSum) / static_cast<double>(count)),
            Milliseconds(static_cast<double>(m_waitMax)) };
    }
}
