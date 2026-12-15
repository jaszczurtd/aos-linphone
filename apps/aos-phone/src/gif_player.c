#include "gif_player.h"
#include "localization.h"
#include "mui_compat.h"

#include <cybergraphx/cybergraphics.h>
#include <nsgif.h>

#include <SDI/SDI_hook.h>
#include <clib/alib_protos.h>
#include <proto/cybergraphics.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>

#include <stdlib.h>

#define MUIM_Gif_Tick     (TAG_USER | 0x41470001)
#define GIF_MAX_DIMENSION 1024
#define GIF_TIMER_CS      2

struct player_data {
    Object *app;
    unsigned char *bytes;
    nsgif_t *gif;
    nsgif_bitmap_t *pixels;
    uint32_t delay;
    struct MUI_InputHandlerNode timer;
    BOOL timer_added;
};

static nsgif_bitmap_t *bitmap_create(int width, int height) {
    if (width <= 0 || height <= 0 || width > GIF_MAX_DIMENSION || height > GIF_MAX_DIMENSION) {
        return NULL;
    }
    return calloc((size_t)width * height, 4);
}

static uint8_t *bitmap_pixels(nsgif_bitmap_t *bitmap) {
    return bitmap;
}

static const nsgif_bitmap_cb_vt bitmap_callbacks = {
    .create = bitmap_create,
    .destroy = free,
    .get_buffer = bitmap_pixels,
};

static BOOL prepare_frame(struct player_data *data) {
    nsgif_rect_t area;
    uint32_t frame;
    return nsgif_frame_prepare(data->gif, &area, &data->delay, &frame) == NSGIF_OK &&
           nsgif_frame_decode(data->gif, frame, &data->pixels) == NSGIF_OK;
}

static void stop_timer(struct player_data *data) {
    if (data->timer_added) {
        DoMethod(data->app, MUIM_Application_RemInputHandler, (IPTR)&data->timer);
        data->timer_added = FALSE;
    }
}

static IPTR draw_frame(Class *cl, Object *obj, struct MUIP_Draw *msg) {
    struct player_data *data = INST_DATA(cl, obj);
    DoSuperMethodA(cl, obj, (Msg)msg);
    if (!(msg->flags & (MADF_DRAWOBJECT | MADF_DRAWUPDATE)) || data->pixels == NULL) {
        return 0;
    }
    const nsgif_info_t *info = nsgif_get_info(data->gif);
    int sw = (int)info->width, sh = (int)info->height;
    int x = _mleft(obj), y = _mtop(obj), w = _mwidth(obj), h = _mheight(obj);
    if (w < 1 || h < 1) {
        return 0;
    }
    int dw = w < sw ? w : sw;
    int dh = dw * sh / sw;
    if (dh > h) {
        dh = h;
        dw = dh * sw / sh;
    }
    if (dw == 0) {
        dw = 1;
    }
    if (dh == 0) {
        dh = 1;
    }
    int dx = x + (w - dw) / 2, dy = y + (h - dh) / 2;
    FillPixelArray(_rp(obj), x, y, w, h, 0);
    if (dw == sw && dh == sh) {
        WritePixelArray(data->pixels, 0, 0, sw * 4, _rp(obj), dx, dy, dw, dh, RECTFMT_ARGB);
    } else {
        ScalePixelArray(data->pixels, sw, sh, sw * 4, _rp(obj), dx, dy, dw, dh, RECTFMT_ARGB);
    }
    return 0;
}

SDISPATCHER(player_dispatcher) {
    switch (msg->MethodID) {
    case MUIM_AskMinMax: {
        struct player_data *data = INST_DATA(cl, obj);
        DoSuperMethodA(cl, obj, msg);
        struct MUI_MinMax *mm = ((struct MUIP_AskMinMax *)msg)->MinMaxInfo;
        const nsgif_info_t *info = nsgif_get_info(data->gif);
        mm->MinWidth += 80;
        mm->MinHeight += 60;
        mm->DefWidth += info->width > 480 ? 480 : info->width < 80 ? 80
                                                                   : info->width;
        mm->DefHeight += info->height > 360 ? 360 : info->height < 60 ? 60
                                                                      : info->height;
        mm->MaxWidth = mm->MaxHeight = MUI_MAXMAX;
        return 0;
    }
    case MUIM_Draw:
        return draw_frame(cl, obj, (struct MUIP_Draw *)msg);
    case MUIM_Show: {
        if (!DoSuperMethodA(cl, obj, msg)) {
            return FALSE;
        }
        struct player_data *data = INST_DATA(cl, obj);
        if (data->delay != NSGIF_INFINITE && !data->timer_added) {
            DoMethod(data->app, MUIM_Application_AddInputHandler, (IPTR)&data->timer);
            data->timer_added = TRUE;
        }
        return TRUE;
    }
    case MUIM_Hide:
        stop_timer(INST_DATA(cl, obj));
        break;
    case MUIM_Gif_Tick: {
        struct player_data *data = INST_DATA(cl, obj);
        if (data->delay > GIF_TIMER_CS) {
            data->delay -= GIF_TIMER_CS;
        } else {
            if (!prepare_frame(data) || data->delay == NSGIF_INFINITE) {
                data->delay = NSGIF_INFINITE;
                stop_timer(data);
            }
            MUI_Redraw(obj, MADF_DRAWUPDATE);
        }
        return 0;
    }
    case OM_DISPOSE: {
        struct player_data *data = INST_DATA(cl, obj);
        stop_timer(data);
        if (data->gif != NULL) {
            nsgif_destroy(data->gif);
        }
        free(data->bytes);
        break;
    }
    }
    return DoSuperMethodA(cl, obj, msg);
}

struct MUI_CustomClass *aos_gif_class_create(void) {
    return MUI_CreateCustomClass(NULL, AOS_SUPERCLASS(MUIC_Area), NULL, sizeof(struct player_data),
                                 ENTRY(player_dispatcher));
}

Object *aos_gif_window_new(struct MUI_CustomClass *player, Object *app, unsigned char *bytes, size_t size) {
    Object *area = NewObject(player->mcc_Class, NULL, MUIA_FillArea, FALSE, TAG_DONE);
    if (area == NULL) {
        free(bytes);
        return NULL;
    }
    struct player_data *data = INST_DATA(player->mcc_Class, area);
    data->app = app;
    data->bytes = bytes;
    if (nsgif_create(&bitmap_callbacks, NSGIF_BITMAP_FMT_A8R8G8B8, &data->gif) != NSGIF_OK ||
        nsgif_data_scan(data->gif, size, bytes) != NSGIF_OK) {
        MUI_DisposeObject(area);
        return NULL;
    }
    nsgif_data_complete(data->gif);
    if (!prepare_frame(data)) {
        MUI_DisposeObject(area);
        return NULL;
    }
    data->timer.ihn_Object = area;
    data->timer.ihn_Flags = MUIIHNF_TIMER;
    data->timer.ihn_Millis = GIF_TIMER_CS * 10;
    data->timer.ihn_Method = MUIM_Gif_Tick;
    /* clang-format off */
    Object *win = WindowObject,
        MUIA_Window_Title, (IPTR)aos_label(MSG_GIF_TITLE),
        WindowContents, area,
    End;
    /* clang-format on */
    if (win != NULL) {
        DoMethod(app, OM_ADDMEMBER, (IPTR)win);
        DoMethod(win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, MUIV_Notify_Self, 3,
                 MUIM_Set, MUIA_Window_Open, FALSE);
    }
    return win;
}
