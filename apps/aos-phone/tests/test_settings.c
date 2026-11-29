/*
 * Tests of the settings as text, which the ARexx commands SETTINGS, SET
 * and DEVICES use: the format, devices chosen by a part of their id among
 * those that can do the job, the ranges of numbers, switches, settings a
 * tool type fixes, and settings left as they were after a refused value.
 */
#include "aos_test.h"
#include "settings_text.h"

#include <string.h>

static struct aos_core_devices devices;
static struct aos_core_settings settings;

static void add_sound(const char *id, const char *name, int plays, int records) {
    struct aos_core_sound_device *d = &devices.sound[devices.sound_count++];
    snprintf(d->id, sizeof(d->id), "%s", id);
    snprintf(d->driver, sizeof(d->driver), "AHI");
    snprintf(d->name, sizeof(d->name), "%s", name);
    d->plays = plays;
    d->records = records;
}

static void setup(void) {
    memset(&devices, 0, sizeof(devices));
    add_sound("AHI: unit 0 [Unknown]", "unit 0", 1, 1);
    add_sound("AHI: unit 1 [Unknown]", "unit 1", 1, 1);
    add_sound("AHI: unit 2 [Unknown]", "unit 2", 1, 0);
    snprintf(devices.cameras[devices.camera_count++], AOS_CORE_ADDR_MAX, "Mire: Mire (synthetic moving picture)");
    snprintf(devices.cameras[devices.camera_count++], AOS_CORE_ADDR_MAX, "VHI: uvc0.vhi");

    memset(&settings, 0, sizeof(settings));
    snprintf(settings.playback, sizeof(settings.playback), "AHI: unit 0 [Unknown]");
    snprintf(settings.ringer, sizeof(settings.ringer), "AHI: unit 0 [Unknown]");
    snprintf(settings.capture, sizeof(settings.capture), "AHI: unit 0 [Unknown]");
    settings.echo_cancellation = 1;
    settings.encryption = AOS_ENCRYPTION_SRTP;
    snprintf(settings.camera, sizeof(settings.camera), "VHI: uvc0.vhi");
    settings.send_video = 1;
    settings.download_kbit = 512;
}

static void test_format(void) {
    char text[1024];
    setup();
    settings.locked = AOS_LOCK_PORT | AOS_LOCK_STUN;
    settings.sip_port = 5060;
    aos_settings_format(&settings, text, sizeof(text));
    AOS_CHECK(strcmp(text, "playback=AHI: unit 0 [Unknown]|ringer=AHI: unit 0 [Unknown]|capture=AHI: unit 0 "
                           "[Unknown]|micgain=0|playgain=0|echo=1|encryption=srtp|mandatory=0|camera=VHI: "
                           "uvc0.vhi|video=1|downloadbw=512|port=5060|stun=|locked=port,stun") == 0,
              "format: every setting and the locked ones in order");
    char small[16];
    aos_settings_format(&settings, small, sizeof(small));
    AOS_CHECK(strlen(small) == sizeof(small) - 1 && strncmp(small, "playback=AHI: u", 15) == 0,
              "format: cut to the buffer, still terminated");

    aos_settings_format_devices(&devices, text, sizeof(text));
    AOS_CHECK(strcmp(text, "sound AHI: unit 0 [Unknown] play,record|sound AHI: unit 1 [Unknown] play,record|"
                           "sound AHI: unit 2 [Unknown] play|camera Mire: Mire (synthetic moving picture)|"
                           "camera VHI: uvc0.vhi") == 0,
              "format: devices with what they can do, then the cameras");
}

static const char *set_setting(const char *key, const char *value) {
    return aos_settings_set(&settings, &devices, key, value, NULL);
}

static int unchanged(const struct aos_core_settings *before) {
    return memcmp(before, &settings, sizeof(settings)) == 0;
}

static void test_set(void) {
    struct aos_core_settings before;
    setup();
    AOS_CHECK(set_setting("playback", "unit 1") == NULL &&
                  strcmp(settings.playback, "AHI: unit 1 [Unknown]") == 0,
              "set: a sound device by a part of its id");
    AOS_CHECK(set_setting("RINGER", "AHI: unit 2 [Unknown]") == NULL &&
                  strcmp(settings.ringer, "AHI: unit 2 [Unknown]") == 0,
              "set: a sound device by its id, the key in any case");
    before = settings;
    AOS_CHECK(set_setting("playback", "unit") != NULL && unchanged(&before),
              "set: a part of several ids chooses none");
    AOS_CHECK(set_setting("capture", "unit 2") != NULL && unchanged(&before),
              "set: the microphone only among devices that record");
    AOS_CHECK(set_setting("capture", "UNIT 1") == NULL &&
                  strcmp(settings.capture, "AHI: unit 1 [Unknown]") == 0,
              "set: a part of an id in any case");

    AOS_CHECK(set_setting("micgain", "-30") == NULL && settings.mic_gain_db == -30 &&
                  set_setting("playgain", "30") == NULL && settings.playback_gain_db == 30,
              "set: gains at both ends of the range");
    before = settings;
    AOS_CHECK(set_setting("micgain", "31") != NULL &&
                  set_setting("playgain", "-31") != NULL &&
                  set_setting("micgain", "5x") != NULL &&
                  set_setting("micgain", "") != NULL && unchanged(&before),
              "set: gains beyond the range or not numbers are refused");

    AOS_CHECK(set_setting("echo", "OFF") == NULL && settings.echo_cancellation == 0 &&
                  set_setting("echo", "yes") == NULL && settings.echo_cancellation == 1 &&
                  set_setting("video", "0") == NULL && settings.send_video == 0 &&
                  set_setting("mandatory", "on") == NULL &&
                  settings.encryption_mandatory == 1,
              "set: switches as ON/OFF, YES/NO and 1/0");
    before = settings;
    AOS_CHECK(set_setting("echo", "maybe") != NULL && unchanged(&before),
              "set: another word is no switch");

    AOS_CHECK(set_setting("encryption", "none") == NULL &&
                  settings.encryption == AOS_ENCRYPTION_NONE &&
                  set_setting("encryption", "SRTP") == NULL &&
                  settings.encryption == AOS_ENCRYPTION_SRTP,
              "set: encryption NONE and SRTP");
    before = settings;
    AOS_CHECK(set_setting("encryption", "zrtp") != NULL && unchanged(&before),
              "set: encryption the build lacks is refused");

    AOS_CHECK(set_setting("camera", "mire") == NULL &&
                  strcmp(settings.camera, "Mire: Mire (synthetic moving picture)") == 0,
              "set: a camera by a part of its id");
    AOS_CHECK(set_setting("port", "65535") == NULL && settings.sip_port == 65535 &&
                  set_setting("port", "0") == NULL && settings.sip_port == 0,
              "set: the highest port, and 0 for a random one");
    AOS_CHECK(set_setting("downloadbw", "0") == NULL && settings.download_kbit == 0,
              "set: no bandwidth limit");
    before = settings;
    AOS_CHECK(set_setting("port", "65536") != NULL &&
                  set_setting("port", "-1") != NULL &&
                  set_setting("downloadbw", "-5") != NULL &&
                  set_setting("downloadbw", "1000001") != NULL && unchanged(&before),
              "set: a port beyond 65535, a limit beyond the window's and negative numbers are refused");

    AOS_CHECK(set_setting("stun", "stun.linphone.org") == NULL &&
                  strcmp(settings.stun_server, "stun.linphone.org") == 0 &&
                  set_setting("stun", "") == NULL && settings.stun_server[0] == '\0',
              "set: a STUN server, and none");
    before = settings;
    AOS_CHECK(set_setting("stun", "stun linphone") != NULL &&
                  set_setting("volume", "3") != NULL && unchanged(&before),
              "set: a STUN server with a blank and an unknown key are refused");
}

static void test_locked(void) {
    setup();
    settings.locked = AOS_LOCK_PORT | AOS_LOCK_CAMERA | AOS_LOCK_CAPTURE | AOS_LOCK_ECHO | AOS_LOCK_STUN;
    struct aos_core_settings before = settings;
    AOS_CHECK(set_setting("port", "5060") != NULL &&
                  set_setting("camera", "mire") != NULL &&
                  set_setting("capture", "unit 1") != NULL &&
                  set_setting("echo", "off") != NULL &&
                  set_setting("stun", "stun.linphone.org") != NULL && unchanged(&before),
              "set: settings fixed for this start are refused");
    AOS_CHECK(set_setting("playback", "unit 1") == NULL,
              "set: the settings no tool type fixes still change");
}

static void test_explicit_field(void) {
    setup();
    enum aos_setting_field field = 0;
    AOS_CHECK(aos_settings_set(&settings, &devices, "video", "on", &field) == NULL &&
                  field == AOS_SETTING_SEND_VIDEO && settings.send_video == 1,
              "set: an explicit value matching the current value still identifies its field");
}

int main(void) {
    test_format();
    test_set();
    test_locked();
    test_explicit_field();
    return aos_test_result();
}
