#include "contacts.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

struct paths {
    char book[512];
    char backup[512];
    char temporary[512];
};

static int make_paths(struct paths *paths, const char *dir) {
    size_t len = strlen(dir);
    const char *slash = len == 0 || dir[len - 1] == ':' || dir[len - 1] == '/' ? "" : "/";
    int n = snprintf(paths->book, sizeof(paths->book), "%s%scontacts.tsv", dir, slash);
    if (n < 0 || (size_t)n + sizeof(".tmp") > sizeof(paths->book)) {
        return -1;
    }
    snprintf(paths->backup, sizeof(paths->backup), "%.*s.bak", n, paths->book);
    snprintf(paths->temporary, sizeof(paths->temporary), "%.*s.tmp", n, paths->book);
    return 0;
}

static int plain_text(const char *value, size_t size) {
    for (size_t i = 0; i < size; ++i) {
        unsigned char ch = (unsigned char)value[i];
        if (ch == '\0') {
            return 1;
        }
        if (ch < 0x20 || ch == 0x7f) {
            return 0;
        }
    }
    return 0;
}

int aos_contact_valid(const struct aos_contact *contact) {
    return plain_text(contact->name, sizeof(contact->name)) && plain_text(contact->address, sizeof(contact->address)) &&
           contact->address[strspn(contact->address, " ")] != '\0';
}

static int read_book(FILE *file, struct aos_contacts *book) {
    char line[AOS_CONTACT_NAME_MAX + AOS_CORE_ADDR_MAX + 1];
    while (fgets(line, sizeof(line), file) != NULL) {
        char *end = strchr(line, '\n');
        if (end == NULL || book->count == AOS_CONTACTS_MAX) {
            return -1;
        }
        *end = '\0';
        if (end > line && end[-1] == '\r') {
            end[-1] = '\0';
        }
        char *address = strchr(line, '\t');
        if (address == NULL) {
            return -1;
        }
        *address++ = '\0';
        struct aos_contact *entry = &book->entries[book->count];
        if (strlen(line) >= sizeof(entry->name) || strlen(address) >= sizeof(entry->address)) {
            return -1;
        }
        strcpy(entry->name, line);
        strcpy(entry->address, address);
        if (!aos_contact_valid(entry)) {
            return -1;
        }
        ++book->count;
    }
    return ferror(file) ? -1 : 0;
}

int aos_contacts_load(const char *data_dir, struct aos_contacts *book) {
    struct paths paths;
    if (make_paths(&paths, data_dir) != 0) {
        return -1;
    }
    book->count = 0;
    FILE *file = fopen(paths.book, "r");
    if (file == NULL && errno == ENOENT) {
        file = fopen(paths.backup, "r");
    }
    if (file == NULL) {
        return errno == ENOENT ? 0 : -1;
    }
    int result = read_book(file, book);
    if (fclose(file) != 0 || result != 0) {
        book->count = 0;
        return -1;
    }
    return 0;
}

static int write_book(const char *path, const struct aos_contacts *book) {
    FILE *file = fopen(path, "w");
    if (file == NULL) {
        return -1;
    }
    int result = 0;
    for (size_t i = 0; i < book->count; ++i) {
        const struct aos_contact *entry = &book->entries[i];
        if (!aos_contact_valid(entry) || fprintf(file, "%s\t%s\n", entry->name, entry->address) < 0) {
            result = -1;
            break;
        }
    }
    return fclose(file) == 0 ? result : -1;
}

int aos_contacts_save(const char *data_dir, const struct aos_contacts *book) {
    struct paths paths;
    if (book->count > AOS_CONTACTS_MAX || make_paths(&paths, data_dir) != 0) {
        return -1;
    }
    if (write_book(paths.temporary, book) != 0) {
        remove(paths.temporary);
        return -1;
    }

    /* Some Amiga C libraries unlink the destination before renaming. Keep
       the old book under a second name until the new book is in place. */
    FILE *old = fopen(paths.book, "r");
    int moved = old != NULL;
    if ((moved && (fclose(old) != 0 || rename(paths.book, paths.backup) != 0)) || (!moved && errno != ENOENT)) {
        remove(paths.temporary);
        return -1;
    }
    if (rename(paths.temporary, paths.book) != 0) {
        if (moved) {
            rename(paths.backup, paths.book);
        }
        remove(paths.temporary);
        return -1;
    }
    remove(paths.backup);
    return 0;
}
