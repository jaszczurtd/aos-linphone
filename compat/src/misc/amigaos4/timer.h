/*
 * Private header of libaoscompat for AmigaOS 4: timer.device requests of
 * the calling thread, each with its own reply port, so that threads never
 * share one.
 */
#ifndef AOS_MISC_AMIGAOS4_TIMER_H
#define AOS_MISC_AMIGAOS4_TIMER_H

#include <exec/io.h>

/* An I/O request of size bytes, open on the given unit of timer.device;
   NULL when the port, the request or the unit cannot be had. */
struct IORequest *aos_timer_open(uint32 unit, uint32 size);
/* Closes the device and frees what aos_timer_open() allocated; NULL is
   allowed. */
void aos_timer_close(struct IORequest *req);

#endif /* AOS_MISC_AMIGAOS4_TIMER_H */
