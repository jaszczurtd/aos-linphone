#include "text.h"

#include <ctype.h>
#include <errno.h>
#include <iconv.h>
#include <langinfo.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define NO_CONVERTER ((iconv_t)(-1))

static iconv_t from_utf8 = NO_CONVERTER;
static iconv_t to_utf8 = NO_CONVERTER;
static iconv_t chat_from_utf8 = NO_CONVERTER;

static const struct {
    const char *name;
    const char *utf8;
} emoji[AOS_EMOJI_COUNT] = {
    [AOS_EMOJI_SMILE] = {":smile:", "\xf0\x9f\x99\x82"},
    [AOS_EMOJI_GRIN] = {":grin:", "\xf0\x9f\x98\x80"},
    [AOS_EMOJI_LAUGH] = {":laugh:", "\xf0\x9f\x98\x82"},
    [AOS_EMOJI_WINK] = {":wink:", "\xf0\x9f\x98\x89"},
    [AOS_EMOJI_SAD] = {":sad:", "\xf0\x9f\x98\xa2"},
    [AOS_EMOJI_SURPRISED] = {":surprised:", "\xf0\x9f\x98\xae"},
    [AOS_EMOJI_HEART] = {":heart:", "\xe2\x9d\xa4\xef\xb8\x8f"},
    [AOS_EMOJI_THUMBS_UP] = {":thumbsup:", "\xf0\x9f\x91\x8d"},
    [AOS_EMOJI_THUMBS_DOWN] = {":thumbsdown:", "\xf0\x9f\x91\x8e"},
    [AOS_EMOJI_PARTY] = {":party:", "\xf0\x9f\x8e\x89"},
    [AOS_EMOJI_THANKS] = {":thanks:", "\xf0\x9f\x99\x8f"},
    [AOS_EMOJI_TECHNOLOGIST] = {":technologist:", "\xf0\x9f\x91\xa9\xe2\x80\x8d\xf0\x9f\x92\xbb"},
    [AOS_EMOJI_KISS] = {":kiss:", "\xf0\x9f\x98\x98"},
    [AOS_EMOJI_TONGUE] = {":tongue:", "\xf0\x9f\x98\x9b"},
    [AOS_EMOJI_WINK_TONGUE] = {":winktongue:", "\xf0\x9f\x98\x9c"},
    [AOS_EMOJI_COOL] = {":cool:", "\xf0\x9f\x98\x8e"},
    [AOS_EMOJI_CRY] = {":cry:", "\xf0\x9f\x98\xad"},
    [AOS_EMOJI_BLUSH] = {":blush:", "\xf0\x9f\x98\xb3"},
    [AOS_EMOJI_CONFUSED] = {":confused:", "\xf0\x9f\x98\x95"},
    [AOS_EMOJI_ANGRY] = {":angry:", "\xf0\x9f\x98\xa0"},
    [AOS_EMOJI_EYE_ROLL] = {":eyeroll:", "\xf0\x9f\x99\x84"},
    [AOS_EMOJI_ANGEL] = {":angel:", "\xf0\x9f\x98\x87"},
    [AOS_EMOJI_DEVIL] = {":devil:", "\xf0\x9f\x98\x88"},
    [AOS_EMOJI_ROFL] = {":rofl:", "\xf0\x9f\xa4\xa3"},
    [AOS_EMOJI_HUG] = {":hug:", "\xf0\x9f\xa4\x97"},
    [AOS_EMOJI_CLAP] = {":clap:", "\xf0\x9f\x91\x8f"},
    [AOS_EMOJI_WAVE] = {":wave:", "\xf0\x9f\x91\x8b"},
    [AOS_EMOJI_BEER] = {":beer:", "\xf0\x9f\x8d\xba"},
    [AOS_EMOJI_ROSE] = {":rose:", "\xf0\x9f\x8c\xb9"},
    [AOS_EMOJI_OK_HAND] = {":okhand:", "\xf0\x9f\x91\x8c"},
};

int aos_text_init(void) {
    /* "unknown" from the AROS C library names the system code page. */
    const char *system = nl_langinfo(CODESET);
    char target[64];
    snprintf(target, sizeof(target), "%s//TRANSLIT", system);
    from_utf8 = iconv_open(target, "UTF-8");
    to_utf8 = iconv_open("UTF-8//TRANSLIT", system);
    chat_from_utf8 = iconv_open(system, "UTF-8");
    return from_utf8 != NO_CONVERTER && to_utf8 != NO_CONVERTER ? 0 : -1;
}

void aos_text_cleanup(void) {
    if (from_utf8 != NO_CONVERTER) {
        iconv_close(from_utf8);
        from_utf8 = NO_CONVERTER;
    }
    if (to_utf8 != NO_CONVERTER) {
        iconv_close(to_utf8);
        to_utf8 = NO_CONVERTER;
    }
    if (chat_from_utf8 != NO_CONVERTER) {
        iconv_close(chat_from_utf8);
        chat_from_utf8 = NO_CONVERTER;
    }
}

static void convert(iconv_t cd, const char *in, char *out, size_t out_size) {
    if (out_size == 0) {
        return;
    }
    char *dst = out;
    size_t room = out_size - 1;
    if (cd == NO_CONVERTER) {
        for (; *in != '\0' && room > 0; ++in, --room) {
            *dst++ = ((unsigned char)*in < 0x80) ? *in : '?';
        }
        *dst = '\0';
        return;
    }

    iconv(cd, NULL, NULL, NULL, NULL);
    char *src = (char *)in;
    size_t left = strlen(in);
    while (left > 0) {
        if (iconv(cd, &src, &left, &dst, &room) != (size_t)-1) {
            break;
        }
        /* E2BIG: the output is full; iconv stops before a character that
           does not fit, so the text ends at a character boundary. */
        if ((errno != EILSEQ && errno != EINVAL) || room == 0) {
            break;
        }
        /* An invalid or cut sequence: mark it and go on after its first
           byte. */
        *dst++ = '?';
        --room;
        ++src;
        --left;
    }
    *dst = '\0';
}

void aos_text_from_utf8(const char *in, char *out, size_t out_size) {
    convert(from_utf8, in, out, out_size);
}

void aos_text_to_utf8(const char *in, char *out, size_t out_size) {
    convert(to_utf8, in, out, out_size);
}

const char *aos_text_emoji_name(size_t index) {
    return index < AOS_EMOJI_COUNT ? emoji[index].name : NULL;
}

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static int is_scalar(uint32_t code) {
    return code <= 0x10ffff && (code < 0xd800 || code > 0xdfff);
}

static size_t encode_utf8(uint32_t code, char out[4]) {
    if (code < 0x800) {
        out[0] = (char)(0xc0 | (code >> 6));
        out[1] = (char)(0x80 | (code & 0x3f));
        return 2;
    }
    if (code < 0x10000) {
        out[0] = (char)(0xe0 | (code >> 12));
        out[1] = (char)(0x80 | ((code >> 6) & 0x3f));
        out[2] = (char)(0x80 | (code & 0x3f));
        return 3;
    }
    out[0] = (char)(0xf0 | (code >> 18));
    out[1] = (char)(0x80 | ((code >> 12) & 0x3f));
    out[2] = (char)(0x80 | ((code >> 6) & 0x3f));
    out[3] = (char)(0x80 | (code & 0x3f));
    return 4;
}

static size_t parse_code(const char *in, char utf8[4], size_t *bytes) {
    if (strncmp(in, "[U+", 3) != 0) {
        return 0;
    }
    uint32_t code = 0;
    size_t n = 3;
    for (; n < 9; ++n) {
        int digit = hex_digit(in[n]);
        if (digit < 0) {
            break;
        }
        code = code * 16 + (unsigned)digit;
    }
    if (in[n] != ']' || code < 0x80 || !is_scalar(code)) {
        return 0;
    }
    *bytes = encode_utf8(code, utf8);
    return n + 1;
}

/* Bracketed names delimit themselves. Other shortcuts need trailing
   punctuation or whitespace, and word-like ones need a left boundary too. */
static size_t emoji_shortcut(const char *in, unsigned char previous, size_t *face) {
    static const struct {
        const char *shortcut;
        enum aos_emoji face;
    } aliases[] = {
        {":D:", AOS_EMOJI_GRIN},
        {":-D", AOS_EMOJI_GRIN},
        {":D", AOS_EMOJI_GRIN},
        {":-)", AOS_EMOJI_SMILE},
        {":)", AOS_EMOJI_SMILE},
        {";-)", AOS_EMOJI_WINK},
        {";)", AOS_EMOJI_WINK},
        {":()", AOS_EMOJI_SURPRISED},
        {":-O", AOS_EMOJI_SURPRISED},
        {":O", AOS_EMOJI_SURPRISED},
        {":-o", AOS_EMOJI_SURPRISED},
        {":o", AOS_EMOJI_SURPRISED},
        {":-(", AOS_EMOJI_SAD},
        {":(", AOS_EMOJI_SAD},
        {":-*", AOS_EMOJI_KISS},
        {":*", AOS_EMOJI_KISS},
        {":-P", AOS_EMOJI_TONGUE},
        {":-p", AOS_EMOJI_TONGUE},
        {":P", AOS_EMOJI_TONGUE},
        {":p", AOS_EMOJI_TONGUE},
        {";-P", AOS_EMOJI_WINK_TONGUE},
        {";-p", AOS_EMOJI_WINK_TONGUE},
        {";P", AOS_EMOJI_WINK_TONGUE},
        {";p", AOS_EMOJI_WINK_TONGUE},
        {"B-)", AOS_EMOJI_COOL},
        {"B)", AOS_EMOJI_COOL},
        {"8-)", AOS_EMOJI_COOL},
        {":'-(", AOS_EMOJI_CRY},
        {":'(", AOS_EMOJI_CRY},
        {":-/", AOS_EMOJI_CONFUSED},
        {":/", AOS_EMOJI_CONFUSED},
        {">:-(", AOS_EMOJI_ANGRY},
        {">:(", AOS_EMOJI_ANGRY},
        {"O:-)", AOS_EMOJI_ANGEL},
        {"O:)", AOS_EMOJI_ANGEL},
        {">:-)", AOS_EMOJI_DEVIL},
        {">:)", AOS_EMOJI_DEVIL},
        {"xD", AOS_EMOJI_LAUGH},
        {"XD", AOS_EMOJI_LAUGH},
        {"<3", AOS_EMOJI_HEART},
        {"<cmok>", AOS_EMOJI_KISS},
        {"<calus>", AOS_EMOJI_KISS},
        {"<całus>", AOS_EMOJI_KISS},
        {"<buziak>", AOS_EMOJI_KISS},
        {"<jezyk>", AOS_EMOJI_TONGUE},
        {"<język>", AOS_EMOJI_TONGUE},
        {"<cool>", AOS_EMOJI_COOL},
        {"<beczy>", AOS_EMOJI_CRY},
        {"<zawstydzony>", AOS_EMOJI_BLUSH},
        {"<kwasny>", AOS_EMOJI_CONFUSED},
        {"<wsciekly>", AOS_EMOJI_ANGRY},
        {"<wściekły>", AOS_EMOJI_ANGRY},
        {"<zly>", AOS_EMOJI_ANGRY},
        {"<zły>", AOS_EMOJI_ANGRY},
        {"<oczy>", AOS_EMOJI_EYE_ROLL},
        {"<aniolek>", AOS_EMOJI_ANGEL},
        {"<aniołek>", AOS_EMOJI_ANGEL},
        {"<diabelek>", AOS_EMOJI_DEVIL},
        {"<lol>", AOS_EMOJI_LAUGH},
        {"<lol2>", AOS_EMOJI_LAUGH},
        {"<rotfl>", AOS_EMOJI_ROFL},
        {"<rotfl2>", AOS_EMOJI_ROFL},
        {"<przytul>", AOS_EMOJI_HUG},
        {"<brawo>", AOS_EMOJI_CLAP},
        {"<papa>", AOS_EMOJI_WAVE},
        {"<papapa>", AOS_EMOJI_WAVE},
        {"<piwo>", AOS_EMOJI_BEER},
        {"<kwiatek>", AOS_EMOJI_ROSE},
        {"<ok>", AOS_EMOJI_OK_HAND},
        {"<spoko>", AOS_EMOJI_THUMBS_UP},
        {"<serce>", AOS_EMOJI_HEART},
        {"<jupi>", AOS_EMOJI_PARTY},
        {"<wow>", AOS_EMOJI_SURPRISED},
    };
    unsigned char first = (unsigned char)*in;
    if (first == 0 || strchr(":;B8OxX<>", first) == NULL ||
        (isalnum(first) && (isalnum(previous) || previous == '_' || previous >= 0x80))) {
        return 0;
    }
    for (size_t i = 0; i < sizeof(aliases) / sizeof(aliases[0]); ++i) {
        const char *shortcut = aliases[i].shortcut;
        size_t len = strlen(shortcut);
        if (strncmp(in, shortcut, len) != 0) {
            continue;
        }
        unsigned char next = (unsigned char)in[len];
        if (shortcut[len - 1] == '>' || isspace(next) || strchr(".,!?;:<", next) != NULL) {
            *face = aliases[i].face;
            return len;
        }
    }
    return 0;
}

int aos_text_expand_emoji(const char *in, char *out, size_t out_size) {
    if (out_size == 0) {
        return -1;
    }
    const char *input = in;
    char *dst = out;
    size_t room = out_size - 1;
    while (*in != '\0') {
        int escaped = *in == '\\';
        const char *start = in + escaped;
        const char *value = in;
        size_t bytes = 1, used = 0;
        char utf8[4];
        size_t face;
        used = emoji_shortcut(start, in == input ? 0 : (unsigned char)in[-1], &face);
        if (used != 0) {
            value = emoji[face].utf8;
            bytes = strlen(value);
        } else if (*start == ':') {
            for (size_t i = 0; i < AOS_EMOJI_COUNT; ++i) {
                size_t len = strlen(emoji[i].name);
                if (strncmp(start, emoji[i].name, len) == 0) {
                    value = emoji[i].utf8;
                    bytes = strlen(value);
                    used = len;
                    break;
                }
            }
        } else if (*start == '[') {
            used = parse_code(start, utf8, &bytes);
            if (used != 0) {
                value = utf8;
            }
        }
        if (used != 0 && escaped) {
            value = start;
            bytes = used;
        }
        if (bytes > room) {
            out[0] = '\0';
            return -1;
        }
        memcpy(dst, value, bytes);
        dst += bytes;
        room -= bytes;
        in += used != 0 ? used + escaped : 1;
    }
    *dst = '\0';
    return 0;
}

static size_t decode_utf8(const char *in, uint32_t *code) {
    unsigned char first = (unsigned char)in[0];
    if (first < 0x80) {
        *code = first;
        return 1;
    }
    *code = 0xfffd;
    if (first < 0xc2 || first > 0xf4) {
        return 1;
    }
    size_t len = first < 0xe0 ? 2 : first < 0xf0 ? 3
                                                 : 4;
    uint32_t value = first & (0x7f >> len);
    for (size_t i = 1; i < len; ++i) {
        unsigned char next = (unsigned char)in[i];
        if ((next & 0xc0) != 0x80) {
            return 1;
        }
        value = (value << 6) | (next & 0x3f);
    }
    if (!is_scalar(value) || (len == 3 && value < 0x800) || (len == 4 && value < 0x10000)) {
        return 1;
    }
    *code = value;
    return len;
}

static int chat_local_char(const char *in, size_t bytes, char *out) {
    if (chat_from_utf8 == NO_CONVERTER) {
        return 0;
    }
    char *src = (char *)in;
    size_t room = 1;
    iconv(chat_from_utf8, NULL, NULL, NULL, NULL);
    return iconv(chat_from_utf8, &src, &bytes, &out, &room) == 0 && bytes == 0 && room == 0;
}

static const char *display_emoji(size_t index, const char *const *icons) {
    return icons != NULL && icons[index] != NULL ? icons[index] : emoji[index].name;
}

void aos_text_chat_display(const char *in, char *out, size_t out_size, const char *const icons[AOS_EMOJI_COUNT]) {
    if (out_size == 0) {
        return;
    }
    const char *input = in;
    while (*in != '\0') {
        const char *value = NULL;
        char local[sizeof("[U+FFFFFFFF]")];
        size_t face;
        size_t used = emoji_shortcut(in, in == input ? 0 : (unsigned char)in[-1], &face);
        if (used != 0) {
            value = display_emoji(face, icons);
        } else if ((unsigned char)*in >= 0x80) {
            for (size_t i = 0; i < AOS_EMOJI_COUNT; ++i) {
                size_t len = strlen(emoji[i].utf8);
                if (len > (value != NULL ? used : 0) && strncmp(in, emoji[i].utf8, len) == 0) {
                    value = display_emoji(i, icons);
                    used = len;
                }
            }
            if (value == NULL) {
                uint32_t code;
                used = decode_utf8(in, &code);
                if (chat_local_char(in, used, local)) {
                    local[1] = '\0';
                } else {
                    snprintf(local, sizeof(local), "[U+%04lX]", (unsigned long)code);
                }
                value = local;
            }
        } else {
            used = 1;
            local[0] = (unsigned char)*in < 0x20 ? ' ' : *in;
            local[1] = '\0';
            value = local;
        }
        size_t len = strlen(value);
        if (len >= out_size) {
            break;
        }
        memcpy(out, value, len);
        out += len;
        out_size -= len;
        in += used;
    }
    *out = '\0';
}
