#pragma once

// C interface of the DLL.
//
// - Every function returns one of the SYNTH_* codes, uses __cdecl and never throws.
// - Strings are UTF-16. The caller owns every buffer, and the DLL keeps no pointer to it.
//   Sizes are in characters and include the final zero. A buffer that is too small
//   gives SYNTH_BAD_ARGUMENT and an empty string.
// - The functions can be called from any thread and any COM apartment, but not from DllMain.
// - No function waits for Windows longer than 5 seconds. While a call that reached this limit is
//   still blocked, the functions that need the MIDI service return SYNTH_MIDI_UNAVAILABLE at once.
// - Keep the DLL loaded until the process ends: do not call FreeLibrary.
// - Call Synth_Stop before the process ends. Otherwise the port stays until the next
//   Synth_Start, Synth_Cleanup or restart of the MIDI service.
// - There is one port. The mode given to Synth_Start chooses the synthesizer behind it, so
//   only one mode runs at a time on the PC: stop it before starting another.
// - A user can put a settings file next to the DLL, with the same name and the extension .ini.
//   It is read by Synth_Check and Synth_Start. What is wrong in it is logged and ignored.

#include <wchar.h>

#ifdef SYNTH_EXPORTS
    #define SYNTH_API __declspec(dllexport)
#else
    #define SYNTH_API __declspec(dllimport)
#endif

#ifdef __cplusplus
extern "C" {
#endif

// The executable returns the same values.
enum
{
    SYNTH_OK = 0,
    SYNTH_UNSUPPORTED_WINDOWS = 10, // Windows is too old
    SYNTH_MIDI_UNAVAILABLE = 11,    // MIDI service or API missing or not answering, or legacy MIDI mode
    SYNTH_ROMS_MISSING = 20,        // no known MT-32 ROM found
    SYNTH_ROMS_INVALID = 21,        // known ROMs found, but no complete set
    SYNTH_SOUNDFONT_MISSING = 22,   // no SoundFont found
    SYNTH_SOUNDFONT_INVALID = 23,   // files found, but none can be used
    SYNTH_PORT_FAILED = 30,        // the port could not be created or removed
    SYNTH_PORT_TIMEOUT = 31,        // older apps do not see the port
    SYNTH_AUDIO_FAILED = 40,        // no usable audio output
    SYNTH_ALREADY_RUNNING = 50,     // an instance, in this process or another, owns the port
    SYNTH_BAD_ARGUMENT = 60,
    SYNTH_INTERNAL = 99
};

enum
{
    SYNTH_MODE_MT32 = 0, // needs the ROMs of an MT-32
    SYNTH_MODE_GM = 1    // General MIDI and GS, needs a SoundFont in the .sf2 format
};

enum
{
    SYNTH_LOG_ERROR = 0,
    SYNTH_LOG_WARNING = 1,
    SYNTH_LOG_INFO = 2,
    SYNTH_LOG_DEBUG = 3
};

// Longest port name accepted by Synth_Start, without the final zero.
#define SYNTH_MAX_PORT_NAME 23

// Starts or stops logging to a file. A null path stops it. The folder must exist.
// If the file cannot be opened, returns SYNTH_BAD_ARGUMENT; everything else still works.
SYNTH_API int __cdecl Synth_SetLog(const wchar_t* path, int level);

// Adds one line from the caller to the same file, such as its reason for stopping.
// Does nothing without a file.
SYNTH_API int __cdecl Synth_Log(int level, const wchar_t* message);

// Runs the checks of Synth_Start and creates nothing.
//
// dataPaths gives dataPathCount folders where the ROMs or the SoundFont can be. In SYNTH_MODE_GM,
// it can also give files. It can be null if the count is 0. The first usable data is taken from:
//   1. the path of the settings file;
//   2. the folder of the DLL;
//   3. dataPaths, in order.
// Subfolders are not searched. If a folder has several SoundFonts, the one named in the settings
// file is used, otherwise the first one in alphabetical order. The log says which one.
SYNTH_API int __cdecl Synth_Check(int mode, const wchar_t* const* dataPaths, int dataPathCount);

// Creates the port, and returns SYNTH_OK only when older apps can see it.
// dataPaths and dataPathCount are the same as for Synth_Check.
// A null portName means the default name.
// SYNTH_PORT_TIMEOUT: older apps did not see the port in time, so it was removed.
SYNTH_API int __cdecl Synth_Start(int mode, const wchar_t* const* dataPaths, int dataPathCount, const wchar_t* portName);

// Gives the name of the port that the emulator must select, and its current WinMM number.
// The number changes when other MIDI devices come and go, so read it just before use.
// SYNTH_PORT_TIMEOUT: older apps do not see the port at this moment.
SYNTH_API int __cdecl Synth_GetPortInfo(wchar_t* name, int nameChars, int* winmmNumber);

// Gives the reason of the last failure of Check, Start, GetPortInfo, Stop or Cleanup, in English.
// Empty after a success. It can contain several paths: give at least 4096 characters.
SYNTH_API int __cdecl Synth_GetLastError(wchar_t* buffer, int bufferChars);

// Removes the port. SYNTH_OK if nothing is running.
SYNTH_API int __cdecl Synth_Stop(void);

SYNTH_API int __cdecl Synth_GetVersion(wchar_t* buffer, int bufferChars);

// Gives the name of a WinMM MIDI output. Numbers start at 0;
// SYNTH_BAD_ARGUMENT marks the end of the list. Another code is a failure.
SYNTH_API int __cdecl Synth_GetOutputPort(int number, wchar_t* name, int nameChars);

// The same for the audio outputs, whose names can be written in the settings file.
SYNTH_API int __cdecl Synth_GetAudioOutput(int number, wchar_t* name, int nameChars);

// Removes the port left by a process that was killed, and only that one.
// SYNTH_ALREADY_RUNNING if a live instance owns it.
SYNTH_API int __cdecl Synth_Cleanup(void);

#ifdef __cplusplus
}
#endif
