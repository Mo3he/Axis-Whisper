/* Passwords must leave the settings file as soon as protected storage works. */
#include "settings.h"

#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>

static int failures;
static gboolean store_works;
static GHashTable *protected_values;

static void check(gboolean ok, const char *what) {
    if (!ok) {
        printf("FAIL %s\n", what);
        failures++;
    }
}

static gboolean fake_store(const char *name, const char *value, void *user) {
    check(user == &store_works, "user pointer passed on");
    if (store_works)
        g_hash_table_insert(protected_values, g_strdup(name), g_strdup(value));
    return store_works;
}

static gboolean file_has(const char *path, const char *text) {
    gchar *all = NULL;
    if (!g_file_get_contents(path, &all, NULL, NULL))
        return FALSE;
    gboolean found = strstr(all, text) != NULL;
    g_free(all);
    return found;
}

static gboolean is(const char *name, const char *want) {
    gchar *v = settings_get(name);
    gboolean same = g_strcmp0(v, want) == 0;
    g_free(v);
    return same;
}

int main(void) {
    static const char *const secrets[] = {"MqttPass", "RemoteAudioPass"};
    protected_values = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    gchar *dir = g_dir_make_tmp("settings-XXXXXX", NULL);
    gchar *path = g_build_filename(dir, "settings.conf", NULL);

    /* An older version's file: one password, one empty. */
    g_file_set_contents(path, "[Whisper_Subtitles]\nMqttHost=broker\nMqttPass=old-one\nRemoteAudioPass=\n", -1, NULL);
    settings_init(path);

    store_works = FALSE;
    check(settings_migrate_secrets(secrets, 2, fake_store, &store_works) == 0, "nothing moved when the store fails");
    check(file_has(path, "old-one"), "password kept in the file when the store fails");
    check(settings_migrate_secrets(secrets, 2, NULL, NULL) == 0 && is("MqttPass", "old-one"), "no store: password kept");

    store_works = TRUE;
    check(settings_migrate_secrets(secrets, 2, fake_store, &store_works) == 1, "one password moved");
    check(g_strcmp0(g_hash_table_lookup(protected_values, "MqttPass"), "old-one") == 0, "moved password is the old one");
    check(!g_hash_table_contains(protected_values, "RemoteAudioPass"), "an empty copy does not erase the protected one");
    check(!file_has(path, "old-one") && !file_has(path, "MqttPass") && !file_has(path, "RemoteAudioPass"), "file has no password left");
    check(file_has(path, "MqttHost=broker"), "other settings stay");
    check(settings_migrate_secrets(secrets, 2, fake_store, &store_works) == 0, "second start moves nothing");

    settings_store_secret("MqttPass", "new-one", fake_store, &store_works);
    settings_save();
    check(g_strcmp0(g_hash_table_lookup(protected_values, "MqttPass"), "new-one") == 0, "new password protected");
    check(!file_has(path, "new-one"), "new password not in the file");

    store_works = FALSE;
    settings_store_secret("MqttPass", "fallback", fake_store, &store_works);
    settings_save();
    check(file_has(path, "fallback"), "file used when the store fails");
    store_works = TRUE;
    settings_store_secret("MqttPass", "later", fake_store, &store_works);
    settings_save();
    check(!file_has(path, "fallback") && is("MqttPass", NULL), "old copy removed once the store works");

    g_unlink(path);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);
    g_hash_table_destroy(protected_values);
    printf("%s\n", failures ? "settings: FAILED" : "settings: ok");
    return failures ? 1 : 0;
}
