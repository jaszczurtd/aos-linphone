/*
 * The value of the POSIX timezone variable, which neither libnix nor newlib
 * of AmigaOS 4 has. aos/compat_morphos.h turns the name into a call of this
 * function; on AmigaOS 4 it sets the variable (amigaos4/timezone.c).
 */
#include <time.h>

/* Seconds west of UTC of standard time, as mktime() applies it: the
   broken-down UTC time of now, read as local time. */
long aos_timezone(void) {
    time_t now = time(NULL);
    struct tm utc;
    if (gmtime_r(&now, &utc) == NULL) {
        return 0;
    }
    utc.tm_isdst = 0;
    time_t as_local = mktime(&utc);
    return as_local == (time_t)-1 ? 0 : (long)(as_local - now);
}
