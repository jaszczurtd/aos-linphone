#include "aos_test.h"
#include "text.h"

#include <string.h>

#define SMILE        "\xf0\x9f\x99\x82"
#define WINK         "\xf0\x9f\x98\x89"
#define GRIN         "\xf0\x9f\x98\x80"
#define SAD          "\xf0\x9f\x98\xa2"
#define SURPRISED    "\xf0\x9f\x98\xae"
#define HEART        "\xe2\x9d\xa4\xef\xb8\x8f"
#define TECHNOLOGIST "\xf0\x9f\x91\xa9\xe2\x80\x8d\xf0\x9f\x92\xbb"
#define ROCKET       "\xf0\x9f\x9a\x80"
#define KISS         "\xf0\x9f\x98\x98"
#define TONGUE       "\xf0\x9f\x98\x9b"
#define WINK_TONGUE  "\xf0\x9f\x98\x9c"
#define LAUGH        "\xf0\x9f\x98\x82"
#define ROFL         "\xf0\x9f\xa4\xa3"
#define HUG          "\xf0\x9f\xa4\x97"
#define BEER         "\xf0\x9f\x8d\xba"

int main(void) {
    const char *utf8 = "Hello " SMILE " " SMILE HEART TECHNOLOGIST ROCKET;
    const char *draft = "Hello :smile: :smile::heart::technologist:[U+1F680]";
    char output[128];

    aos_text_init();
    aos_text_chat_display(utf8, output, sizeof(output), NULL);
    AOS_CHECK(strcmp(output, draft) == 0, "chat display preserves emoji sequences");
    AOS_CHECK(aos_text_expand_emoji(output, output + 64, 64) == 0 && strcmp(output + 64, utf8) == 0,
              "draft spellings encode the original UTF-8 bytes");
    AOS_CHECK(aos_text_expand_emoji("\\:smile: \\[U+1F680] [U+D800] [U+110000] [U+0000] [U+",
                                    output, sizeof(output)) == 0 &&
                  strcmp(output, ":smile: [U+1F680] [U+D800] [U+110000] [U+0000] [U+") == 0,
              "escaped spellings and invalid Unicode literals stay plain text");

    AOS_CHECK(aos_text_expand_emoji("hi:) :-) https://example.org/:)/x \\:)", output, sizeof(output)) == 0 &&
                  strcmp(output, "hi" SMILE " " SMILE " https://example.org/:)/x :)") == 0,
              "ASCII smiles become Unicode unless escaped or followed by a nondelimiter");
    AOS_CHECK(aos_text_expand_emoji(";) :D :D: :( :() :o ;", output, sizeof(output)) == 0 &&
                  strcmp(output, WINK " " GRIN " " GRIN " " SAD " " SURPRISED " " SURPRISED " ;") == 0,
              "ASCII facial expressions map to distinct Unicode characters, and a semicolon stays punctuation");
    AOS_CHECK(aos_text_expand_emoji("hej:*! :-* :P ;p xD <3", output, sizeof(output)) == 0 &&
                  strcmp(output, "hej" KISS "! " KISS " " TONGUE " " WINK_TONGUE " " LAUGH " " HEART) == 0,
              "classic punctuation shortcuts expand to UTF-8");
    AOS_CHECK(aos_text_expand_emoji("<cmok><całus>:kiss: <rotfl> <przytul> <piwo>", output, sizeof(output)) == 0 &&
                  strcmp(output, KISS KISS KISS " " ROFL " " HUG " " BEER) == 0,
              "Gadu-Gadu shortcuts and the picker spelling expand to the same emoji");
    const char *plain = "0xD model_XD B)2 8-)5 a:*b <30 https://example.org <unknown>";
    AOS_CHECK(aos_text_expand_emoji(plain, output, sizeof(output)) == 0 && strcmp(output, plain) == 0,
              "shortcuts preserve identifiers, numbers, URLs and unknown tags");
    AOS_CHECK(aos_text_expand_emoji("\\:* \\<piwo> \\<3", output, sizeof(output)) == 0 &&
                  strcmp(output, ":* <piwo> <3") == 0,
              "classic shortcuts accept the same escape as other draft spellings");
    const char *icons[AOS_EMOJI_COUNT] = {
        [AOS_EMOJI_SMILE] = "\033O[9876]",
        [AOS_EMOJI_WINK] = "\033O[2345]",
        [AOS_EMOJI_HEART] = "\033O[3456]",
        [AOS_EMOJI_KISS] = "\033O[4567]",
        [AOS_EMOJI_BEER] = "\033O[5678]",
    };
    aos_text_chat_display(":) " SMILE " \033O[1234]", output, sizeof(output), icons);
    AOS_CHECK(strcmp(output, "\033O[9876] \033O[9876]  O[1234]") == 0,
              "both smile spellings use the trusted image and received image escapes stay plain text");
    aos_text_chat_display(";) " WINK " " HEART " :D", output, sizeof(output), icons);
    AOS_CHECK(strcmp(output, "\033O[2345] \033O[2345] \033O[3456] :grin:") == 0,
              "faces and symbols use their images, with a text spelling when the image is missing");
    aos_text_chat_display(":* " KISS " <piwo>" BEER " <rotfl>" HUG, output, sizeof(output), icons);
    AOS_CHECK(strcmp(output, "\033O[4567] \033O[4567] \033O[5678]\033O[5678] :rofl::hug:") == 0,
              "received classic shortcuts and Unicode emoji share images and textual fallbacks");
    aos_text_chat_display("\033b\n" SMILE, output, sizeof(output), NULL);
    AOS_CHECK(strcmp(output, " b :smile:") == 0, "message text cannot inject MUI formatting");
    aos_text_chat_display("x" HEART, output, 5, NULL);
    AOS_CHECK(strcmp(output, "x") == 0, "display truncation keeps the emoji spelling whole");
    AOS_CHECK(aos_text_expand_emoji(":heart:", output, sizeof(HEART) - 1) == -1 && output[0] == '\0',
              "a short send buffer never produces a partial emoji");
    aos_text_chat_display("\xf0", output, sizeof(output), NULL);
    AOS_CHECK(strcmp(output, "[U+FFFD]") == 0, "truncated UTF-8 is handled without reading past the end");

    aos_text_cleanup();
    return aos_test_result();
}
