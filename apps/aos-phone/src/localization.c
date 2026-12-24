#include "localization.h"
#include "text.h"

#include <proto/exec.h>
#include <utility/tagitem.h>

#ifdef __AROS__
#define __LOCALE_NOLIBBASE__
#define __aros_getbase_LocaleBase() (LocaleBase)
static struct LocaleBase *LocaleBase;
#else
#define __NOLIBBASE__
#ifdef __amigaos4__
#define __NOGLOBALIFACE__
static struct LocaleIFace *ILocale;
#endif
static struct Library *LocaleBase;
#endif
#include <proto/locale.h>

#include <stdlib.h>
#include <string.h>

static const char *const english[] = {
#define AOS_MESSAGE(id, number, text) [id] = text,
#include "aos-phone-messages.inc"
#undef AOS_MESSAGE
};

enum { MESSAGE_COUNT = sizeof(english) / sizeof(english[0]) };

static struct Catalog *catalog;
static const char *translations[MESSAGE_COUNT];
static char *labels[MESSAGE_COUNT];

/* The formatted messages use %s, %d and %.*s. Keep their argument order
   and types when a catalog supplies the format. */
static int same_format(const char *original, const char *translated) {
    while ((original = strchr(original, '%')) != NULL) {
        translated = strchr(translated, '%');
        size_t length = original[1] == '.' ? 4 : 2;
        if (translated == NULL || strncmp(original, translated, length) != 0) {
            return 0;
        }
        original += length;
        translated += length;
    }
    return strchr(translated, '%') == NULL;
}

void aos_localization_open(void) {
    LocaleBase = (APTR)OpenLibrary((CONST_STRPTR) "locale.library", 38);
    if (LocaleBase == NULL) {
        return;
    }
#ifdef __amigaos4__
    ILocale = (struct LocaleIFace *)GetInterface(LocaleBase, (CONST_STRPTR) "main", 1, NULL);
    if (ILocale == NULL) {
        return;
    }
#endif
    struct TagItem tags[] = {{OC_BuiltInLanguage, (IPTR) "english"},
                             {OC_Version, 1},
#ifdef __amigaos4__
                             /* Keeps the catalog in UTF-8 (IANA number 106) as on the other systems:
                                locale.library would convert it to the system code page. */
                             {OC_WantedCodeSet, 106},
#endif
                             {TAG_DONE, 0}};
    catalog = OpenCatalogA(NULL, (CONST_STRPTR) "aos-phone.catalog", tags);
    if (catalog == NULL) {
        return;
    }
    for (unsigned i = 0; i < MESSAGE_COUNT; ++i) {
        if (english[i] == NULL) {
            continue;
        }
        const char *translated = (const char *)GetCatalogStr(catalog, i, (CONST_STRPTR)english[i]);
        if (translated != english[i] && translated != NULL && translated[0] != '\0' &&
            same_format(english[i], translated)) {
            translations[i] = translated;
        }
    }
}

void aos_localization_close(void) {
    for (unsigned i = 0; i < MESSAGE_COUNT; ++i) {
        free(labels[i]);
        labels[i] = NULL;
        translations[i] = NULL;
    }
    if (catalog != NULL) {
        CloseCatalog(catalog);
        catalog = NULL;
    }
#ifdef __amigaos4__
    if (ILocale != NULL) {
        DropInterface((struct Interface *)ILocale);
        ILocale = NULL;
    }
#endif
    if (LocaleBase != NULL) {
        CloseLibrary((struct Library *)LocaleBase);
        LocaleBase = NULL;
    }
}

const char *aos_english(enum aos_message_id id) {
    return english[id];
}

const char *aos_message(enum aos_message_id id) {
    return translations[id] != NULL ? translations[id] : english[id];
}

const char *aos_label(enum aos_message_id id) {
    const char *translated = translations[id];
    if (translated == NULL) {
        return english[id];
    }
    /* MUI borrows many labels and help strings for the lifetime of the GUI. */
    if (labels[id] == NULL) {
        size_t size = 2 * strlen(translated) + 1;
        labels[id] = malloc(size);
        if (labels[id] == NULL) {
            return english[id];
        }
        aos_text_from_utf8(translated, labels[id], size);
    }
    return labels[id];
}
