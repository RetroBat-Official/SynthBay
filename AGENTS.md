# Guidance for AI agents

General guidance for the AI agents of anyone who contributes to this project. `README.md` explains how to build and use it.

## The project

SynthBay is a native Windows program that creates a MIDI port and plays what it receives with a software synthesizer: the MT-32, or General MIDI with a SoundFont. It is a DLL with a C interface, which a host program can load, and an executable over that DLL. RetroBat's EmulatorLauncher, in C#, is an example of a host program. The port is created through Windows MIDI Services. There is one port, and the mode given at the start chooses the synthesizer, so only one mode runs at a time.

| Path | Content |
|---|---|
| `include/Api.h` | Public C interface, and the only reference for it |
| `src/api/` | Exported functions |
| `src/core/` | Checks, log, settings file, instance lock, time limits, fixed ids |
| `src/midi/` | MIDI ports |
| `src/synth/` | Synthesizers, with Munt for the MT-32 and FluidSynth for General MIDI, and the search of their ROMs and SoundFonts |
| `src/audio/` | Audio output, and the player that joins MIDI, synthesizer and output |
| `src/cli/` | Executable, a thin layer over the DLL |
| `tests/` | Tests without MIDI ports, and a C# program that creates one |
| `cmake/` | Product name and version, pinned packages and generated files |
| `resources/` | Icon of the executable, and its SVG sources |
| `docs/` | Reserved for user documentation |

## Discuss before you change

Ask the person you work for, and open an issue first, for changes to:

- the public C interface or the meaning of a return code, because host programs depend on them;
- the name of the product and the ids in `src/core/Identity.h`, which come from it: a port left by a version with another name is not recognized;
- dependencies, licences and supported Windows versions.

Keep changes focused. Report unrelated problems instead of fixing them in the same change.

## Code

- C++20, x64, built with CMake. Code, comments, messages and commits are in English. Save files as UTF-8.
- The name of the product, which is also the name of the port, is defined once, in `cmake/ProductInfo.cmake`, with the version, the author and the copyright. The code uses neutral names: do not write the product name in the names of source files, functions, constants or namespaces, nor as fixed text. Use `PRODUCT_NAME` from `Product.h`. Do not hardcode paths.
- No exception may cross the C interface. Return a code and make the reason available through `Synth_GetLastError`.
- State who owns every pointer that crosses the interface, its encoding and its calling convention.
- Calls to Windows MIDI Services and WinMM can block. Make them through `TimedCalls`, on a thread of the DLL. The host's main thread can be STA.
- A failure must never stop the game: return a code, leave no port behind and write the reason to the log.
- Never wait, allocate memory or write to the log on an audio thread or in a MIDI callback. The only exception is inside FluidSynth, which allocates a little at a GM or GS reset. Tests check this.
- Missing data or a missing DLL for one mode must not prevent the other from starting.
- Munt and FluidSynth are under the LGPL. Keep each in its own DLL, unchanged, and use only its C interface.
- Windows MIDI Services changes quickly. Check Microsoft's current documentation and the version pinned in `cmake/Dependencies.cmake`.

## MIDI ports

- Remove only the port of this project, found by its ids. Never touch the user's other ports.
- `run`, `stop`, `cleanup` and the C# program create or remove ports on the PC. Ask the user before you run them, and leave no port behind.
- Do not restart the MIDI service without the user's agreement: it interrupts other programs.

## Checks

- Build in Release x64 without new warnings and run `ctest`. These tests create no MIDI port.
- For a change to the ports, also test, with the user's agreement: a first launch, a second launch in a new process, a normal stop, and a launch after the process was killed.
- Say what you ran and what it returned. "It compiles", "it is tested" and "it works" are three different claims.

## Never commit

- MT-32 ROMs, or SoundFonts without a verified licence. Tests use invented data.
- Credentials, personal names or personal paths.
- Generated files and logs. Put them under `build/`, which Git ignores.
