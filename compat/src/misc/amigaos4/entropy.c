/*
 * Entropy source for mbedtls built with MBEDTLS_ENTROPY_HARDWARE_ALT: the
 * entropy collector of timer.device (UNIT_ENTROPY, TR_READENTROPY, since
 * timer.device 51.10). One byte can take several milliseconds, so a call
 * reads at most AOS_ENTROPY_MAX bytes; mbedtls polls again for more.
 */
#include "timer.h"

#include <devices/timer.h>
#include <proto/exec.h>
#include <stddef.h>

#define AOS_ENTROPY_MAX 64

/* Same prototype as in mbedtls/entropy_poll.h. */
int mbedtls_hardware_poll(void *data, unsigned char *output, size_t len, size_t *olen);

int mbedtls_hardware_poll(void *data, unsigned char *output, size_t len, size_t *olen) {
    (void)data;
    *olen = 0;
    struct IOStdReq *req = (struct IOStdReq *)aos_timer_open(UNIT_ENTROPY, sizeof(struct IOStdReq));
    if (req == NULL) {
        return -1; /* the caller treats any non-zero value as a failure */
    }
    req->io_Command = TR_READENTROPY;
    req->io_Data = output;
    req->io_Length = len > AOS_ENTROPY_MAX ? AOS_ENTROPY_MAX : (uint32)len;
    int rc = IExec->DoIO((struct IORequest *)req) == 0 ? 0 : -1;
    if (rc == 0) {
        *olen = req->io_Actual;
    }
    aos_timer_close((struct IORequest *)req);
    return rc;
}
