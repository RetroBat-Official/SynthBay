#pragma once

#include "synth/Synth.h"

#include <memory>
#include <string>
#include <vector>

struct mt32emu_data;

namespace midisynth::synth
{
    using RomFile = std::vector<uint8_t>;

    // MT-32 emulated by Munt, with the ROMs of the user.
    class Mt32Synth final : public Synth
    {
    public:
        // Looks for ROMs by content in the folder, not in its subfolders.
        // SYNTH_ROMS_MISSING: no file has the size of a ROM.
        // SYNTH_ROMS_INVALID: there are candidates, but no complete set.
        static Result Load(const wchar_t* folder, std::unique_ptr<Mt32Synth>& synth);

        // Same choice among files already in memory.
        static Result Load(std::vector<RomFile> files, std::unique_ptr<Mt32Synth>& synth);

        // Munt's name of the chosen set, such as mt32_2_04.
        const std::string& Machine() const { return m_machine; }

        Result Open(uint32_t sampleRate) override;
        bool PlayShort(uint32_t message) noexcept override;
        bool PlaySysex(const uint8_t* data, size_t size) noexcept override;
        void Render(float* samples, uint32_t frames) noexcept override;

    private:
        struct ContextDeleter
        {
            void operator()(mt32emu_data* context) const noexcept;
        };

        Mt32Synth() = default;
        bool AddRoms(const char* machine);

        std::vector<RomFile> m_files; // Munt reads the ROMs from here until the context is freed
        std::unique_ptr<mt32emu_data, ContextDeleter> m_context;
        std::string m_machine;
    };
}
