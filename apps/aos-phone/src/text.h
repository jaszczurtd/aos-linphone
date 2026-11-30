/*
 * text - conversion between the UTF-8 of SIP messages and the 8-bit code
 * page of the system, which Zune displays and the keyboard produces.
 *
 * Characters the code page lacks become '?'. Both functions always end the
 * output with a NUL and cut it at a character boundary when it does not fit.
 */
#ifndef AOS_PHONE_TEXT_H
#define AOS_PHONE_TEXT_H

#include <stddef.h>

/* Opens the converters. Returns 0, or -1 when the system code page is
   unknown to the converter; the functions then copy only ASCII. */
int aos_text_init(void);

void aos_text_cleanup(void);

void aos_text_from_utf8(const char *in, char *out, size_t out_size);

void aos_text_to_utf8(const char *in, char *out, size_t out_size);

/* The picker labels and the spelling used in the editable chat draft. */
const char *aos_text_emoji_name(size_t index);

enum aos_emoji {
    AOS_EMOJI_SMILE,
    AOS_EMOJI_GRIN,
    AOS_EMOJI_LAUGH,
    AOS_EMOJI_WINK,
    AOS_EMOJI_SAD,
    AOS_EMOJI_SURPRISED,
    AOS_EMOJI_HEART,
    AOS_EMOJI_THUMBS_UP,
    AOS_EMOJI_THUMBS_DOWN,
    AOS_EMOJI_PARTY,
    AOS_EMOJI_THANKS,
    AOS_EMOJI_TECHNOLOGIST,
    AOS_EMOJI_KISS,
    AOS_EMOJI_TONGUE,
    AOS_EMOJI_WINK_TONGUE,
    AOS_EMOJI_COOL,
    AOS_EMOJI_CRY,
    AOS_EMOJI_BLUSH,
    AOS_EMOJI_CONFUSED,
    AOS_EMOJI_ANGRY,
    AOS_EMOJI_EYE_ROLL,
    AOS_EMOJI_ANGEL,
    AOS_EMOJI_DEVIL,
    AOS_EMOJI_ROFL,
    AOS_EMOJI_HUG,
    AOS_EMOJI_CLAP,
    AOS_EMOJI_WAVE,
    AOS_EMOJI_BEER,
    AOS_EMOJI_ROSE,
    AOS_EMOJI_OK_HAND,
    AOS_EMOJI_COUNT,
};

/* Expand emoji spellings in a UTF-8 draft. Returns -1 if the result does
   not fit, so the caller can keep the draft instead of sending a fragment. */
int aos_text_expand_emoji(const char *in, char *out, size_t out_size);

/* Convert a chat line for MUI, spelling out characters the code page lacks.
   icons holds the list's trusted image escapes, or NULL for text spellings.
   Each spelling or image escape is added whole. */
void aos_text_chat_display(const char *in, char *out, size_t out_size, const char *const icons[AOS_EMOJI_COUNT]);

/* The longest display spelling of a single Unicode character, in bytes. */
#define AOS_TEXT_CHAT_DISPLAY_FACTOR 10

#endif
