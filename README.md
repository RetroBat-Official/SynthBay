# SynthBay

Native Windows program that creates a MIDI port and plays what it receives with a
software synthesizer. It gives MT-32 or General MIDI music to emulators and to
any other program that can select a Windows MIDI output.

For example, a front end such as RetroBat could start it with a game and stop it when
the game ends.

Source: https://github.com/RetroBat-Official/SynthBay

## Goals

- Provide MT-32 and CM-32L emulation through Munt (libmt32emu), with ROMs
  supplied by the user.
- Play General MIDI and GS through FluidSynth, with a SoundFont supplied by the user.
- Receive MIDI through Windows MIDI Services.
- Manage the MIDI loopback endpoints required by emulators.
- Render audio through the Windows audio subsystem.
- Expose a stable C ABI, so that another program can load the DLL.
- Provide an executable with command-line arguments.

## Status

Early development. **MT-32 and General MIDI music work in a first game**, on one
Windows 11 machine: Akumajou Dracula for the X68000, in XM6 Pro.

- Select the same type of sound in the game: MT-32 (sometimes called LA) for the
  `mt32` mode, and General MIDI, GS or SC-55 for the `gm` mode. Otherwise, the
  instruments are wrong.
- There is one port, named `SynthBay`. The mode given at the start chooses the
  synthesizer, and only one mode runs at a time.
- General MIDI does not reproduce the exact sound or effects of a real SC-55.
- The C interface changed in version 0.2.0: a host program made for 0.1.0 must be
  adapted.

## Supported systems

Windows 11 25H2 (build 26200) or later, x64. Windows MIDI Services is not
available to apps on older versions.
On other versions, the program does nothing and returns a code.

It uses a preview version of the Windows MIDI Services API.

## Build

Requirements:

- Visual Studio 2022 or 2026 with "Desktop development with C++"
- a Windows 11 SDK (tested with 10.0.26100)
- CMake 3.25 or newer; 4.2 or newer for Visual Studio 2026

Visual Studio can install CMake, but a normal PowerShell does not find it. In that case,
run the commands below in "Developer PowerShell for VS", from the Start menu.

From the root of the repository, download the pinned packages once. The script
checks their hashes and puts them in `build/deps`:

```powershell
cmake -P cmake/RestoreDependencies.cmake
```

Then, with Visual Studio 2026:

```powershell
cmake --preset windows-x64-vs2026
cmake --build --preset windows-x64-vs2026-release
```

Or with Visual Studio 2022:

```powershell
cmake --preset windows-x64-vs2022
cmake --build --preset windows-x64-vs2022-release
```

The files are in `build/<preset>/Release`. These tests create no MIDI port:

```powershell
ctest --test-dir build/windows-x64-vs2026 -C Release --output-on-failure
```

A small C# program loads the DLL as a host program would. **It creates the
MIDI port, then removes it.** Compile it next to the DLL, so that it finds
`Windows.Devices.Midi2.dll`:

```powershell
$out = "build\windows-x64-vs2026\Release"
& "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /platform:x64 "/out:$out\CSharpTest.exe" tests\csharp\Program.cs
& "$out\CSharpTest.exe" "$PWD\$out\SynthBay.dll" mt32 "D:\path\to\roms" "$PWD\build\csharp-test.log"
```

## Use

```powershell
SynthBay.exe run --mode mt32 --rom-dir "D:\path\to\roms"
SynthBay.exe stop

SynthBay.exe run --mode gm --soundfont "D:\path\to\soundfonts"
SynthBay.exe stop
```

Then select the MIDI output `SynthBay` in the emulator. Windows also lists
`SynthBay (Synth)`: the program uses it itself, do not select it.

Each mode needs its own data, which is not supplied:

- **`mt32`**: a folder with an MT-32 control ROM and its PCM ROM. They are recognized
  by their SHA-1, so their names do not matter. If there are several sets, the newest
  MT-32 version is used, and a CM-32L only if there is no complete MT-32 set.
- **`gm`**: a SoundFont in the `.sf2` format, or a folder that contains some. If there
  are several, the first one in alphabetical order is used. If it cannot be loaded, the
  next one is tried.

The data is searched in this order, without the subfolders:

1. the path in the settings file;
2. the folder of the program;
3. the paths given on the command line or by the host program. `--rom-dir` and
   `--soundfont` can be repeated.

`run` creates the port and prints one line of JSON with its name and number.
Start the program without arguments to see the other commands. The C interface
of the DLL is described in `include/Api.h`.

## Settings

The settings file is optional. Copy `SynthBay.example.ini` as `SynthBay.ini`, in the
same folder, next to the DLL. A wrong value is reported in the log and ignored.

| Section | Setting | Meaning |
|---|---|---|
| `[GeneralMidi]` | `SoundFont` | A `.sf2` file: its path, or only its name, searched in the folders above |
| `[MT32]` | `RomFolder` | Folder of the MT-32 ROMs |
| `[Audio]` | `Volume` | From 0 to 200, 100 by default. 50 is only a little quieter; about 30 sounds half as loud. Above 100, loud music can distort |
| | `Output` | Name of a Windows audio output, or its beginning. `SynthBay.exe list-audio` shows the names. The default output is used if it is not found |
| | `Latency` | Size of the audio buffer in ms, from 10 to 500, or 0 for the smallest safe size. Increase it if the sound is cut |

A Bluetooth speaker or headset adds a delay that these settings cannot remove.

The name of the product, which is also the name of the port, is defined once, in
`cmake/ProductInfo.cmake`, with the version, the author and the copyright.

## License

MIT, see `LICENSE`.

The port uses `Windows.Devices.Midi2.dll` and its `.pri` file, from the preview package of
[Windows MIDI Services](https://github.com/microsoft/MIDI) by Microsoft, also under the MIT
License. Its licence is in `licenses/windows-midi-services`. If you distribute these files,
read the go-live agreement in the notes of
[Preview 11](https://github.com/microsoft/MIDI/releases/tag/inbox-preview-11).

The MT-32 emulation is [Munt](https://github.com/munt/munt), under the LGPL 2.1 or
later. It is a separate library, `mt32emu-2.dll`, built from its unchanged source.
Its licence and notices are in `licenses/munt` next to the program.

General MIDI is played by [FluidSynth](https://github.com/FluidSynth/fluidsynth), also
under the LGPL 2.1 or later, in the separate library `libfluidsynth-3.dll`, built from
its unchanged source with its optional parts disabled. It contains code from
[GCE-Math](https://github.com/kthohr/gcem), under the Apache License 2.0. Their licences
are in `licenses/fluidsynth` and `licenses/gcem`.
