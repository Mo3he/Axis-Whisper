#include "textfilter.h"

#include <ctype.h>
#include <glib.h>
#include <string.h>

bool tf_is_nonspeech(const char *text) {
    if (text == NULL || text[0] == '\0')
        return true;
    /* Musical notes (U+2669..U+266C) share the UTF-8 prefix E2 99. */
    if ((unsigned char)text[0] == 0xE2 && (unsigned char)text[1] == 0x99)
        return true;
    size_t len = strlen(text);
    if (len >= 2) {
        if (text[0] == '[' && text[len - 1] == ']')
            return true;
        if (text[0] == '(' && text[len - 1] == ')')
            return true;
        /* Asterisk-wrapped stage directions, e.g. "*crying*", "*cackling*". */
        if (text[0] == '*' && text[len - 1] == '*')
            return true;
    }
    return false;
}

/* Conservative so real repetitive speech (numbers, counting) survives. */
bool tf_looks_repetitive(const char *text) {
    gchar **words = g_strsplit(text, " ", -1);
    int total = 0;
    for (int i = 0; words[i] != NULL; i++)
        if (words[i][0] != '\0')
            total++;
    if (total < 16) {
        g_strfreev(words);
        return false;
    }
    int distinct = 0;
    for (int i = 0; words[i] != NULL; i++) {
        if (words[i][0] == '\0')
            continue;
        bool seen = false;
        for (int j = 0; j < i; j++) {
            if (words[j][0] != '\0' && g_ascii_strcasecmp(words[i], words[j]) == 0) {
                seen = true;
                break;
            }
        }
        if (!seen)
            distinct++;
    }
    g_strfreev(words);
    return distinct * 5 <= total;
}

static bool sentence_end(char c) {
    return c == '.' || c == '!' || c == '?';
}

/* Sentences with their end punctuation, trimmed; the last may be unfinished. */
static GPtrArray *split_sentences(const char *text) {
    GPtrArray *out = g_ptr_array_new_with_free_func(g_free);
    size_t start = 0, len = strlen(text);
    for (size_t i = 0; i <= len; i++) {
        if (i < len && !sentence_end(text[i]))
            continue;
        size_t end = i;
        while (end < len && sentence_end(text[end]))
            end++;
        gchar *s = g_strstrip(g_strndup(text + start, end - start));
        if (s[0] != '\0')
            g_ptr_array_add(out, s);
        else
            g_free(s);
        start = end;
        i = end > i ? end - 1 : i;
    }
    return out;
}

/* Letters and digits only, lower case: "North Gate." == "north gate". */
static gchar *norm(const char *s) {
    GString *g = g_string_new(NULL);
    for (; *s; s++)
        if (isalnum((unsigned char)*s) || (unsigned char)*s >= 0x80)
            g_string_append_c(g, (char)tolower((unsigned char)*s));
    return g_string_free(g, FALSE);
}

bool tf_collapse_repeats(char *text) {
    GPtrArray *s = split_sentences(text);
    guint n = s->len;
    GPtrArray *k = g_ptr_array_new_with_free_func(g_free);
    for (guint i = 0; i < n; i++)
        g_ptr_array_add(k, norm(g_ptr_array_index(s, i)));
    guint period = 0;
    for (guint p = 1; p * 2 <= n && !period; p++) {
        bool ok = true;
        for (guint i = 0; i + p < n && ok; i++) {
            const char *a = g_ptr_array_index(k, i), *b = g_ptr_array_index(k, i + p);
            if (i + p == n - 1)
                ok = b[0] != '\0' && g_str_has_prefix(a, b);
            else
                ok = strcmp(a, b) == 0;
        }
        if (ok && n >= 2 * p)
            period = p;
    }
    if (period) {
        GString *g = g_string_new(NULL);
        for (guint i = 0; i < period; i++) {
            if (i)
                g_string_append_c(g, ' ');
            g_string_append(g, g_ptr_array_index(s, i));
        }
        /* One cycle is never longer than the text it came from. */
        memcpy(text, g->str, g->len + 1);
        g_string_free(g, TRUE);
    }
    g_ptr_array_free(k, TRUE);
    g_ptr_array_free(s, TRUE);
    return period != 0;
}

void tf_initial_prompt(const char *setting, char *out, size_t out_sz) {
    out[0] = '\0';
    if (out_sz < 2 || !g_utf8_validate(setting, -1, NULL))
        return;
    gchar *text = g_strstrip(g_strdup(setting));
    if (text[0] != '\0') {
        size_t len = strlen(text);
        if (len > out_sz - 2) {
            const char *cut = g_utf8_find_prev_char(text, text + out_sz - 1);
            len = cut != NULL ? (size_t)(cut - text) : 0;
            text[len] = '\0';
        }
        out[0] = ' ';
        memcpy(out + 1, text, len + 1);
    }
    g_free(text);
}
