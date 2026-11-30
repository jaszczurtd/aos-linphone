#ifndef AOS_PHONE_CONTACTS_H
#define AOS_PHONE_CONTACTS_H

#include "core.h"

#include <stddef.h>

#define AOS_CONTACTS_MAX     64
#define AOS_CONTACT_NAME_MAX 128

struct aos_contact {
    char name[AOS_CONTACT_NAME_MAX];
    char address[AOS_CORE_ADDR_MAX];
};

struct aos_contacts {
    size_t count;
    struct aos_contact entries[AOS_CONTACTS_MAX];
};

/* Contacts are UTF-8. A name is optional but an address is required. */
int aos_contact_valid(const struct aos_contact *contact);

/* Return zero on success. A missing address book is an empty one. */
int aos_contacts_load(const char *data_dir, struct aos_contacts *book);
int aos_contacts_save(const char *data_dir, const struct aos_contacts *book);

#endif
