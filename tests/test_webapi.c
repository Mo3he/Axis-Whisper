/* The HTTP requests of the page, of scripts and of other websites. */
#include "settings.h"
#include "transcript.h"
#include "webapi.h"

#include <gio/gio.h>
#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>

#define FORM "Content-Type: application/x-www-form-urlencoded\r\n"
#define SAVE "X-Whisper-Action: save\r\n"

static int failures;
static guint16 api_port, config_port;
static GMainLoop *loop;
static gint applied; /* calls of on_apply() */

static void check(gboolean ok, const char *what) {
    if (!ok) {
        printf("FAIL %s\n", what);
        failures++;
    }
}

static gboolean on_secret(const char *name, const char *value, void *user) {
    GString *last = user;
    g_string_printf(last, "%s=%s", name, value);
    return TRUE;
}

static void on_apply(const char *name, const char *value, void *user) {
    (void)name;
    (void)value;
    (void)user;
    g_atomic_int_inc(&applied);
}

static gboolean is(const char *name, const char *want) {
    gchar *v = settings_get(name);
    gboolean same = g_strcmp0(v, want) == 0;
    g_free(v);
    return same;
}

static guint16 free_port(void) {
    GSocketListener *l = g_socket_listener_new();
    guint16 port = g_socket_listener_add_any_inet_port(l, NULL, NULL);
    g_socket_listener_close(l);
    g_object_unref(l);
    return port;
}

static GSocketConnection *dial(guint16 port) {
    GSocketClient *c = g_socket_client_new();
    g_socket_client_set_timeout(c, 10);
    GSocketConnection *conn = g_socket_client_connect_to_host(c, "127.0.0.1", port, NULL, NULL);
    g_object_unref(c);
    g_assert_nonnull(conn);
    return conn;
}

static void put(GSocketConnection *conn, const char *text) {
    g_output_stream_write_all(g_io_stream_get_output_stream(G_IO_STREAM(conn)), text, strlen(text), NULL, NULL, NULL);
}

/* Sends first, then second a moment later, and returns the whole answer. */
static gchar *ask2(guint16 port, const char *first, const char *second) {
    GSocketConnection *conn = dial(port);
    put(conn, first);
    if (second != NULL) {
        g_usleep(100000);
        put(conn, second);
    }
    gchar buf[8192];
    gsize got = 0;
    g_input_stream_read_all(g_io_stream_get_input_stream(G_IO_STREAM(conn)), buf, sizeof(buf) - 1, &got, NULL, NULL);
    buf[got] = '\0';
    g_object_unref(conn);
    return g_strdup(buf);
}

static gboolean answers(guint16 port, const char *request, const char *status) {
    gchar *a = ask2(port, request, NULL);
    gchar *want = g_strdup_printf("HTTP/1.1 %s ", status);
    gboolean ok = g_str_has_prefix(a, want);
    if (!ok)
        printf("got: %.60s\n", a);
    /* Another website may never read an answer of the settings port. */
    if (port == config_port)
        check(strstr(a, "Access-Control") == NULL, "no CORS header on the settings port");
    g_free(want);
    g_free(a);
    return ok;
}

static gchar *post(const char *headers, const char *body) {
    return g_strdup_printf(
        "POST /config/settings HTTP/1.1\r\nHost: x\r\n" FORM "%sContent-Length: %zu\r\n\r\n%s",
        headers,
        strlen(body),
        body);
}

static gboolean posts(const char *headers, const char *body, const char *status) {
    gchar *request = post(headers, body);
    gboolean ok = answers(config_port, request, status);
    g_free(request);
    return ok;
}

/* Sends part of a request and leaves. */
static void hang_up(const char *part) {
    GSocketConnection *conn = dial(config_port);
    put(conn, part);
    g_object_unref(conn);
}

static void test_settings(GString *secret, const char *path) {
    /* Reading. */
    gchar *a = ask2(config_port, "GET /config/settings HTTP/1.1\r\nHost: x\r\n\r\n", NULL);
    check(g_str_has_prefix(a, "HTTP/1.1 200 ") && strstr(a, "\"Language\":\"en\"") != NULL, "GET lists the settings");
    check(strstr(a, "Access-Control") == NULL, "no CORS header on the list");
    check(strstr(a, "\"MqttPass\":\"\"") != NULL && strstr(a, "kept") == NULL, "a password is not listed");
    g_free(a);
    check(answers(config_port, "GET /config/settings?action=list HTTP/1.1\r\n\r\n", "200"), "the old list address");

    /* What another website, or an old script, can send. */
    check(
        answers(config_port, "GET /config/settings?action=update&Language=sv HTTP/1.1\r\n\r\n", "405"), "old GET link");
    check(
        answers(config_port, "GET /config/settings?Language=sv&action=update HTTP/1.1\r\n" SAVE "\r\n", "405"),
        "old GET link, other order, with the header");
    check(posts("", "Language=sv", "403"), "form without the header");
    check(posts("X-Whisper-Action:\r\n", "Language=sv", "403"), "empty header");
    check(
        answers(
            config_port,
            "OPTIONS /config/settings HTTP/1.1\r\nOrigin: http://other.example\r\n"
            "Access-Control-Request-Headers: x-whisper-action\r\n\r\n",
            "405"),
        "OPTIONS");

    /* Bodies that are not usable. */
    check(answers(config_port, "POST /config/settings HTTP/1.1\r\n" SAVE "\r\n", "411"), "no Content-Length");
    check(
        answers(config_port, "POST /config/settings HTTP/1.1\r\n" SAVE "Content-Length: -5\r\n\r\n", "411"),
        "negative Content-Length");
    check(
        answers(config_port, "POST /config/settings HTTP/1.1\r\n" SAVE "Content-Length: 12x\r\n\r\n", "411"),
        "Content-Length that is no number");
    check(
        answers(
            config_port,
            "POST /config/settings HTTP/1.1\r\n" SAVE "Content-Length: 99999999999999999999\r\n\r\n",
            "411"),
        "Content-Length that does not fit");
    check(
        answers(config_port, "POST /config/settings HTTP/1.1\r\n" SAVE "Content-Length: 65537\r\n\r\n", "413"),
        "Content-Length over the limit");

    /* Clients that leave half way. */
    hang_up("");
    hang_up("POST /config/set");
    hang_up("POST /config/settings HTTP/1.1\r\n" SAVE);
    hang_up("POST /config/settings HTTP/1.1\r\n" SAVE "Content-Length: 50\r\n\r\nLanguage=sv");
    GString *many = g_string_new("POST /config/settings HTTP/1.1\r\n");
    for (int i = 0; i < 101; i++)
        g_string_append(many, "X-Filler: 1\r\n");
    gchar *none = ask2(config_port, many->str, NULL);
    check(none[0] == '\0', "too many headers: hung up");
    g_free(none);
    g_string_free(many, TRUE);

    check(is("Language", "en") && g_atomic_int_get(&applied) == 0, "nothing was changed so far");

    /* Saving. */
    check(
        posts(SAVE, "Language=sv&InitialPrompt=a+b%2Bc%26d%3D1%C3%A5&MqttPass=p%26+1&action=update&Junk=1", "200"),
        "save");
    check(is("Language", "sv"), "a setting");
    check(is("InitialPrompt", "a b+c&d=1\xc3\xa5"), "plus and percent signs in a value");
    check(g_strcmp0(secret->str, "MqttPass=p& 1") == 0 && is("MqttPass", NULL), "password to the protected storage");
    check(is("action", NULL) && is("Junk", NULL), "names that are no setting are left out");
    check(g_atomic_int_get(&applied) == 3, "applied live");
    g_string_assign(secret, "untouched");
    check(
        posts("x-whisper-action: save\r\n", "MqttPass=&Language=de&bad&=x&InitialPrompt=%zz", "200"),
        "header in lower case");
    check(strcmp(secret->str, "untouched") == 0, "an empty password changes nothing");
    check(is("Language", "de") && is("InitialPrompt", "a b+c&d=1\xc3\xa5"), "a broken value is left out");
    check(posts(SAVE, "", "200") && is("Language", "de"), "empty form");

    a = ask2(config_port, "POST /config/settings HTTP/1.1\r\n" SAVE "Content-Length: 11\r\n\r\nLang", "uage=fr");
    check(g_str_has_prefix(a, "HTTP/1.1 200 ") && is("Language", "fr"), "body in two parts");
    g_free(a);
    gchar *big = g_strnfill(65536 - strlen("InitialPrompt="), 'a');
    gchar *form = g_strconcat("InitialPrompt=", big, NULL);
    check(posts(SAVE, form, "200") && is("InitialPrompt", big), "body as long as allowed");
    g_free(form);
    g_free(big);

    gchar *file = NULL;
    check(g_file_get_contents(path, &file, NULL, NULL) && strstr(file, "Language=fr") != NULL, "saved in the file");
    g_free(file);
}

static void test_api(void) {
    gchar *a = ask2(api_port, "GET /api/latest HTTP/1.1\r\nHost: x\r\n\r\n", NULL);
    check(g_str_has_prefix(a, "HTTP/1.1 200 ") && strstr(a, "Access-Control-Allow-Origin: *") != NULL, "latest");
    g_free(a);
    check(answers(api_port, "GET /api/history HTTP/1.1\r\n\r\n", "200"), "history");
    check(answers(api_port, "GET /api/ HTTP/1.1\r\n\r\n", "200"), "list of endpoints");
    /* A viewer's port has no settings. */
    check(answers(api_port, "GET /api/settings HTTP/1.1\r\n\r\n", "404"), "no settings on the API port");
    check(
        answers(api_port, "POST /api/settings HTTP/1.1\r\n" SAVE "Content-Length: 0\r\n\r\n", "405"),
        "no POST on the API port");

    GSocketConnection *conn = dial(api_port);
    put(conn, "GET /api/stream HTTP/1.1\r\nHost: x\r\n\r\n");
    GDataInputStream *in = g_data_input_stream_new(g_io_stream_get_input_stream(G_IO_STREAM(conn)));
    gboolean opened = FALSE, heard = FALSE;
    gchar *line;
    while (!heard && (line = g_data_input_stream_read_line(in, NULL, NULL, NULL)) != NULL) {
        if (!opened && g_str_has_prefix(line, "data: ")) {
            opened = TRUE; /* the latest transcript, sent at once */
            transcript_publish("hello there", TRUE);
        }
        heard = strstr(line, "hello there") != NULL;
        g_free(line);
    }
    check(opened && heard, "stream delivers a new transcript");
    g_object_unref(in);
    g_object_unref(conn);
}

struct job {
    GString *secret;
    const char *path;
};

static gpointer client(gpointer data) {
    struct job *job = data;
    test_settings(job->secret, job->path);
    test_api();
    g_main_loop_quit(loop);
    return NULL;
}

int main(void) {
    static const char *const names[] = {"Language", "InitialPrompt", "MqttPass"};
    static const char *const secrets[] = {"MqttPass"};
    gchar *dir = g_dir_make_tmp("webapi-XXXXXX", NULL);
    gchar *path = g_build_filename(dir, "settings.conf", NULL);
    struct job job = {g_string_new(NULL), path};

    settings_init(path);
    settings_set("Language", "en");
    settings_set("MqttPass", "kept");
    transcript_init();
    api_port = free_port();
    config_port = free_port();
    webapi_start(api_port, TRUE, config_port, names, 3, secrets, 1, on_secret, job.secret, on_apply, NULL);
    loop = g_main_loop_new(NULL, FALSE);
    GThread *t = g_thread_new("client", client, &job);
    g_main_loop_run(loop);
    g_thread_join(t);
    webapi_stop();
    while (g_main_context_iteration(NULL, FALSE))
        ;
    g_main_loop_unref(loop);

    g_string_free(job.secret, TRUE);
    g_unlink(path);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);
    if (failures == 0)
        printf("webapi: all tests passed\n");
    return failures != 0;
}
