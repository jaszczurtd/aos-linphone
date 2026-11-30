#ifndef AOS_PHONE_GIF_PLAYER_H
#define AOS_PHONE_GIF_PLAYER_H

#include <intuition/classusr.h>
#include <libraries/mui.h>
#include <stddef.h>

struct MUI_CustomClass *aos_gif_class_create(void);

/* Takes ownership of bytes even when the file cannot be opened. */
Object *aos_gif_window_new(struct MUI_CustomClass *player, Object *app, unsigned char *bytes, size_t size);

#endif
