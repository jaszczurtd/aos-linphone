/*
 * memory.h - the old name of string.h, which newlib of AmigaOS 4 does not
 * have (the G.722 code of mediastreamer2 includes it). The other systems
 * have a header of their own.
 */
#ifdef __amigaos4__
#include <string.h>
#else
#include_next <memory.h>
#endif
