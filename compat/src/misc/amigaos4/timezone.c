/*
 * The POSIX timezone variable, which newlib lacks, set before main(). A
 * variable, unlike a macro, leaves struct timezone usable.
 */
#include "aos_compat.h"

long timezone;

__attribute__((constructor)) static void set_timezone(void) {
    timezone = aos_timezone();
}
