/*
 * SoundBar remote API (C ABI) – architecture.md 7.3.
 * soundbar_remote64.dll (Windows) / libsoundbar_remote.so connects to the running engine through the
 * local control server (port and token from the engine's control.json) and offers simple calls for
 * Stream Deck, Touch Portal, scripts and other programs. All functions are thread-safe.
 *
 * Return codes: 0 = ok, negative = error (see SB_REMOTE_*).
 */
#ifndef SOUNDBAR_SB_REMOTE_H
#define SOUNDBAR_SB_REMOTE_H

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#  if defined(SB_REMOTE_BUILD)
#    define SB_REMOTE_API __declspec(dllexport)
#  else
#    define SB_REMOTE_API __declspec(dllimport)
#  endif
#else
#  define SB_REMOTE_API __attribute__((visibility("default")))
#endif

#define SB_REMOTE_OK 0
#define SB_REMOTE_NOT_CONNECTED (-1)
#define SB_REMOTE_NO_ENGINE (-2)
#define SB_REMOTE_REFUSED (-3)
#define SB_REMOTE_UNKNOWN_PARAMETER (-4)
#define SB_REMOTE_BUFFER_TOO_SMALL (-5)

/* Connects to the engine (control.json of the current user). */
SB_REMOTE_API int sb_remote_login(void);
SB_REMOTE_API int sb_remote_logout(void);
/* Version of this library, e.g. "1.0.0-alpha.1". */
SB_REMOTE_API const char* sb_remote_version(void);

/* Parameters by canonical or Voicemeeter-style name: "strip[0].gain", "Strip(0).Gain", "Strip[1].A1". */
SB_REMOTE_API int sb_remote_set_float(const char* name, float value);
SB_REMOTE_API int sb_remote_get_float(const char* name, float* value);
SB_REMOTE_API int sb_remote_set_string(const char* name, const char* value);
SB_REMOTE_API int sb_remote_get_string(const char* name, char* buffer, int size);
/* Script: "Strip(0).Gain = -6; Bus(2).Mute = 1;". */
SB_REMOTE_API int sb_remote_script(const char* text);
/* 1 if any parameter changed since the last call (any client, MIDI, scenes …), 0 if not. */
SB_REMOTE_API int sb_remote_is_dirty(void);
/* Peak level in dBFS since the last read: kind 0 = input strip, 1 = bus. */
SB_REMOTE_API int sb_remote_get_level(int kind, int index, int channel, float* db);

#ifdef __cplusplus
}
#endif
#endif
