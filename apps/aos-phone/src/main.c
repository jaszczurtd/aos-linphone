/*
 * aos-phone - a SIP phone for AROS with a Zune interface, built on
 * liblinphone.
 *
 * usage: aos-phone [DATA=<directory>] [PORT=<number>] [RECORD=<directory>]
 *                  [CAMERA=<name>] [VERBOSE]
 *                  [TESTVIDEO=<file>] [TESTVIDEOSIZE=<w>x<h>] [TESTVIDEOFPS=<n>]
 *                  [TESTSOUND=<file>] [TESTSOUNDRATE=<n>] [MICUNIT=<n>]
 *                  [STUN=<server>]
 *
 *   DATA  where the linphone core keeps its configuration, including the
 *         account and the settings; default PROGDIR:aos-phone-data. It must
 *         be a directory, not the root of a volume.
 *
 * PORT, CAMERA, MICUNIT, STUN and TESTSOUND fix the settings of the same
 * meaning for this start only: the settings window shows them greyed out,
 * and the saved settings stay as they were.
 *
 *   PORT  UDP port for SIP; by default the setting, a random free port
 *         unless set. A fixed port helps when others call this computer by
 *         its IP address.
 *   RECORD  records every call to a WAV file in this directory, both sides
 *         mixed; default no recording.
 *   CAMERA  sends video from the camera whose id contains this name, e.g.
 *         Mire (a moving test picture) or StaticImage; by default the
 *         camera of the settings.
 *   VERBOSE  prints all liblinphone messages, not only warnings and errors.
 *   TESTVIDEO  adds the camera "File: <file name>", which plays a file of
 *         raw RGB24 pictures in a loop, of TESTVIDEOSIZE pixels (default
 *         320x240) at TESTVIDEOFPS pictures per second (default 15). Calls
 *         send video from it unless CAMERA names another camera.
 *   TESTSOUND  makes every AHI unit capture a file of raw 16-bit mono
 *         samples in the byte order of the processor, played in a loop at
 *         TESTSOUNDRATE samples per second (default 16000), so calls send
 *         it as the sound of the microphone, without echo cancellation.
 *   MICUNIT  the AHI unit (0-3) calls record the microphone from, with
 *         the input chosen in the AHI preferences for that unit; by default
 *         the microphone of the settings, unit 0 unless set.
 *   STUN  STUN server (e.g. stun.linphone.org) for ICE, which finds a way
 *         for the media through NAT; by default the setting, no ICE unless
 *         set.
 *
 * Started from its icon, the program takes the same settings from the tool
 * types of the same names. Its output then goes nowhere, unless the tool
 * type DEBUG asks for a console window.
 *
 * The SIP parsers read their grammars from PROGDIR:share/belr/grammars,
 * the ring tones come from PROGDIR:share/sounds/linphone, and the picture of
 * the StaticImage camera from PROGDIR:share/images.
 * The program prints what happens to its standard output and offers the
 * ARexx port AOSPHONE.1; see README.md.
 *
 * Exit code: 0, or 20 when the program cannot start (no network, no
 * interface).
 */
#include "core.h"
#include "gui.h"
#include "localization.h"
#include "text.h"

#include "aos/net.h"
#include "ahi/ahi_source.h"
#include "files/file_source.h"

#ifdef __AROS__
#include <aros/startup.h>
#elif defined(__amigaos4__)
/* The Workbench start-up message, which newlib passes as argv; main() sets
   it. */
static struct WBStartup *WBenchMsg;
#else
/* The Workbench start-up message, which the AROS startup code names
   WBenchMsg and libnix _WBenchMsg. */
extern struct WBStartup *_WBenchMsg;
#define WBenchMsg _WBenchMsg
#endif
#include <dos/dos.h>
#include <exec/types.h>
#include <workbench/startup.h>
#include <intuition/intuition.h>
#include <workbench/workbench.h>
#include <proto/dos.h>
#include <proto/icon.h>
#include <proto/intuition.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define DEFAULT_DATA_DIR "PROGDIR:aos-phone-data"
#define RESOURCES_DIR    "PROGDIR:share"

#define DEFAULT_TEST_WIDTH  320
#define DEFAULT_TEST_HEIGHT 240
#define DEFAULT_TEST_FPS    15
#define DEFAULT_TEST_RATE   16000

/* The interface task: Zune and the C library need more than the default
   stack of a Shell command. AmigaOS 4 takes the size from a cookie. */
#ifdef __amigaos4__
static const char stack_cookie[] __attribute__((used)) = "$STACK:262144";
#else
ULONG __stack = 256 * 1024;
#endif

/* The console window the C library opens, on the first output, for a
   program started from Workbench. It stays open after the program ends, so
   the debug output can be read. The startup code of newlib (AmigaOS 4)
   reads a pointer, that of the others the characters. */
#define STDIO_WINDOW "CON:0/30/640/240/aos-phone debug output/AUTO/CLOSE/WAIT"
#ifdef __amigaos4__
const char *__stdiowin = STDIO_WINDOW;
#else
char const __stdiowin[] = STDIO_WINDOW;
#endif

struct settings {
    char data_dir[256];
    char record_dir[256]; /* "": calls are not recorded */
    char camera[256];     /* "": the camera the core chose */
    int sip_port;
    int sip_port_override;
    int verbose;
    int debug;
    /* One byte more than a source takes, so that a path too long is
       reported as such instead of being cut. */
    char test_video[AOS_FILE_PATH_MAX + 1]; /* "": no file camera */
    char test_video_size[32];               /* "": the default size */
    int test_video_fps;
    char test_sound[AOS_FILE_PATH_MAX + 1]; /* "": the AHI cards record their units */
    int test_sound_rate;
    int mic_unit; /* -1: the microphone of the settings */
    int mic_unit_override;
    char stun[256]; /* "": no ICE */
};

/* The sources of the test files and of the AHI cards; the core thread uses
   them until it ends. */
static struct aos_file_video test_video;
static struct aos_file_audio test_sound;
static struct aos_ahi_source microphones[AOS_AHI_UNITS];
static const struct aos_audio_source *capture[AOS_AHI_UNITS];

/* Copies a setting, cut to the size of dst. */
static void copy_setting(char *dst, size_t size, const char *value) {
    size_t len = strlen(value) < size - 1 ? strlen(value) : size - 1;
    memcpy(dst, value, len);
    dst[len] = '\0';
}

static int read_arguments(struct settings *settings) {
    SIPTR args[12] = {0};
    struct RDArgs *rdargs = ReadArgs((CONST_STRPTR) "DATA/K,PORT/K/N,RECORD/K,CAMERA/K,VERBOSE/S,"
                                                    "TESTVIDEO/K,TESTVIDEOSIZE/K,TESTVIDEOFPS/K/N,"
                                                    "TESTSOUND/K,TESTSOUNDRATE/K/N,MICUNIT/K/N,STUN/K",
                                     args, NULL);
    if (rdargs == NULL) {
        PrintFault(IoErr(), (CONST_STRPTR) "aos-phone");
        return -1;
    }
    if (args[0] != 0) {
        snprintf(settings->data_dir, sizeof(settings->data_dir), "%s", (const char *)args[0]);
    }
    if (args[1] != 0) {
        settings->sip_port = (int)*(LONG *)args[1];
        settings->sip_port_override = 1;
    }
    if (args[2] != 0) {
        snprintf(settings->record_dir, sizeof(settings->record_dir), "%s", (const char *)args[2]);
    }
    if (args[3] != 0) {
        snprintf(settings->camera, sizeof(settings->camera), "%s", (const char *)args[3]);
    }
    settings->verbose = args[4] != 0;
    if (args[5] != 0) {
        copy_setting(settings->test_video, sizeof(settings->test_video), (const char *)args[5]);
    }
    if (args[6] != 0) {
        copy_setting(settings->test_video_size, sizeof(settings->test_video_size), (const char *)args[6]);
    }
    if (args[7] != 0) {
        settings->test_video_fps = (int)*(LONG *)args[7];
    }
    if (args[8] != 0) {
        copy_setting(settings->test_sound, sizeof(settings->test_sound), (const char *)args[8]);
    }
    if (args[9] != 0) {
        settings->test_sound_rate = (int)*(LONG *)args[9];
    }
    if (args[10] != 0) {
        settings->mic_unit = (int)*(LONG *)args[10];
        settings->mic_unit_override = 1;
    }
    if (args[11] != 0) {
        copy_setting(settings->stun, sizeof(settings->stun), (const char *)args[11]);
    }
    FreeArgs(rdargs);
    return 0;
}

/* Reports a failure to start: on the standard error, and in a requester
   when started from Workbench, whose output is usually hidden. */
static int fail(const char *message) {
    fprintf(stderr, "aos-phone: %s\n", message);
    if (WBenchMsg != NULL) {
        /* Through APTR: the AROS headers take CONST_STRPTR and RAWARG, the
           MorphOS ones UBYTE * and APTR. */
        struct EasyStruct request = {.es_StructSize = sizeof(struct EasyStruct),
                                     .es_Title = (APTR) "aos-phone",
                                     .es_TextFormat = (APTR) "%s",
                                     .es_GadgetFormat = (APTR)aos_label(MSG_OK)};
        IPTR args[1] = {(IPTR)message};
        EasyRequestArgs(NULL, &request, NULL, (APTR)args);
    }
    return 20;
}

/* The value of the tool type name: "" for a bare NAME, the text after '='
   for NAME=value, NULL when the icon has no such tool type. It compares the
   whole name, unlike FindToolType() of AROS, which also takes a tool type
   that only starts with the name: TESTVIDEO would find TESTVIDEOSIZE=... */
static const char *tool_type(const STRPTR *types, const char *name) {
    size_t len = strlen(name);
    for (; types != NULL && *types != NULL; ++types) {
        const char *type = (const char *)*types;
        if (strncasecmp(type, name, len) == 0 && (type[len] == '=' || type[len] == '\0')) {
            return type[len] == '=' ? type + len + 1 : type + len;
        }
    }
    return NULL;
}

/* Copies the text value of a tool type; an empty one is ignored. */
static void path_tool_type(const STRPTR *types, const char *name, char *dst, size_t size) {
    const char *value = tool_type(types, name);
    if (value != NULL && value[0] != '\0') {
        copy_setting(dst, size, value);
    }
}

/* Loads the program's icon from its own directory, including Shell starts
   from another directory. */
static struct DiskObject *load_program_icon(void) {
    char program_name[256];
    STRPTR name;
    BPTR directory;
    if (WBenchMsg != NULL) {
        const struct WBArg *arg = &WBenchMsg->sm_ArgList[0];
        name = (STRPTR)arg->wa_Name;
        directory = arg->wa_Lock;
    } else {
        if (!GetProgramName((STRPTR)program_name, sizeof(program_name))) {
            return NULL;
        }
        name = (STRPTR)FilePart((CONST_STRPTR)program_name);
        directory = GetProgramDir();
    }
    BPTR old_dir = CurrentDir(directory);
    struct DiskObject *icon = GetDiskObject(name);
    CurrentDir(old_dir);
    return icon;
}

/* Takes the settings and DEBUG from the Workbench icon. */
static void read_tool_types(struct settings *settings, const struct DiskObject *icon) {
    if (icon == NULL) {
        return;
    }
    const STRPTR *types = (const STRPTR *)icon->do_ToolTypes;
    const char *value;
    path_tool_type(types, "DATA", settings->data_dir, sizeof(settings->data_dir));
    if ((value = tool_type(types, "PORT")) != NULL) {
        char *end;
        errno = 0;
        long port = strtol(value, &end, 10);
        settings->sip_port = errno == 0 && end != value && *end == '\0' && port >= 0 && port <= 65535 ? (int)port : -1;
        settings->sip_port_override = 1;
    }
    path_tool_type(types, "RECORD", settings->record_dir, sizeof(settings->record_dir));
    path_tool_type(types, "CAMERA", settings->camera, sizeof(settings->camera));
    settings->verbose = tool_type(types, "VERBOSE") != NULL;
    settings->debug = tool_type(types, "DEBUG") != NULL;
    path_tool_type(types, "TESTVIDEO", settings->test_video, sizeof(settings->test_video));
    path_tool_type(types, "TESTVIDEOSIZE", settings->test_video_size, sizeof(settings->test_video_size));
    if ((value = tool_type(types, "TESTVIDEOFPS")) != NULL) {
        settings->test_video_fps = atoi(value);
    }
    path_tool_type(types, "TESTSOUND", settings->test_sound, sizeof(settings->test_sound));
    if ((value = tool_type(types, "TESTSOUNDRATE")) != NULL) {
        settings->test_sound_rate = atoi(value);
    }
    if ((value = tool_type(types, "MICUNIT")) != NULL) {
        char *end;
        errno = 0;
        long unit = strtol(value, &end, 10);
        settings->mic_unit = errno == 0 && end != value && *end == '\0' && unit >= 0 && unit < AOS_AHI_UNITS ? (int)unit : -1;
        settings->mic_unit_override = 1;
    }
    path_tool_type(types, "STUN", settings->stun, sizeof(settings->stun));
}

/* Sets up the sources of TESTVIDEO and TESTSOUND. Returns NULL, or what is
   wrong, in message. */
static const char *setup_test_files(struct settings *settings, char *message, size_t size) {
    if (settings->sip_port_override && (settings->sip_port < 0 || settings->sip_port > 65535)) {
        return aos_label(MSG_PORT_ARGUMENT_INVALID);
    }
    if (settings->test_video[0] != '\0') {
        int width = DEFAULT_TEST_WIDTH, height = DEFAULT_TEST_HEIGHT;
        char rest;
        if (settings->test_video_size[0] != '\0' &&
            sscanf(settings->test_video_size, "%dx%d%c", &width, &height, &rest) != 2) {
            return aos_label(MSG_VIDEO_SIZE_INVALID);
        }
        const char *error = aos_file_video_init(&test_video, settings->test_video, width, height,
                                                (float)settings->test_video_fps);
        if (error != NULL) {
            snprintf(message, size, "TESTVIDEO %s: %s", settings->test_video, error);
            return message;
        }
        if (settings->camera[0] == '\0') {
            snprintf(settings->camera, sizeof(settings->camera), "%s: %s", test_video.source.driver,
                     test_video.source.name);
        }
    }
    if (settings->test_sound[0] != '\0') {
        const char *error = aos_file_audio_init(&test_sound, settings->test_sound, settings->test_sound_rate, 1);
        if (error != NULL) {
            snprintf(message, size, "TESTSOUND %s: %s", settings->test_sound, error);
            return message;
        }
        /* Every card records the file, whichever the settings choose. */
        for (int unit = 0; unit < AOS_AHI_UNITS; ++unit) {
            capture[unit] = &test_sound.source;
        }
        return NULL;
    }
    if (settings->mic_unit_override && (settings->mic_unit < 0 || settings->mic_unit >= AOS_AHI_UNITS)) {
        return aos_label(MSG_MICUNIT_INVALID);
    }
    for (int unit = 0; unit < AOS_AHI_UNITS; ++unit) {
        aos_ahi_source_init(&microphones[unit], (unsigned long)unit);
        capture[unit] = &microphones[unit].source;
    }
    return NULL;
}

static int run_phone(int argc, struct DiskObject *icon, int text_status) {
    struct settings settings = {
        .data_dir = DEFAULT_DATA_DIR,
        .test_video_fps = DEFAULT_TEST_FPS,
        .test_sound_rate = DEFAULT_TEST_RATE,
        .mic_unit = -1,
    };
    if (argc > 0) {
        if (read_arguments(&settings) != 0) {
            return 20;
        }
    } else {
        read_tool_types(&settings, icon);
        if (!settings.debug) {
            /* Nothing reaches the console, so it never opens. */
            freopen("NIL:", "w", stdout);
            freopen("NIL:", "w", stderr);
        }
    }

    char message[2 * AOS_FILE_PATH_MAX + 128];
    const char *test_error = setup_test_files(&settings, message, sizeof(message));
    if (test_error != NULL) {
        return fail(test_error);
    }
    if (aos_net_status() != 0) {
        return fail(aos_label(MSG_NO_NETWORK));
    }
    if (text_status != 0) {
        fprintf(stderr, "aos-phone: no converter for the system code page; using ASCII and Unicode spellings in chat\n");
    }
    if (aos_gui_create(settings.data_dir, icon) != 0) {
        return fail(aos_label(MSG_NO_INTERFACE));
    }
    struct aos_core_config config = {
        .data_dir = settings.data_dir,
        .resources_dir = RESOURCES_DIR,
        .sip_port = settings.sip_port,
        .sip_port_override = settings.sip_port_override,
        .record_dir = settings.record_dir,
        .video_surface = aos_gui_video_surface(),
        .camera = settings.camera,
        .extra_camera = settings.test_video[0] != '\0' ? &test_video.source : NULL,
        .capture = capture,
        .capture_unit = settings.test_sound[0] != '\0' ? -1 : settings.mic_unit,
        .capture_without_echo = settings.test_sound[0] != '\0',
        .stun_server = settings.stun,
        .verbose = settings.verbose,
        .notify = aos_gui_notify,
        .context = NULL,
    };
    if (aos_core_start(&config) != 0) {
        aos_gui_dispose();
        return fail(aos_label(MSG_NO_CORE_THREAD));
    }
    printf("aos-phone: running, data in %s\n", settings.data_dir);

    aos_gui_run();

    printf("aos-phone: stopping\n");
    aos_core_stop();
    aos_gui_dispose();
    return 0;
}

int main(int argc, char **argv) {
#ifdef __amigaos4__
    if (argc == 0) {
        WBenchMsg = (struct WBStartup *)argv;
    }
#else
    (void)argv;
#endif
    struct DiskObject *icon = load_program_icon();
    int text_status = aos_text_init();
    aos_localization_open();
    int result = run_phone(argc, icon, text_status);
    aos_localization_close();
    aos_text_cleanup();
    if (icon != NULL) {
        FreeDiskObject(icon);
    }
    return result;
}
