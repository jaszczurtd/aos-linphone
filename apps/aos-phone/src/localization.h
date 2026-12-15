#ifndef AOS_PHONE_LOCALIZATION_H
#define AOS_PHONE_LOCALIZATION_H

enum aos_message_id {
#define AOS_MESSAGE(id, number, english) id = number,
#include "aos-phone-messages.inc"
#undef AOS_MESSAGE
};

/* Call after aos_text_init(), and close after disposing the interface. */
void aos_localization_open(void);
void aos_localization_close(void);

const char *aos_english(enum aos_message_id id);
const char *aos_message(enum aos_message_id id); /* UTF-8 */
const char *aos_label(enum aos_message_id id);   /* system code page */

#endif
