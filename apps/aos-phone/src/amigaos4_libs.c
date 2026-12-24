/*
 * Opens muimaster.library and cybergraphics.library with their interfaces
 * before main() on AmigaOS 4. libauto of the SDK opens the other libraries
 * the program calls and has no part for these two. Like libauto, it ends
 * the program with a message when a library is missing.
 */
#include <libraries/mui.h>

#include <proto/cybergraphics.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/muimaster.h>

#include <stdlib.h>

#define CYBERGRAPHICS_VERSION 41

struct Library *MUIMasterBase;
struct MUIMasterIFace *IMUIMaster;
struct Library *CyberGfxBase;
struct CyberGfxIFace *ICyberGfx;

static void close_library(struct Interface *interface, struct Library *base) {
    if (interface != NULL) {
        DropInterface(interface);
    }
    if (base != NULL) {
        CloseLibrary(base);
    }
}

__attribute__((destructor)) static void close_libraries(void) {
    close_library((struct Interface *)ICyberGfx, CyberGfxBase);
    close_library((struct Interface *)IMUIMaster, MUIMasterBase);
    ICyberGfx = NULL;
    CyberGfxBase = NULL;
    IMUIMaster = NULL;
    MUIMasterBase = NULL;
}

static struct Interface *open_library(const char *name, ULONG version, struct Library **base) {
    *base = OpenLibrary((CONST_STRPTR)name, version);
    struct Interface *interface = *base != NULL ? GetInterface(*base, (CONST_STRPTR) "main", 1, NULL) : NULL;
    if (interface == NULL) {
        TimedDosRequesterTags(TDR_TitleString, "aos-phone", TDR_GadgetString, "OK", TDR_FormatString,
                              "Cannot open %s version %lu.", TDR_Arg1, name, TDR_Arg2, version, TAG_DONE);
        /* abort() runs no destructors. */
        close_libraries();
        abort();
    }
    return interface;
}

__attribute__((constructor)) static void open_libraries(void) {
    IMUIMaster = (struct MUIMasterIFace *)open_library(MUIMASTER_NAME, MUIMASTER_VMIN, &MUIMasterBase);
    ICyberGfx = (struct CyberGfxIFace *)open_library("cybergraphics.library", CYBERGRAPHICS_VERSION, &CyberGfxBase);
}
