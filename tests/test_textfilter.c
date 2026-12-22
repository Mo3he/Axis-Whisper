/* Unit tests for common/app/textfilter.c. */
#include <stdio.h>
#include <string.h>

#include "textfilter.h"

static int failures;

static void check_collapse(const char *in, const char *want) {
    char buf[1024];
    strcpy(buf, in);
    bool changed = tf_collapse_repeats(buf);
    if (strcmp(buf, want) != 0 || changed != (strcmp(in, want) != 0)) {
        printf("FAIL collapse(\"%s\") = \"%s\", want \"%s\"\n", in, buf, want);
        failures++;
    }
}

int main(void) {
    /* A looped sentence pair, cut off mid-repeat (seen on an AXIS P3288-LV). */
    check_collapse(
        "Good morning. A delivery truck in waving at the North Gate. Good morning. "
        "A delivery truck in waving at the north gate. Good morning. A delivery truck in wa",
        "Good morning. A delivery truck in waving at the North Gate.");
    check_collapse("Long day. Long day. Long day. Long day.", "Long day.");
    check_collapse("Stop! Stop! Stop!", "Stop!");
    /* Not a loop: left alone. */
    check_collapse("One. Two. Three.", "One. Two. Three.");
    check_collapse("Gate open. Truck in. Gate open.", "Gate open. Truck in. Gate open.");
    check_collapse("no punctuation at all here", "no punctuation at all here");
    check_collapse("", "");

    /* A word loop without sentences stays repetitive, so it is still dropped. */
    char words[] = "the the the the the the the the the the the the the the the the the the";
    tf_collapse_repeats(words);
    if (!tf_looks_repetitive(words)) {
        printf("FAIL word loop no longer looks repetitive\n");
        failures++;
    }
    if (tf_looks_repetitive(
            "one two three four five six seven eight nine ten eleven twelve thirteen "
            "fourteen fifteen sixteen")) {
        printf("FAIL counting looks repetitive\n");
        failures++;
    }
    if (!tf_is_nonspeech("[MUSIC]") || !tf_is_nonspeech("*crying*") || tf_is_nonspeech("Hello (there)")) {
        printf("FAIL nonspeech\n");
        failures++;
    }

    char prompt[8];
    static const struct {
        const char *in, *want;
    } prompts[] = {
        {"", ""},
        {"   ", ""},
        {"  Dock 4 ", " Dock 4"},
        {"abcdef", " abcdef"},
        {"abcdefg", " abcdef"},      /* cut to 6 bytes */
        {"abcde\xc3\xa9", " abcde"}, /* never half a character */
        {"abcd\xc3\xa9", " abcd\xc3\xa9"},
        {"abcd\xc3\xa9x", " abcd\xc3\xa9"},
        {"bad \xff", ""},
    };
    for (size_t i = 0; i < sizeof(prompts) / sizeof(prompts[0]); i++) {
        tf_initial_prompt(prompts[i].in, prompt, sizeof(prompt));
        if (strcmp(prompt, prompts[i].want) != 0) {
            printf("FAIL initial prompt \"%s\" = \"%s\", want \"%s\"\n", prompts[i].in, prompt, prompts[i].want);
            failures++;
        }
    }
    printf("%s\n", failures ? "textfilter: FAILED" : "textfilter: ok");
    return failures ? 1 : 0;
}
