#include "synth/Mt32Synth.h"

#include "core/Log.h"
#include "synth/MuntLibrary.h"

#include <mt32emu/mt32emu.h>

#include <algorithm>
#include <cstdarg>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string_view>
#include <utility>

namespace
{
    constexpr wchar_t Component[] = L"synth";

    // Decided by the maintainer: the latest Roland MT-32 first. BlueRidge is not named like a
    // Roland version, and the CM-32L is another device: they are used only if nothing else is there.
    constexpr const char* Machines[] = {
        "mt32_2_07", "mt32_2_06", "mt32_2_04", "mt32_2_03",
        "mt32_1_07", "mt32_1_06", "mt32_1_05", "mt32_1_04", "mt32_bluer",
        "cm32l_1_02", "cm32l_1_00", "cm32ln_1_00",
    };

    // Sizes of the ROMs known to Munt: whole, or one half as read from a single chip.
    constexpr uintmax_t RomSizes[] = { 32768, 65536, 131072, 262144, 524288, 1048576 };

    // Messages can wait while Windows changes the audio output, so both are larger than Munt's
    // defaults. The space for SysEx is allocated in advance, which makes it safe for the audio thread.
    constexpr mt32emu_bit32u QueuedMessages = 8192;
    constexpr mt32emu_bit32u SysexStorage = 262144;

    // By default, Munt prints these two on the standard output, which belongs to the caller.
    void MT32EMU_C_CALL IgnoreDebug(void*, const char*, va_list) {}
    void MT32EMU_C_CALL IgnoreDisplay(void*, const char*) {}
    mt32emu_report_handler_version MT32EMU_C_CALL HandlerVersion(mt32emu_report_handler_i)
    {
        return MT32EMU_REPORT_HANDLER_VERSION_0;
    }

    const mt32emu_report_handler_i_v0 ReportHandler = {
        .getVersionID = HandlerVersion,
        .printDebug = IgnoreDebug,
        .showLCDMessage = IgnoreDisplay,
    };

    std::wstring Widen(std::string_view ascii)
    {
        return { ascii.begin(), ascii.end() };
    }
}

namespace midisynth::synth
{
    void Mt32Synth::ContextDeleter::operator()(mt32emu_data* context) const noexcept
    {
        mt32emu_free_context(context);
    }

    Result Mt32Synth::Load(const wchar_t* folder, std::unique_ptr<Mt32Synth>& synth)
    {
        namespace fs = std::filesystem;

        if (folder == nullptr || *folder == L'\0')
            return Fail(SYNTH_BAD_ARGUMENT, L"No MT-32 ROM folder was given.");

        std::error_code error;
        fs::directory_iterator it(folder, error);
        if (error)
            return Fail(SYNTH_ROMS_MISSING, std::format(L"The MT-32 ROM folder cannot be read: {}", folder));

        if (Result result = LoadMunt(); !result.Ok())
            return result;

        // The folder can contain anything, so keep only the files that Munt knows.
        std::vector<RomFile> known;
        size_t unknown = 0;
        std::wstring firstUnknown;
        while (it != fs::directory_iterator())
        {
            std::error_code fileError;
            const uintmax_t size = it->is_regular_file(fileError) ? it->file_size(fileError) : 0;
            if (!fileError && std::ranges::find(RomSizes, size) != std::end(RomSizes))
            {
                RomFile data(static_cast<size_t>(size));
                std::ifstream file(it->path(), std::ios::binary);
                mt32emu_rom_info info{};
                if (file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size))
                    && mt32emu_identify_rom_data(&info, data.data(), data.size(), nullptr) == MT32EMU_RC_OK)
                {
                    known.push_back(std::move(data));
                }
                else if (unknown++ == 0)
                    firstUnknown = it->path().filename().wstring();
            }
            it.increment(error);
            if (error)
                break;
        }

        if (unknown > 0)
            log::Write(SYNTH_LOG_WARNING, Component, SYNTH_OK, std::format(
                L"{} file(s) with the size of a ROM not recognized, the first one is {}", unknown, firstUnknown));
        if (known.empty() && unknown == 0)
            return Fail(SYNTH_ROMS_MISSING, std::format(L"The folder contains no MT-32 ROM: {}", folder));

        Result result = Load(std::move(known), synth);
        if (result.code == SYNTH_ROMS_INVALID)
            result.message += std::format(L" Folder: {}", folder);
        return result;
    }

    Result Mt32Synth::Load(std::vector<RomFile> files, std::unique_ptr<Mt32Synth>& synth)
    {
        if (Result result = LoadMunt(); !result.Ok())
            return result;

        std::unique_ptr<Mt32Synth> created(new Mt32Synth());
        created->m_files = std::move(files);

        mt32emu_report_handler_i handler{};
        handler.v0 = &ReportHandler;
        created->m_context.reset(mt32emu_create_context(handler, nullptr));
        if (!created->m_context)
            return Fail(SYNTH_INTERNAL, L"The synthesizer could not be created.");

        for (const char* machine : Machines)
        {
            if (!created->AddRoms(machine))
                continue;
            created->m_machine = machine;
            log::Write(SYNTH_LOG_INFO, Component, SYNTH_OK, std::format(L"ROMs: {}", Widen(machine)));
            synth = std::move(created);
            return {};
        }
        return Fail(SYNTH_ROMS_INVALID, L"No complete MT-32 ROM set: a control ROM and its PCM ROM are needed.");
    }

    // Finds a control ROM and a PCM ROM of this machine, each whole or in two halves.
    bool Mt32Synth::AddRoms(const char* machine)
    {
        std::vector<const RomFile*> control;
        std::vector<const RomFile*> pcm;
        for (const RomFile& file : m_files)
        {
            mt32emu_rom_info info{};
            if (mt32emu_identify_rom_data(&info, file.data(), file.size(), machine) != MT32EMU_RC_OK)
                continue;
            if (info.control_rom_id != nullptr)
                control.push_back(&file);
            else if (info.pcm_rom_id != nullptr)
                pcm.push_back(&file);
        }

        const auto add = [this](const std::vector<const RomFile*>& candidates, mt32emu_return_code expected)
        {
            for (const RomFile* file : candidates)
            {
                if (mt32emu_add_rom_data(m_context.get(), file->data(), file->size(), nullptr) == expected)
                    return true;
            }
            for (const RomFile* first : candidates)
            {
                for (const RomFile* second : candidates)
                {
                    if (first != second && mt32emu_merge_and_add_rom_data(m_context.get(),
                        first->data(), first->size(), nullptr, second->data(), second->size(), nullptr) == expected)
                    {
                        return true;
                    }
                }
            }
            return false;
        };
        return add(control, MT32EMU_RC_ADDED_CONTROL_ROM) && add(pcm, MT32EMU_RC_ADDED_PCM_ROM);
    }

    Result Mt32Synth::Open(uint32_t sampleRate)
    {
        mt32emu_set_stereo_output_samplerate(m_context.get(), sampleRate);
        mt32emu_set_midi_event_queue_size(m_context.get(), QueuedMessages);
        mt32emu_configure_midi_event_queue_sysex_storage(m_context.get(), SysexStorage);
        const mt32emu_return_code code = mt32emu_open_synth(m_context.get());
        if (code != MT32EMU_RC_OK)
            return Fail(SYNTH_INTERNAL, std::format(L"The synthesizer did not start, Munt error {}.", static_cast<int>(code)));
        return {};
    }

    bool Mt32Synth::PlayShort(uint32_t message) noexcept
    {
        return mt32emu_play_msg(m_context.get(), message) == MT32EMU_RC_OK;
    }

    bool Mt32Synth::PlaySysex(const uint8_t* data, size_t size) noexcept
    {
        return size <= SysexStorage
            && mt32emu_play_sysex(m_context.get(), data, static_cast<mt32emu_bit32u>(size)) == MT32EMU_RC_OK;
    }

    void Mt32Synth::Render(float* samples, uint32_t frames) noexcept
    {
        mt32emu_render_float(m_context.get(), samples, frames);
    }
}
