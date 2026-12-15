/*
 * gui - the Zune interface of aos-phone: the windows, their actions, the
 * ARexx port and the handling of core events.
 *
 * Everything here runs in the task that called aos_gui_create(), except
 * aos_gui_notify(), which the core thread calls.
 */
#ifndef AOS_PHONE_GUI_H
#define AOS_PHONE_GUI_H

struct DiskObject;

/* Creates the application and opens the main window. Returns 0, or -1.
   The optional icon is borrowed until aos_gui_dispose(). */
int aos_gui_create(const char *data_dir, struct DiskObject *icon);

/* Runs the interface until the user quits or the task gets Ctrl-C. */
void aos_gui_run(void);

/* Closes the windows and frees the interface; the core must be stopped. */
void aos_gui_dispose(void);

/* The notify function for struct aos_core_config: wakes the interface
   task, which then takes the new core events. */
void aos_gui_notify(void *context);

struct aos_video_surface;

/* The call window's video surface, valid until aos_gui_dispose(). */
struct aos_video_surface *aos_gui_video_surface(void);

#endif
