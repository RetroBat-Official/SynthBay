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
    SYNTH_ROMS_MISSING = 20,        // MT-32 ROMs not found
    SYNTH_ROMS_INVALID = 21,        // files found, but no complete set recognized
    SYNTH_PORT_FAILED = 30,         // the port could not be created or removed
    SYNTH_PORT_TIMEOUT = 31,        // older apps do not see the port
    SYNTH_AUDIO_FAILED = 40,        // no usable audio output
    SYNTH_ALREADY_RUNNING = 50,     // an instance, in this process or another, owns the port
    SYNTH_BAD_ARGUMENT = 60,
    SYNTH_INTERNAL = 99
};

enum
{
    SYNTH_MODE_MT32 = 0,
    SYNTH_MODE_GM = 1 // not available yet: SYNTH_BAD_ARGUMENT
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
// dataPath is the ROM folder in MT-32 mode.
SYNTH_API int __cdecl Synth_Check(int mode, const wchar_t* dataPath);

// Creates the port, and returns SYNTH_OK only when older apps can see it.
// A null portName means the default name.
// SYNTH_PORT_TIMEOUT: older apps did not see the port in time, so it was removed.
SYNTH_API int __cdecl Synth_Start(int mode, const wchar_t* dataPath, const wchar_t* portName);

// Gives the name of the port that the emulator must select, and its current WinMM number.
// The number changes when other MIDI devices come and go, so read it just before use.
// SYNTH_PORT_TIMEOUT: older apps do not see the port at this moment.
SYNTH_API int __cdecl Synth_GetPortInfo(wchar_t* name, int nameChars, int* winmmNumber);

// Gives the reason of the last failure of Check, Start, GetPortInfo, Stop or Cleanup, in English.
// Empty after a success.
SYNTH_API int __cdecl Synth_GetLastError(wchar_t* buffer, int bufferChars);

// Removes the port. SYNTH_OK if nothing is running.
SYNTH_API int __cdecl Synth_Stop(void);

SYNTH_API int __cdecl Synth_GetVersion(wchar_t* buffer, int bufferChars);

// Gives the name of a WinMM MIDI output. Numbers start at 0;
// SYNTH_BAD_ARGUMENT marks the end of the list. Another code is a failure.
SYNTH_API int __cdecl Synth_GetOutputPort(int number, wchar_t* name, int nameChars);

// Removes the port left by a process that was killed, and only that one.
// SYNTH_ALREADY_RUNNING if a live instance owns it.
SYNTH_API int __cdecl Synth_Cleanup(void);

#ifdef __cplusplus
}
#endif
