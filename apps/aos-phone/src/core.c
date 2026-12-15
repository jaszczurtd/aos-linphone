/*
 * The linphone core thread. This is the only file of aos-phone that uses
 * liblinphone; every function that calls it starts with CORE_THREAD_ONLY(),
 * which stops the program when it runs in any other thread.
 */
#include "core.h"
#include "queue.h"

#include "ahi/ahi_sound.h"
#include "ahi/ahi_units.h"
#include "video/camera.h"
#include "video/mire_camera.h"
#include "video/video_display.h"
#include "vhi/vhi_camera.h"

#include "aos/net.h"

#include <bctoolbox/port.h>
#include <bctoolbox/vconnect.h>
#include <belle-sip/sipstack.h>
#include <linphone/api/c-buffer.h>
#include <linphone/core.h>
#include <linphone/factory.h>

#include <arpa/inet.h>
#include <limits.h>
#include <math.h>
#include <netdb.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define CORE_STACK_SIZE       (1024 * 1024)
#define CORE_TICK_US          20000
#define LEVELS_INTERVAL_MS    250
#define EVENT_WAIT_MS         2000 /* longest wait for room in a full event queue */
#define SHUTDOWN_MS           2000 /* time given to calls to end before the core stops */
#define EVENT_CAPACITY        64
#define COMMAND_CAPACITY      16
#define MAX_MESSAGES          16 /* sent messages waiting for their final state */
#define MAX_GIFS              8  /* recent GIF offers and their compressed data */
#define GIF_DOWNLOAD_MS       30000
#define PASSWORD_MAX          128
#define PATH_MAX_LEN          256
#define MAX_LEAVING           4   /* removed accounts still unregistering */
#define DEFAULT_DOWNLOAD_KBIT 512 /* the other side then sends VP8 at VGA size or less */
#define MESSAGE_EXPIRES_PARAM "message-expires"
/* [app] aos_settings_version in linphonerc: 1 since the settings window. */
#define SETTINGS_VERSION 1

/* The SDK can construct its HTTP provider before it applies the SIP
   transport settings. Both supported socket stacks need native IPv4. */
belle_http_provider_t *__real_belle_sip_stack_create_http_provider_with_transports(belle_sip_stack_t *stack,
                                                                                   const char *bind_ip,
                                                                                   uint8_t transports);

belle_http_provider_t *__wrap_belle_sip_stack_create_http_provider_with_transports(belle_sip_stack_t *stack,
                                                                                   const char *bind_ip,
                                                                                   uint8_t transports) {
    return __real_belle_sip_stack_create_http_provider_with_transports(stack,
                                                                       strchr(bind_ip, ':') != NULL ? "0.0.0.0" : bind_ip,
                                                                       transports);
}

enum command_type {
    CORE_CMD_REGISTER,
    CORE_CMD_UNREGISTER,
    CORE_CMD_REMOVE_ACCOUNT,
    CORE_CMD_SET_DEFAULT,
    CORE_CMD_CALL,
    CORE_CMD_ANSWER,
    CORE_CMD_HANGUP,
    CORE_CMD_PLAY,
    CORE_CMD_SNAPSHOT,
    CORE_CMD_VIDEO,
    CORE_CMD_MESSAGE,
    CORE_CMD_OPEN_GIF,
    CORE_CMD_SETTINGS,
    CORE_CMD_STOP
};

struct command {
    enum command_type type;
    int id;
    int flag; /* CORE_CMD_VIDEO: on or off */
    union {
        struct {
            char address[AOS_CORE_ADDR_MAX]; /* identity, callee or message peer */
            char server[AOS_CORE_ADDR_MAX];
            char password[PASSWORD_MAX];
            char text[AOS_CORE_TEXT_MAX]; /* message, file to play or snapshot file */
        };
        struct {
            unsigned fields;
            struct aos_core_settings values;
        } settings;
    };
};

struct call_slot {
    int id; /* 0: free */
    int state;
    LinphoneCall *call;
    int video;       /* video ran when the streams last started; 0 when not connected */
    int runs;        /* times the call entered StreamsRunning */
    int player_runs; /* runs when the call player was first taken; 0: never */
};

struct message_slot {
    int id; /* 0: free */
    LinphoneChatMessage *message;
    char peer[AOS_CORE_ADDR_MAX];
};

struct gif_slot {
    int id;
    char peer[AOS_CORE_ADDR_MAX];
    char name[AOS_CORE_NAME_MAX];
    LinphoneChatMessage *message;
    LinphoneContent *content;
    unsigned char *data;
    size_t size;
};

static struct {
    /* Shared by both threads. */
    struct aos_queue commands;
    struct aos_queue events;
    struct command command_storage[COMMAND_CAPACITY];
    struct aos_core_event event_storage[EVENT_CAPACITY];
    pthread_mutex_t lock; /* guards finished */
    int finished;         /* the core thread has left its loop */
    /* The settings for the interface, under settings_lock. */
    pthread_mutex_t settings_lock;
    int settings_valid;                /* settings and devices are filled */
    struct aos_core_settings settings; /* as of the last AOS_EVENT_SETTINGS */
    struct aos_core_devices devices;

    /* Interface side. */
    pthread_t thread;
    int started;
    int next_message_id;
    int next_settings_id;

    /* Set once before the thread starts. */
    struct aos_core_config config;
    char data_dir[PATH_MAX_LEN];
    char resources_dir[PATH_MAX_LEN];
    char record_dir[PATH_MAX_LEN];
    char camera[AOS_CORE_ADDR_MAX];

    /* Core thread only. */
    pthread_t self;
    LinphoneFactory *factory;
    LinphoneCore *core;
    struct call_slot calls[AOS_CORE_MAX_CALLS];
    struct message_slot messages[MAX_MESSAGES];
    struct gif_slot gifs[MAX_GIFS];
    int next_gif_id;
    unsigned next_gif_slot;
    struct {
        struct gif_slot *slot;
        LinphoneChatMessageCbs *callbacks;
        size_t capacity;
        struct timespec started;
        int result; /* 0 pending, 1 done, -1 failed */
    } gif_download;
    /* Removed accounts whose password stays until their unregistration has
       ended, since unregistering needs it; user@domain, "" when free. */
    char leaving[MAX_LEAVING][AOS_CORE_ADDR_MAX];
    int next_call_id;
    int recordings;  /* recording files named so far */
    int vhi_cameras; /* cameras of uvc.class found at start */
    unsigned lost;
    int stop;
    int devices_registered;        /* aos_ms_factory_init() ran for this core */
    unsigned locked;               /* enum aos_setting_lock */
    int saved_initiate;            /* linphonerc had [video] automatically_initiate at start */
    struct aos_core_settings work; /* settings being read or applied */
    struct aos_core_devices work_devices;
    char next_camera[AOS_CORE_ADDR_MAX]; /* saved choice waiting for an idle core */
    /* What linphonerc held for the locked settings, put back before the
       core stops; NULL when it held nothing. */
    char *saved_capture;
    char *saved_camera;
    char *saved_port;
    /* The core's NAT policy before STUN locked it: its server, which may be
       set while STUN is off, and whether it used STUN and ICE. */
    char saved_stun[AOS_CORE_ADDR_MAX];
    int saved_stun_on;
    int saved_ice_on;
} g;

static void core_thread_only(const char *where) {
    if (!pthread_equal(pthread_self(), g.self)) {
        fprintf(stderr, "aos-phone: %s() called outside the core thread\n", where);
        abort();
    }
}

#define CORE_THREAD_ONLY() core_thread_only(__func__)

static void copy_text(char *dst, size_t size, const char *src) {
    snprintf(dst, size, "%s", src != NULL ? src : "");
}

/* Copies UTF-8 text, cut at a character boundary when it does not fit. */
static void copy_utf8(char *dst, size_t size, const char *src) {
    size_t len = src != NULL ? strlen(src) : 0;
    if (len >= size) {
        len = size - 1;
        while (len > 0 && ((unsigned char)src[len] & 0xc0) == 0x80) {
            --len;
        }
    }
    if (len > 0) {
        memcpy(dst, src, len);
    }
    dst[len] = '\0';
}

static long elapsed_ms(const struct timespec *since) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (long)(now.tv_sec - since->tv_sec) * 1000 + (now.tv_nsec - since->tv_nsec) / 1000000;
}

/* ---- events ---- */

static void event_init(struct aos_core_event *event, enum aos_event_type type) {
    memset(event, 0, sizeof(*event));
    event->type = type;
}

static void copy_address(char *dst, size_t size, const LinphoneAddress *address) {
    CORE_THREAD_ONLY();
    if (address == NULL) {
        dst[0] = '\0';
        return;
    }
    char *text = linphone_address_as_string_uri_only(address);
    copy_text(dst, size, text);
    bctbx_free(text);
}

static int try_push(const struct aos_core_event *event, int wait) {
    int waited = 0;
    while (aos_queue_push(&g.events, event) != 0) {
        if (!wait || waited >= EVENT_WAIT_MS) {
            return -1;
        }
        g.config.notify(g.config.context);
        usleep(10000);
        waited += 10;
    }
    return 0;
}

/* Queues an event for the interface. A full queue gets EVENT_WAIT_MS to
   drain; after that, events are counted as lost, without waiting, until
   an AOS_EVENT_LOST fits in again. */
static int publish_lost_events(void) {
    CORE_THREAD_ONLY();
    if (g.lost == 0) {
        return 0;
    }
    struct aos_core_event lost;
    event_init(&lost, AOS_EVENT_LOST);
    lost.id = (int)g.lost;
    if (try_push(&lost, 0) != 0) {
        return 0;
    }
    g.lost = 0;
    return 1;
}

static int push_event(const struct aos_core_event *event) {
    CORE_THREAD_ONLY();
    publish_lost_events();
    int queued = g.lost == 0 && try_push(event, 1) == 0;
    if (!queued) {
        ++g.lost;
    }
    g.config.notify(g.config.context);
    return queued;
}

static void push_error(const char *what) {
    struct aos_core_event event;
    event_init(&event, AOS_EVENT_ERROR);
    copy_text(event.text, sizeof(event.text), what);
    push_event(&event);
}

/* An error of a request about an account, with the identity as requested. */
static void push_account_error(const char *identity, const char *what) {
    struct aos_core_event event;
    event_init(&event, AOS_EVENT_ERROR);
    copy_text(event.peer, sizeof(event.peer), identity);
    copy_text(event.text, sizeof(event.text), what);
    push_event(&event);
}

/* ---- calls ---- */

static struct call_slot *find_call(LinphoneCall *call) {
    for (int i = 0; i < AOS_CORE_MAX_CALLS; ++i) {
        if (g.calls[i].id != 0 && g.calls[i].call == call) {
            return &g.calls[i];
        }
    }
    return NULL;
}

static struct call_slot *find_call_id(int id) {
    for (int i = 0; i < AOS_CORE_MAX_CALLS; ++i) {
        if (g.calls[i].id != 0 && g.calls[i].id == id) {
            return &g.calls[i];
        }
    }
    return NULL;
}

static struct call_slot *add_call(LinphoneCall *call) {
    CORE_THREAD_ONLY();
    for (int i = 0; i < AOS_CORE_MAX_CALLS; ++i) {
        if (g.calls[i].id == 0) {
            g.calls[i].id = ++g.next_call_id;
            g.calls[i].state = -1;
            g.calls[i].call = linphone_call_ref(call);
            return &g.calls[i];
        }
    }
    return NULL;
}

static void free_call(struct call_slot *slot) {
    CORE_THREAD_ONLY();
    linphone_call_unref(slot->call);
    memset(slot, 0, sizeof(*slot));
}

/* Returns the reported state, or -1 for states the interface does not see. */
static int map_call_state(LinphoneCallState state) {
    switch (state) {
    case LinphoneCallStateIncomingReceived:
    case LinphoneCallStatePushIncomingReceived:
    case LinphoneCallStateIncomingEarlyMedia:
        return AOS_CALL_INCOMING;
    case LinphoneCallStateOutgoingInit:
    case LinphoneCallStateOutgoingProgress:
        return AOS_CALL_OUTGOING;
    case LinphoneCallStateOutgoingRinging:
    case LinphoneCallStateOutgoingEarlyMedia:
        return AOS_CALL_RINGING;
    case LinphoneCallStateConnected:
    case LinphoneCallStateStreamsRunning:
    case LinphoneCallStateUpdating:
    case LinphoneCallStateUpdatedByRemote:
    case LinphoneCallStateResuming:
        return AOS_CALL_CONNECTED;
    case LinphoneCallStatePausing:
    case LinphoneCallStatePaused:
    case LinphoneCallStatePausedByRemote:
        return AOS_CALL_PAUSED;
    case LinphoneCallStateEnd:
        return AOS_CALL_ENDED;
    case LinphoneCallStateError:
        return AOS_CALL_FAILED;
    default:
        return -1;
    }
}

/* Writes dir and name joined as an AmigaDOS path: no '/' after a volume
   or assign name ("RAM:"), whose parent "RAM:/" does not exist. */
static void join_path(char *dst, size_t size, const char *dir, const char *name) {
    copy_text(dst, size, dir);
    size_t n = strlen(dst);
    if (n > 0 && dst[n - 1] != ':' && dst[n - 1] != '/' && n + 1 < size) {
        dst[n++] = '/';
        dst[n] = '\0';
    }
    copy_text(dst + n, size - n, name);
}

/* Parameters to start or answer a call, including any limit on audio
   direction and the path of a new recording. */
static LinphoneCallParams *create_params(LinphoneCall *call, LinphoneMediaDirection audio_direction) {
    CORE_THREAD_ONLY();
    LinphoneCallParams *params = linphone_core_create_call_params(g.core, call);
    if (params == NULL) {
        return NULL;
    }
    if (audio_direction == LinphoneMediaDirectionRecvOnly) {
        LinphoneMediaDirection current = linphone_call_params_get_audio_direction(params);
        linphone_call_params_set_audio_direction(params, current & LinphoneMediaDirectionRecvOnly);
    }
    if (g.record_dir[0] != '\0') {
        time_t now = time(NULL);
        struct tm local;
        char stamp[16], name[48], path[PATH_MAX_LEN + 48];
        localtime_r(&now, &local);
        strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &local);
        snprintf(name, sizeof(name), "call-%s-%d.wav", stamp, ++g.recordings);
        join_path(path, sizeof(path), g.record_dir, name);
        linphone_call_params_set_record_file(params, path);
    }
    return params;
}

/* Starts recording a call that has just connected, when its parameters
   name a file. liblinphone resumes the recording by itself after a restart
   of the sound stream and stops it when the call ends. */
static void start_recording(struct call_slot *slot) {
    CORE_THREAD_ONLY();
    /* Copy the name first: the string belongs to the call parameters, which
       starting the recording may replace. */
    struct aos_core_event event;
    event_init(&event, AOS_EVENT_RECORDING);
    event.id = slot->id;
    copy_text(event.text, sizeof(event.text),
              linphone_call_params_get_record_file(linphone_call_get_params(slot->call)));
    if (event.text[0] == '\0') {
        return;
    }
    linphone_call_start_recording(slot->call);
    /* The recorder creates the file when it starts. */
    if (access(event.text, F_OK) != 0) {
        push_error("the call could not be recorded");
        return;
    }
    push_event(&event);
}

static void on_call_state(LinphoneCore *core, LinphoneCall *call, LinphoneCallState state, const char *message) {
    (void)core;
    CORE_THREAD_ONLY();
    struct call_slot *slot = find_call(call);
    if (slot == NULL) {
        /* A call joins the table in its first state; the later states of a
           refused call are ignored. */
        if (state != LinphoneCallStateIncomingReceived && state != LinphoneCallStatePushIncomingReceived &&
            state != LinphoneCallStateOutgoingInit) {
            return;
        }
        slot = add_call(call);
        if (slot == NULL) {
            push_error("too many calls; the new one is refused");
            if (state != LinphoneCallStateOutgoingInit) {
                linphone_call_decline(call, LinphoneReasonBusy);
            } else {
                linphone_call_terminate(call);
            }
            return;
        }
    }

    int reported = map_call_state(state);
    /* Video can come and go each time the streams start again, and runs
       only while the call is connected. */
    int video = slot->video;
    if (state == LinphoneCallStateStreamsRunning) {
        video = linphone_call_params_video_enabled(linphone_call_get_current_params(call)) != 0;
    } else if (reported != AOS_CALL_CONNECTED) {
        video = 0;
    }
    if (reported >= 0 && (reported != slot->state || video != slot->video)) {
        /* End and Error are final for the interface; Released follows. */
        slot->state = reported;
        slot->video = video;
        struct aos_core_event event;
        event_init(&event, AOS_EVENT_CALL);
        event.id = slot->id;
        event.state = reported;
        event.video = video;
        copy_address(event.peer, sizeof(event.peer), linphone_call_get_remote_address(call));
        copy_text(event.text, sizeof(event.text), message);
        push_event(&event);
    }
    if (state == LinphoneCallStateStreamsRunning && ++slot->runs == 1) {
        start_recording(slot);
    }
    if (state == LinphoneCallStateReleased) {
        free_call(slot);
    }
}

static void report_levels(void) {
    CORE_THREAD_ONLY();
    for (int i = 0; i < AOS_CORE_MAX_CALLS; ++i) {
        struct call_slot *slot = &g.calls[i];
        if (slot->id != 0 && slot->state == AOS_CALL_CONNECTED) {
            struct aos_core_event event;
            event_init(&event, AOS_EVENT_LEVELS);
            event.id = slot->id;
            event.play_db = linphone_call_get_play_volume(slot->call);
            event.record_db = linphone_call_get_record_volume(slot->call);
            push_event(&event);
        }
    }
}

/* ---- account ---- */

static int map_reg_state(LinphoneRegistrationState state) {
    switch (state) {
    case LinphoneRegistrationProgress: return AOS_REG_PROGRESS;
    case LinphoneRegistrationOk: return AOS_REG_OK;
    case LinphoneRegistrationRefreshing: return AOS_REG_REFRESHING;
    case LinphoneRegistrationCleared: return AOS_REG_CLEARED;
    case LinphoneRegistrationFailed: return AOS_REG_FAILED;
    default: return AOS_REG_NONE;
    }
}

static void leaving_key(const LinphoneAddress *identity, char *key, size_t size) {
    snprintf(key, size, "%s@%s", linphone_address_get_username(identity) ? linphone_address_get_username(identity) : "",
             linphone_address_get_domain(identity) ? linphone_address_get_domain(identity) : "");
}

static void remove_password(const char *key) {
    CORE_THREAD_ONLY();
    char username[AOS_CORE_ADDR_MAX];
    copy_text(username, sizeof(username), key);
    char *at = strrchr(username, '@');
    if (at == NULL) {
        return;
    }
    *at = '\0';
    const LinphoneAuthInfo *auth = linphone_core_find_auth_info(g.core, NULL, username, at + 1);
    if (auth != NULL) {
        linphone_core_remove_auth_info(g.core, auth);
        linphone_config_sync(linphone_core_get_config(g.core));
    }
}

/* Drops the password of a removed account once its registration has
   ended; accounts still in the list keep theirs. */
static void forget_leaving(const LinphoneAddress *identity) {
    CORE_THREAD_ONLY();
    if (identity == NULL) {
        return;
    }
    char key[AOS_CORE_ADDR_MAX];
    leaving_key(identity, key, sizeof(key));
    for (int i = 0; i < MAX_LEAVING; ++i) {
        if (g.leaving[i][0] != '\0' && strcmp(g.leaving[i], key) == 0) {
            remove_password(key);
            g.leaving[i][0] = '\0';
        }
    }
}

static void on_account_state(LinphoneCore *core, LinphoneAccount *account, LinphoneRegistrationState state,
                             const char *message) {
    (void)core;
    CORE_THREAD_ONLY();
    struct aos_core_event event;
    event_init(&event, AOS_EVENT_ACCOUNT);
    event.state = map_reg_state(state);
    event.id = account == linphone_core_get_default_account(g.core);
    copy_address(event.peer, sizeof(event.peer),
                 linphone_account_params_get_identity_address(linphone_account_get_params(account)));
    copy_text(event.text, sizeof(event.text), message);
    push_event(&event);
    if (state != LinphoneRegistrationProgress && state != LinphoneRegistrationOk &&
        state != LinphoneRegistrationRefreshing) {
        forget_leaving(linphone_account_params_get_identity_address(linphone_account_get_params(account)));
    }
}

/* The account whose identity matches the address (user, domain, port), or
   NULL. */
static LinphoneAccount *find_account(const char *identity) {
    CORE_THREAD_ONLY();
    if (identity == NULL || identity[0] == '\0') {
        return linphone_core_get_default_account(g.core);
    }
    LinphoneAddress *wanted = linphone_factory_create_address(g.factory, identity);
    if (wanted == NULL) {
        return NULL;
    }
    LinphoneAccount *found = NULL;
    for (const bctbx_list_t *it = linphone_core_get_account_list(g.core); it != NULL && found == NULL;
         it = bctbx_list_next(it)) {
        LinphoneAccount *account = bctbx_list_get_data(it);
        const LinphoneAddress *address = linphone_account_params_get_identity_address(linphone_account_get_params(account));
        if (address != NULL && linphone_address_weak_equal(address, wanted)) {
            found = account;
        }
    }
    linphone_address_unref(wanted);
    return found;
}

/* Sends the whole list of accounts (AOS_EVENT_ACCOUNTS, then one
   AOS_EVENT_ACCOUNT_INFO each) and writes linphonerc, so that a change of
   the accounts survives whatever happens next. */
static void push_accounts(void) {
    CORE_THREAD_ONLY();
    const bctbx_list_t *list = linphone_core_get_account_list(g.core);
    LinphoneAccount *def = linphone_core_get_default_account(g.core);
    struct aos_core_event event;
    event_init(&event, AOS_EVENT_ACCOUNTS);
    event.id = (int)bctbx_list_size(list);
    push_event(&event);
    for (const bctbx_list_t *it = list; it != NULL; it = bctbx_list_next(it)) {
        LinphoneAccount *account = bctbx_list_get_data(it);
        const LinphoneAccountParams *params = linphone_account_get_params(account);
        event_init(&event, AOS_EVENT_ACCOUNT_INFO);
        event.id = account == def;
        event.state = map_reg_state(linphone_account_get_state(account));
        copy_address(event.peer, sizeof(event.peer), linphone_account_params_get_identity_address(params));
        copy_address(event.text, sizeof(event.text), linphone_account_params_get_server_address(params));
        push_event(&event);
    }
    linphone_config_sync(linphone_core_get_config(g.core));
}

/* Replaces the password saved for user@domain. */
static void set_password(const char *username, const char *domain, const char *password) {
    CORE_THREAD_ONLY();
    const LinphoneAuthInfo *old = linphone_core_find_auth_info(g.core, NULL, username, domain);
    if (old != NULL) {
        linphone_core_remove_auth_info(g.core, old);
    }
    LinphoneAuthInfo *auth =
        linphone_factory_create_auth_info_2(g.factory, username, NULL, password, NULL, NULL, domain, NULL);
    linphone_core_add_auth_info(g.core, auth);
    linphone_auth_info_unref(auth);
}

static int use_message_expiry(const LinphoneAddress *server) {
    CORE_THREAD_ONLY();
    const char *host = server != NULL ? linphone_address_get_domain(server) : NULL;
    return strcmp(AOS_MESSAGE_EXPIRES_SECONDS, "0") != 0 && host != NULL && strcasecmp(host, "sip.linphone.org") == 0;
}

static int has_message_expiry(const char *params) {
    const size_t key_len = sizeof(MESSAGE_EXPIRES_PARAM) - 1;
    while (*params != '\0') {
        params += strspn(params, "; \t");
        if (strcspn(params, "=; \t") == key_len && strncasecmp(params, MESSAGE_EXPIRES_PARAM, key_len) == 0) {
            return 1;
        }
        params += strcspn(params, ";");
    }
    return 0;
}

/* Keep message-expires first for Flexisip versions that only read the first
   Contact parameter. The dictionary API does not preserve parameter order. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
static int default_message_expiry(LinphoneAccountParams *params, const LinphoneAddress *server) {
    CORE_THREAD_ONLY();
    if (!use_message_expiry(server)) {
        return 0;
    }
    const char *contact = linphone_account_params_get_contact_parameters(params);
    if (contact != NULL && has_message_expiry(contact)) {
        return 0;
    }
    if (contact == NULL || *contact == '\0') {
        linphone_account_params_add_contact_parameter(params, MESSAGE_EXPIRES_PARAM, AOS_MESSAGE_EXPIRES_SECONDS);
        return 1;
    }
    char *value = bctbx_strdup_printf(MESSAGE_EXPIRES_PARAM "=" AOS_MESSAGE_EXPIRES_SECONDS ";%s", contact);
    if (value == NULL) {
        return 0;
    }
    linphone_account_params_set_contact_parameters(params, value);
    bctbx_free(value);
    return 1;
}
#pragma GCC diagnostic pop

/* Update saved accounts before the core sends their first REGISTER. */
static void setup_message_expiry(void) {
    CORE_THREAD_ONLY();
    for (const bctbx_list_t *it = linphone_core_get_account_list(g.core); it != NULL; it = bctbx_list_next(it)) {
        LinphoneAccount *account = bctbx_list_get_data(it);
        const LinphoneAccountParams *old = linphone_account_get_params(account);
        const LinphoneAddress *server = linphone_account_params_get_server_address(old);
        if (!use_message_expiry(server)) {
            continue;
        }
        LinphoneAccountParams *params = linphone_account_params_clone(old);
        if (default_message_expiry(params, server)) {
            linphone_account_set_params(account, params);
        }
        linphone_account_params_unref(params);
    }
}

static void do_register(const struct command *cmd) {
    CORE_THREAD_ONLY();
    LinphoneAddress *identity = linphone_factory_create_address(g.factory, cmd->address);
    if (identity == NULL || linphone_address_get_username(identity) == NULL) {
        push_account_error(cmd->address, "invalid identity");
        if (identity != NULL) {
            linphone_address_unref(identity);
        }
        return;
    }
    char server_text[AOS_CORE_ADDR_MAX + 8];
    if (cmd->server[0] != '\0') {
        copy_text(server_text, sizeof(server_text), cmd->server);
    } else {
        snprintf(server_text, sizeof(server_text), "sip:%s", linphone_address_get_domain(identity));
    }
    LinphoneAddress *server = linphone_factory_create_address(g.factory, server_text);
    if (server == NULL) {
        push_account_error(cmd->address, "invalid server address");
        linphone_address_unref(identity);
        return;
    }

    LinphoneAccount *account = find_account(cmd->address);
    if (account == NULL && cmd->password[0] == '\0') {
        push_account_error(cmd->address, "a new account needs a password");
    } else {
        if (cmd->password[0] != '\0') {
            set_password(linphone_address_get_username(identity), linphone_address_get_domain(identity),
                         cmd->password);
        }
        if (account != NULL) {
            const LinphoneAccountParams *old = linphone_account_get_params(account);
            const LinphoneAddress *old_server = linphone_account_params_get_server_address(old);
            /* A new server or a registration turned back on makes the core
               register by itself; otherwise the parameters stay the same
               and only a refresh sends a REGISTER, with a new password or
               again after a failure. */
            int refresh = linphone_account_params_register_enabled(old) && old_server != NULL &&
                          linphone_address_equal(old_server, server);
            LinphoneAccountParams *params = linphone_account_params_clone(old);
            linphone_account_params_set_server_address(params, server);
            linphone_account_params_enable_register(params, TRUE);
            default_message_expiry(params, server);
            linphone_account_set_params(account, params);
            linphone_account_params_unref(params);
            if (refresh) {
                linphone_account_refresh_register(account);
            }
        } else {
            LinphoneAccountParams *params = linphone_core_create_account_params(g.core);
            linphone_account_params_set_identity_address(params, identity);
            linphone_account_params_set_server_address(params, server);
            linphone_account_params_enable_register(params, TRUE);
            default_message_expiry(params, server);
            account = linphone_core_create_account(g.core, params);
            linphone_account_params_unref(params);
            linphone_core_add_account(g.core, account);
            linphone_account_unref(account);
        }
        linphone_core_set_default_account(g.core, account);
        push_accounts();
    }
    linphone_address_unref(identity);
    linphone_address_unref(server);
}

static void do_unregister(const struct command *cmd) {
    CORE_THREAD_ONLY();
    LinphoneAccount *account = find_account(cmd->address);
    if (account == NULL) {
        push_account_error(cmd->address, "no such account to unregister");
        return;
    }
    LinphoneAccountParams *params = linphone_account_params_clone(linphone_account_get_params(account));
    linphone_account_params_enable_register(params, FALSE);
    linphone_account_set_params(account, params);
    linphone_account_params_unref(params);
    push_accounts();
}

static void do_remove_account(const struct command *cmd) {
    CORE_THREAD_ONLY();
    LinphoneAccount *account = cmd->address[0] != '\0' ? find_account(cmd->address) : NULL;
    if (account == NULL) {
        push_account_error(cmd->address, "no such account to remove");
        return;
    }
    char key[AOS_CORE_ADDR_MAX];
    leaving_key(linphone_account_params_get_identity_address(linphone_account_get_params(account)), key, sizeof(key));
    int registered = linphone_account_get_state(account) == LinphoneRegistrationOk ||
                     linphone_account_get_state(account) == LinphoneRegistrationRefreshing ||
                     linphone_account_get_state(account) == LinphoneRegistrationProgress;
    /* The core unregisters a registered account before it lets it go, and
       needs the password for that: it goes when the registration ends
       (on_account_state()), or when the core stops. */
    linphone_core_remove_account(g.core, account);
    int queued = 0;
    for (int i = 0; registered && !queued && i < MAX_LEAVING; ++i) {
        if (g.leaving[i][0] == '\0') {
            copy_text(g.leaving[i], sizeof(g.leaving[i]), key);
            queued = 1;
        }
    }
    if (!queued) {
        remove_password(key);
    }
    if (linphone_core_get_default_account(g.core) == NULL && linphone_core_get_account_list(g.core) != NULL) {
        linphone_core_set_default_account(g.core, bctbx_list_get_data(linphone_core_get_account_list(g.core)));
    }
    push_accounts();
}

static void do_set_default(const struct command *cmd) {
    CORE_THREAD_ONLY();
    LinphoneAccount *account = cmd->address[0] != '\0' ? find_account(cmd->address) : NULL;
    if (account == NULL) {
        push_account_error(cmd->address, "no such account");
        return;
    }
    linphone_core_set_default_account(g.core, account);
    push_accounts();
}

/* ---- call requests ---- */

static LinphoneMediaDirection call_audio_direction(void);

/* Liblinphone guesses its primary contact using a public destination.
   A direct IPv4 call can have a route to the peer without a default route. */
static void set_direct_call_from(LinphoneCallParams *params, const LinphoneAddress *destination) {
    CORE_THREAD_ONLY();
    if (linphone_core_get_account_list(g.core) != NULL || !linphone_core_get_guess_hostname(g.core)) {
        return;
    }
    const char *host = linphone_address_get_domain(destination);
    struct in_addr peer;
    if (host == NULL || inet_pton(AF_INET, host, &peer) != 1) {
        return;
    }
    char source[AOS_NET_ADDRSTRLEN];
    if (bctbx_get_local_ip_for(AF_INET, host, linphone_address_get_port(destination), source, sizeof(source)) != 0) {
        return;
    }
    LinphoneAddress *from = linphone_core_get_primary_contact_address(g.core);
    if (from == NULL) {
        return;
    }
    if (linphone_address_set_domain(from, source) == 0) {
        char *header = linphone_address_as_string(from);
        linphone_call_params_set_from_header(params, header);
        bctbx_free(header);
    }
    linphone_address_unref(from);
}

static void do_call(const struct command *cmd) {
    CORE_THREAD_ONLY();
    LinphoneMediaDirection audio_direction = call_audio_direction();
    if (audio_direction == LinphoneMediaDirectionInvalid) {
        return;
    }
    LinphoneAddress *address = linphone_core_interpret_url_2(g.core, cmd->address, FALSE);
    if (address == NULL) {
        push_error("invalid address to call");
        return;
    }
    LinphoneCallParams *params = create_params(NULL, audio_direction);
    if (params != NULL) {
        set_direct_call_from(params, address);
    }
    if (params == NULL || linphone_core_invite_address_with_params(g.core, address, params) == NULL) {
        push_error("the call could not be started");
    }
    if (params != NULL) {
        linphone_call_params_unref(params);
    }
    linphone_address_unref(address);
}

static struct call_slot *first_call_in(int state) {
    for (int i = 0; i < AOS_CORE_MAX_CALLS; ++i) {
        if (g.calls[i].id != 0 && (state < 0 || g.calls[i].state == state)) {
            return &g.calls[i];
        }
    }
    return NULL;
}

static void do_answer(int id) {
    CORE_THREAD_ONLY();
    struct call_slot *slot = id != 0 ? find_call_id(id) : first_call_in(AOS_CALL_INCOMING);
    if (slot == NULL || slot->state != AOS_CALL_INCOMING) {
        push_error("no incoming call to answer");
        return;
    }
    LinphoneMediaDirection audio_direction = call_audio_direction();
    if (audio_direction == LinphoneMediaDirectionInvalid) {
        return;
    }
    LinphoneCallParams *params = create_params(slot->call, audio_direction);
    if (params == NULL || linphone_call_accept_with_params(slot->call, params) != 0) {
        push_error("the call could not be answered");
    }
    if (params != NULL) {
        linphone_call_params_unref(params);
    }
}

static void do_hangup(int id) {
    CORE_THREAD_ONLY();
    struct call_slot *slot = NULL;
    if (id != 0) {
        slot = find_call_id(id);
    } else {
        LinphoneCall *current = linphone_core_get_current_call(g.core);
        slot = current != NULL ? find_call(current) : first_call_in(-1);
    }
    if (slot == NULL) {
        push_error("no call to hang up");
        return;
    }
    if (slot->state == AOS_CALL_INCOMING) {
        linphone_call_decline(slot->call, LinphoneReasonDeclined);
    } else {
        linphone_call_terminate(slot->call);
    }
}

static void do_play(const struct command *cmd) {
    CORE_THREAD_ONLY();
    struct call_slot *slot = NULL;
    if (cmd->id != 0) {
        slot = find_call_id(cmd->id);
    } else {
        LinphoneCall *current = linphone_core_get_current_call(g.core);
        slot = current != NULL ? find_call(current) : NULL;
    }
    if (slot == NULL || linphone_call_get_state(slot->call) != LinphoneCallStateStreamsRunning) {
        push_error("no connected call to play the file to");
        return;
    }
    /* liblinphone creates the call player once, on the sound stream of that
       moment, and keeps it when a restart of the sound replaces the stream:
       the player must not be touched after that. */
    if (slot->player_runs == 0) {
        slot->player_runs = slot->runs;
    }
    if (slot->player_runs != slot->runs) {
        push_error("the sound of the call was restarted; files cannot be played to it any more");
        return;
    }
    LinphonePlayer *player = linphone_call_get_player(slot->call);
    /* Opening closes the file played before. */
    if (player == NULL || linphone_player_open(player, cmd->text) != 0 || linphone_player_start(player) != 0) {
        push_error("the file could not be played to the call");
    }
}

static void do_snapshot(const struct command *cmd) {
    CORE_THREAD_ONLY();
    struct call_slot *slot = NULL;
    if (cmd->id != 0) {
        slot = find_call_id(cmd->id);
    } else {
        LinphoneCall *current = linphone_core_get_current_call(g.core);
        slot = current != NULL ? find_call(current) : NULL;
    }
    if (slot == NULL || !slot->video) {
        push_error("no call with video to take a snapshot of");
        return;
    }
    /* The picture is written by the video stream, after this returns. */
    if (linphone_call_take_video_snapshot(slot->call, cmd->text) != 0) {
        push_error("the snapshot could not be taken");
        return;
    }
    struct aos_core_event event;
    event_init(&event, AOS_EVENT_SNAPSHOT);
    event.id = slot->id;
    copy_text(event.text, sizeof(event.text), cmd->text);
    push_event(&event);
}

static void do_set_video(const struct command *cmd) {
    CORE_THREAD_ONLY();
    struct call_slot *slot = NULL;
    if (cmd->id != 0) {
        slot = find_call_id(cmd->id);
    } else {
        LinphoneCall *current = linphone_core_get_current_call(g.core);
        slot = current != NULL ? find_call(current) : NULL;
    }
    if (slot == NULL || linphone_call_get_state(slot->call) != LinphoneCallStateStreamsRunning) {
        push_error("no connected call to change the video of");
        return;
    }
    /* A re-INVITE with or without the video stream; the call goes through
       Updating to StreamsRunning, whose event reports the outcome. */
    LinphoneCallParams *params = linphone_core_create_call_params(g.core, slot->call);
    if (params == NULL) {
        push_error("the video of the call could not be changed");
        return;
    }
    linphone_call_params_enable_video(params, cmd->flag ? TRUE : FALSE);
    if (linphone_call_update(slot->call, params) != 0) {
        push_error("the video of the call could not be changed");
    }
    linphone_call_params_unref(params);
}

/* ---- messages ---- */

static int map_msg_state(LinphoneChatMessageState state) {
    switch (state) {
    case LinphoneChatMessageStateInProgress: return AOS_MSG_SENDING;
    case LinphoneChatMessageStateDelivered:
    case LinphoneChatMessageStateDeliveredToUser:
    case LinphoneChatMessageStateDisplayed:
        return AOS_MSG_DELIVERED;
    case LinphoneChatMessageStateNotDelivered:
    case LinphoneChatMessageStateFileTransferError:
        return AOS_MSG_FAILED;
    default: return -1;
    }
}

static void push_message_state(int id, int state, const char *peer) {
    struct aos_core_event event;
    event_init(&event, AOS_EVENT_MESSAGE_STATE);
    event.id = id;
    event.state = state;
    copy_text(event.peer, sizeof(event.peer), peer);
    push_event(&event);
}

static void on_message_state(LinphoneChatMessage *message, LinphoneChatMessageState state) {
    CORE_THREAD_ONLY();
    struct message_slot *slot = NULL;
    for (int i = 0; i < MAX_MESSAGES; ++i) {
        if (g.messages[i].id != 0 && g.messages[i].message == message) {
            slot = &g.messages[i];
        }
    }
    int reported = map_msg_state(state);
    if (slot == NULL || reported < 0) {
        return;
    }
    push_message_state(slot->id, reported, slot->peer);
    if (reported != AOS_MSG_SENDING) {
        linphone_chat_message_unref(slot->message);
        memset(slot, 0, sizeof(*slot));
    }
}

static int is_gif_data(const unsigned char *data, size_t size) {
    return data != NULL && size >= 13 && (memcmp(data, "GIF87a", 6) == 0 || memcmp(data, "GIF89a", 6) == 0);
}

static void clear_gif(struct gif_slot *slot) {
    if (slot->content != NULL) {
        linphone_content_unref(slot->content);
    }
    if (slot->message != NULL) {
        linphone_chat_message_unref(slot->message);
    }
    free(slot->data);
    memset(slot, 0, sizeof(*slot));
}

static void gif_event(const struct gif_slot *slot, enum aos_event_type type) {
    struct aos_core_event event;
    event_init(&event, type);
    event.id = slot->id;
    copy_text(event.peer, sizeof(event.peer), slot->peer);
    copy_text(event.text, sizeof(event.text), slot->name);
    if (type == AOS_EVENT_GIF_READY) {
        event.gif_data = malloc(slot->size);
        if (event.gif_data == NULL) {
            push_error("Cannot allocate memory to play the GIF.");
            return;
        }
        memcpy(event.gif_data, slot->data, slot->size);
        event.gif_size = slot->size;
    }
    if (!push_event(&event)) {
        free(event.gif_data);
    }
}

static void announce_gifs(LinphoneChatMessage *message) {
    for (const bctbx_list_t *it = linphone_chat_message_get_contents(message); it != NULL; it = bctbx_list_next(it)) {
        LinphoneContent *content = bctbx_list_get_data(it);
        const char *type = linphone_content_get_type(content);
        const char *subtype = linphone_content_get_subtype(content);
        const char *name = linphone_content_get_name(content);
        const char *extension = name != NULL ? strrchr(name, '.') : NULL;
        int transfer = linphone_content_is_file_transfer(content);
        /* FileTransferContent reports the wrapper's MIME type. Its decoded
           file name is available through the C API before downloading. */
        if (transfer ? extension == NULL || strcasecmp(extension, ".gif") != 0
                     : type == NULL || subtype == NULL || strcasecmp(type, "image") != 0 || strcasecmp(subtype, "gif") != 0) {
            continue;
        }
        if (!transfer && !is_gif_data(linphone_content_get_buffer(content), linphone_content_get_size(content))) {
            continue;
        }
        struct gif_slot *slot;
        do {
            slot = &g.gifs[g.next_gif_slot++ % MAX_GIFS];
        } while (slot == g.gif_download.slot);
        clear_gif(slot);
        g.next_gif_id = g.next_gif_id == INT_MAX ? 1 : g.next_gif_id + 1;
        slot->id = g.next_gif_id;
        slot->message = linphone_chat_message_ref(message);
        slot->content = linphone_content_ref(content);
        copy_address(slot->peer, sizeof(slot->peer), linphone_chat_message_get_from_address(message));
        copy_utf8(slot->name, sizeof(slot->name), name != NULL && *name != '\0' ? name : "animation.gif");
        gif_event(slot, AOS_EVENT_GIF);
    }
}

static void on_gif_bytes(LinphoneChatMessage *message, LinphoneContent *content, const LinphoneBuffer *buffer) {
    (void)content;
    struct gif_slot *slot = g.gif_download.slot;
    size_t size = linphone_buffer_get_size(buffer);
    if (slot == NULL || slot->message != message || g.gif_download.result != 0 || size == 0) {
        return;
    }
    if (size > AOS_GIF_MAX_BYTES - slot->size) {
        g.gif_download.result = -1;
        return;
    }
    size_t need = slot->size + size;
    if (need > g.gif_download.capacity) {
        size_t capacity = g.gif_download.capacity > 0 ? 2 * g.gif_download.capacity : 8192;
        if (capacity < need) {
            capacity = need;
        }
        if (capacity > AOS_GIF_MAX_BYTES) {
            capacity = AOS_GIF_MAX_BYTES;
        }
        unsigned char *data = realloc(slot->data, capacity);
        if (data == NULL) {
            g.gif_download.result = -1;
            return;
        }
        slot->data = data;
        g.gif_download.capacity = capacity;
    }
    memcpy(slot->data + slot->size, linphone_buffer_get_content(buffer), size);
    slot->size = need;
}

static void on_gif_state(LinphoneChatMessage *message, LinphoneChatMessageState state) {
    if (g.gif_download.slot == NULL || g.gif_download.slot->message != message || g.gif_download.result != 0) {
        return;
    }
    if (state == LinphoneChatMessageStateFileTransferDone) {
        g.gif_download.result = 1;
    } else if (state == LinphoneChatMessageStateFileTransferError || state == LinphoneChatMessageStateNotDelivered) {
        g.gif_download.result = -1;
    }
}

/* Run after iterate, so removing callbacks or cancelling cannot re-enter
   the SDK's transfer callback while it is processing a chunk. */
static void finish_gif(int stopping) {
    struct gif_slot *slot = g.gif_download.slot;
    int result = g.gif_download.result;
    if (slot == NULL || (result == 0 && !stopping && elapsed_ms(&g.gif_download.started) < GIF_DOWNLOAD_MS)) {
        return;
    }
    LinphoneChatMessageCbs *callbacks = g.gif_download.callbacks;
    memset(&g.gif_download, 0, sizeof(g.gif_download));
    linphone_chat_message_remove_callbacks(slot->message, callbacks);
    linphone_chat_message_cbs_unref(callbacks);
    if (result != 1 || stopping) {
        linphone_chat_message_cancel_file_transfer(slot->message);
    }
    if (result != 1 || !is_gif_data(slot->data, slot->size)) {
        free(slot->data);
        slot->data = NULL;
        slot->size = 0;
        if (!stopping) {
            push_error("The GIF could not be downloaded or is not a GIF file.");
        }
    } else if (!stopping) {
        gif_event(slot, AOS_EVENT_GIF_READY);
    }
}

static void do_open_gif(int id) {
    struct gif_slot *slot = NULL;
    for (int i = 0; i < MAX_GIFS; ++i) {
        if (g.gifs[i].id == id) {
            slot = &g.gifs[i];
            break;
        }
    }
    if (slot == NULL || id == 0) {
        push_error("This GIF is no longer in the recent attachments.");
        return;
    }
    if (slot->data != NULL && slot != g.gif_download.slot) {
        gif_event(slot, AOS_EVENT_GIF_READY);
        return;
    }
    if (!linphone_content_is_file_transfer(slot->content)) {
        slot->size = linphone_content_get_size(slot->content);
        const unsigned char *data = linphone_content_get_buffer(slot->content);
        if (slot->size > AOS_GIF_MAX_BYTES || !is_gif_data(data, slot->size)) {
            push_error("The attachment is not a GIF file or exceeds 4 MiB.");
            return;
        }
        slot->data = malloc(slot->size);
        if (slot->data == NULL) {
            push_error("Cannot allocate memory to play the GIF.");
            return;
        }
        memcpy(slot->data, data, slot->size);
        gif_event(slot, AOS_EVENT_GIF_READY);
        return;
    }
    if (g.gif_download.slot != NULL) {
        push_error("A GIF is already downloading.");
        return;
    }
    if (linphone_content_get_file_size(slot->content) > AOS_GIF_MAX_BYTES) {
        push_error("The GIF exceeds 4 MiB.");
        return;
    }
    LinphoneChatMessageCbs *callbacks = linphone_factory_create_chat_message_cbs(g.factory);
    if (callbacks == NULL) {
        push_error("Cannot start the GIF download.");
        return;
    }
    g.gif_download.slot = slot;
    g.gif_download.callbacks = callbacks;
    clock_gettime(CLOCK_MONOTONIC, &g.gif_download.started);
    linphone_chat_message_cbs_set_file_transfer_recv(callbacks, on_gif_bytes);
    linphone_chat_message_cbs_set_msg_state_changed(callbacks, on_gif_state);
    linphone_chat_message_add_callbacks(slot->message, callbacks);
    if (!linphone_chat_message_download_content(slot->message, slot->content)) {
        g.gif_download.result = -1;
    }
}

static void on_message_received(LinphoneCore *core, LinphoneChatRoom *room, LinphoneChatMessage *message) {
    (void)core;
    (void)room;
    CORE_THREAD_ONLY();
    const char *text = NULL;
    for (const bctbx_list_t *it = linphone_chat_message_get_contents(message); it != NULL; it = bctbx_list_next(it)) {
        const LinphoneContent *content = bctbx_list_get_data(it);
        const char *type = linphone_content_get_type(content);
        const char *subtype = linphone_content_get_subtype(content);
        if (type != NULL && subtype != NULL && strcasecmp(type, "text") == 0 && strcasecmp(subtype, "plain") == 0) {
            text = linphone_content_get_utf8_text(content);
            break;
        }
    }
    if (text != NULL) {
        struct aos_core_event event;
        event_init(&event, AOS_EVENT_MESSAGE);
        copy_address(event.peer, sizeof(event.peer), linphone_chat_message_get_from_address(message));
        copy_utf8(event.text, sizeof(event.text), text);
        push_event(&event);
    }
    announce_gifs(message);
}

static LinphoneChatRoom *basic_chat_room(const LinphoneAddress *peer) {
    CORE_THREAD_ONLY();
    LinphoneConferenceParams *params = linphone_core_create_conference_params_2(g.core, NULL);
    linphone_conference_params_enable_chat(params, TRUE);
    linphone_conference_params_enable_group(params, FALSE);
    linphone_chat_params_set_backend(linphone_conference_params_get_chat_params(params),
                                     LinphoneChatRoomBackendBasic);
    bctbx_list_t *participants = bctbx_list_append(NULL, (void *)peer);
    LinphoneChatRoom *room = linphone_core_create_chat_room_7(g.core, params, participants);
    bctbx_list_free(participants);
    linphone_conference_params_unref(params);
    return room;
}

static void do_message(const struct command *cmd) {
    CORE_THREAD_ONLY();
    struct message_slot *slot = NULL;
    for (int i = 0; i < MAX_MESSAGES && slot == NULL; ++i) {
        if (g.messages[i].id == 0) {
            slot = &g.messages[i];
        }
    }
    LinphoneAddress *peer = linphone_core_interpret_url_2(g.core, cmd->address, FALSE);
    LinphoneChatRoom *room = peer != NULL && slot != NULL ? basic_chat_room(peer) : NULL;
    if (room == NULL) {
        push_error(slot == NULL   ? "too many messages waiting for delivery"
                   : peer == NULL ? "invalid message address"
                                  : "no chat room for the message");
        push_message_state(cmd->id, AOS_MSG_FAILED, cmd->address);
        if (peer != NULL) {
            linphone_address_unref(peer);
        }
        return;
    }

    LinphoneChatMessage *message = linphone_chat_room_create_message_from_utf8(room, cmd->text);
    LinphoneChatMessageCbs *cbs = linphone_factory_create_chat_message_cbs(g.factory);
    linphone_chat_message_cbs_set_msg_state_changed(cbs, on_message_state);
    linphone_chat_message_add_callbacks(message, cbs);
    linphone_chat_message_cbs_unref(cbs);

    slot->id = cmd->id;
    slot->message = message; /* our reference, dropped at the final state */
    copy_address(slot->peer, sizeof(slot->peer), peer);
    linphone_chat_message_send(message);

    linphone_chat_room_unref(room);
    linphone_address_unref(peer);
}

/* ---- the thread ---- */

static void publish_settings(void);

static void push_started(void) {
    CORE_THREAD_ONLY();
    struct aos_core_event event;
    event_init(&event, AOS_EVENT_STARTED);
    LinphoneTransports *used = linphone_core_get_transports_used(g.core);
    event.id = linphone_transports_get_udp_port(used);
    linphone_transports_unref(used);
    LinphoneAccount *account = linphone_core_get_default_account(g.core);
    if (account != NULL) {
        const LinphoneAccountParams *params = linphone_account_get_params(account);
        copy_address(event.peer, sizeof(event.peer), linphone_account_params_get_identity_address(params));
        copy_address(event.text, sizeof(event.text), linphone_account_params_get_server_address(params));
    }
    push_event(&event);
    push_accounts();
    publish_settings();
}

/* ---- devices ---- */

/* The devices of the program: the AHI cards, the cameras and the video
   display. */
static void register_devices(MSFactory *factory) {
    CORE_THREAD_ONLY();
    aos_ahi_register(factory, g.config.capture);
    aos_mire_register(factory);
    g.vhi_cameras = aos_vhi_cameras_register(factory);
    if (g.config.extra_camera != NULL && aos_camera_register(factory, g.config.extra_camera) != 0) {
        push_error("the extra camera could not be added");
    }
    aos_video_display_register(factory);
}

/* Called by liblinphone (patch 0014) once the core has created its
   mediastreamer2 factory, before it reads its sound and video settings, so
   that the saved choices find the devices of the program. Only the core of
   the core thread creates one. */
void aos_ms_factory_init(MSFactory *factory);
void aos_ms_factory_init(MSFactory *factory) {
    register_devices(factory);
    g.devices_registered = 1;
}

/* Copies a value of linphonerc; NULL when it has none. */
static char *config_dup(const char *section, const char *key) {
    CORE_THREAD_ONLY();
    const char *value = linphone_config_get_string(linphone_core_get_config(g.core), section, key, NULL);
    return value != NULL ? bctbx_strdup(value) : NULL;
}

/* Puts back a value config_dup() took; NULL removes the entry. */
static void config_restore(const char *section, const char *key, const char *value) {
    CORE_THREAD_ONLY();
    LinphoneConfig *config = linphone_core_get_config(g.core);
    if (value != NULL) {
        linphone_config_set_string(config, section, key, value);
    } else {
        linphone_config_clean_entry(config, section, key);
    }
}

/* Rings on the sound device with this id; on the first device that plays
   when id is NULL or no device has it. */
static void set_ringer(const char *id) {
    CORE_THREAD_ONLY();
    bctbx_list_t *devices = linphone_core_get_extended_audio_devices(g.core);
    LinphoneAudioDevice *chosen = NULL, *first = NULL;
    for (const bctbx_list_t *it = devices; it != NULL; it = bctbx_list_next(it)) {
        LinphoneAudioDevice *device = bctbx_list_get_data(it);
        if (!linphone_audio_device_has_capability(device, LinphoneAudioDeviceCapabilityPlay)) {
            continue;
        }
        if (first == NULL) {
            first = device;
        }
        if (chosen == NULL && id != NULL && strcmp(linphone_audio_device_get_id(device), id) == 0) {
            chosen = device;
        }
    }
    if (chosen == NULL) {
        chosen = first;
    }
    for (const bctbx_list_t *it = devices; it != NULL; it = bctbx_list_next(it)) {
        LinphoneAudioDevice *device = bctbx_list_get_data(it);
        int ring = device == chosen;
        if ((linphone_audio_device_get_use_for_ringing(device) != 0) != ring) {
            linphone_audio_device_set_use_for_ringing(device, ring ? TRUE : FALSE);
        }
    }
    bctbx_list_free_with_data(devices, (bctbx_list_free_func)linphone_audio_device_unref);
}

/* Whether any sound device rings. */
static int has_ringer(void) {
    CORE_THREAD_ONLY();
    bctbx_list_t *devices = linphone_core_get_extended_audio_devices(g.core);
    int ringing = 0;
    for (const bctbx_list_t *it = devices; it != NULL; it = bctbx_list_next(it)) {
        ringing |= linphone_audio_device_get_use_for_ringing(bctbx_list_get_data(it)) != 0;
    }
    bctbx_list_free_with_data(devices, (bctbx_list_free_func)linphone_audio_device_unref);
    return ringing;
}

/* liblinphone without patch 0014 chose its devices before the devices of
   the program existed, and reloading them makes the defaults the chosen
   ones, also in linphonerc: keep the saved choices across the reload, in
   the core and in linphonerc. */
static void register_devices_late(void) {
    CORE_THREAD_ONLY();
    fprintf(stderr, "aos-phone: liblinphone lacks patch 0014; the devices join after the core chose its own\n");
    char *playback = config_dup("sound", "playback_dev_id");
    char *capture = config_dup("sound", "capture_dev_id");
    char *ringer = config_dup("sound", "ringer_dev_id");
    char *camera = config_dup("video", "device");
    register_devices(linphone_core_get_ms_factory(g.core));
    linphone_core_reload_sound_devices(g.core);
    linphone_core_reload_video_devices(g.core);
    if (playback != NULL) {
        linphone_core_set_playback_device(g.core, playback);
    }
    if (capture != NULL) {
        linphone_core_set_capture_device(g.core, capture);
    }
    set_ringer(ringer);
    if (camera != NULL) {
        linphone_core_set_video_device(g.core, camera);
    }
    config_restore("sound", "playback_dev_id", playback);
    config_restore("sound", "capture_dev_id", capture);
    config_restore("sound", "ringer_dev_id", ringer);
    config_restore("video", "device", camera);
    bctbx_free(playback);
    bctbx_free(capture);
    bctbx_free(ringer);
    bctbx_free(camera);
}

/* The id of the first device whose id contains name, ignoring case:
   "Mire" finds "Mire: Mire (synthetic moving picture)". */
static const char *find_camera(const bctbx_list_t *cameras, const char *name) {
    size_t len = strlen(name);
    for (const bctbx_list_t *it = cameras; it != NULL; it = bctbx_list_next(it)) {
        const char *id = bctbx_list_get_data(it);
        for (const char *p = id; *p != '\0'; ++p) {
            if (strncasecmp(p, name, len) == 0) {
                return id;
            }
        }
    }
    return NULL;
}

/* The camera of this start: the one CAMERA names (locked), else the saved
   one, else the first camera of uvc.class. Set before the core runs, it
   is not saved. */
static void choose_camera(void) {
    CORE_THREAD_ONLY();
    const char *name = g.camera;
    if (name[0] == '\0') {
        const char *saved = linphone_config_get_string(linphone_core_get_config(g.core), "video", "device", NULL);
        if (saved != NULL || g.vhi_cameras == 0) {
            return; /* the core took the saved camera, or its default */
        }
        name = "VHI:";
    }
    bctbx_list_t *cameras = linphone_core_get_video_devices_list(g.core);
    const char *found = find_camera(cameras, name);
    if (found == NULL || linphone_core_set_video_device(g.core, found) != 0) {
        char text[AOS_CORE_ADDR_MAX + 32];
        snprintf(text, sizeof(text), "no camera %s; video comes from %s", name,
                 linphone_core_get_video_device(g.core) != NULL ? linphone_core_get_video_device(g.core) : "none");
        push_error(text);
    }
    bctbx_list_free_with_data(cameras, bctbx_free);
}

/* ---- settings ---- */

/* The STUN server of the core's NAT policy, "" when it uses none. */
static void read_stun(char *server, size_t size) {
    CORE_THREAD_ONLY();
    LinphoneNatPolicy *policy = linphone_core_get_nat_policy(g.core);
    const char *stun = policy != NULL ? linphone_nat_policy_get_stun_server(policy) : NULL;
    copy_text(server, size, policy != NULL && linphone_nat_policy_stun_enabled(policy) ? stun : "");
}

static void configure_stun(LinphoneNatPolicy *policy, const char *server) {
    int on = server[0] != '\0';
    linphone_nat_policy_set_stun_server(policy, on ? server : NULL);
    linphone_nat_policy_enable_stun(policy, on != 0);
    linphone_nat_policy_enable_ice(policy, on != 0);
}

/* Gives the core's NAT policy this STUN server, with ICE, or none ("").
   The new policy is for future calls. */
static int set_stun(const char *server) {
    CORE_THREAD_ONLY();
    LinphoneNatPolicy *previous = linphone_core_get_nat_policy(g.core);
    LinphoneNatPolicy *policy = previous != NULL ? linphone_nat_policy_clone(previous)
                                                 : linphone_core_create_nat_policy(g.core);
    if (policy == NULL) {
        return -1;
    }
    if (previous != NULL) {
        /* The SDK clone leaves out these settings. Keep them when replacing
           the policy so a call still gathering ICE can finish with its own. */
        linphone_nat_policy_set_nat_v4_address(policy, linphone_nat_policy_get_nat_v4_address(previous));
        linphone_nat_policy_set_nat_v6_address(policy, linphone_nat_policy_get_nat_v6_address(previous));
        linphone_nat_policy_enable_tcp_turn_transport(policy, linphone_nat_policy_tcp_turn_transport_enabled(previous));
        linphone_nat_policy_enable_tls_turn_transport(policy, linphone_nat_policy_tls_turn_transport_enabled(previous));
    }
    configure_stun(policy, server);
    linphone_core_set_nat_policy(g.core, policy);
    linphone_nat_policy_unref(policy);
    return 0;
}

/* Puts the core's NAT policy back as apply_locked() found it and saves it. */
static void restore_stun(void) {
    CORE_THREAD_ONLY();
    LinphoneNatPolicy *policy = linphone_core_get_nat_policy(g.core);
    if (policy == NULL) {
        return;
    }
    linphone_nat_policy_set_stun_server(policy, g.saved_stun[0] != '\0' ? g.saved_stun : NULL);
    linphone_nat_policy_enable_stun(policy, g.saved_stun_on ? TRUE : FALSE);
    linphone_nat_policy_enable_ice(policy, g.saved_ice_on ? TRUE : FALSE);
    linphone_core_set_nat_policy(g.core, policy);
}

/* The UDP port of the settings: 0 for a random one. */
static int saved_sip_port(void) {
    CORE_THREAD_ONLY();
    int port = linphone_config_get_int(linphone_core_get_config(g.core), "sip", "sip_port", LC_SIP_TRANSPORT_RANDOM);
    return port > 0 ? port : 0;
}

static void set_sip_transport(int port) {
    CORE_THREAD_ONLY();
    LinphoneTransports *transports = linphone_factory_create_transports(g.factory);
    linphone_transports_set_udp_port(transports, port);
    linphone_transports_set_tcp_port(transports, LC_SIP_TRANSPORT_DISABLED);
    linphone_transports_set_tls_port(transports, LC_SIP_TRANSPORT_DISABLED);
    linphone_core_set_transports(g.core, transports);
    linphone_transports_unref(transports);
}

static void set_sip_port(int port) {
    set_sip_transport(port > 0 ? port : LC_SIP_TRANSPORT_RANDOM);
}

static int active_sip_port(void) {
    CORE_THREAD_ONLY();
    LinphoneTransports *used = linphone_core_get_transports_used(g.core);
    int port = linphone_transports_get_udp_port(used);
    linphone_transports_unref(used);
    return port;
}

/* Like the SDK's UDP listener, resolve the first address of the configured
   bind host. An exclusive probe rejects a port occupied by another phone
   before the SDK closes the existing listener. */
static int can_bind_sip_port(int port) {
    CORE_THREAD_ONLY();
    LinphoneConfig *config = linphone_core_get_config(g.core);
    const char *host = linphone_config_get_string(config, "sip", "bind_address", "0.0.0.0");
    const struct addrinfo hints = {.ai_family = AF_UNSPEC, .ai_socktype = SOCK_DGRAM, .ai_protocol = IPPROTO_UDP, .ai_flags = AI_NUMERICSERV};
    struct addrinfo *address = NULL;
    char service[6];
    snprintf(service, sizeof(service), "%u", (unsigned)port);
    if (getaddrinfo(host, service, &hints, &address) != 0) {
        return 0;
    }
    bctbx_socket_t fd = bctbx_socket(address->ai_family, address->ai_socktype, address->ai_protocol);
    int available = 0;
    if (fd != (bctbx_socket_t)-1) {
        available = bctbx_bind(fd, address->ai_addr, (socklen_t)address->ai_addrlen) == 0;
        bctbx_socket_close(fd);
    }
    freeaddrinfo(address);
    return available;
}

static const char *change_sip_port(int port) {
    CORE_THREAD_ONLY();
    if (linphone_core_get_calls_nb(g.core) != 0) {
        return "end the calls before changing the SIP port";
    }
    int old_used = active_sip_port();
    if (port != old_used && !can_bind_sip_port(port)) {
        return "cannot bind the requested SIP port";
    }
    int old_port = saved_sip_port();
    char *old_saved = config_dup("sip", "sip_port");
    if (old_used <= 0 && old_port == port) {
        /* The SDK skips an unchanged transport even if its last bind
           failed. Clear the requested transport to let it try again. */
        set_sip_transport(LC_SIP_TRANSPORT_DISABLED);
    }
    set_sip_port(port);
    int used = active_sip_port();
    const char *error = NULL;
    if (used <= 0 || (port != 0 && port != used)) {
        /* A bind can still fail between the probe and the SDK opening its
           socket. Recover the previous port, including a random one in use. */
        set_sip_port(old_used > 0 ? old_used : old_port);
        config_restore("sip", "sip_port", old_saved);
        error = old_used > 0 && active_sip_port() != old_used
                    ? "cannot bind the requested SIP port or restore the previous one"
                    : "cannot bind the requested SIP port";
    }
    bctbx_free(old_saved);
    return error;
}

static int round_db(float db) {
    if (isnan(db))
        return 0;
    if (db <= AOS_CORE_MIN_GAIN_DB)
        return AOS_CORE_MIN_GAIN_DB;
    if (db >= AOS_CORE_MAX_GAIN_DB)
        return AOS_CORE_MAX_GAIN_DB;
    return (int)(db < 0.0f ? db - 0.5f : db + 0.5f);
}

static void read_settings(struct aos_core_settings *s) {
    CORE_THREAD_ONLY();
    memset(s, 0, sizeof(*s));
    copy_text(s->playback, sizeof(s->playback), linphone_core_get_playback_device(g.core));
    copy_text(s->capture, sizeof(s->capture), linphone_core_get_capture_device(g.core));
    bctbx_list_t *devices = linphone_core_get_extended_audio_devices(g.core);
    for (const bctbx_list_t *it = devices; it != NULL; it = bctbx_list_next(it)) {
        LinphoneAudioDevice *device = bctbx_list_get_data(it);
        if (s->ringer[0] == '\0' && linphone_audio_device_get_use_for_ringing(device)) {
            copy_text(s->ringer, sizeof(s->ringer), linphone_audio_device_get_id(device));
        }
    }
    bctbx_list_free_with_data(devices, (bctbx_list_free_func)linphone_audio_device_unref);
    s->mic_gain_db = round_db(linphone_core_get_mic_gain_db(g.core));
    s->playback_gain_db = round_db(linphone_core_get_playback_gain_db(g.core));
    s->echo_cancellation = linphone_core_echo_cancellation_enabled(g.core) != 0;
    s->encryption = linphone_core_get_media_encryption(g.core) == LinphoneMediaEncryptionSRTP ? AOS_ENCRYPTION_SRTP
                                                                                              : AOS_ENCRYPTION_NONE;
    s->encryption_mandatory = linphone_core_is_media_encryption_mandatory(g.core) != 0;
    copy_text(s->camera, sizeof(s->camera),
              g.next_camera[0] != '\0' ? g.next_camera : linphone_core_get_video_device(g.core));
    s->send_video =
        linphone_video_activation_policy_get_automatically_initiate(linphone_core_get_video_activation_policy(g.core)) != 0;
    s->download_kbit = linphone_core_get_download_bandwidth(g.core);
    s->sip_port = g.locked & AOS_LOCK_PORT ? g.config.sip_port : saved_sip_port();
    read_stun(s->stun_server, sizeof(s->stun_server));
    s->locked = g.locked;
}

static void refresh_recording_devices(struct aos_core_devices *d) {
    for (int i = 0; i < d->sound_count; ++i) {
        struct aos_core_sound_device *device = &d->sound[i];
        if (device->ahi_microphone) {
            int unit = aos_ahi_card_unit(device->name);
            struct aos_ahi_unit_info info;
            device->records = unit >= 0 && aos_ahi_unit_info((unsigned)unit, &info) == 0 && info.records;
        }
    }
}

static void read_devices(struct aos_core_devices *d) {
    CORE_THREAD_ONLY();
    memset(d, 0, sizeof(*d));
    bctbx_list_t *devices = linphone_core_get_extended_audio_devices(g.core);
    for (const bctbx_list_t *it = devices; it != NULL && d->sound_count < AOS_CORE_MAX_DEVICES;
         it = bctbx_list_next(it)) {
        LinphoneAudioDevice *device = bctbx_list_get_data(it);
        struct aos_core_sound_device *out = &d->sound[d->sound_count++];
        copy_text(out->id, sizeof(out->id), linphone_audio_device_get_id(device));
        copy_text(out->driver, sizeof(out->driver), linphone_audio_device_get_driver_name(device));
        copy_text(out->name, sizeof(out->name), linphone_audio_device_get_device_name(device));
        out->plays = linphone_audio_device_has_capability(device, LinphoneAudioDeviceCapabilityPlay) != 0;
        out->records = linphone_audio_device_has_capability(device, LinphoneAudioDeviceCapabilityRecord) != 0;
        out->ahi_microphone = out->records && strcmp(out->driver, "AHI") == 0 && !g.config.capture_without_echo;
    }
    bctbx_list_free_with_data(devices, (bctbx_list_free_func)linphone_audio_device_unref);
    bctbx_list_t *cameras = linphone_core_get_video_devices_list(g.core);
    for (const bctbx_list_t *it = cameras; it != NULL && d->camera_count < AOS_CORE_MAX_DEVICES;
         it = bctbx_list_next(it)) {
        copy_text(d->cameras[d->camera_count++], sizeof(d->cameras[0]), bctbx_list_get_data(it));
    }
    bctbx_list_free_with_data(cameras, bctbx_free);
    refresh_recording_devices(d);
}

/* Hands the settings and devices to the interface. */
static void publish_settings(void) {
    CORE_THREAD_ONLY();
    read_settings(&g.work);
    read_devices(&g.work_devices);
    pthread_mutex_lock(&g.settings_lock);
    g.settings = g.work;
    g.devices = g.work_devices;
    g.settings_valid = 1;
    pthread_mutex_unlock(&g.settings_lock);
    struct aos_core_event event;
    event_init(&event, AOS_EVENT_SETTINGS);
    event.id = active_sip_port();
    push_event(&event);
}

static const struct aos_core_sound_device *find_sound_device(const char *id) {
    if (id == NULL) {
        return NULL;
    }
    for (int i = 0; i < g.work_devices.sound_count; ++i) {
        const struct aos_core_sound_device *device = &g.work_devices.sound[i];
        if (strcmp(device->id, id) == 0) {
            return device;
        }
    }
    return NULL;
}

static int sound_device_ok(const char *id, int record) {
    const struct aos_core_sound_device *device = find_sound_device(id);
    return device != NULL && (record ? device->records : device->plays);
}

static int ahi_unit_for(const char *id) {
    const struct aos_core_sound_device *device = find_sound_device(id);
    return device != NULL && strcmp(device->driver, "AHI") == 0 ? aos_ahi_card_unit(device->name) : -1;
}

static int sound_devices_conflict(const char *playback, const char *capture) {
    if (g.config.capture_without_echo) {
        return 0; /* a file does not open an AHI unit for recording */
    }
    int speaker_unit = ahi_unit_for(playback);
    int microphone_unit = ahi_unit_for(capture);
    struct aos_ahi_unit_info speaker, microphone;
    return speaker_unit >= 0 && microphone_unit >= 0 && speaker_unit != microphone_unit &&
           aos_ahi_unit_info((unsigned)speaker_unit, &speaker) == 0 &&
           aos_ahi_unit_info((unsigned)microphone_unit, &microphone) == 0 &&
           aos_ahi_modes_share_hda(&speaker, &microphone);
}

static const char hda_conflict[] = "use the same AHI unit for playback and the microphone of this HDAudio card";

static LinphoneMediaDirection call_audio_direction(void) {
    CORE_THREAD_ONLY();
    /* Preferences can change after the user saves a pair of devices. */
    read_devices(&g.work_devices);
    const char *playback = linphone_core_get_playback_device(g.core);
    const char *capture = linphone_core_get_capture_device(g.core);
    const struct aos_core_sound_device *microphone = find_sound_device(capture);
    if (microphone == NULL || !microphone->records) {
        /* Without capture samples, Speex's echo canceller drops the remote
           audio. Receive-only audio keeps both capture and echo cancellation
           out of the stream while the selected input is unavailable. */
        push_error("no working microphone selected, receiving audio only");
        return LinphoneMediaDirectionRecvOnly;
    }
    if (sound_devices_conflict(playback, capture)) {
        push_error(hda_conflict);
        return LinphoneMediaDirectionInvalid;
    }
    return LinphoneMediaDirectionSendRecv;
}

static int camera_ok(const char *id) {
    for (int i = 0; i < g.work_devices.camera_count; ++i) {
        if (strcmp(g.work_devices.cameras[i], id) == 0) {
            return 1;
        }
    }
    return 0;
}

/* Setters can change the source of a running video stream. Keep the saved
   choice separate until every call has ended. */
static void apply_waiting_camera(void) {
    CORE_THREAD_ONLY();
    if (g.next_camera[0] == '\0' || linphone_core_get_calls_nb(g.core) != 0) {
        return;
    }
    linphone_core_set_video_device(g.core, g.next_camera);
    /* The setter removes this key for StaticImage. An empty key means
       automatic selection here, so keep the exact id, also for StaticImage. */
    linphone_config_set_string(linphone_core_get_config(g.core), "video", "device", g.next_camera);
    g.next_camera[0] = '\0';
}

static const char *update_settings(const struct command *cmd) {
    CORE_THREAD_ONLY();
    LinphoneConfig *config = linphone_core_get_config(g.core);
    if (linphone_config_is_readonly(config)) {
        return "linphonerc is read-only";
    }
    const struct aos_core_settings *want = &cmd->settings.values;
    unsigned fields = cmd->settings.fields;
    if (g.locked & AOS_LOCK_CAPTURE)
        fields &= ~AOS_SETTING_CAPTURE;
    if (g.locked & AOS_LOCK_ECHO)
        fields &= ~AOS_SETTING_ECHO;
    if (g.locked & AOS_LOCK_CAMERA)
        fields &= ~AOS_SETTING_CAMERA;
    if (g.locked & AOS_LOCK_PORT)
        fields &= ~AOS_SETTING_PORT;
    if (g.locked & AOS_LOCK_STUN)
        fields &= ~AOS_SETTING_STUN;

    read_settings(&g.work);
    read_devices(&g.work_devices);
    const struct aos_core_settings *now = &g.work;
    if ((fields & AOS_SETTING_PLAYBACK) && !sound_device_ok(want->playback, 0)) {
        return "no such sound device to play calls";
    }
    if ((fields & AOS_SETTING_RINGER) && !sound_device_ok(want->ringer, 0)) {
        return "no such sound device to ring";
    }
    if ((fields & AOS_SETTING_CAPTURE) && !sound_device_ok(want->capture, 1)) {
        return "the chosen sound device cannot record";
    }
    if ((fields & (AOS_SETTING_PLAYBACK | AOS_SETTING_CAPTURE)) &&
        sound_devices_conflict(fields & AOS_SETTING_PLAYBACK ? want->playback : now->playback,
                               fields & AOS_SETTING_CAPTURE ? want->capture : now->capture)) {
        return hda_conflict;
    }
    int encryption = fields & AOS_SETTING_ENCRYPTION ? want->encryption : now->encryption;
    int mandatory = fields & AOS_SETTING_MANDATORY ? want->encryption_mandatory : now->encryption_mandatory;
    if ((fields & (AOS_SETTING_ENCRYPTION | AOS_SETTING_MANDATORY)) && mandatory && encryption == AOS_ENCRYPTION_NONE) {
        return "select SRTP before requiring encryption";
    }
    if ((fields & AOS_SETTING_CAMERA) && !camera_ok(want->camera)) {
        return "no such camera";
    }
    if ((fields & AOS_SETTING_DOWNLOAD) &&
        (want->download_kbit < 0 || want->download_kbit > AOS_CORE_MAX_DOWNLOAD_KBIT)) {
        return "the received video limit is out of range";
    }
    if ((fields & AOS_SETTING_PORT) && (want->sip_port < 0 || want->sip_port > 65535)) {
        return "the SIP port must be from 1 to 65535, or 0 for a random one";
    }
    if ((fields & AOS_SETTING_PORT) && (want->sip_port != now->sip_port || active_sip_port() <= 0)) {
        const char *error = change_sip_port(want->sip_port);
        if (error != NULL) {
            return error;
        }
    }
    if ((fields & AOS_SETTING_STUN) && set_stun(want->stun_server) != 0) {
        return "cannot change the STUN policy";
    }

    if (fields & AOS_SETTING_PLAYBACK)
        linphone_core_set_playback_device(g.core, want->playback);
    if (fields & AOS_SETTING_RINGER)
        set_ringer(want->ringer);
    if (fields & AOS_SETTING_CAPTURE)
        linphone_core_set_capture_device(g.core, want->capture);
    if (fields & AOS_SETTING_MIC_GAIN)
        linphone_core_set_mic_gain_db(g.core, (float)round_db((float)want->mic_gain_db));
    if (fields & AOS_SETTING_PLAYBACK_GAIN) {
        linphone_core_set_playback_gain_db(g.core, (float)round_db((float)want->playback_gain_db));
    }
    if (fields & AOS_SETTING_ECHO)
        linphone_core_enable_echo_cancellation(g.core, want->echo_cancellation != 0);
    if ((fields & AOS_SETTING_ENCRYPTION) &&
        linphone_core_set_media_encryption(g.core, encryption == AOS_ENCRYPTION_SRTP ? LinphoneMediaEncryptionSRTP
                                                                                     : LinphoneMediaEncryptionNone) != 0) {
        return "this build cannot encrypt calls with SRTP";
    }
    if (fields & AOS_SETTING_MANDATORY)
        linphone_core_set_media_encryption_mandatory(g.core, mandatory != 0);
    if (fields & AOS_SETTING_CAMERA) {
        if (strcmp(want->camera, now->camera) != 0) {
            copy_text(g.next_camera, sizeof(g.next_camera), want->camera);
            apply_waiting_camera();
        }
        linphone_config_set_string(config, "video", "device", want->camera);
    }
    if ((fields & AOS_SETTING_SEND_VIDEO) && want->send_video != now->send_video) {
        LinphoneVideoActivationPolicy *policy = linphone_factory_create_video_activation_policy(g.factory);
        linphone_video_activation_policy_set_automatically_initiate(policy, want->send_video != 0);
        linphone_video_activation_policy_set_automatically_accept(policy, TRUE);
        linphone_core_set_video_activation_policy(g.core, policy);
        linphone_video_activation_policy_unref(policy);
    }
    if (fields & AOS_SETTING_DOWNLOAD)
        linphone_core_set_download_bandwidth(g.core, want->download_kbit);
    if (linphone_config_sync(config) != 0) {
        return fields != 0 ? "changes applied, but could not save them to linphonerc"
                           : "could not save the settings to linphonerc";
    }
    return NULL;
}

static void apply_settings(const struct command *cmd) {
    CORE_THREAD_ONLY();
    const char *error = update_settings(cmd);
    publish_settings();
    if (cmd->id != 0) {
        struct aos_core_event result;
        event_init(&result, AOS_EVENT_SETTINGS_RESULT);
        result.id = cmd->id;
        copy_text(result.text, sizeof(result.text), error);
        push_event(&result);
    } else if (error != NULL) {
        push_error(error);
    }
}

/* Applies what the tool types or arguments fix for this start, before the
   core runs: liblinphone does not save these settings then, and keeps
   what linphonerc holds for them, which restore_locked() puts back in case
   anything saved them meanwhile. */
static void apply_locked(void) {
    CORE_THREAD_ONLY();
    g.locked = 0;
    if (g.config.sip_port_override) {
        g.locked |= AOS_LOCK_PORT;
        g.saved_port = config_dup("sip", "sip_port");
    }
    if (g.camera[0] != '\0') {
        g.locked |= AOS_LOCK_CAMERA;
        g.saved_camera = config_dup("video", "device");
    }
    if (g.config.capture_unit >= 0 || g.config.capture_without_echo) {
        g.locked |= AOS_LOCK_CAPTURE;
        g.saved_capture = config_dup("sound", "capture_dev_id");
    }
    if (g.config.capture_without_echo) {
        g.locked |= AOS_LOCK_ECHO;
        linphone_core_enable_echo_cancellation(g.core, FALSE);
    }
    if (g.config.capture_unit >= 0) {
        read_devices(&g.work_devices);
        const char *id = NULL;
        for (int i = 0; i < g.work_devices.sound_count && id == NULL; ++i) {
            const struct aos_core_sound_device *d = &g.work_devices.sound[i];
            if (strcmp(d->driver, "AHI") == 0 && aos_ahi_card_unit(d->name) == g.config.capture_unit && d->records) {
                id = d->id;
            }
        }
        if (id != NULL && sound_devices_conflict(linphone_core_get_playback_device(g.core), id)) {
            push_error(hda_conflict);
        } else if (id == NULL || linphone_core_set_capture_device(g.core, id) != 0) {
            push_error("the AHI unit for the microphone cannot record");
        }
    }
    if (g.config.stun_server != NULL && g.config.stun_server[0] != '\0') {
        g.locked |= AOS_LOCK_STUN;
        LinphoneNatPolicy *policy = linphone_core_get_nat_policy(g.core);
        g.saved_stun_on = policy != NULL && linphone_nat_policy_stun_enabled(policy);
        g.saved_ice_on = policy != NULL && linphone_nat_policy_ice_enabled(policy);
        copy_text(g.saved_stun, sizeof(g.saved_stun), policy != NULL ? linphone_nat_policy_get_stun_server(policy) : NULL);
        if (policy != NULL) {
            /* No calls can use the policy yet. Updating it here keeps the
               startup override out of the configuration's next sync. */
            configure_stun(policy, g.config.stun_server);
        } else if (set_stun(g.config.stun_server) != 0) {
            push_error("cannot set the STUN policy for this start");
        }
    }
}

/* Puts back the settings of linphonerc that the locked ones replaced for
   this start, before the core saves its configuration for the last time. */
static void restore_locked(void) {
    CORE_THREAD_ONLY();
    if (g.locked & AOS_LOCK_PORT) {
        config_restore("sip", "sip_port", g.saved_port);
    }
    if (g.locked & AOS_LOCK_CAMERA) {
        config_restore("video", "device", g.saved_camera);
    }
    if (g.locked & AOS_LOCK_CAPTURE) {
        config_restore("sound", "capture_dev_id", g.saved_capture);
    }
    if (g.locked & AOS_LOCK_STUN) {
        /* The core may have saved its NAT policy with the STUN of this start
           (an account change does): save it as it was before. */
        restore_stun();
    }
    bctbx_free(g.saved_port);
    bctbx_free(g.saved_camera);
    bctbx_free(g.saved_capture);
    g.saved_port = g.saved_camera = g.saved_capture = NULL;
}

/* Video in both directions, shown by the AROS display filter on the surface
   of the interface; calls accept video always and offer it as the settings
   say, by default too. */
static void setup_video(void) {
    CORE_THREAD_ONLY();
    linphone_core_set_video_display_filter(g.core, AOS_VIDEO_DISPLAY_NAME);
    void *remote = aos_video_surface_window_id(g.config.video_surface, AOS_VIDEO_REMOTE);
    void *preview = linphone_core_self_view_enabled(g.core)
                        ? aos_video_surface_window_id(g.config.video_surface, AOS_VIDEO_PREVIEW)
                        : LINPHONE_VIDEO_DISPLAY_NONE;
    linphone_core_set_native_video_window_id(g.core, remote);
    /* A send-only stream has no remote display to feed the local preview. */
    linphone_core_use_preview_window(g.core, TRUE);
    linphone_core_set_native_preview_window_id(g.core, preview);
    linphone_core_enable_video_capture(g.core, TRUE);
    linphone_core_enable_video_display(g.core, TRUE);
    int initiate = g.saved_initiate ? linphone_config_get_int(linphone_core_get_config(g.core), "video",
                                                              "automatically_initiate", 1)
                                    : 1;
    LinphoneVideoActivationPolicy *policy = linphone_factory_create_video_activation_policy(g.factory);
    linphone_video_activation_policy_set_automatically_initiate(policy, initiate ? TRUE : FALSE);
    linphone_video_activation_policy_set_automatically_accept(policy, TRUE);
    linphone_core_set_video_activation_policy(g.core, policy);
    linphone_video_activation_policy_unref(policy);
    choose_camera();
}

static int create_core(void) {
    CORE_THREAD_ONLY();
    g.factory = linphone_factory_get();
    linphone_logging_service_set_log_level(linphone_logging_service_get(),
                                           g.config.verbose ? LinphoneLogLevelMessage : LinphoneLogLevelWarning);
    linphone_factory_set_top_resources_dir(g.factory, g.resources_dir);
    mkdir(g.data_dir, 0755);
    linphone_factory_set_data_dir(g.factory, g.data_dir);
    linphone_factory_set_config_dir(g.factory, g.data_dir);
    linphone_factory_set_download_dir(g.factory, g.data_dir);
    /* The default cache directory is the data directory with "cache/"
       appended without a separator, i.e. a sibling named <data>cache. */
    char cache_dir[PATH_MAX_LEN + 8];
    snprintf(cache_dir, sizeof(cache_dir), "%s/cache", g.data_dir);
    mkdir(cache_dir, 0755);
    linphone_factory_set_cache_dir(g.factory, cache_dir);
    if (g.record_dir[0] != '\0') {
        mkdir(g.record_dir, 0755); /* fails harmlessly when it exists */
    }

    char config_path[PATH_MAX_LEN + 16];
    snprintf(config_path, sizeof(config_path), "%s/linphonerc", g.data_dir);
    /* What linphonerc holds before the core starts writing its defaults
       into it, e.g. media_encryption=none. */
    LinphoneConfig *config = linphone_factory_create_config(g.factory, config_path);
    if (config == NULL) {
        push_error("could not read linphonerc");
        return 0;
    }
    int saved_download = linphone_config_has_entry(config, "net", "download_bw");
    /* liblinphone writes media_encryption=none on every start, and versions
       before SETTINGS_VERSION had no way to choose: their value is no
       choice of the user. */
    int saved_encryption = linphone_config_get_int(config, "app", "aos_settings_version", 0) >= SETTINGS_VERSION &&
                           linphone_config_has_entry(config, "sip", "media_encryption");
    g.saved_initiate = linphone_config_has_entry(config, "video", "automatically_initiate");
    /* The SDK picks the HTTP provider's address family when it creates the
       core. The Amiga network stacks need a native IPv4 socket. */
    linphone_config_set_int(config, "sip", "use_ipv6", FALSE);
    /* The devices of the program join the factory of the core in
       aos_ms_factory_init(), before the core reads its settings. */
    g.core = linphone_factory_create_core_with_config_3(g.factory, config, NULL);
    linphone_config_unref(config);
    if (g.core == NULL) {
        return 0;
    }
    setup_message_expiry();
    linphone_core_add_content_type_support(g.core, "image/gif");
    if (!g.devices_registered) {
        register_devices_late();
    }
    linphone_core_enable_ipv6(g.core, FALSE); /* AROSTCP cannot send to IPv4-mapped addresses */
    /* The other side picks the size and rate of its video from the
       bandwidth this side announces (b=AS). Without a limit a desktop client
       sends 1280x720 at 25 pictures per second, whose decoding takes the
       whole processor of a modest machine, sound included. Without a saved
       value ([net] download_bw, 0 for no limit) this default applies; set
       before the core runs, it is not saved. */
    if (!saved_download) {
        linphone_core_set_download_bandwidth(g.core, DEFAULT_DOWNLOAD_KBIT);
    }
    /* Without a saved choice, calls offer SRTP without requiring it: the
       Linphone apps on linphone.org accounts refuse calls without
       encryption, and liblinphone repeats a call refused with 488 without
       encryption for the other side that does not take SRTP. */
    if (!saved_encryption) {
        linphone_core_set_media_encryption(g.core, LinphoneMediaEncryptionSRTP);
    }
    linphone_core_set_user_agent(g.core, "aos-phone", "0.1");
    setup_video();
    apply_locked();

    /* SIP over UDP only, on the port of this start, the saved one or a
       random one. Set before the core runs, it is not saved. */
    set_sip_port(g.locked & AOS_LOCK_PORT ? g.config.sip_port : saved_sip_port());

    /* The linphone resolver would look for /etc/resolv.conf. */
    char servers[4][AOS_NET_ADDRSTRLEN];
    int count = aos_net_dns_servers(servers, 4);
    bctbx_list_t *dns = NULL;
    for (int i = 0; i < count && i < 4; ++i) {
        dns = bctbx_list_append(dns, servers[i]);
    }
    linphone_core_set_dns_servers(g.core, dns);
    bctbx_list_free(dns);

    LinphoneCoreCbs *cbs = linphone_factory_create_core_cbs(g.factory);
    linphone_core_cbs_set_call_state_changed(cbs, on_call_state);
    linphone_core_cbs_set_account_registration_state_changed(cbs, on_account_state);
    linphone_core_cbs_set_message_received(cbs, on_message_received);
    linphone_core_add_callbacks(g.core, cbs);
    linphone_core_cbs_unref(cbs);

    if (linphone_core_start(g.core) != 0) {
        restore_locked();
        linphone_core_unref(g.core);
        g.core = NULL;
        return 0;
    }
    /* A saved ring device that no longer exists (e.g. "AHI: default unit"
       of versions before one card per unit) leaves no device ringing: ring
       on the first one that plays. The core runs, so it saves the choice. */
    if (!has_ringer()) {
        set_ringer(NULL);
    }
    linphone_config_set_int(linphone_core_get_config(g.core), "app", "aos_settings_version", SETTINGS_VERSION);
    return 1;
}

static void run_command(struct command *cmd) {
    CORE_THREAD_ONLY();
    switch (cmd->type) {
    case CORE_CMD_REGISTER: do_register(cmd); break;
    case CORE_CMD_UNREGISTER: do_unregister(cmd); break;
    case CORE_CMD_REMOVE_ACCOUNT: do_remove_account(cmd); break;
    case CORE_CMD_SET_DEFAULT: do_set_default(cmd); break;
    case CORE_CMD_CALL: do_call(cmd); break;
    case CORE_CMD_ANSWER: do_answer(cmd->id); break;
    case CORE_CMD_HANGUP: do_hangup(cmd->id); break;
    case CORE_CMD_PLAY: do_play(cmd); break;
    case CORE_CMD_SNAPSHOT: do_snapshot(cmd); break;
    case CORE_CMD_VIDEO: do_set_video(cmd); break;
    case CORE_CMD_MESSAGE: do_message(cmd); break;
    case CORE_CMD_OPEN_GIF: do_open_gif(cmd->id); break;
    case CORE_CMD_SETTINGS: apply_settings(cmd); break;
    case CORE_CMD_STOP: g.stop = 1; break;
    }
    memset(cmd->password, 0, sizeof(cmd->password));
}

static void destroy_core(void) {
    CORE_THREAD_ONLY();
    if (linphone_core_get_calls_nb(g.core) > 0) {
        linphone_core_terminate_all_calls(g.core);
        struct timespec start;
        clock_gettime(CLOCK_MONOTONIC, &start);
        while (linphone_core_get_calls_nb(g.core) > 0 && elapsed_ms(&start) < SHUTDOWN_MS) {
            linphone_core_iterate(g.core);
            usleep(CORE_TICK_US);
        }
    }
    for (int i = 0; i < MAX_MESSAGES; ++i) {
        if (g.messages[i].id != 0) {
            linphone_chat_message_unref(g.messages[i].message);
            memset(&g.messages[i], 0, sizeof(g.messages[i]));
        }
    }
    finish_gif(TRUE);
    for (int i = 0; i < MAX_GIFS; ++i) {
        clear_gif(&g.gifs[i]);
    }
    /* Removed accounts still unregistering lose their password now, so
       that linphonerc does not keep it. */
    for (int i = 0; i < MAX_LEAVING; ++i) {
        if (g.leaving[i][0] != '\0') {
            remove_password(g.leaving[i]);
            g.leaving[i][0] = '\0';
        }
    }
    restore_locked();
    linphone_core_stop(g.core);
    for (int i = 0; i < AOS_CORE_MAX_CALLS; ++i) {
        if (g.calls[i].id != 0) {
            free_call(&g.calls[i]);
        }
    }
    linphone_core_unref(g.core);
    g.core = NULL;
}

static void *core_main(void *arg) {
    (void)arg;
    g.self = pthread_self();
    CORE_THREAD_ONLY();
    if (!create_core()) {
        struct aos_core_event event;
        event_init(&event, AOS_EVENT_START_FAILED);
        push_event(&event);
    } else {
        push_started();
        if (active_sip_port() <= 0) {
            push_error("could not open the SIP UDP port");
        }
        struct timespec levels;
        clock_gettime(CLOCK_MONOTONIC, &levels);
        while (!g.stop) {
            struct command cmd;
            while (!g.stop && aos_queue_pop(&g.commands, &cmd)) {
                apply_waiting_camera();
                run_command(&cmd);
            }
            linphone_core_iterate(g.core);
            finish_gif(FALSE);
            apply_waiting_camera();
            if (publish_lost_events()) {
                g.config.notify(g.config.context);
            }
            if (elapsed_ms(&levels) >= LEVELS_INTERVAL_MS) {
                report_levels();
                clock_gettime(CLOCK_MONOTONIC, &levels);
            }
            usleep(CORE_TICK_US);
        }
        destroy_core();
    }
    pthread_mutex_lock(&g.lock);
    g.finished = 1;
    pthread_mutex_unlock(&g.lock);
    return NULL;
}

/* ---- interface side ---- */

int aos_core_start(const struct aos_core_config *config) {
    if (g.started) {
        return -1;
    }
    g.config = *config;
    copy_text(g.data_dir, sizeof(g.data_dir), config->data_dir);
    copy_text(g.resources_dir, sizeof(g.resources_dir), config->resources_dir);
    copy_text(g.record_dir, sizeof(g.record_dir), config->record_dir);
    copy_text(g.camera, sizeof(g.camera), config->camera);
    g.finished = 0;
    g.stop = 0;
    if (aos_queue_init(&g.commands, g.command_storage, sizeof(struct command), COMMAND_CAPACITY) != 0) {
        return -1;
    }
    if (aos_queue_init(&g.events, g.event_storage, sizeof(struct aos_core_event), EVENT_CAPACITY) != 0) {
        aos_queue_destroy(&g.commands);
        return -1;
    }
    pthread_mutex_init(&g.lock, NULL);
    pthread_mutex_init(&g.settings_lock, NULL);
    g.settings_valid = 0;
    g.next_camera[0] = '\0';

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, CORE_STACK_SIZE);
    int rc = pthread_create(&g.thread, &attr, core_main, NULL);
    pthread_attr_destroy(&attr);
    if (rc != 0) {
        pthread_mutex_destroy(&g.settings_lock);
        pthread_mutex_destroy(&g.lock);
        aos_queue_destroy(&g.events);
        aos_queue_destroy(&g.commands);
        return -1;
    }
    g.started = 1;
    return 0;
}

static int thread_finished(void) {
    pthread_mutex_lock(&g.lock);
    int finished = g.finished;
    pthread_mutex_unlock(&g.lock);
    return finished;
}

static int push_command(const struct command *cmd) {
    return g.started ? aos_queue_push(&g.commands, cmd) : -1;
}

void aos_core_stop(void) {
    if (!g.started) {
        return;
    }
    struct command cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = CORE_CMD_STOP;
    while (push_command(&cmd) != 0 && !thread_finished()) {
        usleep(CORE_TICK_US);
    }
    pthread_join(g.thread, NULL);
    g.started = 0;
    struct aos_core_event event;
    while (aos_queue_pop(&g.events, &event)) {
        free(event.gif_data);
    }
    pthread_mutex_destroy(&g.settings_lock);
    pthread_mutex_destroy(&g.lock);
    aos_queue_destroy(&g.events);
    aos_queue_destroy(&g.commands);
}

int aos_core_next_event(struct aos_core_event *event) {
    return g.started ? aos_queue_pop(&g.events, event) : 0;
}

int aos_core_register(const char *identity, const char *password, const char *server) {
    struct command cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = CORE_CMD_REGISTER;
    copy_text(cmd.address, sizeof(cmd.address), identity);
    copy_text(cmd.password, sizeof(cmd.password), password);
    copy_text(cmd.server, sizeof(cmd.server), server);
    int rc = push_command(&cmd);
    memset(cmd.password, 0, sizeof(cmd.password));
    return rc;
}

static int simple_command(enum command_type type, int id, const char *address) {
    struct command cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = type;
    cmd.id = id;
    copy_text(cmd.address, sizeof(cmd.address), address);
    return push_command(&cmd);
}

int aos_core_unregister(const char *identity) {
    return simple_command(CORE_CMD_UNREGISTER, 0, identity);
}

int aos_core_remove_account(const char *identity) {
    return simple_command(CORE_CMD_REMOVE_ACCOUNT, 0, identity);
}

int aos_core_set_default_account(const char *identity) {
    return simple_command(CORE_CMD_SET_DEFAULT, 0, identity);
}

int aos_core_call(const char *address) {
    return simple_command(CORE_CMD_CALL, 0, address);
}

int aos_core_answer(int call_id) {
    return simple_command(CORE_CMD_ANSWER, call_id, NULL);
}

int aos_core_hangup(int call_id) {
    return simple_command(CORE_CMD_HANGUP, call_id, NULL);
}

int aos_core_play(int call_id, const char *file) {
    struct command cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = CORE_CMD_PLAY;
    cmd.id = call_id;
    copy_text(cmd.text, sizeof(cmd.text), file);
    return push_command(&cmd);
}

int aos_core_snapshot(int call_id, const char *file) {
    struct command cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = CORE_CMD_SNAPSHOT;
    cmd.id = call_id;
    copy_text(cmd.text, sizeof(cmd.text), file);
    return push_command(&cmd);
}

int aos_core_set_video(int call_id, int on) {
    struct command cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = CORE_CMD_VIDEO;
    cmd.id = call_id;
    cmd.flag = on != 0;
    return push_command(&cmd);
}

int aos_core_send_message(const char *peer, const char *text) {
    struct command cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = CORE_CMD_MESSAGE;
    cmd.id = ++g.next_message_id;
    copy_text(cmd.address, sizeof(cmd.address), peer);
    copy_utf8(cmd.text, sizeof(cmd.text), text);
    return push_command(&cmd) == 0 ? cmd.id : -1;
}

int aos_core_open_gif(int id) {
    return simple_command(CORE_CMD_OPEN_GIF, id, "");
}

int aos_core_get_settings(struct aos_core_settings *out) {
    if (!g.started) {
        memset(out, 0, sizeof(*out));
        return -1;
    }
    pthread_mutex_lock(&g.settings_lock);
    int valid = g.settings_valid;
    if (valid) {
        *out = g.settings;
    } else {
        memset(out, 0, sizeof(*out));
    }
    pthread_mutex_unlock(&g.settings_lock);
    return valid ? 0 : -1;
}

int aos_core_get_devices(struct aos_core_devices *out) {
    if (!g.started) {
        memset(out, 0, sizeof(*out));
        return -1;
    }
    pthread_mutex_lock(&g.settings_lock);
    int valid = g.settings_valid;
    if (valid) {
        *out = g.devices;
    } else {
        memset(out, 0, sizeof(*out));
    }
    pthread_mutex_unlock(&g.settings_lock);
    if (valid) {
        refresh_recording_devices(out);
    }
    return valid ? 0 : -1;
}

static int queue_settings(unsigned fields, const struct aos_core_settings *settings, int id) {
    struct command cmd = {.type = CORE_CMD_SETTINGS, .id = id};
    cmd.settings.fields = fields;
    cmd.settings.values = *settings;
    return push_command(&cmd) == 0 ? id : -1;
}

int aos_core_apply_settings(const struct aos_core_settings *base, const struct aos_core_settings *settings) {
    unsigned fields = 0;
    if (strcmp(base->playback, settings->playback) != 0)
        fields |= AOS_SETTING_PLAYBACK;
    if (strcmp(base->ringer, settings->ringer) != 0)
        fields |= AOS_SETTING_RINGER;
    if (strcmp(base->capture, settings->capture) != 0)
        fields |= AOS_SETTING_CAPTURE;
    if (base->mic_gain_db != settings->mic_gain_db)
        fields |= AOS_SETTING_MIC_GAIN;
    if (base->playback_gain_db != settings->playback_gain_db)
        fields |= AOS_SETTING_PLAYBACK_GAIN;
    if (base->echo_cancellation != settings->echo_cancellation)
        fields |= AOS_SETTING_ECHO;
    if (base->encryption != settings->encryption)
        fields |= AOS_SETTING_ENCRYPTION;
    if (base->encryption_mandatory != settings->encryption_mandatory)
        fields |= AOS_SETTING_MANDATORY;
    if (strcmp(base->camera, settings->camera) != 0)
        fields |= AOS_SETTING_CAMERA;
    if (base->send_video != settings->send_video)
        fields |= AOS_SETTING_SEND_VIDEO;
    if (base->download_kbit != settings->download_kbit)
        fields |= AOS_SETTING_DOWNLOAD;
    if (base->sip_port != settings->sip_port)
        fields |= AOS_SETTING_PORT;
    if (strcmp(base->stun_server, settings->stun_server) != 0)
        fields |= AOS_SETTING_STUN;

    g.next_settings_id = g.next_settings_id == INT_MAX ? 1 : g.next_settings_id + 1;
    return queue_settings(fields, settings, g.next_settings_id);
}

int aos_core_set_setting(enum aos_setting_field field, const struct aos_core_settings *settings) {
    return queue_settings(field, settings, 0);
}
