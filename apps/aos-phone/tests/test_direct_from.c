/*
 * Test of the local address of direct calls and messages, made without an
 * account. The peer answers a message at its From address, so From must
 * hold the local address that the peer can reach.
 *
 * liblinphone guesses that address from the route to a public host. On a
 * network without a default route that guess is the loopback address,
 * though the peer on the local network is reachable. With the peer given
 * by its IP address, the From of a message and of a call holds the local
 * address routed to the peer instead (patch 0017 of the SDK).
 *
 * The peer is a UDP socket of this program on 127.0.0.1, which records the
 * requests it gets. With a default route the guessed address is another
 * one, so the checks fail without the patch.
 *
 * Checked: the basic chat room for the peer (as aos-phone creates it) has
 * the local address routed to the peer, and so has the From of the
 * MESSAGE and of the INVITE that reach the peer; a peer given by name
 * keeps the guessed address; a primary contact set by hand
 * (guess_hostname off) stays as it is.
 *
 * Needs the belr grammars in share/belr/grammars next to the program.
 */
#include "aos_test.h"

#include "aos/net.h"

#include <linphone/core.h>
#include <linphone/factory.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define TIMEOUT_MS 5000
#define DATA_DIR   "T:aos-test-direct-from"

static LinphoneCore *core;
static int peer_socket = -1;
static int peer_port;

/* Binds the peer's UDP socket on 127.0.0.1 with a free port. */
static int open_peer(void) {
    peer_socket = socket(AF_INET, SOCK_DGRAM, 0);
    if (peer_socket < 0) {
        return -1;
    }
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t len = sizeof(addr);
    if (bind(peer_socket, (struct sockaddr *)&addr, sizeof(addr)) != 0 ||
        getsockname(peer_socket, (struct sockaddr *)&addr, &len) != 0) {
        return -1;
    }
    peer_port = ntohs(addr.sin_port);
    return 0;
}

/* Runs the core until the peer gets a request with the given method and
   copies the host part of its From header into host; 0 when one came. */
static int wait_request_from(const char *method, char *host, size_t host_size) {
    char packet[4096];
    size_t method_len = strlen(method);
    long start = aos_test_now_ms();
    while (aos_test_now_ms() - start < TIMEOUT_MS) {
        linphone_core_iterate(core);
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(peer_socket, &fds);
        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 50000;
        if (select(peer_socket + 1, &fds, NULL, NULL, &tv) <= 0) {
            continue;
        }
        ssize_t got = recv(peer_socket, packet, sizeof(packet) - 1, 0);
        if (got <= 0) {
            continue;
        }
        packet[got] = '\0';
        if (strncmp(packet, method, method_len) != 0 || packet[method_len] != ' ') {
            continue; /* another request, e.g. the MESSAGE sent again */
        }
        const char *from = strstr(packet, "\r\nFrom:");
        const char *eol = from != NULL ? strstr(from + 2, "\r\n") : NULL;
        const char *at = from != NULL ? strchr(from, '@') : NULL;
        if (at == NULL || (eol != NULL && at > eol)) {
            return -1;
        }
        size_t n = strcspn(at + 1, ":;>\r\n");
        if (n >= host_size) {
            return -1;
        }
        memcpy(host, at + 1, n);
        host[n] = '\0';
        return 0;
    }
    return -1;
}

/* The basic chat room for peer that aos-phone creates. */
static LinphoneChatRoom *basic_chat_room(const LinphoneAddress *peer) {
    LinphoneConferenceParams *params = linphone_core_create_conference_params_2(core, NULL);
    linphone_conference_params_enable_chat(params, TRUE);
    linphone_conference_params_enable_group(params, FALSE);
    linphone_chat_params_set_backend(linphone_conference_params_get_chat_params(params), LinphoneChatRoomBackendBasic);
    bctbx_list_t *participants = bctbx_list_append(NULL, (void *)peer);
    LinphoneChatRoom *room = linphone_core_create_chat_room_7(core, params, participants);
    bctbx_list_free(participants);
    linphone_conference_params_unref(params);
    return room;
}

/* Copies the host part of the chat room's local address; "" without one. */
static void room_local_host(LinphoneChatRoom *room, char *host, size_t host_size) {
    const LinphoneAddress *local = room != NULL ? linphone_chat_room_get_local_address(room) : NULL;
    const char *domain = local != NULL ? linphone_address_get_domain(local) : NULL;
    snprintf(host, host_size, "%s", domain != NULL ? domain : "");
}

static void test_message(const LinphoneAddress *peer) {
    char host[64];
    LinphoneChatRoom *room = basic_chat_room(peer);
    room_local_host(room, host, sizeof(host));
    printf("info: local address of the chat room: %s\n", host);
    AOS_CHECK(strcmp(host, "127.0.0.1") == 0, "the chat room has the local address routed to the peer");
    if (room == NULL) {
        return;
    }
    LinphoneChatMessage *message = linphone_chat_room_create_message_from_utf8(room, "hello");
    linphone_chat_message_send(message);
    int got = wait_request_from("MESSAGE", host, sizeof(host));
    printf("info: From of the MESSAGE: %s\n", got == 0 ? host : "(none)");
    AOS_CHECK(got == 0 && strcmp(host, "127.0.0.1") == 0,
              "the MESSAGE reaches the peer with the local address routed to it in From");
    linphone_chat_message_unref(message);
    linphone_chat_room_unref(room);
}

static void test_call(const LinphoneAddress *peer) {
    char host[64];
    LinphoneCallParams *params = linphone_core_create_call_params(core, NULL);
    linphone_call_params_enable_video(params, FALSE);
    LinphoneCall *call = linphone_core_invite_address_with_params(core, peer, params);
    linphone_call_params_unref(params);
    AOS_CHECK(call != NULL, "the call starts");
    if (call == NULL) {
        return;
    }
    linphone_call_ref(call);
    int got = wait_request_from("INVITE", host, sizeof(host));
    printf("info: From of the INVITE: %s\n", got == 0 ? host : "(none)");
    AOS_CHECK(got == 0 && strcmp(host, "127.0.0.1") == 0,
              "the INVITE reaches the peer with the local address routed to it in From");
    linphone_call_terminate(call);
    long start = aos_test_now_ms();
    while (linphone_call_get_state(call) != LinphoneCallStateReleased && aos_test_now_ms() - start < TIMEOUT_MS) {
        linphone_core_iterate(core);
        aos_test_sleep_ms(20);
    }
    AOS_CHECK(linphone_call_get_state(call) == LinphoneCallStateReleased, "the call ends");
    linphone_call_unref(call);
}

/* Copies the host part of the local address of the chat room for uri. */
static void local_host_for(LinphoneFactory *factory, const char *uri, char *host, size_t host_size) {
    LinphoneAddress *peer = linphone_factory_create_address(factory, uri);
    LinphoneChatRoom *room = peer != NULL ? basic_chat_room(peer) : NULL;
    room_local_host(room, host, host_size);
    if (room != NULL) {
        linphone_chat_room_unref(room);
    }
    if (peer != NULL) {
        linphone_address_unref(peer);
    }
}

/* A peer given by name keeps the guessed local address. */
static void test_named_peer(LinphoneFactory *factory, const char *guessed) {
    char host[64];
    local_host_for(factory, "sip:peer@aos-test.invalid", host, sizeof(host));
    printf("info: local address of the chat room with a named peer: %s\n", host);
    AOS_CHECK(strcmp(host, guessed) == 0, "a peer given by name keeps the guessed local address");
}

/* With guess_hostname off, the primary contact set by hand is used as it is. */
static void test_contact_by_hand(LinphoneFactory *factory) {
    char host[64], uri[64];
    linphone_core_set_primary_contact(core, "sip:aos@192.0.2.1");
    linphone_core_set_guess_hostname(core, FALSE);
    snprintf(uri, sizeof(uri), "sip:other@127.0.0.1:%d", peer_port + 1);
    local_host_for(factory, uri, host, sizeof(host));
    printf("info: local address with the contact set by hand: %s\n", host);
    AOS_CHECK(strcmp(host, "192.0.2.1") == 0, "a primary contact set by hand stays as it is");
}

static int create_core(LinphoneFactory *factory) {
    linphone_factory_set_top_resources_dir(factory, "PROGDIR:share"); /* as aos-phone */
    mkdir(DATA_DIR, 0755);
    linphone_factory_set_data_dir(factory, DATA_DIR);
    linphone_factory_set_config_dir(factory, DATA_DIR);
    linphone_factory_set_download_dir(factory, DATA_DIR);
    linphone_factory_set_cache_dir(factory, DATA_DIR);
    linphone_logging_service_set_log_level(linphone_logging_service_get(), LinphoneLogLevelError);
    core = linphone_factory_create_core_3(factory, NULL, NULL, NULL);
    if (core == NULL) {
        return -1;
    }
    linphone_core_enable_ipv6(core, FALSE);
    linphone_core_set_use_files(core, TRUE);
    linphone_core_enable_video_capture(core, FALSE);
    linphone_core_enable_video_display(core, FALSE);
    LinphoneTransports *transports = linphone_factory_create_transports(factory);
    linphone_transports_set_udp_port(transports, LC_SIP_TRANSPORT_RANDOM);
    linphone_transports_set_tcp_port(transports, LC_SIP_TRANSPORT_DISABLED);
    linphone_transports_set_tls_port(transports, LC_SIP_TRANSPORT_DISABLED);
    linphone_core_set_transports(core, transports);
    linphone_transports_unref(transports);
    return linphone_core_start(core);
}

int main(void) {
    AOS_CHECK(aos_net_status() == 0, "bsdsocket.library opened before main()");
    if (aos_net_status() != 0) {
        return aos_test_result();
    }
    LinphoneFactory *factory = linphone_factory_get();
    AOS_CHECK(open_peer() == 0, "the peer's UDP socket listens on 127.0.0.1");
    AOS_CHECK(create_core(factory) == 0, "a core without an account starts");
    if (peer_socket < 0 || core == NULL) {
        return aos_test_result();
    }

    LinphoneAddress *contact = linphone_core_get_primary_contact_address(core);
    char guessed[64];
    snprintf(guessed, sizeof(guessed), "%s", contact != NULL ? linphone_address_get_domain(contact) : "");
    printf("info: guessed local address: %s%s\n", guessed,
           strcmp(guessed, "127.0.0.1") == 0 ? " (no default route: the checks cannot fail)" : "");
    if (contact != NULL) {
        linphone_address_unref(contact);
    }

    char uri[64];
    snprintf(uri, sizeof(uri), "sip:peer@127.0.0.1:%d", peer_port);
    LinphoneAddress *peer = linphone_factory_create_address(factory, uri);
    AOS_CHECK(peer != NULL, "the peer's address parses");
    if (peer != NULL) {
        test_message(peer);
        test_call(peer);
        linphone_address_unref(peer);
    }
    test_named_peer(factory, guessed);
    test_contact_by_hand(factory);

    linphone_core_stop(core);
    linphone_core_unref(core);
    close(peer_socket);
    rmdir(DATA_DIR); /* when the core left nothing in it */
    return aos_test_result();
}
