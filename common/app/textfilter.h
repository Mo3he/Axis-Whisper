/* Filters for whisper's output: non-speech tags and repetition loops. */
#ifndef TEXTFILTER_H
#define TEXTFILTER_H

#include <stdbool.h>
#include <stddef.h>

/* A whole line in [], () or **, or one starting with a musical note. */
bool tf_is_nonspeech(const char *text);

/* At most 20% distinct words over 16 or more: a hallucinated loop. */
bool tf_looks_repetitive(const char *text);

/* When text is a cycle of sentences said again and again ("A. B. A. B. A."),
 * possibly ending in a cut-off repeat, keeps one cycle, in place. Returns
 * whether text changed. */
bool tf_collapse_repeats(char *text);

/* Room for the longest initial prompt: 500 bytes, a space and the end. */
#define INITIAL_PROMPT_MAX 502

/* Turns the "names and terms" setting into whisper's initial prompt: trimmed,
 * cut to size at a character boundary, and starting with a space as OpenAI's
 * whisper does. A blank or non-UTF-8 setting gives "", no prompt. */
void tf_initial_prompt(const char *setting, char *out, size_t out_sz);

#endif
