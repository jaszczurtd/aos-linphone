/*
 * settings - the settings window of aos-phone: pages for sound, calls,
 * video and the network, filled from the settings and devices of the core
 * and read back into settings for aos_core_apply_settings(). Settings that
 * a tool type or argument fixes for this start show greyed out.
 *
 * Everything runs in the interface task. The window lives in the
 * application, which disposes of it.
 */
#ifndef AOS_PHONE_SETTINGS_H
#define AOS_PHONE_SETTINGS_H

#include "core.h"

#include <intuition/classusr.h>

struct aos_settings_actions {
    Object *app;
    ULONG save_method;   /* the Save button */
    ULONG cancel_method; /* the Cancel button and the close gadget */
    ULONG ahi_method;    /* the AHI preferences button */
};

/* Makes the window for these settings and devices and adds it to the
   application, in place of the one made before, which must be closed.
   Returns the window, not yet open, or NULL. */
Object *aos_settings_window_create(const struct aos_settings_actions *actions, const struct aos_core_settings *s,
                                   const struct aos_core_devices *d);

/* The window made last, or NULL. */
Object *aos_settings_window(void);

/* Reads the fields into out, starting from the settings the window was
   made with, which go to base: aos_core_apply_settings() then changes only
   what the user changed. Returns NULL, or what the user has to correct
   (UTF-8). */
const char *aos_settings_window_read(struct aos_core_settings *base, struct aos_core_settings *out);

/* Forgets the window, for an application being disposed of with it. */
void aos_settings_window_forget(void);

/* Starts the AHI preferences program in the background. Returns 0, or -1
   when it is missing or does not start. */
int aos_settings_run_ahi_prefs(void);

#endif
