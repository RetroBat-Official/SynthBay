# SynthBay

Native Windows program that creates a MIDI port and plays what it receives with a
software synthesizer. It gives MT-32 music, and later General MIDI, to emulators
and to any other program that can select a Windows MIDI output.

For example, a front end such as RetroBat could start it with a game and stop it when
the game ends.

Source: https://github.com/RetroBat-Official/SynthBay

## Goals

- Provide MT-32 and CM-32L emulation through Munt (libmt32emu), with ROMs
  supplied by the user.
- Receive MIDI through Windows MIDI Services.
- Manage the MIDI loopback endpoints required by emulators.
- Render audio through the Windows audio subsystem.
- Expose a stable C ABI, so that another program can load the DLL.
- Provide an executable with command-line arguments.

## Status

Early development. **MT-32 music works in a first game**, on one Windows 11
machine: Akumajou Dracula for the X68000, in XM6 Pro.

- Works: the MIDI port, recognition of the user's MT-32 ROMs, their emulation by
  Munt, and sound on the default Windows output.
- Select the MT-32 (sometimes called LA) in the game too. If the game plays for
  another device, such as the SC-55, the instruments are wrong.
- There is one port, named `SynthBay`. The mode given at the start chooses the
  synthesizer, and only one mode runs at a time.
- Not started: General MIDI. Only the `mt32` mode is available.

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
& "$out\CSharpTest.exe" "$PWD\$out\SynthBay.dll" "D:\path\to\roms" "$PWD\build\csharp-test.log"
```

## Use

```powershell
SynthBay.exe run --mode mt32 --rom-dir "D:\path\to\roms"
SynthBay.exe stop
```

Then select the MIDI output `SynthBay` in the emulator. Windows also lists
`SynthBay (Synth)`: the program uses it itself, do not select it.

The folder must contain an MT-32 control ROM and its PCM ROM. They are recognized
by content, so their names do not matter. If there are several sets, the newest
MT-32 version is used, and a CM-32L only if there is no complete MT-32 set.

`run` creates the port and prints one line of JSON with its name and number.
Start the program without arguments to see the other commands. The C interface
of the DLL is described in `include/Api.h`.

The name of the product, which is also the name of the port, is defined once, in
`cmake/ProductInfo.cmake`, with the version, the author and the copyright.

## License

MIT, see `LICENSE`. The Windows MIDI Services package has its own terms.

The MT-32 emulation is [Munt](https://github.com/munt/munt), under the LGPL 2.1 or
later. It is a separate library, `mt32emu-2.dll`, built from its unchanged source.
Its licence and notices are in `licenses/munt` next to the program.
