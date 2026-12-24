/*
 * The audio modes of the units of ahi.device. The preferences file is IFF:
 * FORM PREF holding chunks, each an id and a size in big-endian order, then
 * the data padded to an even length. An AHIU chunk is a struct
 * AHIUnitPrefs, also big-endian: the unit in its first byte, the audio mode
 * at offset 4.
 */
#include "ahi/ahi_units.h"
#include "ahi/ahi_source.h"

#include <devices/ahi.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <libraries/iffparse.h>
#include <prefs/prefhdr.h>
#include <proto/ahi.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <utility/tagitem.h>

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#ifdef __AROS__
#include <aros/macros.h>
#else
#define AROS_BE2LONG(x) (x) /* MorphOS and AmigaOS 4 are big-endian */
#endif

#define UNIT_PREFS_MODE_OFFSET offsetof(struct AHIUnitPrefs, ahiup_AudioMode)

static ULONG load_be32(const UBYTE *p) {
    ULONG value;
    memcpy(&value, p, sizeof(value));
    return AROS_BE2LONG(value);
}

/* Larger than any preferences file AHI writes (some hundred bytes). */
#define PREFS_MAX_BYTES 65536

/* ahi.device takes nothing from a file it cannot parse to the end of the
   FORM, so neither does this: a setting found counts once the whole FORM
   has been walked. */
static int find_unit_mode(const UBYTE *buf, ULONG len, unsigned unit, unsigned long *mode) {
    if (len < 12 || load_be32(buf) != ID_FORM || load_be32(buf + 8) != ID_PREF) {
        return -1;
    }
    ULONG form = load_be32(buf + 4); /* counts the type, not the id and size */
    if (form < 4 || form > len - 8) {
        return -1;
    }
    const UBYTE *p = buf + 12, *end = buf + 8 + form;
    int found = 0;
    while (end - p >= 8) {
        ULONG size = load_be32(p + 4);
        const UBYTE *data = p + 8;
        if (size > (ULONG)(end - data)) {
            return -1; /* a chunk beyond the FORM */
        }
        if (!found && load_be32(p) == ID_AHIU && size >= UNIT_PREFS_MODE_OFFSET + 4 &&
            data[offsetof(struct AHIUnitPrefs, ahiup_Unit)] == unit) {
            *mode = load_be32(data + UNIT_PREFS_MODE_OFFSET);
            found = 1;
        }
        /* The pad byte of an odd size may be missing at the very end. */
        p = data + size + ((size & 1) && size < (ULONG)(end - data));
    }
    return found && p == end ? 0 : -1;
}

/* The size of a file just opened, whose position is its start again
   afterwards; -1 on error (on AmigaOS 4 also beyond PREFS_MAX_BYTES). */
static LONG file_size(BPTR file) {
#ifdef __amigaos4__
    int64 size = GetFileSize(file);
    return size >= 0 && size <= PREFS_MAX_BYTES ? (LONG)size : -1;
#else
    /* The second Seek() returns where the first one went: the end. */
    return Seek(file, 0, OFFSET_END) >= 0 ? Seek(file, 0, OFFSET_BEGINNING) : -1;
#endif
}

int aos_ahi_prefs_unit_mode(const char *path, unsigned unit, unsigned long *mode) {
    BPTR file = Open((CONST_STRPTR)path, MODE_OLDFILE);
    if (file == 0) {
        return -1;
    }
    LONG len = file_size(file);
    UBYTE *buf = len > 0 && len <= PREFS_MAX_BYTES ? malloc((size_t)len) : NULL;
    int rc = -1;
    if (buf != NULL && Read(file, buf, len) == len) {
        unsigned long found_mode = 0;
        if (find_unit_mode(buf, (ULONG)len, unit, &found_mode) == 0) {
            *mode = found_mode;
            rc = 0;
        }
    }
    free(buf);
    Close(file);
    return rc;
}

int aos_ahi_card_unit(const char *name) {
    size_t len = strlen(AOS_AHI_CARD_NAME_PREFIX);
    if (name == NULL || strncmp(name, AOS_AHI_CARD_NAME_PREFIX, len) != 0 || name[len] < '0' ||
        name[len] >= '0' + AOS_AHI_UNITS || name[len + 1] != '\0') {
        return -1;
    }
    return name[len] - '0';
}

int aos_ahi_unit_info(unsigned unit, struct aos_ahi_unit_info *info) {
    memset(info, 0, sizeof(*info));
    unsigned long mode = AHI_INVALID_ID;
    info->configured = aos_ahi_prefs_unit_mode(AOS_AHI_PREFS_FILE, unit, &mode) == 0;

    int rc = -1;
    struct MsgPort *port = CreateMsgPort();
    struct AHIRequest *req = port != NULL ? (struct AHIRequest *)CreateIORequest(port, sizeof(*req)) : NULL;
    if (req != NULL) {
        req->ahir_Version = 4;
        if (OpenDevice((CONST_STRPTR)AHINAME, AHI_NO_UNIT, (struct IORequest *)req, 0) == 0) {
            struct Library *AHIBase = (struct Library *)req->ahir_Std.io_Device;
#ifdef __amigaos4__
            struct AHIIFace *IAHI = (struct AHIIFace *)GetInterface(AHIBase, (CONST_STRPTR) "main", 1, NULL);
            if (IAHI == NULL) {
                CloseDevice((struct IORequest *)req);
                DeleteIORequest((struct IORequest *)req);
                DeleteMsgPort(port);
                return -1;
            }
#endif
            if (!info->configured) {
                /* What ahi.device takes for a unit without a setting. */
                struct TagItem best[] = {{AHIDB_Realtime, TRUE}, {TAG_DONE, 0}};
                mode = AHI_BestAudioIDA(best);
            }
            ULONG records = FALSE;
            struct TagItem tags[] = {
                {AHIDB_BufferLen, sizeof(info->mode)},
                {AHIDB_Name, (IPTR)info->mode},
                {AHIDB_Record, (IPTR)&records},
                {TAG_DONE, 0},
            };
            if (mode != AHI_INVALID_ID && AHI_GetAudioAttrsA((ULONG)mode, NULL, tags)) {
                struct TagItem driver_tags[] = {
                    {AHIDB_BufferLen, sizeof(info->driver)},
                    {AHIDB_Driver, (IPTR)info->driver},
                    {TAG_DONE, 0},
                };
                AHI_GetAudioAttrsA((ULONG)mode, NULL, driver_tags);
                info->audio_id = mode;
                info->records = records != FALSE;
                rc = 0;
            } else {
                info->mode[0] = '\0';
            }
#ifdef __amigaos4__
            DropInterface((struct Interface *)IAHI);
#endif
            CloseDevice((struct IORequest *)req);
        }
        DeleteIORequest((struct IORequest *)req);
    }
    if (port != NULL) {
        DeleteMsgPort(port);
    }
    info->mode[sizeof(info->mode) - 1] = '\0';
    info->driver[sizeof(info->driver) - 1] = '\0';
    return rc;
}

int aos_ahi_modes_share_hda(const struct aos_ahi_unit_info *a, const struct aos_ahi_unit_info *b) {
    /* HDAudio's AllocAudio extracts the physical card index from bits
       12-15 of the mode id. Different modes of the same card also clash. */
    return strncasecmp(a->driver, "hdaudio", 7) == 0 && strncasecmp(b->driver, "hdaudio", 7) == 0 &&
           ((a->audio_id ^ b->audio_id) & 0xf000UL) == 0;
}
