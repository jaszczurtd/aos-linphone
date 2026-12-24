# AOS_AMIGA_DEFINITIONS: compile definitions for code that calls system
# libraries. On AmigaOS 4 the calls go through interfaces (IExec->Wait());
# with __USE_INLINE__ the SDK headers also take the classic names (Wait()),
# which the sources use on every system. Two of those have a new name in
# dos.library. The SDK marks many classic calls that still work, such as
# CreateMsgPort(), with DEPRECATED, which it lets the program define. Its
# <exec/types.h> has no IPTR and SIPTR, the integers of pointer size.
if(CMAKE_SYSTEM_NAME STREQUAL "AmigaOS4")
    set(AOS_AMIGA_DEFINITIONS __USE_INLINE__ DEPRECATED= IPTR=ULONG SIPTR=LONG
        CurrentDir=SetCurrentDir GetProgramName=GetCliProgramName)
else()
    set(AOS_AMIGA_DEFINITIONS)
endif()
