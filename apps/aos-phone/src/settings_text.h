/*
 * settings_text - the settings of the core as text, for the ARexx
 * commands SETTINGS, SET and DEVICES. All text is UTF-8.
 */
#ifndef AOS_PHONE_SETTINGS_TEXT_H
#define AOS_PHONE_SETTINGS_TEXT_H

#include "core.h"

#include <stddef.h>

/* Writes the settings as key=value pairs separated by '|', in the order
   playback, ringer, capture, micgain, playgain, echo, encryption,
   mandatory, camera, video, downloadbw, port, stun, locked (the names of
   the locked settings, separated by ','). Cut to size. */
void aos_settings_format(const struct aos_core_settings *s, char *out, size_t size);

/* Writes the devices as "sound <id> play,record" and "camera <id>"
   entries separated by '|'. Cut to size. */
void aos_settings_format_devices(const struct aos_core_devices *d, char *out, size_t size);

/* Sets one setting of s from text, as SET <key> <value> gives it: the keys
   above (any case) except locked; devices and cameras by their id or a part
   of it ("unit 1" for "AHI: unit 1 [Unknown]"), among those in d that can
   do the job; switches as ON/OFF, YES/NO or 1/0; numbers in decimal; an
   empty STUN turns ICE off. Returns NULL and sets *field when provided,
   or returns what is wrong and leaves s and *field as they were. */
const char *aos_settings_set(struct aos_core_settings *s, const struct aos_core_devices *d, const char *key,
                             const char *value, enum aos_setting_field *field);

#endif
