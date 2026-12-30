#include "synth/SoundFontSynth.h"

#include "synth/FluidLibrary.h"

#include <Windows.h>
#include <fluidsynth.h>

#include <format>

namespace
{
    // About as loud as the MT-32, measured with the same music and a SoundFont of the SC-55. The
    // default of FluidSynth, 0.2, is half as loud.
    constexpr double Gain = 0.4;

    std::string ToUtf8(const std::wstring& text)
    {
        const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        std::string result(static_cast<size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);
        return result;
    }
}

namespace midisynth::synth
{
    void SoundFontSynth::Deleter::operator()(_fluid_hashtable_t* settings) const noexcept
    {
        delete_fluid_settings(settings);
    }

    void SoundFontSynth::Deleter::operator()(_fluid_synth_t* synth) const noexcept
    {
        delete_fluid_synth(synth);
    }

    Result SoundFontSynth::Load(const std::wstring& file, uint32_t sampleRate, std::unique_ptr<SoundFontSynth>& synth)
    {
        if (Result result = LoadFluid(); !result.Ok())
            return result;

        const FluidErrors errors;
        std::unique_ptr<SoundFontSynth> created(new SoundFontSynth());
        created->m_sampleRate = sampleRate;
        created->m_settings.reset(new_fluid_settings());
        fluid_settings_t* const settings = created->m_settings.get();
        if (settings == nullptr
            || fluid_settings_setnum(settings, "synth.sample-rate", sampleRate) != FLUID_OK
            || fluid_settings_setnum(settings, "synth.gain", Gain) != FLUID_OK
            || fluid_settings_setint(settings, "synth.threadsafe-api", 0) != FLUID_OK)
        {
            return Fail(SYNTH_INTERNAL, L"The synthesizer refused its settings. " + errors.Text());
        }

        created->m_synth.reset(new_fluid_synth(settings));
        if (!created->m_synth)
            return Fail(SYNTH_INTERNAL, L"The synthesizer could not be created. " + errors.Text());
        if (fluid_synth_sfload(created->m_synth.get(), ToUtf8(file).c_str(), 1) == FLUID_FAILED)
            return Fail(SYNTH_SOUNDFONT_INVALID, std::format(L"This SoundFont cannot be used: {} ({})", file, errors.Text()));

        synth = std::move(created);
        return {};
    }

    Result SoundFontSynth::Open(uint32_t sampleRate)
    {
        if (sampleRate != m_sampleRate)
            return Fail(SYNTH_INTERNAL, L"The SoundFont was loaded for another sample rate.");
        return {};
    }

    bool SoundFontSynth::PlayShort(uint32_t message) noexcept
    {
        return m_queue.PushShort(message);
    }

    bool SoundFontSynth::PlaySysex(const uint8_t* data, size_t size) noexcept
    {
        return m_queue.PushSysex(data, size);
    }

    void SoundFontSynth::Render(float* samples, uint32_t frames) noexcept
    {
        MessageQueue::Message message;
        while (m_queue.Peek(message))
        {
            Play(message);
            m_queue.Pop();
        }
        fluid_synth_write_float(m_synth.get(), static_cast<int>(frames), samples, 0, 2, samples, 1, 2);
    }

    void SoundFontSynth::Play(const MessageQueue::Message& message) noexcept
    {
        fluid_synth_t* const synth = m_synth.get();
        if (message.sysex != nullptr)
        {
            // FluidSynth wants the content, without F0 and F7.
            if (message.size > 2)
                fluid_synth_sysex(synth, reinterpret_cast<const char*>(message.sysex + 1), static_cast<int>(message.size - 2),
                    nullptr, nullptr, nullptr, 0);
            return;
        }

        const int channel = message.shortMessage & 0x0F;
        const int data1 = message.shortMessage >> 8 & 0x7F;
        const int data2 = message.shortMessage >> 16 & 0x7F;
        switch (message.shortMessage & 0xF0)
        {
        case 0x80: fluid_synth_noteoff(synth, channel, data1); break;
        case 0x90: fluid_synth_noteon(synth, channel, data1, data2); break; // volume 0 ends the note
        case 0xA0: fluid_synth_key_pressure(synth, channel, data1, data2); break;
        case 0xB0: fluid_synth_cc(synth, channel, data1, data2); break;
        case 0xC0: fluid_synth_program_change(synth, channel, data1); break;
        case 0xD0: fluid_synth_channel_pressure(synth, channel, data1); break;
        case 0xE0: fluid_synth_pitch_bend(synth, channel, data1 | data2 << 7); break;
        default: break; // system messages, such as the clock
        }
    }
}
