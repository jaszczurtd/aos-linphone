/*
 * The settings window. Its cycle gadgets list the devices the core offered
 * when the window was made; a window is made again for each opening, so it
 * always shows the devices and settings of that moment. Labels of AHI
 * cards name the audio mode the AHI preferences give their unit.
 */
#include "settings.h"
#include "localization.h"
#include "mui_compat.h"
#include "text.h"

#include "ahi/ahi_units.h"

#include <dos/dos.h>
#include <dos/dostags.h>
#include <exec/types.h>
#include <libraries/mui.h>
#include <utility/tagitem.h>

#include <clib/alib_protos.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LABEL_MAX 96

enum list { LIST_PLAYBACK,
            LIST_RINGER,
            LIST_CAPTURE,
            LIST_CAMERA,
            LIST_COUNT };

static const char *const ahi_prefs_programs[] = {"SYS:Prefs/AHI", "MOSSYS:Prefs/AHI"};

static const char *register_titles[5];
static const char *encryption_entries[3];

static struct {
    Object *app;
    Object *win;
    Object *cycles[LIST_COUNT];
    Object *mic_gain, *playback_gain, *echo;
    Object *encryption, *mandatory;
    Object *send_video, *download;
    Object *port, *stun;
    /* What the window shows: the settings and devices it was made with,
       and for each cycle gadget its labels and the ids behind them. */
    struct aos_core_settings base;
    struct aos_core_devices devices;
    char labels[LIST_COUNT][AOS_CORE_MAX_DEVICES + 1][LABEL_MAX];
    const char *entries[LIST_COUNT][AOS_CORE_MAX_DEVICES + 2];
    const char *ids[LIST_COUNT][AOS_CORE_MAX_DEVICES + 1];
    int counts[LIST_COUNT];
    char port_text[8], download_text[12];
    char stun_text[AOS_CORE_ADDR_MAX];
} w;

/* Text of the core (UTF-8) in the system code page, without control
   characters, which MUI would read as formatting. */
static void to_display(const char *utf8, char *out, size_t size) {
    aos_text_from_utf8(utf8, out, size);
    for (char *c = out; *c != '\0'; ++c) {
        if ((unsigned char)*c < 0x20) {
            *c = ' ';
        }
    }
}

/* The label of a sound device: "Unit 1: <audio mode>" for an AHI card. */
static void sound_label(const struct aos_core_sound_device *d, char *out, size_t size) {
    int unit = strcmp(d->driver, "AHI") == 0 ? aos_ahi_card_unit(d->name) : -1;
    char text[sizeof(((struct aos_ahi_unit_info *)0)->mode) + 48];
    if (unit < 0) {
        snprintf(text, sizeof(text), "%s", d->id);
    } else {
        struct aos_ahi_unit_info info;
        if (aos_ahi_unit_info((unsigned)unit, &info) != 0) {
            snprintf(text, sizeof(text), aos_message(MSG_AHI_UNIT), unit);
        } else {
            snprintf(text, sizeof(text), aos_message(MSG_AHI_UNIT_MODE), unit, info.mode);
        }
    }
    to_display(text, out, size);
}

/* Fills one cycle gadget's list; returns the entry of current, 0 when the
   list does not have it. An empty list gets one entry without an id. */
static int fill_list(enum list list, const char *current) {
    int n = 0, active = 0;
    if (list == LIST_CAMERA) {
        for (int i = 0; i < w.devices.camera_count && n < AOS_CORE_MAX_DEVICES; ++i, ++n) {
            to_display(w.devices.cameras[i], w.labels[list][n], LABEL_MAX);
            w.ids[list][n] = w.devices.cameras[i];
        }
    } else {
        for (int i = 0; i < w.devices.sound_count && n < AOS_CORE_MAX_DEVICES; ++i) {
            const struct aos_core_sound_device *d = &w.devices.sound[i];
            if (list == LIST_CAPTURE ? !d->records : !d->plays) {
                continue;
            }
            sound_label(d, w.labels[list][n], LABEL_MAX);
            w.ids[list][n++] = d->id;
        }
    }
    for (int i = 0; i < n; ++i) {
        if (strcmp(w.ids[list][i], current) == 0) {
            active = i;
        }
        w.entries[list][i] = w.labels[list][i];
    }
    if (n == 0) {
        snprintf(w.labels[list][0], LABEL_MAX, "%s", aos_label(MSG_DEVICE_NONE));
        w.entries[list][0] = w.labels[list][0];
        w.ids[list][0] = NULL;
    }
    w.counts[list] = n;
    w.entries[list][n > 0 ? n : 1] = NULL;
    return active;
}

static Object *cycle(enum list list, const char *current) {
    int active = fill_list(list, current);
    return MUI_NewObject(MUIC_Cycle, MUIA_Cycle_Entries, (IPTR)w.entries[list], MUIA_Cycle_Active, active,
                         MUIA_CycleChain, 1, TAG_DONE);
}

static Object *checkmark(int selected) {
    Object *obj = MUI_MakeObject(MUIO_Checkmark, (IPTR)NULL);
    if (obj != NULL) {
        SetAttrs(obj, MUIA_Selected, selected ? TRUE : FALSE, MUIA_CycleChain, 1, TAG_DONE);
    }
    return obj;
}

static Object *gain_slider(int value, const char *help) {
    return MUI_NewObject(MUIC_Slider, MUIA_Numeric_Min, (IPTR)(SIPTR)AOS_CORE_MIN_GAIN_DB, MUIA_Numeric_Max,
                         AOS_CORE_MAX_GAIN_DB, MUIA_Numeric_Value, (IPTR)(SIPTR)value, MUIA_Numeric_Format,
                         (IPTR) "%ld dB", MUIA_CycleChain, 1, MUIA_ShortHelp, (IPTR)help, TAG_DONE);
}

static Object *number_string(char *text, size_t size, int value, const char *help) {
    snprintf(text, size, "%d", value);
    return MUI_NewObject(MUIC_String, StringFrame, MUIA_String_Accept, (IPTR) "0123456789", MUIA_String_MaxLen,
                         size, MUIA_String_Contents, (IPTR)text, MUIA_CycleChain, 1, MUIA_ShortHelp, (IPTR)help,
                         TAG_DONE);
}

/* Greys out a setting fixed for this start and says why. */
static void lock(Object *obj, int locked, const char *by) {
    if (locked) {
        SetAttrs(obj, MUIA_Disabled, TRUE, MUIA_ShortHelp, (IPTR)by, TAG_DONE);
    }
}

Object *aos_settings_window(void) {
    return w.win;
}

void aos_settings_window_forget(void) {
    w.win = NULL;
}

Object *aos_settings_window_create(const struct aos_settings_actions *actions, const struct aos_core_settings *s,
                                   const struct aos_core_devices *d) {
    if (w.win != NULL) {
        DoMethod(w.app, OM_REMMEMBER, (IPTR)w.win);
        MUI_DisposeObject(w.win);
        w.win = NULL;
    }
    w.app = actions->app;
    w.base = *s;
    w.devices = *d;
    to_display(s->stun_server, w.stun_text, sizeof(w.stun_text));
    register_titles[0] = aos_label(MSG_SOUND_TAB);
    register_titles[1] = aos_label(MSG_CALLS);
    register_titles[2] = aos_label(MSG_VIDEO_TAB);
    register_titles[3] = aos_label(MSG_NETWORK_TAB);
    encryption_entries[0] = aos_label(MSG_ENCRYPTION_NONE);
    encryption_entries[1] = "SRTP";
    Object *ahi_button, *save_button, *cancel_button;

    /* clang-format off */
    Object *win = WindowObject,
        MUIA_Window_Title, (IPTR)aos_label(MSG_SETTINGS_TITLE),
        MUIA_Window_ID, MAKE_ID('A', 'P', 'S', 'T'),
        WindowContents, VGroup,
            Child, RegisterGroup((IPTR)register_titles),
                MUIA_CycleChain, 1,
                Child, VGroup,
                    Child, ColGroup(2),
                        Child, Label2(aos_label(MSG_SPEAKER_LABEL)),
                        Child, w.cycles[LIST_PLAYBACK] = cycle(LIST_PLAYBACK, s->playback),
                        Child, Label2(aos_label(MSG_RINGTONE_LABEL)),
                        Child, w.cycles[LIST_RINGER] = cycle(LIST_RINGER, s->ringer),
                        Child, Label2(aos_label(MSG_MICROPHONE_LABEL)),
                        Child, w.cycles[LIST_CAPTURE] = cycle(LIST_CAPTURE, s->capture),
                        Child, Label2(aos_label(MSG_MICROPHONE_GAIN)),
                        Child, w.mic_gain = gain_slider(s->mic_gain_db,
                            aos_label(MSG_MICROPHONE_GAIN_HELP)),
                        Child, Label2(aos_label(MSG_SPEAKER_GAIN)),
                        Child, w.playback_gain = gain_slider(s->playback_gain_db,
                            aos_label(MSG_SPEAKER_GAIN_HELP)),
                        Child, Label1(aos_label(MSG_ECHO_CANCELLATION)),
                        Child, HGroup,
                            Child, w.echo = checkmark(s->echo_cancellation),
                            Child, HSpace(0),
                        End,
                    End,
                    Child, HGroup,
                        Child, TextObject,
                            MUIA_Text_Contents, (IPTR)aos_label(MSG_AHI_PREFERENCES_HELP),
                        End,
                        Child, HSpace(0),
                        Child, ahi_button = SimpleButton(aos_label(MSG_AHI_PREFERENCES_BUTTON)),
                    End,
                End,
                Child, VGroup,
                    Child, ColGroup(2),
                        Child, Label2(aos_label(MSG_MEDIA_ENCRYPTION)),
                        Child, w.encryption = MUI_NewObject(MUIC_Cycle,
                            MUIA_Cycle_Entries, (IPTR)encryption_entries,
                            MUIA_Cycle_Active, s->encryption == AOS_ENCRYPTION_SRTP ? 1 : 0,
                            MUIA_CycleChain, 1, TAG_DONE),
                        Child, Label1(aos_label(MSG_REQUIRE_ENCRYPTION)),
                        Child, HGroup,
                            Child, w.mandatory = checkmark(s->encryption_mandatory),
                            Child, HSpace(0),
                        End,
                    End,
                    Child, TextObject,
                        MUIA_Text_Contents, (IPTR)aos_label(MSG_SRTP_HELP),
                    End,
                    Child, VSpace(0),
                End,
                Child, VGroup,
                    Child, ColGroup(2),
                        Child, Label2(aos_label(MSG_CAMERA_LABEL)),
                        Child, w.cycles[LIST_CAMERA] = cycle(LIST_CAMERA, s->camera),
                        Child, Label1(aos_label(MSG_START_VIDEO)),
                        Child, HGroup,
                            Child, w.send_video = checkmark(s->send_video),
                            Child, HSpace(0),
                        End,
                        Child, Label2(aos_label(MSG_VIDEO_LIMIT)),
                        Child, HGroup,
                            Child, w.download = number_string(w.download_text, sizeof(w.download_text),
                                s->download_kbit,
                                aos_label(MSG_VIDEO_LIMIT_HELP)),
                            Child, Label2(aos_label(MSG_VIDEO_LIMIT_UNIT)),
                        End,
                    End,
                    Child, VSpace(0),
                End,
                Child, VGroup,
                    Child, ColGroup(2),
                        Child, Label2(aos_label(MSG_SIP_PORT_LABEL)),
                        Child, HGroup,
                            Child, w.port = number_string(w.port_text, sizeof(w.port_text), s->sip_port,
                                aos_label(MSG_SIP_PORT_HELP)),
                            Child, Label2(aos_label(MSG_SIP_PORT_RANDOM)),
                        End,
                        Child, Label2(aos_label(MSG_STUN_SERVER)),
                        Child, w.stun = StringObject, StringFrame,
                            MUIA_String_MaxLen, AOS_CORE_ADDR_MAX, MUIA_String_Contents, (IPTR)w.stun_text,
                            MUIA_CycleChain, 1,
                            MUIA_ShortHelp, (IPTR)aos_label(MSG_STUN_HELP),
                        End,
                    End,
                    Child, VSpace(0),
                End,
            End,
            Child, TextObject,
                MUIA_ShowMe, s->locked != 0,
                MUIA_Text_Contents, (IPTR)aos_label(MSG_LOCKED_HELP),
            End,
            Child, HGroup,
                Child, save_button = SimpleButton(aos_label(MSG_SAVE_BUTTON)),
                Child, HSpace(0),
                Child, cancel_button = SimpleButton(aos_label(MSG_CANCEL_BUTTON)),
            End,
        End,
    End;
    /* clang-format on */
    if (win == NULL) {
        return NULL;
    }
    lock(w.cycles[LIST_CAPTURE], s->locked & AOS_LOCK_CAPTURE, aos_label(MSG_CAPTURE_LOCKED));
    lock(w.echo, s->locked & AOS_LOCK_ECHO, aos_label(MSG_ECHO_LOCKED));
    lock(w.cycles[LIST_CAMERA], s->locked & AOS_LOCK_CAMERA, aos_label(MSG_CAMERA_LOCKED));
    lock(w.port, s->locked & AOS_LOCK_PORT, aos_label(MSG_PORT_LOCKED));
    lock(w.stun, s->locked & AOS_LOCK_STUN, aos_label(MSG_STUN_LOCKED));
    set(ahi_button, MUIA_CycleChain, 1);
    set(save_button, MUIA_CycleChain, 1);
    set(cancel_button, MUIA_CycleChain, 1);
    set(save_button, MUIA_ShortHelp, (IPTR)aos_label(MSG_SAVE_SETTINGS_HELP));

    DoMethod(w.app, OM_ADDMEMBER, (IPTR)win);
    DoMethod(save_button, MUIM_Notify, MUIA_Pressed, FALSE, w.app, 1, actions->save_method);
    DoMethod(cancel_button, MUIM_Notify, MUIA_Pressed, FALSE, w.app, 1, actions->cancel_method);
    DoMethod(win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, w.app, 1, actions->cancel_method);
    DoMethod(ahi_button, MUIM_Notify, MUIA_Pressed, FALSE, w.app, 1, actions->ahi_method);
    w.win = win;
    return win;
}

static IPTR attribute(Object *obj, ULONG tag) {
    IPTR value = 0;
    get(obj, tag, &value);
    return value;
}

/* The number in a string gadget that accepts digits only: -1 when empty or
   above max. */
static long string_number(Object *obj, long max) {
    const char *text = (const char *)attribute(obj, MUIA_String_Contents);
    if (text == NULL || text[0] == '\0' || strlen(text) > 10) {
        return -1;
    }
    long value = strtol(text, NULL, 10);
    return value <= max ? value : -1;
}

/* The id the cycle gadget of list shows; NULL when its list was empty. */
static const char *chosen(enum list list) {
    IPTR active = attribute(w.cycles[list], MUIA_Cycle_Active);
    return w.counts[list] > 0 && active < (IPTR)w.counts[list] ? w.ids[list][active] : NULL;
}

static void copy_id(char *dst, size_t size, const char *id) {
    if (id != NULL) {
        snprintf(dst, size, "%s", id);
    }
}

const char *aos_settings_window_read(struct aos_core_settings *base, struct aos_core_settings *out) {
    *base = w.base;
    *out = w.base;
    if (w.win == NULL) {
        return aos_message(MSG_SETTINGS_WINDOW_GONE);
    }
    copy_id(out->playback, sizeof(out->playback), chosen(LIST_PLAYBACK));
    copy_id(out->ringer, sizeof(out->ringer), chosen(LIST_RINGER));
    if (!(w.base.locked & AOS_LOCK_CAPTURE)) {
        copy_id(out->capture, sizeof(out->capture), chosen(LIST_CAPTURE));
    }
    out->mic_gain_db = (int)(SIPTR)attribute(w.mic_gain, MUIA_Numeric_Value);
    out->playback_gain_db = (int)(SIPTR)attribute(w.playback_gain, MUIA_Numeric_Value);
    if (!(w.base.locked & AOS_LOCK_ECHO)) {
        out->echo_cancellation = attribute(w.echo, MUIA_Selected) != 0;
    }
    out->encryption = attribute(w.encryption, MUIA_Cycle_Active) == 1 ? AOS_ENCRYPTION_SRTP : AOS_ENCRYPTION_NONE;
    out->encryption_mandatory = attribute(w.mandatory, MUIA_Selected) != 0;
    if (out->encryption_mandatory && out->encryption == AOS_ENCRYPTION_NONE) {
        return aos_message(MSG_SRTP_REQUIRED);
    }
    if (!(w.base.locked & AOS_LOCK_CAMERA)) {
        copy_id(out->camera, sizeof(out->camera), chosen(LIST_CAMERA));
    }
    out->send_video = attribute(w.send_video, MUIA_Selected) != 0;
    long download = string_number(w.download, AOS_CORE_MAX_DOWNLOAD_KBIT);
    if (download < 0) {
        return aos_message(MSG_VIDEO_LIMIT_INVALID);
    }
    out->download_kbit = (int)download;
    if (!(w.base.locked & AOS_LOCK_PORT)) {
        long port = string_number(w.port, 65535);
        if (port < 0) {
            return aos_message(MSG_SIP_PORT_INVALID);
        }
        out->sip_port = (int)port;
    }
    if (!(w.base.locked & AOS_LOCK_STUN)) {
        const char *typed = (const char *)attribute(w.stun, MUIA_String_Contents);
        char stun[AOS_CORE_ADDR_MAX];
        aos_text_to_utf8(typed != NULL ? typed : "", stun, sizeof(stun));
        /* Blanks around the name are a typing slip; inside it, a mistake. */
        char *start = stun;
        while (*start == ' ') {
            ++start;
        }
        size_t len = strlen(start);
        while (len > 0 && start[len - 1] == ' ') {
            start[--len] = '\0';
        }
        if (strchr(start, ' ') != NULL) {
            return aos_message(MSG_STUN_HAS_BLANKS);
        }
        snprintf(out->stun_server, sizeof(out->stun_server), "%s", start);
    }
    return NULL;
}

int aos_settings_run_ahi_prefs(void) {
    for (size_t i = 0; i < sizeof(ahi_prefs_programs) / sizeof(ahi_prefs_programs[0]); ++i) {
        BPTR lock = Lock((CONST_STRPTR)ahi_prefs_programs[i], SHARED_LOCK);
        if (lock == 0) {
            continue;
        }
        UnLock(lock);
        /* The program in the background owns both handles; they are ours
           again only when it does not start. */
        BPTR in = Open((CONST_STRPTR) "NIL:", MODE_OLDFILE);
        BPTR out = Open((CONST_STRPTR) "NIL:", MODE_NEWFILE);
        struct TagItem tags[] = {
            {SYS_Input, (IPTR)in},
            {SYS_Output, (IPTR)out},
            {SYS_Asynch, TRUE},
            {TAG_DONE, 0},
        };
        if (in != 0 && out != 0 && SystemTagList((CONST_STRPTR)ahi_prefs_programs[i], tags) != -1) {
            return 0;
        }
        if (in != 0) {
            Close(in);
        }
        if (out != 0) {
            Close(out);
        }
        return -1;
    }
    return -1;
}
