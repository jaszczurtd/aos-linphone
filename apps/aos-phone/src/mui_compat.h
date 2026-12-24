/*
 * Differences between the headers of AROS (Zune), MorphOS and AmigaOS 4
 * (MUI) that the aos-phone sources meet.
 */
#ifndef AOS_PHONE_MUI_COMPAT_H
#define AOS_PHONE_MUI_COMPAT_H

#include <libraries/mui.h>
#include <utility/hooks.h>

/* Superclass name for MUI_CreateCustomClass(): a ClassID (CONST_STRPTR) on
   AROS, a char * on MorphOS. */
#ifdef __MORPHOS__
#define AOS_SUPERCLASS(name) ((char *)(name))
#else
#define AOS_SUPERCLASS(name) ((ClassID)(name))
#endif

/* A function in h_Entry or h_SubEntry of a hook: through APTR, since its
   prototype is not that of HOOKFUNC. */
#define AOS_HOOKFUNC(func) ((HOOKFUNC)(APTR)(func))

/* Makes a hook call func(hook, object, message). AmigaOS 4 calls h_Entry
   that way itself; elsewhere HookEntry() of amiga.lib takes the arguments
   from the 68k registers and calls h_SubEntry. */
#ifdef __amigaos4__
#define AOS_SET_HOOK(hook, func) ((void)((hook)->h_Entry = AOS_HOOKFUNC(func)))
#else
#define AOS_SET_HOOK(hook, func) \
    ((void)((hook)->h_Entry = AOS_HOOKFUNC(HookEntry), (hook)->h_SubEntry = AOS_HOOKFUNC(func)))
#endif

#ifndef MAKE_ID
#define MAKE_ID(a, b, c, d) ((ULONG)(a) << 24 | (ULONG)(b) << 16 | (ULONG)(c) << 8 | (ULONG)(d))
#endif

#endif /* AOS_PHONE_MUI_COMPAT_H */
