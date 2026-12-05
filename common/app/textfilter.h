/* Filters for whisper's output: non-speech tags and repetition loops. */
#ifndef TEXTFILTER_H
#define TEXTFILTER_H

#include <stdbool.h>

/* A whole line in [], () or **, or one starting with a musical note. */
bool tf_is_nonspeech(const char *text);

/* At most 20% distinct words over 16 or more: a hallucinated loop. */
bool tf_looks_repetitive(const char *text);

/* When text is a cycle of sentences said again and again ("A. B. A. B. A."),
 * possibly ending in a cut-off repeat, keeps one cycle, in place. Returns
 * whether text changed. */
bool tf_collapse_repeats(char *text);

#endif
