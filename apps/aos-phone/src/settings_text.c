/*
 * The settings as text for ARexx. Pure C, without the system: the tests
 * link it alone.
 */
#include "settings_text.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define LOCKED_TEXT "fixed by a tool type or argument for this start"

static const struct {
    unsigned lock;
    const char *name;
} lock_names[] = {
    {AOS_LOCK_PORT, "port"},
    {AOS_LOCK_CAMERA, "camera"},
    {AOS_LOCK_CAPTURE, "capture"},
    {AOS_LOCK_ECHO, "echo"},
    {AOS_LOCK_STUN, "stun"},
};

/* Appends formatted text at *n, keeping out terminated when it is cut. */
static void append(char *out, size_t size, size_t *n, const char *format, ...)
    __attribute__((format(printf, 4, 5)));

static void append(char *out, size_t size, size_t *n, const char *format, ...) {
    if (*n >= size) {
        return;
    }
    va_list args;
    va_start(args, format);
    int w = vsnprintf(out + *n, size - *n, format, args);
    va_end(args);
    *n = w < 0 ? size : *n + (size_t)w;
}

void aos_settings_format(const struct aos_core_settings *s, char *out, size_t size) {
    size_t n = 0;
    out[0] = '\0';
    append(out, size, &n, "playback=%s|ringer=%s|capture=%s|micgain=%d|playgain=%d|echo=%d|encryption=%s|",
           s->playback, s->ringer, s->capture, s->mic_gain_db, s->playback_gain_db, s->echo_cancellation != 0,
           s->encryption == AOS_ENCRYPTION_SRTP ? "srtp" : "none");
    append(out, size, &n, "mandatory=%d|camera=%s|video=%d|downloadbw=%d|port=%d|stun=%s|locked=",
           s->encryption_mandatory != 0, s->camera, s->send_video != 0, s->download_kbit, s->sip_port, s->stun_server);
    const char *sep = "";
    for (size_t i = 0; i < sizeof(lock_names) / sizeof(lock_names[0]); ++i) {
        if (s->locked & lock_names[i].lock) {
            append(out, size, &n, "%s%s", sep, lock_names[i].name);
            sep = ",";
        }
    }
}

void aos_settings_format_devices(const struct aos_core_devices *d, char *out, size_t size) {
    size_t n = 0;
    const char *sep = "";
    out[0] = '\0';
    for (int i = 0; i < d->sound_count; ++i) {
        const struct aos_core_sound_device *dev = &d->sound[i];
        append(out, size, &n, "%ssound %s %s%s%s", sep, dev->id, dev->plays ? "play" : "",
               dev->plays && dev->records ? "," : "", dev->records ? "record" : "");
        sep = "|";
    }
    for (int i = 0; i < d->camera_count; ++i) {
        append(out, size, &n, "%scamera %s", sep, d->cameras[i]);
        sep = "|";
    }
}

/* Whether text contains part, ignoring the case of ASCII letters. */
static int contains(const char *text, const char *part) {
    size_t len = strlen(part);
    for (; *text != '\0'; ++text) {
        if (strncasecmp(text, part, len) == 0) {
            return 1;
        }
    }
    return len == 0;
}

/* The id of the device that matches value: the same id, else the only one
   whose id contains it. role: 0 plays, 1 records, 2 a camera. */
static const char *match_device(const struct aos_core_devices *d, const char *value, int role) {
    const char *found = NULL;
    int matches = 0;
    int count = role == 2 ? d->camera_count : d->sound_count;
    for (int i = 0; i < count; ++i) {
        const char *id = role == 2 ? d->cameras[i] : d->sound[i].id;
        if (role != 2 && !(role == 1 ? d->sound[i].records : d->sound[i].plays)) {
            continue;
        }
        if (strcmp(id, value) == 0) {
            return id;
        }
        if (value[0] != '\0' && contains(id, value)) {
            found = id;
            ++matches;
        }
    }
    return matches == 1 ? found : NULL;
}

static int parse_switch(const char *value, int *out) {
    if (strcasecmp(value, "on") == 0 || strcasecmp(value, "yes") == 0 || strcmp(value, "1") == 0) {
        *out = 1;
        return 0;
    }
    if (strcasecmp(value, "off") == 0 || strcasecmp(value, "no") == 0 || strcmp(value, "0") == 0) {
        *out = 0;
        return 0;
    }
    return -1;
}

static int parse_int(const char *value, long min, long max, int *out) {
    char *end = NULL;
    long v = strtol(value, &end, 10);
    if (end == value || *end != '\0' || v < min || v > max) {
        return -1;
    }
    *out = (int)v;
    return 0;
}

static void copy_id(char *dst, size_t size, const char *src) {
    snprintf(dst, size, "%s", src);
}

const char *aos_settings_set(struct aos_core_settings *s, const struct aos_core_devices *d, const char *key,
                             const char *value, enum aos_setting_field *field) {
    static const struct {
        const char *key;
        enum aos_setting_field field;
        unsigned lock;
    } keys[] = {
        {"playback", AOS_SETTING_PLAYBACK, 0},
        {"ringer", AOS_SETTING_RINGER, 0},
        {"capture", AOS_SETTING_CAPTURE, AOS_LOCK_CAPTURE},
        {"micgain", AOS_SETTING_MIC_GAIN, 0},
        {"playgain", AOS_SETTING_PLAYBACK_GAIN, 0},
        {"echo", AOS_SETTING_ECHO, AOS_LOCK_ECHO},
        {"encryption", AOS_SETTING_ENCRYPTION, 0},
        {"mandatory", AOS_SETTING_MANDATORY, 0},
        {"camera", AOS_SETTING_CAMERA, AOS_LOCK_CAMERA},
        {"video", AOS_SETTING_SEND_VIDEO, 0},
        {"downloadbw", AOS_SETTING_DOWNLOAD, 0},
        {"port", AOS_SETTING_PORT, AOS_LOCK_PORT},
        {"stun", AOS_SETTING_STUN, AOS_LOCK_STUN},
    };
    enum aos_setting_field selected = 0;
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        if (strcasecmp(key, keys[i].key) == 0) {
            if (s->locked & keys[i].lock) {
                return LOCKED_TEXT;
            }
            selected = keys[i].field;
            break;
        }
    }
    const char *id;
    int v;
    switch (selected) {
    case AOS_SETTING_PLAYBACK:
    case AOS_SETTING_RINGER:
        if ((id = match_device(d, value, 0)) == NULL) {
            return "no single sound device that plays matches this";
        }
        if (selected == AOS_SETTING_PLAYBACK) {
            copy_id(s->playback, sizeof(s->playback), id);
        } else {
            copy_id(s->ringer, sizeof(s->ringer), id);
        }
        break;
    case AOS_SETTING_CAPTURE:
        if ((id = match_device(d, value, 1)) == NULL) {
            return "no single sound device that records matches this";
        }
        copy_id(s->capture, sizeof(s->capture), id);
        break;
    case AOS_SETTING_MIC_GAIN:
    case AOS_SETTING_PLAYBACK_GAIN:
        if (parse_int(value, AOS_CORE_MIN_GAIN_DB, AOS_CORE_MAX_GAIN_DB, &v) != 0) {
            return "the gain must be a whole number of dB from -30 to 30";
        }
        *(selected == AOS_SETTING_MIC_GAIN ? &s->mic_gain_db : &s->playback_gain_db) = v;
        break;
    case AOS_SETTING_ECHO:
    case AOS_SETTING_MANDATORY:
    case AOS_SETTING_SEND_VIDEO:
        if (parse_switch(value, &v) != 0) {
            return "use ON or OFF";
        }
        if (selected == AOS_SETTING_ECHO)
            s->echo_cancellation = v;
        if (selected == AOS_SETTING_MANDATORY)
            s->encryption_mandatory = v;
        if (selected == AOS_SETTING_SEND_VIDEO)
            s->send_video = v;
        break;
    case AOS_SETTING_ENCRYPTION:
        if (strcasecmp(value, "srtp") == 0) {
            s->encryption = AOS_ENCRYPTION_SRTP;
        } else if (strcasecmp(value, "none") == 0) {
            s->encryption = AOS_ENCRYPTION_NONE;
        } else {
            return "use NONE or SRTP";
        }
        break;
    case AOS_SETTING_CAMERA:
        if ((id = match_device(d, value, 2)) == NULL) {
            return "no single camera matches this";
        }
        copy_id(s->camera, sizeof(s->camera), id);
        break;
    case AOS_SETTING_DOWNLOAD:
        if (parse_int(value, 0, AOS_CORE_MAX_DOWNLOAD_KBIT, &v) != 0) {
            return "the bandwidth must be a number of kbit/s, 0 for no limit";
        }
        s->download_kbit = v;
        break;
    case AOS_SETTING_PORT:
        if (parse_int(value, 0, 65535, &v) != 0) {
            return "the port must be from 1 to 65535, or 0 for a random one";
        }
        s->sip_port = v;
        break;
    case AOS_SETTING_STUN:
        if (strlen(value) >= sizeof(s->stun_server)) {
            return "the STUN server is too long";
        }
        for (const char *c = value; *c != '\0'; ++c) {
            if (isspace((unsigned char)*c)) {
                return "the STUN server must not contain blanks";
            }
        }
        copy_id(s->stun_server, sizeof(s->stun_server), value);
        break;
    default:
        return "no such setting";
    }
    if (field != NULL) {
        *field = selected;
    }
    return NULL;
}
