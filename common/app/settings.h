/**
 * settings - GKeyFile settings store in the app's localdata directory.
 *
 * Source of truth for the Settings page so it works on devices without
 * param.cgi (e.g. AXIS S3008); axparameter is only a fallback.
 */
#ifndef SETTINGS_H
#define SETTINGS_H

#include <glib.h>

/* Load settings from path; a missing file starts empty. Call once first. */
void settings_init(const char *path);

/* Return the stored value for name, or NULL if absent. Caller frees. */
gchar *settings_get(const char *name);

/* Store name=value in memory. Call settings_save() to persist. Thread-safe. */
void settings_set(const char *name, const char *value);

/* Forget name in memory. Call settings_save() to persist. Thread-safe. */
void settings_remove(const char *name);

/* Puts a password in the camera's protected storage. FALSE when it could not. */
typedef gboolean (*settings_secret_cb)(const char *name, const char *value,
                                       void *user);

/* Store a password through store and forget the copy in the settings file.
 * Without store, or when it fails, the file keeps it. Call settings_save(). */
void settings_store_secret(const char *name, const char *value,
                           settings_secret_cb store, void *user);

/* Move passwords an older version left in the settings file to store. Returns
 * how many were moved; saves the file when it changed. */
guint settings_migrate_secrets(const char *const *names, guint n,
                               settings_secret_cb store, void *user);

/* Persist the in-memory settings to the file. Returns FALSE on error. */
gboolean settings_save(void);

/* Append {"Name":"value",...} to out; names in secret[] get an empty value. */
void settings_to_json(GString *out, const char *const *names, guint n,
                      const char *const *secret, guint n_secret);

#endif /* SETTINGS_H */
