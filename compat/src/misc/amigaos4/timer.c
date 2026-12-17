/*
 * timer.device requests of the calling thread (timer.h) and nanosleep(),
 * which newlib lacks.
 *
 * nanosleep() waits on a request of its own (UNIT_MICROHZ), rounded up to
 * whole microseconds. Signals do not interrupt it, so it never fails with
 * EINTR, and *rem is always zero.
 */
#include "timer.h"

#include <devices/timer.h>
#include <errno.h>
#include <exec/exectags.h>
#include <proto/exec.h>
#include <time.h>

struct IORequest *aos_timer_open(uint32 unit, uint32 size) {
    struct MsgPort *port = IExec->AllocSysObjectTags(ASOT_PORT, TAG_DONE);
    if (port == NULL) {
        return NULL;
    }
    struct IORequest *req = IExec->AllocSysObjectTags(ASOT_IOREQUEST, ASOIOR_Size, size, ASOIOR_ReplyPort, port,
                                                      TAG_DONE);
    if (req == NULL || IExec->OpenDevice(TIMERNAME, unit, req, 0) != 0) {
        IExec->FreeSysObject(ASOT_IOREQUEST, req);
        IExec->FreeSysObject(ASOT_PORT, port);
        return NULL;
    }
    return req;
}

void aos_timer_close(struct IORequest *req) {
    if (req != NULL) {
        struct MsgPort *port = req->io_Message.mn_ReplyPort;
        IExec->CloseDevice(req);
        IExec->FreeSysObject(ASOT_IOREQUEST, req);
        IExec->FreeSysObject(ASOT_PORT, port);
    }
}

int nanosleep(const struct timespec *req, struct timespec *rem) {
    if (req == NULL || req->tv_sec < 0 || req->tv_nsec < 0 || req->tv_nsec >= 1000000000L) {
        errno = EINVAL;
        return -1;
    }
    if (rem != NULL) {
        rem->tv_sec = 0;
        rem->tv_nsec = 0;
    }
    uint32 seconds = (uint32)req->tv_sec;
    uint32 micros = (uint32)((req->tv_nsec + 999) / 1000);
    if (micros == 1000000) {
        ++seconds;
        micros = 0;
    }
    if (seconds == 0 && micros == 0) {
        return 0;
    }

    struct TimeRequest *tr = (struct TimeRequest *)aos_timer_open(UNIT_MICROHZ, sizeof(struct TimeRequest));
    if (tr == NULL) {
        errno = ENOMEM;
        return -1;
    }
    tr->Request.io_Command = TR_ADDREQUEST;
    tr->Time.Seconds = seconds;
    tr->Time.Microseconds = micros;
    IExec->DoIO(&tr->Request);
    aos_timer_close(&tr->Request);
    return 0;
}
